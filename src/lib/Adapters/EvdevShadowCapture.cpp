#include "AutoLayoutLib/Adapters/EvdevShadowCapture.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <iostream>

#if defined(__linux__)
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace autolayout::adapters {

  namespace {

#if defined(__linux__)
    bool testBit(int bit, const unsigned char *array) noexcept {
      return (array[bit / 8] & (1U << (bit % 8))) != 0;
    }

    bool isKeyboardDevice(int fd) noexcept {
      unsigned char keyBits[(KEY_MAX / 8) + 1]{};
      if (::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) < 0) {
        return false;
      }
      return testBit(KEY_A, keyBits) && testBit(KEY_Z, keyBits) && testBit(KEY_SPACE, keyBits);
    }

    std::string usBaseCharForKeyCode(int code, bool shift) {
      switch (code) {
      case KEY_A: return shift ? "A" : "a";
      case KEY_B: return shift ? "B" : "b";
      case KEY_C: return shift ? "C" : "c";
      case KEY_D: return shift ? "D" : "d";
      case KEY_E: return shift ? "E" : "e";
      case KEY_F: return shift ? "F" : "f";
      case KEY_G: return shift ? "G" : "g";
      case KEY_H: return shift ? "H" : "h";
      case KEY_I: return shift ? "I" : "i";
      case KEY_J: return shift ? "J" : "j";
      case KEY_K: return shift ? "K" : "k";
      case KEY_L: return shift ? "L" : "l";
      case KEY_M: return shift ? "M" : "m";
      case KEY_N: return shift ? "N" : "n";
      case KEY_O: return shift ? "O" : "o";
      case KEY_P: return shift ? "P" : "p";
      case KEY_Q: return shift ? "Q" : "q";
      case KEY_R: return shift ? "R" : "r";
      case KEY_S: return shift ? "S" : "s";
      case KEY_T: return shift ? "T" : "t";
      case KEY_U: return shift ? "U" : "u";
      case KEY_V: return shift ? "V" : "v";
      case KEY_W: return shift ? "W" : "w";
      case KEY_X: return shift ? "X" : "x";
      case KEY_Y: return shift ? "Y" : "y";
      case KEY_Z: return shift ? "Z" : "z";
      case KEY_1: return shift ? "!" : "1";
      case KEY_2: return shift ? "@" : "2";
      case KEY_3: return shift ? "#" : "3";
      case KEY_4: return shift ? "$" : "4";
      case KEY_5: return shift ? "%" : "5";
      case KEY_6: return shift ? "^" : "6";
      case KEY_7: return shift ? "&" : "7";
      case KEY_8: return shift ? "*" : "8";
      case KEY_9: return shift ? "(" : "9";
      case KEY_0: return shift ? ")" : "0";
      case KEY_MINUS: return shift ? "_" : "-";
      case KEY_EQUAL: return shift ? "+" : "=";
      case KEY_LEFTBRACE: return shift ? "{" : "[";
      case KEY_RIGHTBRACE: return shift ? "}" : "]";
      case KEY_SEMICOLON: return shift ? ":" : ";";
      case KEY_APOSTROPHE: return shift ? "\"" : "'";
      case KEY_GRAVE: return shift ? "~" : "`";
      case KEY_BACKSLASH: return shift ? "|" : "\\";
      case KEY_COMMA: return shift ? "<" : ",";
      case KEY_DOT: return shift ? ">" : ".";
      case KEY_SLASH: return shift ? "?" : "/";
      default: return {};
      }
    }

    std::string toUpperCzDiacritic(std::string_view lower) {
      if (lower == "ď") {
        return "Ď";
      }
      if (lower == "ň") {
        return "Ň";
      }
      if (lower == "ó") {
        return "Ó";
      }
      if (lower == "ť") {
        return "Ť";
      }
      return std::string(lower);
    }
#endif

  } // namespace

  bool EvdevShadowCapture::isFatalPollRevents(short revents) noexcept {
#if defined(__linux__)
    return (revents & (POLLERR | POLLHUP | POLLNVAL)) != 0;
#else
    (void)revents;
    return false;
#endif
  }

  EvdevShadowCapture::EvdevShadowCapture(core::LayoutMap layoutMap)
      : layoutMap_(std::move(layoutMap)) {}

  EvdevShadowCapture::~EvdevShadowCapture() { stop(); }

  void EvdevShadowCapture::setActiveLayout(std::string_view xkbLayout) {
    std::lock_guard<std::mutex> lock(mutex_);
    activeLayout_ = std::string(xkbLayout);
  }

  std::vector<std::string> EvdevShadowCapture::openedDevices() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::string> paths;
    paths.reserve(devices_.size());
    for (const auto &dev : devices_) {
      paths.push_back(dev.path);
    }
    return paths;
  }

  std::string EvdevShadowCapture::translateKeyCode(int code, bool shift, bool rightAlt,
                                                   bool *outUsedRalt) const {
    if (outUsedRalt != nullptr) {
      *outUsedRalt = false;
    }
#if !defined(__linux__)
    (void)code;
    (void)shift;
    (void)rightAlt;
    return {};
#else
    std::string layout;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      layout = activeLayout_;
    }
    const bool isCzLayout = (layout == layoutMap_.profile().xkbLayout);
    if (rightAlt && isCzLayout) {
      const std::string lowerUs = usBaseCharForKeyCode(code, false);
      if (!lowerUs.empty()) {
        const auto &raltMap = layoutMap_.profile().raltDiacritics;
        if (const auto it = raltMap.find(lowerUs); it != raltMap.end()) {
          if (outUsedRalt != nullptr) {
            *outUsedRalt = true;
          }
          return shift ? toUpperCzDiacritic(it->second) : it->second;
        }
      }
    }

    const std::string us = usBaseCharForKeyCode(code, shift);
    if (us.empty()) {
      return {};
    }
    if (isCzLayout && !shift) {
      return layoutMap_.mapUsToLocal(us);
    }
    return us;
#endif
  }

  void EvdevShadowCapture::rescanDevicesLocked(bool logChanges) {
#if !defined(__linux__)
    (void)logChanges;
#else
    const std::filesystem::path inputDir("/dev/input");
    std::error_code ec;
    if (!std::filesystem::is_directory(inputDir, ec)) {
      return;
    }

    // Drop any open device whose path was deleted or replaced by a new inode.
    for (auto it = devices_.begin(); it != devices_.end();) {
      struct stat pathSt{};
      const bool exists = (::stat(it->path.c_str(), &pathSt) == 0);
      const bool sameNode = exists && static_cast<std::uint64_t>(pathSt.st_dev) == it->dev &&
                            static_cast<std::uint64_t>(pathSt.st_ino) == it->ino;
      if (!sameNode) {
        if (logChanges) {
          std::cout << "[capture] detached " << it->path << std::endl;
        }
        if (it->fd >= 0) {
          ::close(it->fd);
        }
        it = devices_.erase(it);
      } else {
        ++it;
      }
    }

    for (const auto &entry : std::filesystem::directory_iterator(inputDir, ec)) {
      const std::string name = entry.path().filename().string();
      if (name.rfind("event", 0) != 0) {
        continue;
      }
      const std::string pathStr = entry.path().string();

      struct stat st{};
      if (::stat(pathStr.c_str(), &st) != 0) {
        continue;
      }
      const auto devId = static_cast<std::uint64_t>(st.st_dev);
      const auto inoId = static_cast<std::uint64_t>(st.st_ino);

      const bool alreadyOpen =
          std::any_of(devices_.begin(), devices_.end(),
                      [&](const OpenDevice &d) { return d.dev == devId && d.ino == inoId; });
      if (alreadyOpen) {
        continue;
      }

      const int fd = ::open(pathStr.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (fd < 0) {
        continue;
      }
      struct stat fdSt{};
      if (::fstat(fd, &fdSt) != 0 || !isKeyboardDevice(fd)) {
        ::close(fd);
        continue;
      }

      devices_.push_back(OpenDevice{
          fd,
          pathStr,
          static_cast<std::uint64_t>(fdSt.st_dev),
          static_cast<std::uint64_t>(fdSt.st_ino),
      });
      if (logChanges) {
        std::cout << "[capture] attached " << pathStr << std::endl;
      }
    }
#endif
  }

  bool EvdevShadowCapture::start() {
#if !defined(__linux__)
    return false;
#else
    if (running_.exchange(true)) {
      return true;
    }

    const std::filesystem::path inputDir("/dev/input");
    if (!std::filesystem::is_directory(inputDir)) {
      running_ = false;
      return false;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      inotifyFd_ = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
      if (inotifyFd_ >= 0) {
        (void)::inotify_add_watch(inotifyFd_, "/dev/input", IN_CREATE | IN_ATTRIB | IN_DELETE);
      }
      rescanDevicesLocked(false);
    }

    thread_ = std::thread(&EvdevShadowCapture::runLoop, this);
    return true;
#endif
  }

  void EvdevShadowCapture::stop() {
#if defined(__linux__)
    if (!running_.exchange(false)) {
      return;
    }
    if (thread_.joinable()) {
      thread_.join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (inotifyFd_ >= 0) {
      ::close(inotifyFd_);
      inotifyFd_ = -1;
    }
    for (auto &dev : devices_) {
      if (dev.fd >= 0) {
        ::close(dev.fd);
        dev.fd = -1;
      }
    }
    devices_.clear();
#endif
  }

  void EvdevShadowCapture::runLoop() {
#if defined(__linux__)
    bool leftShift = false;
    bool rightShift = false;
    bool leftCtrl = false;
    bool rightCtrl = false;
    bool leftAlt = false;
    bool rightAlt = false;
    bool leftMeta = false;
    bool rightMeta = false;

    auto resetModifiers = [&]() {
      leftShift = false;
      rightShift = false;
      leftCtrl = false;
      rightCtrl = false;
      leftAlt = false;
      rightAlt = false;
      leftMeta = false;
      rightMeta = false;
    };

    auto lastRescan = std::chrono::steady_clock::now();

    while (running_.load()) {
      std::vector<pollfd> pfds;
      std::vector<int> deviceFds;
      int watchFd = -1;
      {
        std::lock_guard<std::mutex> lock(mutex_);
        watchFd = inotifyFd_;
        if (watchFd >= 0) {
          pfds.push_back(pollfd{watchFd, POLLIN, 0});
        }
        deviceFds.reserve(devices_.size());
        for (const auto &dev : devices_) {
          pfds.push_back(pollfd{dev.fd, POLLIN, 0});
          deviceFds.push_back(dev.fd);
        }
      }

      if (pfds.empty()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        std::lock_guard<std::mutex> lock(mutex_);
        rescanDevicesLocked(true);
        lastRescan = std::chrono::steady_clock::now();
        continue;
      }

      const int rc = ::poll(pfds.data(), pfds.size(), 250);
      bool needsRescan = false;
      std::vector<int> deadFds;

      if (rc > 0) {
        std::size_t idx = 0;
        if (watchFd >= 0) {
          const auto &wpfd = pfds[idx++];
          if (isFatalPollRevents(wpfd.revents)) {
            std::lock_guard<std::mutex> lock(mutex_);
            if (inotifyFd_ >= 0) {
              ::close(inotifyFd_);
              inotifyFd_ = -1;
            }
          } else if ((wpfd.revents & POLLIN) != 0) {
            char inotifyBuf[4096];
            while (::read(watchFd, inotifyBuf, sizeof(inotifyBuf)) > 0) {
            }
            needsRescan = true;
          }
        }

        for (std::size_t i = 0; i < deviceFds.size(); ++i, ++idx) {
          const auto &pfd = pfds[idx];
          const int devFd = deviceFds[i];

          if (isFatalPollRevents(pfd.revents)) {
            deadFds.push_back(devFd);
            needsRescan = true;
            resetModifiers();
            continue;
          }
          if ((pfd.revents & POLLIN) == 0) {
            continue;
          }

          struct input_event ev{};
          while (true) {
            const ssize_t n = ::read(devFd, &ev, sizeof(ev));
            if (n < 0) {
              if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
              }
              if (errno == ENODEV || errno == EIO || errno == EBADF) {
                deadFds.push_back(devFd);
                needsRescan = true;
                resetModifiers();
              }
              break;
            }
            if (n != static_cast<ssize_t>(sizeof(ev))) {
              break;
            }
            if (ev.type != EV_KEY) {
              continue;
            }

            const bool down = (ev.value == 1);
            const bool repeat = (ev.value == 2);
            const bool up = (ev.value == 0);

            if (ev.code == KEY_LEFTSHIFT) {
              leftShift = !up;
              continue;
            }
            if (ev.code == KEY_RIGHTSHIFT) {
              rightShift = !up;
              continue;
            }
            if (ev.code == KEY_LEFTCTRL) {
              leftCtrl = !up;
              continue;
            }
            if (ev.code == KEY_RIGHTCTRL) {
              rightCtrl = !up;
              continue;
            }
            if (ev.code == KEY_LEFTALT) {
              leftAlt = !up;
              continue;
            }
            if (ev.code == KEY_RIGHTALT) {
              rightAlt = !up;
              continue;
            }
            if (ev.code == KEY_LEFTMETA) {
              leftMeta = !up;
              continue;
            }
            if (ev.code == KEY_RIGHTMETA) {
              rightMeta = !up;
              continue;
            }

            if (!down && !(repeat && ev.code == KEY_BACKSPACE)) {
              continue;
            }

            if (ev.code == KEY_LEFT || ev.code == KEY_RIGHT || ev.code == KEY_UP ||
                ev.code == KEY_DOWN || ev.code == KEY_HOME || ev.code == KEY_END) {
              CursorCallback cb;
              {
                std::lock_guard<std::mutex> lock(mutex_);
                cb = cursorCallback_;
              }
              if (cb) {
                cb();
              }
              continue;
            }

            protocol::KeyStrokeEvent ks;
            ks.scancode = static_cast<std::uint32_t>(ev.code);
            ks.ctrl = leftCtrl || rightCtrl;
            ks.alt = leftAlt || rightAlt;
            ks.super = leftMeta || rightMeta;
            ks.shift = leftShift || rightShift;

            if (ev.code == KEY_BACKSPACE) {
              ks.keysym = 0xff08U;
            } else if (ev.code == KEY_ENTER || ev.code == KEY_KPENTER) {
              ks.keysym = 0xff0dU;
            } else if (ev.code == KEY_SPACE) {
              ks.utf8 = " ";
            } else if (ev.code == KEY_TAB) {
              ks.utf8 = "\t";
            } else {
              bool usedRalt = false;
              ks.utf8 = translateKeyCode(ev.code, ks.shift,
                                         rightAlt && !leftAlt && !ks.ctrl && !ks.super, &usedRalt);
              ks.alt = leftAlt || (rightAlt && !usedRalt);
            }

            KeyCallback cb;
            {
              std::lock_guard<std::mutex> lock(mutex_);
              cb = keyCallback_;
            }
            if (cb) {
              cb(ks);
            }
          }
        }
      }

      const auto now = std::chrono::steady_clock::now();
      const bool periodicDue =
          std::chrono::duration_cast<std::chrono::seconds>(now - lastRescan).count() >= 2;

      if (!deadFds.empty() || needsRescan || periodicDue) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!deadFds.empty()) {
          for (auto it = devices_.begin(); it != devices_.end();) {
            if (std::find(deadFds.begin(), deadFds.end(), it->fd) != deadFds.end()) {
              std::cout << "[capture] detached " << it->path << std::endl;
              if (it->fd >= 0) {
                ::close(it->fd);
              }
              it = devices_.erase(it);
            } else {
              ++it;
            }
          }
        }
        rescanDevicesLocked(true);
        lastRescan = now;
      }
    }
#endif
  }

  void EvdevShadowCapture::onKeyStroke(KeyCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    keyCallback_ = std::move(callback);
  }

  void EvdevShadowCapture::onCursorMoved(CursorCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    cursorCallback_ = std::move(callback);
  }

  void EvdevShadowCapture::onExternalPaste(PasteCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    pasteCallback_ = std::move(callback);
  }

} // namespace autolayout::adapters

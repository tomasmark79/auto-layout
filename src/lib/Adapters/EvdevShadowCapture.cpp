#include "AutoLayoutLib/Adapters/EvdevShadowCapture.hpp"

#include <cctype>
#include <filesystem>

#if defined(__linux__)
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/ioctl.h>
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
#endif

  } // namespace

  EvdevShadowCapture::EvdevShadowCapture(core::LayoutMap layoutMap)
      : layoutMap_(std::move(layoutMap)) {}

  EvdevShadowCapture::~EvdevShadowCapture() {
    stop();
  }

  void EvdevShadowCapture::setActiveLayout(std::string_view xkbLayout) {
    std::lock_guard<std::mutex> lock(mutex_);
    activeLayout_ = std::string(xkbLayout);
  }

  std::vector<std::string> EvdevShadowCapture::openedDevices() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return devicePaths_;
  }

  std::string EvdevShadowCapture::translateKeyCode(int code, bool shift) const {
#if !defined(__linux__)
    (void)code;
    (void)shift;
    return {};
#else
    const std::string us = usBaseCharForKeyCode(code, shift);
    if (us.empty()) {
      return {};
    }
    std::string layout;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      layout = activeLayout_;
    }
    if (layout == layoutMap_.profile().xkbLayout && !shift) {
      return layoutMap_.mapUsToLocal(us);
    }
    return us;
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

    std::vector<int> foundFds;
    std::vector<std::string> foundPaths;
    for (const auto &entry : std::filesystem::directory_iterator(inputDir)) {
      const std::string name = entry.path().filename().string();
      if (name.rfind("event", 0) != 0) {
        continue;
      }
      const int fd = ::open(entry.path().c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (fd < 0) {
        continue;
      }
      if (isKeyboardDevice(fd)) {
        foundFds.push_back(fd);
        foundPaths.push_back(entry.path().string());
      } else {
        ::close(fd);
      }
    }

    if (foundFds.empty()) {
      running_ = false;
      return false;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      fds_ = std::move(foundFds);
      devicePaths_ = std::move(foundPaths);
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
    for (int fd : fds_) {
      if (fd >= 0) {
        ::close(fd);
      }
    }
    fds_.clear();
    devicePaths_.clear();
#endif
  }

  void EvdevShadowCapture::runLoop() {
#if defined(__linux__)
    std::vector<struct pollfd> pfds;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      pfds.reserve(fds_.size());
      for (int fd : fds_) {
        pfds.push_back(pollfd{fd, POLLIN, 0});
      }
    }

    bool leftShift = false;
    bool rightShift = false;
    bool leftCtrl = false;
    bool rightCtrl = false;
    bool leftAlt = false;
    bool rightAlt = false;
    bool leftMeta = false;
    bool rightMeta = false;

    while (running_.load()) {
      const int rc = ::poll(pfds.data(), pfds.size(), 100);
      if (rc <= 0) {
        continue;
      }

      for (const auto &pfd : pfds) {
        if ((pfd.revents & POLLIN) == 0) {
          continue;
        }
        struct input_event ev {};
        while (::read(pfd.fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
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
            ks.utf8 = translateKeyCode(ev.code, ks.shift);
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

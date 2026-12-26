#include "AutoLayoutLib/Adapters/UmbrielAdapter.hpp"

#include <algorithm>
#include <cctype>
#include <nlohmann/json.hpp>

#if defined(__linux__)
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace autolayout::adapters {

  namespace {

    std::string toLowerAscii(std::string_view s) {
      std::string out;
      out.reserve(s.size());
      for (char ch : s) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
      }
      return out;
    }

  } // namespace

  UmbrielAdapter::~UmbrielAdapter() { stop(); }

  std::string UmbrielAdapter::mapLayoutDisplayName(std::string_view displayName) {
    const std::string lower = toLowerAscii(displayName);
    if (lower.find("czenglish") != std::string::npos || lower.find("czech") != std::string::npos ||
        lower == "cze" || lower == "cz") {
      return "cze";
    }
    if (lower.find("english") != std::string::npos || lower.find("us") != std::string::npos) {
      return "us";
    }
    return std::string(displayName);
  }

  protocol::ContentPurpose UmbrielAdapter::classifyPurpose(std::string_view appId) {
    const std::string lower = toLowerAscii(appId);
    if (lower == "kitty" || lower == "alacritty" || lower == "foot" || lower == "wezterm" ||
        lower == "org.gnome.terminal" || lower == "com.mitchellh.ghostty") {
      return protocol::ContentPurpose::Terminal;
    }
    // VM viewers and remote-desktop clients forward raw scancodes to the guest OS;
    // running host-side wtype injection against them causes garbled digits/double-edits.
    if (lower.find("virt-manager") != std::string::npos ||
        lower.find("virt-viewer") != std::string::npos ||
        lower.find("remote-viewer") != std::string::npos ||
        lower.find("qemu") != std::string::npos ||
        lower.find("looking-glass") != std::string::npos ||
        lower.find("remmina") != std::string::npos || lower.find("freerdp") != std::string::npos ||
        lower.find("rdp") != std::string::npos || lower.find("rustdesk") != std::string::npos ||
        lower.find("anydesk") != std::string::npos ||
        lower.find("vncviewer") != std::string::npos ||
        lower.find("moonlight") != std::string::npos ||
        lower.find("virtualbox") != std::string::npos ||
        lower.find("vmware") != std::string::npos) {
      return protocol::ContentPurpose::Terminal;
    }
    if (lower == "org.keepassxc.keepassxc" || lower == "bitwarden" || lower == "1password") {
      return protocol::ContentPurpose::Password;
    }
    return protocol::ContentPurpose::Normal;
  }

  UmbrielParsedEvent UmbrielAdapter::parseUmbrielEventLine(std::string_view jsonLine) {
    UmbrielParsedEvent out;
    const auto parsed = nlohmann::json::parse(jsonLine, nullptr, false);
    if (parsed.is_discarded() || !parsed.is_object()) {
      return out;
    }

    const std::string event = parsed.value("event", "");
    if (!parsed.contains("data")) {
      return out;
    }
    const auto &data = parsed["data"];

    if (event == "keyboard_layout" && data.is_object()) {
      if (data.contains("names") && data["names"].is_array() && data.contains("current_index")) {
        const auto idx = data["current_index"].get<std::size_t>();
        if (idx < data["names"].size() && data["names"][idx].is_string()) {
          out.layout = mapLayoutDisplayName(data["names"][idx].get<std::string>());
        }
      }
    } else if (event == "windows" && data.is_array()) {
      for (const auto &win : data) {
        if (!win.is_object()) {
          continue;
        }
        if (win.value("active", false)) {
          protocol::FocusContext ctx;
          ctx.appId = win.value("app_id", "");
          ctx.windowTitle = win.value("title", "");
          ctx.purpose = classifyPurpose(ctx.appId);
          ctx.windowId = win.value("id", "");
          out.focus = std::move(ctx);
          break;
        }
      }
    }

    return out;
  }

  bool UmbrielAdapter::start() {
#if !defined(__linux__)
    return false;
#else
    if (running_.exchange(true)) {
      return true;
    }

    int fds[2]{-1, -1};
    if (::pipe2(fds, O_CLOEXEC) != 0) {
      running_ = false;
      return false;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
      ::close(fds[0]);
      ::close(fds[1]);
      running_ = false;
      return false;
    }
    if (pid == 0) {
      ::dup2(fds[1], STDOUT_FILENO);
      ::close(fds[0]);
      ::close(fds[1]);
      const int devNull = ::open("/dev/null", O_WRONLY);
      if (devNull >= 0) {
        ::dup2(devNull, STDERR_FILENO);
        ::close(devNull);
      }
      char *const argv[] = {
          const_cast<char *>("umbriel"),
          const_cast<char *>("subscribe"),
          const_cast<char *>("keyboard_layout,windows"),
          nullptr,
      };
      ::execvp("umbriel", argv);
      _exit(127);
    }

    ::close(fds[1]);
    pipeFd_ = fds[0];
    childPid_ = static_cast<int>(pid);
    readerThread_ = std::thread(&UmbrielAdapter::runSubscribeLoop, this);
    return true;
#endif
  }

  void UmbrielAdapter::stop() {
#if defined(__linux__)
    if (!running_.exchange(false)) {
      return;
    }
    if (childPid_ > 0) {
      ::kill(static_cast<pid_t>(childPid_), SIGTERM);
    }
    if (readerThread_.joinable()) {
      readerThread_.join();
    }
    if (pipeFd_ >= 0) {
      ::close(pipeFd_);
      pipeFd_ = -1;
    }
    if (childPid_ > 0) {
      int status = 0;
      ::waitpid(static_cast<pid_t>(childPid_), &status, 0);
      childPid_ = -1;
    }
#endif
  }

  void UmbrielAdapter::runSubscribeLoop() {
#if defined(__linux__)
    std::string pending;
    char buf[4096];

    while (running_.load()) {
      struct pollfd pfd{};
      pfd.fd = pipeFd_;
      pfd.events = POLLIN;
      const int rc = ::poll(&pfd, 1, 100);
      if (rc < 0) {
        break;
      }
      if (rc == 0) {
        continue;
      }
      if ((pfd.revents & (POLLIN | POLLHUP)) == 0) {
        continue;
      }
      const ssize_t n = ::read(pipeFd_, buf, sizeof(buf));
      if (n <= 0) {
        break;
      }
      pending.append(buf, static_cast<std::size_t>(n));

      std::size_t newlinePos = 0;
      while ((newlinePos = pending.find('\n')) != std::string::npos) {
        const std::string line = pending.substr(0, newlinePos);
        pending.erase(0, newlinePos + 1);
        if (line.empty()) {
          continue;
        }

        const auto parsed = parseUmbrielEventLine(line);
        if (parsed.layout.has_value()) {
          LayoutCallback cb;
          bool changed = false;
          {
            std::lock_guard<std::mutex> lock(mutex_);
            if (activeLayout_ != *parsed.layout) {
              activeLayout_ = *parsed.layout;
              changed = true;
            }
            cb = layoutCallback_;
          }
          if (changed && cb) {
            cb(*parsed.layout);
          }
        }
        if (parsed.focus.has_value()) {
          FocusCallback cb;
          bool changed = false;
          {
            std::lock_guard<std::mutex> lock(mutex_);
            if (focus_.appId != parsed.focus->appId || focus_.windowId != parsed.focus->windowId ||
                focus_.purpose != parsed.focus->purpose) {
              focus_ = *parsed.focus;
              changed = true;
            } else {
              focus_.windowTitle = parsed.focus->windowTitle;
            }
            cb = focusCallback_;
          }
          if (changed && cb) {
            cb(*parsed.focus);
          }
        }
      }
    }
#endif
  }

  protocol::FocusContext UmbrielAdapter::currentFocus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return focus_;
  }

  void UmbrielAdapter::onFocusChanged(FocusCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    focusCallback_ = std::move(callback);
  }

  std::string UmbrielAdapter::currentLayout() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return activeLayout_;
  }

  bool UmbrielAdapter::switchLayout(std::string_view targetXkbLayout) {
#if !defined(__linux__)
    (void)targetXkbLayout;
    return false;
#else
    if (currentLayout() == targetXkbLayout) {
      return true;
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
      return false;
    }
    if (pid == 0) {
      char *const argv[] = {
          const_cast<char *>("umbriel"),
          const_cast<char *>("msg"),
          const_cast<char *>("keyboard-layout-next"),
          nullptr,
      };
      ::execvp("umbriel", argv);
      _exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
  }

  void UmbrielAdapter::onLayoutChanged(LayoutCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    layoutCallback_ = std::move(callback);
  }

} // namespace autolayout::adapters

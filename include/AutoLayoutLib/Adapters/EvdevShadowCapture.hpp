#pragma once

#include "AutoLayoutLib/Adapters/IInputCapture.hpp"
#include "AutoLayoutLib/Core/LayoutMap.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace autolayout::adapters {

  /// Strictly read-only Linux evdev keyboard listener for Shadow / Auto Mode.
  /// Never grabs devices (no EVIOCGRAB) and never writes/injects events.
  /// Handles disconnects (POLLERR/POLLHUP/POLLNVAL/ENODEV) and hotplug rescans.
  class EvdevShadowCapture final : public IInputCapture {
  public:
    explicit EvdevShadowCapture(core::LayoutMap layoutMap);
    ~EvdevShadowCapture() override;

    EvdevShadowCapture(const EvdevShadowCapture &) = delete;
    EvdevShadowCapture &operator=(const EvdevShadowCapture &) = delete;

    [[nodiscard]] static bool isFatalPollRevents(short revents) noexcept;

    void setActiveLayout(std::string_view xkbLayout);
    [[nodiscard]] std::vector<std::string> openedDevices() const;
    [[nodiscard]] std::string translateKeyCode(int code, bool shift, bool rightAlt = false,
                                               bool *outUsedRalt = nullptr) const;

    bool start() override;
    void stop() override;
    void onKeyStroke(KeyCallback callback) override;
    void onCursorMoved(CursorCallback callback) override;
    void onExternalPaste(PasteCallback callback) override;

  private:
    struct OpenDevice {
      int fd{-1};
      std::string path;
      std::uint64_t dev{0};
      std::uint64_t ino{0};
    };

    void runLoop();
    void rescanDevicesLocked(bool logChanges);

    core::LayoutMap layoutMap_;
    mutable std::mutex mutex_;
    std::string activeLayout_{"us"};
    KeyCallback keyCallback_;
    CursorCallback cursorCallback_;
    PasteCallback pasteCallback_;

    std::atomic<bool> running_{false};
    int inotifyFd_{-1};
    std::vector<OpenDevice> devices_;
    std::thread thread_;
  };

} // namespace autolayout::adapters

#pragma once

#include "AutoLayoutLib/Adapters/IInputCapture.hpp"
#include "AutoLayoutLib/Core/LayoutMap.hpp"

#include <atomic>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace autolayout::adapters {

  /// Strictly read-only Linux evdev keyboard listener for Shadow Mode.
  /// Never grabs devices (no EVIOCGRAB) and never writes/injects events.
  class EvdevShadowCapture final : public IInputCapture {
  public:
    explicit EvdevShadowCapture(core::LayoutMap layoutMap);
    ~EvdevShadowCapture() override;

    EvdevShadowCapture(const EvdevShadowCapture &) = delete;
    EvdevShadowCapture &operator=(const EvdevShadowCapture &) = delete;

    void setActiveLayout(std::string_view xkbLayout);
    [[nodiscard]] std::vector<std::string> openedDevices() const;

    bool start() override;
    void stop() override;
    void onKeyStroke(KeyCallback callback) override;
    void onCursorMoved(CursorCallback callback) override;
    void onExternalPaste(PasteCallback callback) override;

  private:
    void runLoop();
    [[nodiscard]] std::string translateKeyCode(int code, bool shift) const;

    core::LayoutMap layoutMap_;
    mutable std::mutex mutex_;
    std::string activeLayout_{"us"};
    KeyCallback keyCallback_;
    CursorCallback cursorCallback_;
    PasteCallback pasteCallback_;

    std::atomic<bool> running_{false};
    std::vector<int> fds_;
    std::vector<std::string> devicePaths_;
    std::thread thread_;
  };

} // namespace autolayout::adapters

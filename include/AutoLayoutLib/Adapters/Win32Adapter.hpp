#pragma once

#include "AutoLayoutLib/Adapters/IContextProvider.hpp"
#include "AutoLayoutLib/Adapters/IInputCapture.hpp"
#include "AutoLayoutLib/Adapters/ILayoutBackend.hpp"
#include "AutoLayoutLib/Adapters/ITextInjector.hpp"
#include "AutoLayoutLib/Adapters/Win32Helpers.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace autolayout::adapters {

  /// Tag placed in INPUT::ki.dwExtraInfo so the WH_KEYBOARD_LL hook ignores synthetic input.
  inline constexpr std::uintptr_t kWin32InjectedExtraInfo = 0x414C4F55U; // "ALOU"

  class Win32LayoutBackend final : public ILayoutBackend {
  public:
    Win32LayoutBackend() = default;

    void refreshLayouts();
    void pollLayout();

    [[nodiscard]] std::string currentLayout() const override;
    [[nodiscard]] bool switchLayout(std::string_view targetXkbLayout) override;
    void onLayoutChanged(LayoutCallback callback) override;

    [[nodiscard]] std::optional<std::uint64_t> czHkl() const noexcept { return selection_.czHkl; }
    [[nodiscard]] std::optional<std::uint64_t> enHkl() const noexcept { return selection_.enHkl; }

  private:
    Win32LayoutSelection selection_{};
    LayoutCallback layoutCallback_{};
    std::string lastLayout_{};
  };

  class Win32ContextProvider final : public IContextProvider {
  public:
    Win32ContextProvider() = default;

    void pollFocus();

    [[nodiscard]] protocol::FocusContext currentFocus() const override;
    void onFocusChanged(FocusCallback callback) override;

  private:
    FocusCallback focusCallback_{};
    protocol::FocusContext lastFocus_{};
    bool hasLast_{false};
  };

  class Win32TextInjector final : public ITextInjector {
  public:
    using GenerationProvider = std::function<std::uint64_t()>;

    explicit Win32TextInjector(GenerationProvider generationProvider);

    [[nodiscard]] bool replaceSurroundingText(std::size_t deleteCodepoints,
                                              std::string_view replacement,
                                              std::uint64_t expectedGenerationId) override;

    [[nodiscard]] bool supportsAtomicCommit() const noexcept override;

  private:
    GenerationProvider generationProvider_{};
  };

  class Win32InputCapture final : public IInputCapture {
  public:
    using ActionCallback = std::function<void()>;

    Win32InputCapture() = default;
    ~Win32InputCapture() override;

    Win32InputCapture(const Win32InputCapture &) = delete;
    Win32InputCapture &operator=(const Win32InputCapture &) = delete;

    bool start() override;
    void stop() override;
    void onKeyStroke(KeyCallback callback) override;
    void onCursorMoved(CursorCallback callback) override;
    void onExternalPaste(PasteCallback callback) override;

    void onUndoRequested(ActionCallback callback);
    void onKillSwitchToggle(ActionCallback callback);

    /// Runs the Win32 message pump until @p stopFlag becomes true or the tray Quit menu is chosen.
    void runMessageLoop(std::atomic<bool> &stopFlag, bool enableTray, std::function<void()> onTick,
                        std::function<std::string()> tooltipProvider,
                        std::function<void()> onTogglePause);

  private:
    KeyCallback keyCb_{};
    CursorCallback cursorCb_{};
    PasteCallback pasteCb_{};
    ActionCallback undoCb_{};
    ActionCallback killSwitchCb_{};
    void *hookHandle_{nullptr};
    std::atomic<bool> running_{false};

    static std::intptr_t __stdcall hookProc(int nCode, std::uintptr_t wParam, std::intptr_t lParam);
  };

} // namespace autolayout::adapters

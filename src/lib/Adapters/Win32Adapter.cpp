#include "AutoLayoutLib/Adapters/Win32Adapter.hpp"

#if defined(_WIN32)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif

// clang-format off
#include <windows.h>
#include <shellapi.h>
// clang-format on

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <deque>
#include <mutex>
#include <vector>

namespace autolayout::adapters {

  namespace {

    constexpr UINT kWmTrayIcon = WM_APP + 1;
    constexpr UINT kWmDeferredInput = WM_APP + 2;
    constexpr UINT_PTR kTimerPollId = 1;
    constexpr UINT kIdmPauseResume = 1001;
    constexpr UINT kIdmQuit = 1002;
    constexpr UINT kTrayIconId = 1;

    Win32InputCapture *gActiveCapture = nullptr;
    std::atomic<HWND> gMessageHwnd{nullptr};

    struct CaptureCallbacks {
      IInputCapture::KeyCallback keyCb;
      IInputCapture::CursorCallback cursorCb;
      IInputCapture::PasteCallback pasteCb;
      Win32InputCapture::ActionCallback undoCb;
      Win32InputCapture::ActionCallback killSwitchCb;
    };

    CaptureCallbacks gCallbacks;

    enum class DeferredKind : std::uint8_t {
      KeyStroke,
      CursorMoved,
      ExternalPaste,
      Undo,
      KillSwitch,
    };

    struct DeferredEvent {
      DeferredKind kind{DeferredKind::KeyStroke};
      protocol::KeyStrokeEvent key{};
    };

    std::mutex gQueueMutex;
    std::deque<DeferredEvent> gEventQueue;

    void enqueueDeferredEvent(DeferredEvent ev) {
      {
        std::lock_guard<std::mutex> lock(gQueueMutex);
        gEventQueue.push_back(std::move(ev));
      }
      if (HWND hwnd = gMessageHwnd.load(); hwnd != nullptr) {
        PostMessageW(hwnd, kWmDeferredInput, 0, 0);
      }
    }

    std::string wideToUtf8(std::wstring_view wide) {
      if (wide.empty()) {
        return {};
      }
      const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                           nullptr, 0, nullptr, nullptr);
      if (size <= 0) {
        return {};
      }
      std::string out(static_cast<std::size_t>(size), '\0');
      WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), size,
                          nullptr, nullptr);
      return out;
    }

    std::wstring utf8ToWide(std::string_view utf8) {
      if (utf8.empty()) {
        return {};
      }
      const int size =
          MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
      if (size <= 0) {
        return {};
      }
      std::wstring out(static_cast<std::size_t>(size), L'\0');
      MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), size);
      return out;
    }

    HWND activeFocusWindow() noexcept {
      HWND fg = GetForegroundWindow();
      if (fg == nullptr) {
        return nullptr;
      }
      DWORD tid = GetWindowThreadProcessId(fg, nullptr);
      GUITHREADINFO gti{};
      gti.cbSize = sizeof(GUITHREADINFO);
      if (tid != 0 && GetGUIThreadInfo(tid, &gti) != 0 && gti.hwndFocus != nullptr) {
        return gti.hwndFocus;
      }
      return fg;
    }

    HKL activeForegroundHkl() noexcept {
      HWND fg = GetForegroundWindow();
      if (fg == nullptr) {
        return GetKeyboardLayout(0);
      }
      DWORD tid = GetWindowThreadProcessId(fg, nullptr);
      return GetKeyboardLayout(tid);
    }

    std::string queryProcessExeBasename(DWORD pid) {
      if (pid == 0) {
        return {};
      }
      HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
      if (proc == nullptr) {
        return {};
      }
      std::array<wchar_t, 1024> buf{};
      DWORD len = static_cast<DWORD>(buf.size());
      std::string result;
      if (QueryFullProcessImageNameW(proc, 0, buf.data(), &len) != 0 && len > 0) {
        std::string full = wideToUtf8(std::wstring_view(buf.data(), len));
        const auto pos = full.find_last_of("\\/");
        std::string base = (pos == std::string::npos) ? full : full.substr(pos + 1);
        for (char &ch : base) {
          ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        }
        result = std::move(base);
      }
      CloseHandle(proc);
      return result;
    }

    std::string formatHwndHex(HWND hwnd) {
      char buf[32]{};
      std::snprintf(buf, sizeof(buf), "0x%llx",
                    static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(hwnd)));
      return std::string(buf);
    }

    bool isModifierDown(int vk) noexcept { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

    struct TrayContext {
      std::atomic<bool> *stopFlag{nullptr};
      std::function<void()> onTick;
      std::function<std::string()> tooltipProvider;
      std::function<void()> onTogglePause;
      bool enableTray{false};
      NOTIFYICONDATAW nid{};
      std::string lastTooltip;
    };

    void updateTrayTooltip(HWND hwnd, TrayContext *ctx) {
      if (ctx == nullptr || !ctx->enableTray || !ctx->tooltipProvider) {
        return;
      }
      std::string tip = ctx->tooltipProvider();
      if (tip == ctx->lastTooltip) {
        return;
      }
      ctx->lastTooltip = tip;
      std::wstring wtip = utf8ToWide(tip);
      const std::size_t maxLen = std::size(ctx->nid.szTip) - 1;
      const std::size_t copyLen = std::min(wtip.size(), maxLen);
      std::wmemcpy(ctx->nid.szTip, wtip.data(), copyLen);
      ctx->nid.szTip[copyLen] = L'\0';
      ctx->nid.hWnd = hwnd;
      Shell_NotifyIconW(NIM_MODIFY, &ctx->nid);
    }

    LRESULT CALLBACK trayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
      auto *ctx = reinterpret_cast<TrayContext *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
      switch (msg) {
      case WM_CREATE: {
        auto *cs = reinterpret_cast<CREATESTRUCTW *>(lParam);
        ctx = static_cast<TrayContext *>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        return 0;
      }
      case kWmDeferredInput:
        if (ctx != nullptr) {
          std::deque<DeferredEvent> batch;
          {
            std::lock_guard<std::mutex> lock(gQueueMutex);
            batch.swap(gEventQueue);
          }
          if (!batch.empty()) {
            if (ctx->onTick) {
              ctx->onTick();
            }
            for (const auto &ev : batch) {
              switch (ev.kind) {
              case DeferredKind::KeyStroke:
                if (gCallbacks.keyCb) {
                  gCallbacks.keyCb(ev.key);
                }
                break;
              case DeferredKind::CursorMoved:
                if (gCallbacks.cursorCb) {
                  gCallbacks.cursorCb();
                }
                break;
              case DeferredKind::ExternalPaste:
                if (gCallbacks.pasteCb) {
                  gCallbacks.pasteCb();
                }
                break;
              case DeferredKind::Undo:
                if (gCallbacks.undoCb) {
                  gCallbacks.undoCb();
                }
                break;
              case DeferredKind::KillSwitch:
                if (gCallbacks.killSwitchCb) {
                  gCallbacks.killSwitchCb();
                }
                break;
              }
            }
            updateTrayTooltip(hwnd, ctx);
          }
        }
        return 0;
      case WM_TIMER:
        if (ctx != nullptr) {
          if (ctx->stopFlag != nullptr && ctx->stopFlag->load()) {
            PostQuitMessage(0);
            return 0;
          }
          if (ctx->onTick) {
            ctx->onTick();
          }
          updateTrayTooltip(hwnd, ctx);
        }
        return 0;
      case kWmTrayIcon:
        if (ctx != nullptr && (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU)) {
          HMENU menu = CreatePopupMenu();
          if (menu != nullptr) {
            AppendMenuW(menu, MF_STRING, kIdmPauseResume, L"Pause / Resume (Ctrl+Alt+P)");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, kIdmQuit, L"Quit AutoLayout");
            POINT pt{};
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);
            TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
          }
        }
        return 0;
      case WM_COMMAND:
        if (ctx != nullptr) {
          const UINT cmd = LOWORD(wParam);
          if (cmd == kIdmPauseResume && ctx->onTogglePause) {
            ctx->onTogglePause();
            updateTrayTooltip(hwnd, ctx);
          } else if (cmd == kIdmQuit) {
            if (ctx->stopFlag != nullptr) {
              ctx->stopFlag->store(true);
            }
            PostQuitMessage(0);
          }
        }
        return 0;
      case WM_DESTROY: PostQuitMessage(0); return 0;
      default: return DefWindowProcW(hwnd, msg, wParam, lParam);
      }
    }

  } // namespace

  void Win32LayoutBackend::refreshLayouts() {
    const int count = GetKeyboardLayoutList(0, nullptr);
    if (count <= 0) {
      return;
    }
    std::vector<HKL> raw(static_cast<std::size_t>(count));
    const int got = GetKeyboardLayoutList(count, raw.data());
    if (got <= 0) {
      return;
    }
    std::vector<std::uint64_t> hkls;
    hkls.reserve(static_cast<std::size_t>(got));
    for (int i = 0; i < got; ++i) {
      hkls.push_back(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(raw[i])));
    }
    selection_ = selectWin32Layouts(hkls);
  }

  void Win32LayoutBackend::pollLayout() {
    const std::string cur = currentLayout();
    if (cur != lastLayout_) {
      lastLayout_ = cur;
      if (layoutCallback_) {
        layoutCallback_(cur);
      }
    }
  }

  std::string Win32LayoutBackend::currentLayout() const {
    const HKL hkl = activeForegroundHkl();
    return classifyWin32Hkl(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(hkl)));
  }

  bool Win32LayoutBackend::switchLayout(std::string_view targetXkbLayout) {
    if (!selection_.czHkl.has_value() && !selection_.enHkl.has_value()) {
      refreshLayouts();
    }

    std::optional<std::uint64_t> target;
    if (targetXkbLayout == "cze") {
      target = selection_.czHkl;
    } else if (targetXkbLayout == "us") {
      target = selection_.enHkl;
    }
    if (!target.has_value()) {
      return false;
    }

    HWND targetHwnd = activeFocusWindow();
    if (targetHwnd == nullptr) {
      return false;
    }

    const LPARAM lparam = static_cast<LPARAM>(static_cast<std::uintptr_t>(*target));
    DWORD_PTR result = 0;
    if (SendMessageTimeoutW(targetHwnd, WM_INPUTLANGCHANGEREQUEST, 0, lparam, SMTO_ABORTIFHUNG, 50,
                            &result) != 0) {
      return true;
    }
    return PostMessageW(targetHwnd, WM_INPUTLANGCHANGEREQUEST, 0, lparam) != 0;
  }

  void Win32LayoutBackend::onLayoutChanged(LayoutCallback callback) {
    layoutCallback_ = std::move(callback);
  }

  void Win32ContextProvider::pollFocus() {
    const protocol::FocusContext cur = currentFocus();
    if (!hasLast_ || cur.appId != lastFocus_.appId || cur.windowId != lastFocus_.windowId ||
        cur.purpose != lastFocus_.purpose) {
      lastFocus_ = cur;
      hasLast_ = true;
      if (focusCallback_) {
        focusCallback_(cur);
      }
    }
  }

  protocol::FocusContext Win32ContextProvider::currentFocus() const {
    protocol::FocusContext ctx;
    HWND fg = GetForegroundWindow();
    if (fg == nullptr) {
      return ctx;
    }

    ctx.windowId = formatHwndHex(fg);

    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    ctx.appId = queryProcessExeBasename(pid);

    std::array<wchar_t, 512> titleBuf{};
    const int titleLen = GetWindowTextW(fg, titleBuf.data(), static_cast<int>(titleBuf.size()));
    if (titleLen > 0) {
      ctx.windowTitle = wideToUtf8(std::wstring_view(titleBuf.data(), titleLen));
    }

    ctx.purpose = classifyWindowsProcess(ctx.appId);
    return ctx;
  }

  void Win32ContextProvider::onFocusChanged(FocusCallback callback) {
    focusCallback_ = std::move(callback);
  }

  Win32TextInjector::Win32TextInjector(GenerationProvider generationProvider)
      : generationProvider_(std::move(generationProvider)) {}

  bool Win32TextInjector::replaceSurroundingText(std::size_t deleteCodepoints,
                                                 std::string_view replacement,
                                                 std::uint64_t expectedGenerationId) {
    if (generationProvider_ && generationProvider_() != expectedGenerationId) {
      return false;
    }

    const std::wstring wide = utf8ToWide(replacement);
    std::vector<INPUT> inputs;
    inputs.reserve((deleteCodepoints + wide.size()) * 2);

    for (std::size_t i = 0; i < deleteCodepoints; ++i) {
      INPUT down{};
      down.type = INPUT_KEYBOARD;
      down.ki.wVk = VK_BACK;
      down.ki.dwExtraInfo = kWin32InjectedExtraInfo;
      inputs.push_back(down);

      INPUT up = down;
      up.ki.dwFlags = KEYEVENTF_KEYUP;
      inputs.push_back(up);
    }

    for (wchar_t ch : wide) {
      INPUT down{};
      down.type = INPUT_KEYBOARD;
      down.ki.wVk = 0;
      down.ki.wScan = static_cast<WORD>(ch);
      down.ki.dwFlags = KEYEVENTF_UNICODE;
      down.ki.dwExtraInfo = kWin32InjectedExtraInfo;
      inputs.push_back(down);

      INPUT up = down;
      up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
      inputs.push_back(up);
    }

    if (inputs.empty()) {
      return true;
    }

    const UINT sent = SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
    return sent == static_cast<UINT>(inputs.size());
  }

  bool Win32TextInjector::supportsAtomicCommit() const noexcept { return false; }

  Win32InputCapture::~Win32InputCapture() { stop(); }

  bool Win32InputCapture::start() {
    if (running_.load()) {
      return true;
    }
    gCallbacks.keyCb = keyCb_;
    gCallbacks.cursorCb = cursorCb_;
    gCallbacks.pasteCb = pasteCb_;
    gCallbacks.undoCb = undoCb_;
    gCallbacks.killSwitchCb = killSwitchCb_;
    gActiveCapture = this;

    HHOOK hook =
        SetWindowsHookExW(WH_KEYBOARD_LL, reinterpret_cast<HOOKPROC>(&Win32InputCapture::hookProc),
                          GetModuleHandleW(nullptr), 0);
    if (hook == nullptr) {
      gActiveCapture = nullptr;
      return false;
    }
    hookHandle_ = hook;
    running_.store(true);
    return true;
  }

  void Win32InputCapture::stop() {
    if (hookHandle_ != nullptr) {
      UnhookWindowsHookEx(static_cast<HHOOK>(hookHandle_));
      hookHandle_ = nullptr;
    }
    running_.store(false);
    {
      std::lock_guard<std::mutex> lock(gQueueMutex);
      gEventQueue.clear();
    }
    if (gActiveCapture == this) {
      gActiveCapture = nullptr;
      gCallbacks = {};
    }
  }

  void Win32InputCapture::onKeyStroke(KeyCallback callback) { keyCb_ = std::move(callback); }

  void Win32InputCapture::onCursorMoved(CursorCallback callback) {
    cursorCb_ = std::move(callback);
  }

  void Win32InputCapture::onExternalPaste(PasteCallback callback) {
    pasteCb_ = std::move(callback);
  }

  void Win32InputCapture::onUndoRequested(ActionCallback callback) {
    undoCb_ = std::move(callback);
  }

  void Win32InputCapture::onKillSwitchToggle(ActionCallback callback) {
    killSwitchCb_ = std::move(callback);
  }

  void Win32InputCapture::runMessageLoop(std::atomic<bool> &stopFlag, bool enableTray,
                                         std::function<void()> onTick,
                                         std::function<std::string()> tooltipProvider,
                                         std::function<void()> onTogglePause) {
    if (enableTray) {
      if (HWND console = GetConsoleWindow(); console != nullptr) {
        ShowWindow(console, SW_HIDE);
      }
    }

    const wchar_t *kClassName = L"AutoLayoutTrayWindowClass";
    WNDCLASSW wc{};
    wc.lpfnWndProc = trayWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    RegisterClassW(&wc);

    TrayContext ctx;
    ctx.stopFlag = &stopFlag;
    ctx.onTick = std::move(onTick);
    ctx.tooltipProvider = std::move(tooltipProvider);
    ctx.onTogglePause = std::move(onTogglePause);
    ctx.enableTray = enableTray;

    HWND hwnd = CreateWindowExW(0, kClassName, L"AutoLayout", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                wc.hInstance, &ctx);
    if (hwnd == nullptr) {
      return;
    }

    if (enableTray) {
      ctx.nid.cbSize = sizeof(NOTIFYICONDATAW);
      ctx.nid.hWnd = hwnd;
      ctx.nid.uID = kTrayIconId;
      ctx.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
      ctx.nid.uCallbackMessage = kWmTrayIcon;
      ctx.nid.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
      std::wstring initialTip = L"AutoLayout - Active";
      std::wmemcpy(ctx.nid.szTip, initialTip.c_str(), initialTip.size() + 1);
      Shell_NotifyIconW(NIM_ADD, &ctx.nid);
      updateTrayTooltip(hwnd, &ctx);
    }

    SetTimer(hwnd, kTimerPollId, 200, nullptr);
    gMessageHwnd.store(hwnd);

    MSG msg{};
    while (!stopFlag.load() && GetMessageW(&msg, nullptr, 0, 0) > 0) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }

    gMessageHwnd.store(nullptr);
    KillTimer(hwnd, kTimerPollId);
    if (enableTray) {
      Shell_NotifyIconW(NIM_DELETE, &ctx.nid);
    }
    DestroyWindow(hwnd);
    UnregisterClassW(kClassName, wc.hInstance);
  }

  std::intptr_t __stdcall Win32InputCapture::hookProc(int nCode, std::uintptr_t wParam,
                                                      std::intptr_t lParam) {
    if (nCode == HC_ACTION && gActiveCapture != nullptr &&
        (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
      const auto *kbd = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
      if (kbd != nullptr && (kbd->flags & LLKHF_INJECTED) == 0 &&
          kbd->dwExtraInfo != kWin32InjectedExtraInfo) {
        const bool ctrl = isModifierDown(VK_CONTROL);
        const bool alt = isModifierDown(VK_MENU);
        const bool shift = isModifierDown(VK_SHIFT);
        const bool win = isModifierDown(VK_LWIN) || isModifierDown(VK_RWIN);

        if (ctrl && alt && !win && kbd->vkCode == 'P') {
          enqueueDeferredEvent({DeferredKind::KillSwitch, {}});
        } else if (alt && !ctrl && !win && kbd->vkCode == VK_BACK) {
          enqueueDeferredEvent({DeferredKind::Undo, {}});
        } else if ((ctrl && !alt && !win && kbd->vkCode == 'V') ||
                   (shift && !ctrl && !alt && !win && kbd->vkCode == VK_INSERT)) {
          enqueueDeferredEvent({DeferredKind::ExternalPaste, {}});
        } else if (kbd->vkCode == VK_LEFT || kbd->vkCode == VK_RIGHT || kbd->vkCode == VK_UP ||
                   kbd->vkCode == VK_DOWN || kbd->vkCode == VK_HOME || kbd->vkCode == VK_END ||
                   kbd->vkCode == VK_PRIOR || kbd->vkCode == VK_NEXT || kbd->vkCode == VK_DELETE ||
                   kbd->vkCode == VK_ESCAPE) {
          enqueueDeferredEvent({DeferredKind::CursorMoved, {}});
        } else if (kbd->vkCode == VK_BACK && !ctrl && !alt && !win) {
          protocol::KeyStrokeEvent ev;
          ev.keysym = 0xff08U;
          ev.shift = shift;
          ev.scancode = kbd->scanCode;
          enqueueDeferredEvent({DeferredKind::KeyStroke, std::move(ev)});
        } else if (kbd->vkCode == VK_RETURN && !ctrl && !alt && !win) {
          protocol::KeyStrokeEvent ev;
          ev.keysym = 0xff0dU;
          ev.scancode = kbd->scanCode;
          enqueueDeferredEvent({DeferredKind::KeyStroke, std::move(ev)});
        } else if (kbd->vkCode == VK_TAB && !ctrl && !alt && !win) {
          protocol::KeyStrokeEvent ev;
          ev.keysym = 0xff09U;
          ev.shift = shift;
          ev.scancode = kbd->scanCode;
          enqueueDeferredEvent({DeferredKind::KeyStroke, std::move(ev)});
        } else if (kbd->vkCode == VK_SPACE && !ctrl && !alt && !win) {
          protocol::KeyStrokeEvent ev;
          ev.utf8 = " ";
          ev.shift = shift;
          enqueueDeferredEvent({DeferredKind::KeyStroke, std::move(ev)});
        } else if (!ctrl && !alt && !win) {
          std::array<BYTE, 256> state{};
          GetKeyboardState(state.data());
          if (shift) {
            state[VK_SHIFT] = 0x80;
          } else {
            state[VK_SHIFT] = 0x00;
          }
          if ((GetKeyState(VK_CAPITAL) & 0x0001) != 0) {
            state[VK_CAPITAL] = 0x01;
          } else {
            state[VK_CAPITAL] = 0x00;
          }
          std::array<wchar_t, 8> wbuf{};
          const HKL hkl = activeForegroundHkl();
          // Flag 0x4 (Windows 10 1607+) avoids mutating kernel dead-key state.
          const int written = ToUnicodeEx(kbd->vkCode, kbd->scanCode, state.data(), wbuf.data(),
                                          static_cast<int>(wbuf.size()), 0x4U, hkl);
          if (written > 0) {
            std::string utf8 = wideToUtf8(std::wstring_view(wbuf.data(), written));
            if (!utf8.empty()) {
              protocol::KeyStrokeEvent ev;
              ev.utf8 = std::move(utf8);
              ev.shift = shift;
              ev.scancode = kbd->scanCode;
              enqueueDeferredEvent({DeferredKind::KeyStroke, std::move(ev)});
            }
          }
        }
      }
    }
    return CallNextHookEx(nullptr, nCode, static_cast<WPARAM>(wParam), static_cast<LPARAM>(lParam));
  }

} // namespace autolayout::adapters

#endif // defined(_WIN32)

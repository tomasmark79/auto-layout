#pragma once

#include "AutoLayoutLib/Adapters/IContextProvider.hpp"
#include "AutoLayoutLib/Adapters/ILayoutBackend.hpp"
#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace autolayout::adapters {

  struct UmbrielParsedEvent {
    std::optional<std::string> layout;
    std::optional<protocol::FocusContext> focus;
  };

  class UmbrielAdapter final : public IContextProvider, public ILayoutBackend {
  public:
    UmbrielAdapter() = default;
    ~UmbrielAdapter() override;

    UmbrielAdapter(const UmbrielAdapter &) = delete;
    UmbrielAdapter &operator=(const UmbrielAdapter &) = delete;

    [[nodiscard]] static std::string mapLayoutDisplayName(std::string_view displayName);
    [[nodiscard]] static protocol::ContentPurpose classifyPurpose(std::string_view appId);
    [[nodiscard]] static UmbrielParsedEvent parseUmbrielEventLine(std::string_view jsonLine);

    bool start();
    void stop();

    // IContextProvider
    [[nodiscard]] protocol::FocusContext currentFocus() const override;
    void onFocusChanged(FocusCallback callback) override;

    // ILayoutBackend
    [[nodiscard]] std::string currentLayout() const override;
    [[nodiscard]] bool switchLayout(std::string_view targetXkbLayout) override;
    void onLayoutChanged(LayoutCallback callback) override;

  private:
    void runSubscribeLoop();

    mutable std::mutex mutex_;
    protocol::FocusContext focus_;
    std::string activeLayout_{"us"};
    FocusCallback focusCallback_;
    LayoutCallback layoutCallback_;

    std::atomic<bool> running_{false};
    int childPid_{-1};
    int pipeFd_{-1};
    std::thread readerThread_;
  };

} // namespace autolayout::adapters

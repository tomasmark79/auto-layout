#pragma once

#include "AutoLayoutLib/Core/Buffer.hpp"
#include "AutoLayoutLib/Core/Estimator.hpp"
#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>

namespace autolayout::core {

  enum class FsmState {
    Idle,
    Bypassed,
    Composing,
    BoundaryEval,
    Suggested,
    Committing,
    UndoWindow,
  };

  struct FsmStepResult {
    std::optional<protocol::DecisionEvent> decision;
    std::optional<UndoTransaction> undoneTx;
    bool indicatorChanged{false};
  };

  class CoreFsm {
  public:
    explicit CoreFsm(protocol::DaemonConfig config);
    CoreFsm(protocol::DaemonConfig config, LanguageLayoutEstimator estimator);

    [[nodiscard]] FsmState state() const noexcept;
    [[nodiscard]] const protocol::DaemonConfig &config() const noexcept;
    [[nodiscard]] const protocol::DaemonIndicatorState &indicator() const noexcept;
    [[nodiscard]] const LineBuffer &buffer() const noexcept;
    [[nodiscard]] const protocol::FocusContext &focus() const noexcept;
    [[nodiscard]] bool isPaused() const noexcept;
    [[nodiscard]] const std::unordered_set<std::string> &sessionBlockedApps() const noexcept;
    [[nodiscard]] const std::unordered_set<std::string> &persistentBlockedApps() const noexcept;

    FsmStepResult onFocusChanged(const protocol::FocusContext &focus);
    FsmStepResult onLayoutChanged(std::string_view xkbLayout);
    FsmStepResult onCursorMoved();
    FsmStepResult onExternalPaste();
    FsmStepResult onKeyStroke(const protocol::KeyStrokeEvent &ev);
    FsmStepResult onTick(std::uint64_t nowSeconds);
    FsmStepResult onControlCommand(const protocol::ControlCommand &cmd, std::uint64_t nowSeconds);

    /// Records a completed correction transaction (used by Phase 2 executor / tests).
    void enterUndoWindow(UndoTransaction tx);

  private:
    static bool isBoundaryDelimiter(std::string_view utf8) noexcept;
    void refreshIndicator(std::uint64_t nowSeconds, bool &changed);

    protocol::DaemonConfig config_;
    LanguageLayoutEstimator estimator_;
    FsmState state_{FsmState::Idle};
    protocol::FocusContext focus_;
    protocol::DaemonIndicatorState indicator_;
    LineBuffer buffer_;

    bool paused_{false};
    std::optional<std::uint64_t> pauseUntilSeconds_;
    std::unordered_set<std::string> sessionBlockedApps_;
    std::unordered_set<std::string> persistentBlockedApps_;
    std::uint64_t nextTxId_{1};
    std::uint64_t lastNowSeconds_{0};
  };

} // namespace autolayout::core

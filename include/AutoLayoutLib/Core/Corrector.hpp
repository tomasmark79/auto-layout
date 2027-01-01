#pragma once

#include "AutoLayoutLib/Adapters/ILayoutBackend.hpp"
#include "AutoLayoutLib/Adapters/ITextInjector.hpp"
#include "AutoLayoutLib/Core/Buffer.hpp"
#include "AutoLayoutLib/Core/Fsm.hpp"
#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <cstdint>
#include <optional>

namespace autolayout::core {

  enum class CorrectionStatus {
    NoOp,
    ShadowOnly,
    Applied,
    AbortedRace,
    LayoutSwitchFailed,
  };

  struct CorrectionOutcome {
    CorrectionStatus status{CorrectionStatus::NoOp};
    std::optional<UndoTransaction> armedUndo;
  };

  /// Executes Phase 2 corrections in strict safe order:
  ///   1) atomically replace token + delimiter (abort on race; gated by
  ///      fsm.config().textCorrection: Off / MismatchOnly / Full),
  ///   2) only then switch active keyboard layout,
  ///   3) arm single-step UndoWindow.
  class ReverseCorrector {
  public:
    [[nodiscard]] static bool
        isPhysicalMismatchDecision(const protocol::DecisionEvent &decision) noexcept;

    [[nodiscard]] CorrectionOutcome applyDecision(CoreFsm &fsm,
                                                  const protocol::DecisionEvent &decision,
                                                  adapters::ITextInjector &injector,
                                                  adapters::ILayoutBackend &layoutBackend) const;

    [[nodiscard]] bool applyUndo(CoreFsm &fsm, adapters::ITextInjector &injector,
                                 adapters::ILayoutBackend &layoutBackend,
                                 std::uint64_t nowSeconds) const;
  };

} // namespace autolayout::core

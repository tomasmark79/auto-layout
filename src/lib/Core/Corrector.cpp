#include "AutoLayoutLib/Core/Corrector.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace autolayout::core {

  namespace {

    std::size_t countUtf8Codepoints(std::string_view utf8) noexcept {
      std::size_t count = 0;
      for (char ch : utf8) {
        if ((static_cast<unsigned char>(ch) & 0xC0U) != 0x80U) {
          ++count;
        }
      }
      return count;
    }

  } // namespace

  bool ReverseCorrector::isPhysicalMismatchDecision(
      const protocol::DecisionEvent &decision) noexcept {
    for (const auto &reason : decision.reasonFeatures) {
      if (reason == "czenglish_us_remap" || reason == "cze_numeric_mismatch") {
        return true;
      }
    }
    return false;
  }

  CorrectionOutcome ReverseCorrector::applyDecision(CoreFsm &fsm,
                                                    const protocol::DecisionEvent &decision,
                                                    adapters::ITextInjector &injector,
                                                    adapters::ILayoutBackend &layoutBackend) const {
    CorrectionOutcome outcome;

    if (decision.mode == protocol::OperationMode::Shadow) {
      outcome.status = CorrectionStatus::ShadowOnly;
      return outcome;
    }

    if (decision.guardVerdict != protocol::GuardVerdict::Allow) {
      outcome.status = CorrectionStatus::NoOp;
      return outcome;
    }

    bool allowEdit = false;
    switch (fsm.config().textCorrection) {
    case protocol::TextCorrectionMode::Off: allowEdit = false; break;
    case protocol::TextCorrectionMode::MismatchOnly:
      allowEdit = isPhysicalMismatchDecision(decision);
      break;
    case protocol::TextCorrectionMode::Full: allowEdit = true; break;
    }
    const bool needsEdit =
        allowEdit && decision.plannedEdit.has_value() && *decision.plannedEdit != decision.token;
    const bool needsSwitch =
        !decision.targetLayout.empty() && decision.targetLayout != decision.activeLayout;

    if (!needsEdit && !needsSwitch) {
      outcome.status = CorrectionStatus::NoOp;
      return outcome;
    }

    // 1) Rewrite current token + delimiter BEFORE switching layout.
    if (needsEdit) {
      const std::size_t deleteCount =
          countUtf8Codepoints(decision.token) + countUtf8Codepoints(decision.delimiter);
      const std::string replacement = *decision.plannedEdit + decision.delimiter;
      if (!injector.replaceSurroundingText(deleteCount, replacement, decision.generationId)) {
        // Race or backend rejection: never switch layout or arm Undo.
        outcome.status = CorrectionStatus::AbortedRace;
        return outcome;
      }
    }

    // 2) Only after token rewrite succeeds, switch active keyboard layout.
    if (needsSwitch) {
      if (!layoutBackend.switchLayout(decision.targetLayout)) {
        outcome.status = CorrectionStatus::LayoutSwitchFailed;
        return outcome;
      }
    }

    // 3) Arm single-step UndoWindow.
    UndoTransaction tx;
    tx.origToken = decision.token;
    tx.replacedToken = needsEdit ? *decision.plannedEdit : decision.token;
    tx.prevLayout = decision.activeLayout;
    tx.newLayout = needsSwitch ? decision.targetLayout : decision.activeLayout;
    tx.delimiter = decision.delimiter;
    tx.generationId = decision.generationId;

    fsm.enterUndoWindow(tx);
    outcome.status = CorrectionStatus::Applied;
    outcome.armedUndo = std::move(tx);
    return outcome;
  }

  bool ReverseCorrector::applyUndo(CoreFsm &fsm, adapters::ITextInjector &injector,
                                   adapters::ILayoutBackend &layoutBackend,
                                   std::uint64_t nowSeconds) const {
    protocol::ControlCommand cmd;
    cmd.type = protocol::ControlCommandType::UndoLast;
    auto res = fsm.onControlCommand(cmd, nowSeconds);
    if (!res.undoneTx.has_value()) {
      return false;
    }

    const UndoTransaction &tx = *res.undoneTx;
    bool ok = true;
    if (tx.replacedToken != tx.origToken) {
      const std::size_t deleteCount =
          countUtf8Codepoints(tx.replacedToken) + countUtf8Codepoints(tx.delimiter);
      const std::string restored = tx.origToken + tx.delimiter;
      ok = injector.replaceSurroundingText(deleteCount, restored, fsm.buffer().generationId());
    }
    if (tx.prevLayout != tx.newLayout) {
      ok = layoutBackend.switchLayout(tx.prevLayout) && ok;
    }
    return ok;
  }

} // namespace autolayout::core

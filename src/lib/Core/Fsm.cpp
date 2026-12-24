#include "AutoLayoutLib/Core/Fsm.hpp"
#include "AutoLayoutLib/Core/Guard.hpp"

namespace autolayout::core {

  namespace {

    bool indicatorsEqual(const protocol::DaemonIndicatorState &a,
                         const protocol::DaemonIndicatorState &b) noexcept {
      return a.kind == b.kind && a.mode == b.mode && a.detectedLang == b.detectedLang &&
             a.activeLayout == b.activeLayout && a.bypassReason == b.bypassReason &&
             a.suppressionScope == b.suppressionScope &&
             a.remainingPauseSeconds == b.remainingPauseSeconds && a.offlineOnly == b.offlineOnly;
    }

    bool isSentencePunctuation(std::string_view utf8) noexcept {
      return utf8 == "." || utf8 == "," || utf8 == "!" || utf8 == "?";
    }

    bool shouldKeepDotInsideToken(std::string_view token) {
      if (token.empty() || ContextGuard::isTechnicalToken(token)) {
        return true;
      }
      if (token.find('/') != std::string_view::npos || token.find(':') != std::string_view::npos ||
          token.find('@') != std::string_view::npos || token.find('_') != std::string_view::npos ||
          token.find('\\') != std::string_view::npos) {
        return true;
      }
      bool allDigits = true;
      for (char ch : token) {
        if (static_cast<unsigned char>(ch) < '0' || static_cast<unsigned char>(ch) > '9') {
          allDigits = false;
          break;
        }
      }
      if (allDigits) {
        return true;
      }
      // Keep dots inside version tokens such as "v1.2.3".
      if (token.size() >= 2 && (token[0] == 'v' || token[0] == 'V')) {
        bool restDigitsOrDot = true;
        for (std::size_t i = 1; i < token.size(); ++i) {
          const char c = token[i];
          if (!((c >= '0' && c <= '9') || c == '.')) {
            restDigitsOrDot = false;
            break;
          }
        }
        if (restDigitsOrDot) {
          return true;
        }
      }
      return false;
    }

  } // namespace

  CoreFsm::CoreFsm(protocol::DaemonConfig config)
      : CoreFsm(std::move(config), LanguageLayoutEstimator::makeDefault()) {}

  CoreFsm::CoreFsm(protocol::DaemonConfig config, LanguageLayoutEstimator estimator)
      : config_(std::move(config)), estimator_(std::move(estimator)) {
    for (const auto &app : config_.persistentBlockedApps) {
      persistentBlockedApps_.insert(app);
    }
    indicator_.kind = protocol::IndicatorKind::Active;
    indicator_.mode = config_.mode;
    indicator_.activeLayout = config_.enLayout;
    indicator_.offlineOnly = config_.offlineOnly;
  }

  FsmState CoreFsm::state() const noexcept { return state_; }

  const protocol::DaemonConfig &CoreFsm::config() const noexcept { return config_; }

  const protocol::DaemonIndicatorState &CoreFsm::indicator() const noexcept { return indicator_; }

  const LineBuffer &CoreFsm::buffer() const noexcept { return buffer_; }

  const protocol::FocusContext &CoreFsm::focus() const noexcept { return focus_; }

  bool CoreFsm::isPaused() const noexcept { return paused_; }

  const std::unordered_set<std::string> &CoreFsm::sessionBlockedApps() const noexcept {
    return sessionBlockedApps_;
  }

  const std::unordered_set<std::string> &CoreFsm::persistentBlockedApps() const noexcept {
    return persistentBlockedApps_;
  }

  bool CoreFsm::isBoundaryDelimiter(std::string_view utf8) noexcept {
    return utf8 == " " || utf8 == "\t";
  }

  void CoreFsm::refreshIndicator(std::uint64_t nowSeconds, bool &changed) {
    protocol::DaemonIndicatorState next;
    next.mode = config_.mode;
    next.detectedLang = indicator_.detectedLang;
    next.activeLayout = indicator_.activeLayout;
    next.offlineOnly = config_.offlineOnly;

    if (paused_) {
      next.kind = protocol::IndicatorKind::Paused;
      if (pauseUntilSeconds_.has_value()) {
        next.remainingPauseSeconds =
            (*pauseUntilSeconds_ > nowSeconds) ? (*pauseUntilSeconds_ - nowSeconds) : 0;
      }
    } else if (!focus_.appId.empty() && persistentBlockedApps_.contains(focus_.appId)) {
      next.kind = protocol::IndicatorKind::AppSuppressed;
      next.suppressionScope = protocol::SuppressionScope::Persistent;
    } else if (!focus_.appId.empty() && sessionBlockedApps_.contains(focus_.appId)) {
      next.kind = protocol::IndicatorKind::AppSuppressed;
      next.suppressionScope = protocol::SuppressionScope::Session;
    } else if (ContextGuard::isSensitivePurpose(focus_.purpose)) {
      next.kind = protocol::IndicatorKind::GuardBypassed;
      next.bypassReason = protocol::GuardVerdict::BlockSensitiveField;
    } else {
      next.kind = protocol::IndicatorKind::Active;
    }

    if (!indicatorsEqual(indicator_, next)) {
      indicator_ = std::move(next);
      changed = true;
    }
  }

  FsmStepResult CoreFsm::onFocusChanged(const protocol::FocusContext &focus) {
    FsmStepResult result;
    // Apps like Sticky Notes update their window title on every keystroke.
    // Do not flush the typing buffer or reset sentence language unless the
    // focused window identity or content purpose actually changed.
    if (!focus_.appId.empty() && focus.appId == focus_.appId && focus.windowId == focus_.windowId &&
        focus.purpose == focus_.purpose) {
      focus_.windowTitle = focus.windowTitle;
      return result;
    }

    focus_ = focus;
    buffer_.flush();
    indicator_.detectedLang = protocol::Language::Unknown;

    const auto verdict =
        ContextGuard::evaluateContext(focus_, paused_, sessionBlockedApps_, persistentBlockedApps_);
    state_ = (verdict == protocol::GuardVerdict::Allow) ? FsmState::Idle : FsmState::Bypassed;
    refreshIndicator(lastNowSeconds_, result.indicatorChanged);
    return result;
  }

  FsmStepResult CoreFsm::onLayoutChanged(std::string_view xkbLayout) {
    FsmStepResult result;
    indicator_.activeLayout = std::string(xkbLayout);
    result.indicatorChanged = true;
    return result;
  }

  FsmStepResult CoreFsm::onCursorMoved() {
    FsmStepResult result;
    buffer_.flush();
    indicator_.detectedLang = protocol::Language::Unknown;
    if (state_ != FsmState::Bypassed) {
      state_ = FsmState::Idle;
    }
    return result;
  }

  FsmStepResult CoreFsm::onExternalPaste() {
    FsmStepResult result;
    buffer_.flush();
    if (state_ != FsmState::Bypassed) {
      state_ = FsmState::Idle;
    }
    return result;
  }

  FsmStepResult CoreFsm::onKeyStroke(const protocol::KeyStrokeEvent &ev) {
    FsmStepResult result;

    // Keyboard shortcuts (Ctrl/Alt/Super) flush composing state without altering text.
    if (ev.ctrl || ev.alt || ev.super) {
      buffer_.invalidateUndo();
      if (state_ != FsmState::Bypassed) {
        buffer_.flush();
        state_ = FsmState::Idle;
      }
      return result;
    }

    const auto ctxVerdict =
        ContextGuard::evaluateContext(focus_, paused_, sessionBlockedApps_, persistentBlockedApps_);
    if (ctxVerdict != protocol::GuardVerdict::Allow) {
      buffer_.flush();
      state_ = FsmState::Bypassed;
      refreshIndicator(lastNowSeconds_, result.indicatorChanged);
      return result;
    }

    // Backspace key (X11/XKB keysym 0xff08) or ASCII DEL/BS.
    if (ev.keysym == 0xff08U || ev.utf8 == "\b" || ev.utf8 == "\x7f") {
      buffer_.backspace();
      if (state_ == FsmState::UndoWindow) {
        buffer_.invalidateUndo();
        state_ = FsmState::Composing;
      }
      return result;
    }

    // Enter key flushes line buffer, resets sentence language, and invalidates UndoWindow.
    if (ev.keysym == 0xff0dU || ev.utf8 == "\n" || ev.utf8 == "\r") {
      buffer_.flush();
      indicator_.detectedLang = protocol::Language::Unknown;
      state_ = FsmState::Idle;
      return result;
    }

    if (ev.utf8.empty()) {
      return result;
    }

    const bool isWhitespaceBoundary = isBoundaryDelimiter(ev.utf8);
    const bool isPunctBoundary =
        isSentencePunctuation(ev.utf8) && !buffer_.currentToken().empty() &&
        !(ev.utf8 == "." && shouldKeepDotInsideToken(buffer_.currentToken())) &&
        !(ev.utf8 == "?" && ContextGuard::isTechnicalToken(buffer_.currentToken()));

    if (isWhitespaceBoundary || isPunctBoundary) {
      const std::vector<std::string> recentWords = buffer_.words();
      std::string rawToken = buffer_.commitToken();
      if (rawToken.empty()) {
        state_ = FsmState::Idle;
        return result;
      }

      std::string token = rawToken;
      std::string delimiter = ev.utf8;

      // Preserve technical tokens (URLs, paths, versions, flags) intact.
      // For regular words, strip trailing sentence punctuation (but keep ';'
      // inside words because ';' maps to 'ů' on czenglish).
      if (!ContextGuard::isTechnicalToken(rawToken)) {
        std::string trailingPunct;
        while (!token.empty()) {
          const char last = token.back();
          if (last == '.' || last == ',' || last == '!' || last == '?' || last == ':' ||
              last == ')') {
            trailingPunct.insert(trailingPunct.begin(), last);
            token.pop_back();
          } else {
            break;
          }
        }
        if (!trailingPunct.empty() && !token.empty()) {
          delimiter = trailingPunct + ev.utf8;
        } else {
          token = rawToken;
        }
      }

      protocol::DecisionEvent decision;
      decision.txId = nextTxId_++;
      decision.generationId = buffer_.generationId();
      decision.token = token;
      decision.delimiter = delimiter;
      decision.activeLayout = indicator_.activeLayout;
      decision.targetLayout = indicator_.activeLayout;
      decision.mode = config_.mode;

      if (buffer_.isSuppressed(token)) {
        decision.guardVerdict = protocol::GuardVerdict::Allow;
        decision.reasonFeatures.emplace_back("suppressed_after_undo");
        state_ = FsmState::Idle;
      } else {
        decision.guardVerdict = ContextGuard::evaluateToken(token);
        if (decision.guardVerdict != protocol::GuardVerdict::Allow) {
          decision.reasonFeatures.emplace_back(
              std::string(protocol::toString(decision.guardVerdict)));
          state_ = FsmState::Idle;
        } else {
          const EstimationResult est = estimator_.evaluate(
              token, recentWords, indicator_.activeLayout, indicator_.detectedLang);
          decision.detectedLang = est.detectedLang;
          decision.confidence = est.confidence;
          decision.plannedEdit = est.plannedEdit;
          decision.targetLayout =
              est.shouldSwitchLayout ? est.targetLayout : indicator_.activeLayout;
          decision.reasonFeatures = est.reasonFeatures;

          if (est.detectedLang != protocol::Language::Unknown && est.confidence >= 0.7) {
            indicator_.detectedLang = est.detectedLang;
            result.indicatorChanged = true;
          }

          if (config_.mode == protocol::OperationMode::Shadow) {
            decision.reasonFeatures.emplace_back("shadow_mode_no_edit");
            state_ = FsmState::Suggested;
          } else {
            state_ = FsmState::Idle;
          }
        }
      }

      result.decision = std::move(decision);
      return result;
    }

    buffer_.appendUtf8(ev.utf8);
    state_ = FsmState::Composing;
    return result;
  }

  FsmStepResult CoreFsm::onTick(std::uint64_t nowSeconds) {
    FsmStepResult result;
    lastNowSeconds_ = nowSeconds;

    if (paused_ && pauseUntilSeconds_.has_value() && nowSeconds >= *pauseUntilSeconds_) {
      paused_ = false;
      pauseUntilSeconds_.reset();
      buffer_.flush();
      const auto verdict = ContextGuard::evaluateContext(focus_, paused_, sessionBlockedApps_,
                                                         persistentBlockedApps_);
      state_ = (verdict == protocol::GuardVerdict::Allow) ? FsmState::Idle : FsmState::Bypassed;
      refreshIndicator(nowSeconds, result.indicatorChanged);
    } else if (paused_ && pauseUntilSeconds_.has_value()) {
      refreshIndicator(nowSeconds, result.indicatorChanged);
    }

    return result;
  }

  FsmStepResult CoreFsm::onControlCommand(const protocol::ControlCommand &cmd,
                                          std::uint64_t nowSeconds) {
    FsmStepResult result;
    lastNowSeconds_ = nowSeconds;

    switch (cmd.type) {
    case protocol::ControlCommandType::Pause: {
      paused_ = true;
      if (cmd.durationSeconds.has_value()) {
        pauseUntilSeconds_ = nowSeconds + *cmd.durationSeconds;
      } else {
        pauseUntilSeconds_.reset();
      }
      buffer_.flush();
      state_ = FsmState::Bypassed;
      refreshIndicator(nowSeconds, result.indicatorChanged);
      break;
    }
    case protocol::ControlCommandType::Resume: {
      paused_ = false;
      pauseUntilSeconds_.reset();
      buffer_.flush();
      const auto verdict = ContextGuard::evaluateContext(focus_, paused_, sessionBlockedApps_,
                                                         persistentBlockedApps_);
      state_ = (verdict == protocol::GuardVerdict::Allow) ? FsmState::Idle : FsmState::Bypassed;
      refreshIndicator(nowSeconds, result.indicatorChanged);
      break;
    }
    case protocol::ControlCommandType::ToggleKillSwitch: {
      if (paused_) {
        paused_ = false;
        pauseUntilSeconds_.reset();
        buffer_.flush();
        const auto verdict = ContextGuard::evaluateContext(focus_, paused_, sessionBlockedApps_,
                                                           persistentBlockedApps_);
        state_ = (verdict == protocol::GuardVerdict::Allow) ? FsmState::Idle : FsmState::Bypassed;
      } else {
        paused_ = true;
        if (cmd.durationSeconds.has_value()) {
          pauseUntilSeconds_ = nowSeconds + *cmd.durationSeconds;
        } else {
          pauseUntilSeconds_.reset();
        }
        buffer_.flush();
        state_ = FsmState::Bypassed;
      }
      refreshIndicator(nowSeconds, result.indicatorChanged);
      break;
    }
    case protocol::ControlCommandType::SuppressApp: {
      const std::string target = cmd.appId.value_or(focus_.appId);
      const auto scope = cmd.scope.value_or(protocol::SuppressionScope::Session);
      if (!target.empty()) {
        if (scope == protocol::SuppressionScope::Persistent) {
          persistentBlockedApps_.insert(target);
        } else {
          sessionBlockedApps_.insert(target);
        }
      }
      if (target == focus_.appId) {
        buffer_.flush();
        state_ = FsmState::Bypassed;
      }
      refreshIndicator(nowSeconds, result.indicatorChanged);
      break;
    }
    case protocol::ControlCommandType::UnsuppressApp: {
      const std::string target = cmd.appId.value_or(focus_.appId);
      if (!target.empty()) {
        sessionBlockedApps_.erase(target);
        persistentBlockedApps_.erase(target);
      }
      const auto verdict = ContextGuard::evaluateContext(focus_, paused_, sessionBlockedApps_,
                                                         persistentBlockedApps_);
      state_ = (verdict == protocol::GuardVerdict::Allow) ? FsmState::Idle : FsmState::Bypassed;
      refreshIndicator(nowSeconds, result.indicatorChanged);
      break;
    }
    case protocol::ControlCommandType::UndoLast: {
      if (state_ == FsmState::UndoWindow) {
        if (auto tx = buffer_.consumeUndo(); tx.has_value()) {
          buffer_.suppressToken(tx->origToken);
          indicator_.activeLayout = tx->prevLayout;
          result.undoneTx = std::move(tx);
          result.indicatorChanged = true;
        }
        state_ = FsmState::Idle;
      }
      break;
    }
    case protocol::ControlCommandType::SetMode: {
      if (cmd.mode.has_value()) {
        config_.mode = *cmd.mode;
        refreshIndicator(nowSeconds, result.indicatorChanged);
      }
      break;
    }
    case protocol::ControlCommandType::GetStatus:
      refreshIndicator(nowSeconds, result.indicatorChanged);
      break;
    }

    return result;
  }

  void CoreFsm::enterUndoWindow(UndoTransaction tx) {
    indicator_.activeLayout = tx.newLayout;
    buffer_.recordUndo(std::move(tx));
    state_ = FsmState::UndoWindow;
  }

} // namespace autolayout::core

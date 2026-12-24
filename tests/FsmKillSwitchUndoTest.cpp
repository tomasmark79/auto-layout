#include <AutoLayoutLib/Core/Fsm.hpp>
#include <gtest/gtest.h>

using namespace autolayout::core;
using namespace autolayout::protocol;

namespace {

  KeyStrokeEvent key(std::string utf8, std::uint32_t keysym = 0) {
    KeyStrokeEvent ev;
    ev.utf8 = std::move(utf8);
    ev.keysym = keysym;
    return ev;
  }

} // namespace

TEST(FsmKillSwitchUndoTest, ShadowModeEmitsDecisionWithoutEditing) {
  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  cfg.offlineOnly = true;

  CoreFsm fsm(cfg);
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});

  for (const auto *ch : {"p", "r", "o", "s", "i", "m"}) {
    auto step = fsm.onKeyStroke(key(ch));
    EXPECT_FALSE(step.decision.has_value());
  }
  EXPECT_EQ(fsm.state(), FsmState::Composing);

  auto boundary = fsm.onKeyStroke(key(" "));
  ASSERT_TRUE(boundary.decision.has_value());
  EXPECT_EQ(boundary.decision->token, "prosim");
  EXPECT_EQ(boundary.decision->guardVerdict, GuardVerdict::Allow);
  EXPECT_EQ(boundary.decision->mode, OperationMode::Shadow);
  EXPECT_EQ(fsm.state(), FsmState::Suggested);
}

TEST(FsmKillSwitchUndoTest, KillSwitchPauseAndTimedExpiry) {
  DaemonConfig cfg;
  CoreFsm fsm(cfg);
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});
  fsm.onKeyStroke(key("a"));
  fsm.onKeyStroke(key("h"));
  EXPECT_EQ(fsm.state(), FsmState::Composing);

  ControlCommand pauseCmd;
  pauseCmd.type = ControlCommandType::Pause;
  pauseCmd.durationSeconds = 60;

  auto paused = fsm.onControlCommand(pauseCmd, 100);
  EXPECT_TRUE(paused.indicatorChanged);
  EXPECT_TRUE(fsm.isPaused());
  EXPECT_EQ(fsm.state(), FsmState::Bypassed);
  EXPECT_TRUE(fsm.buffer().currentToken().empty());
  EXPECT_EQ(fsm.indicator().kind, IndicatorKind::Paused);
  EXPECT_EQ(fsm.indicator().remainingPauseSeconds, 60U);

  // Typing during pause is ignored and never buffered.
  auto ignored = fsm.onKeyStroke(key("x"));
  EXPECT_FALSE(ignored.decision.has_value());
  EXPECT_TRUE(fsm.buffer().currentToken().empty());

  // Tick before expiry keeps paused state and updates countdown.
  auto mid = fsm.onTick(130);
  EXPECT_TRUE(mid.indicatorChanged);
  EXPECT_TRUE(fsm.isPaused());
  EXPECT_EQ(fsm.indicator().remainingPauseSeconds, 30U);

  // Tick at expiry resumes cleanly with empty buffer.
  auto resumed = fsm.onTick(160);
  EXPECT_TRUE(resumed.indicatorChanged);
  EXPECT_FALSE(fsm.isPaused());
  EXPECT_EQ(fsm.state(), FsmState::Idle);
  EXPECT_EQ(fsm.indicator().kind, IndicatorKind::Active);
}

TEST(FsmKillSwitchUndoTest, SuppressAppSessionAndPersistent) {
  DaemonConfig cfg;
  CoreFsm fsm(cfg);
  fsm.onFocusChanged({"editor", "Code", ContentPurpose::Normal});
  fsm.onKeyStroke(key("t"));

  ControlCommand suppressSession;
  suppressSession.type = ControlCommandType::SuppressApp;
  suppressSession.scope = SuppressionScope::Session;

  auto r1 = fsm.onControlCommand(suppressSession, 10);
  EXPECT_TRUE(r1.indicatorChanged);
  EXPECT_EQ(fsm.indicator().kind, IndicatorKind::AppSuppressed);
  EXPECT_EQ(fsm.indicator().suppressionScope, SuppressionScope::Session);
  EXPECT_EQ(fsm.state(), FsmState::Bypassed);
  EXPECT_TRUE(fsm.buffer().currentToken().empty());

  ControlCommand suppressPersistent;
  suppressPersistent.type = ControlCommandType::SuppressApp;
  suppressPersistent.scope = SuppressionScope::Persistent;
  suppressPersistent.appId = "kitty";

  fsm.onControlCommand(suppressPersistent, 11);
  EXPECT_TRUE(fsm.persistentBlockedApps().contains("kitty"));

  auto r2 = fsm.onFocusChanged({"kitty", "Shell", ContentPurpose::Normal});
  EXPECT_TRUE(r2.indicatorChanged);
  EXPECT_EQ(fsm.indicator().kind, IndicatorKind::AppSuppressed);
  EXPECT_EQ(fsm.indicator().suppressionScope, SuppressionScope::Persistent);
}

TEST(FsmKillSwitchUndoTest, UndoRestoresPrevLayoutAndSuppressesOscillation) {
  DaemonConfig cfg;
  CoreFsm fsm(cfg);
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});

  UndoTransaction tx;
  tx.origToken = "prosim";
  tx.replacedToken = "prosím";
  tx.prevLayout = "us";
  tx.newLayout = "cze";
  tx.delimiter = " ";
  tx.generationId = 5;
  fsm.enterUndoWindow(tx);
  EXPECT_EQ(fsm.state(), FsmState::UndoWindow);

  ControlCommand undoCmd;
  undoCmd.type = ControlCommandType::UndoLast;
  auto undone = fsm.onControlCommand(undoCmd, 20);
  ASSERT_TRUE(undone.undoneTx.has_value());
  EXPECT_EQ(undone.undoneTx->origToken, "prosim");
  EXPECT_EQ(fsm.indicator().activeLayout, "us");
  EXPECT_EQ(fsm.state(), FsmState::Idle);
  EXPECT_TRUE(fsm.buffer().isSuppressed("prosim"));

  // Typing the same token again marks it suppressed after undo.
  for (const auto *ch : {"p", "r", "o", "s", "i", "m"}) {
    fsm.onKeyStroke(key(ch));
  }
  auto repeat = fsm.onKeyStroke(key(" "));
  ASSERT_TRUE(repeat.decision.has_value());
  ASSERT_FALSE(repeat.decision->reasonFeatures.empty());
  EXPECT_EQ(repeat.decision->reasonFeatures.front(), "suppressed_after_undo");
}

TEST(FsmKillSwitchUndoTest, CursorMoveInvalidatesUndoWindow) {
  DaemonConfig cfg;
  CoreFsm fsm(cfg);
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});

  UndoTransaction tx;
  tx.origToken = "prosim";
  tx.replacedToken = "prosím";
  tx.prevLayout = "us";
  tx.newLayout = "cze";
  fsm.enterUndoWindow(tx);

  fsm.onCursorMoved();
  EXPECT_EQ(fsm.state(), FsmState::Idle);
  EXPECT_FALSE(fsm.buffer().undoTransaction().has_value());

  ControlCommand undoCmd;
  undoCmd.type = ControlCommandType::UndoLast;
  auto res = fsm.onControlCommand(undoCmd, 30);
  EXPECT_FALSE(res.undoneTx.has_value());
}

TEST(FsmKillSwitchUndoTest, TitleChangeInSameWindowDoesNotFlushBuffer) {
  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  CoreFsm fsm(cfg);
  fsm.onFocusChanged({"com.vixalien.sticky", "J", ContentPurpose::Normal, "win-1"});

  fsm.onKeyStroke(key("z"));
  fsm.onFocusChanged({"com.vixalien.sticky", "Jz", ContentPurpose::Normal, "win-1"});
  fsm.onKeyStroke(key("l"));
  fsm.onFocusChanged({"com.vixalien.sticky", "Jzl", ContentPurpose::Normal, "win-1"});
  fsm.onKeyStroke(key("u"));
  fsm.onKeyStroke(key("t"));
  fsm.onKeyStroke(key("7"));

  auto step = fsm.onKeyStroke(key(" "));
  ASSERT_TRUE(step.decision.has_value());
  EXPECT_EQ(step.decision->token, "zlut7");

  // Switching to a different window ID flushes the buffer as expected.
  fsm.onKeyStroke(key("a"));
  fsm.onFocusChanged({"com.vixalien.sticky", "Other", ContentPurpose::Normal, "win-2"});
  EXPECT_TRUE(fsm.buffer().currentToken().empty());
}

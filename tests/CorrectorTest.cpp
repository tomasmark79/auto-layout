#include <AutoLayoutLib/Adapters/EvdevShadowCapture.hpp>
#include <AutoLayoutLib/Adapters/ILayoutBackend.hpp>
#include <AutoLayoutLib/Adapters/ITextInjector.hpp>
#include <AutoLayoutLib/Adapters/UmbrielAdapter.hpp>
#include <AutoLayoutLib/Adapters/WtypeTextInjector.hpp>
#include <AutoLayoutLib/Core/Corrector.hpp>
#include <AutoLayoutLib/Core/Fsm.hpp>
#include <gtest/gtest.h>
#include <string>
#include <vector>
#if defined(__linux__)
#include <linux/input.h>
#include <poll.h>
#endif

using namespace autolayout::core;
using namespace autolayout::protocol;
using namespace autolayout::adapters;

namespace {

  class MockInjector final : public ITextInjector {
  public:
    explicit MockInjector(std::vector<std::string> &log, bool allow = true)
        : log_(log), allow_(allow) {}

    bool replaceSurroundingText(std::size_t deleteCodepoints, std::string_view replacement,
                                std::uint64_t /*expectedGenerationId*/) override {
      log_.push_back("replace:" + std::to_string(deleteCodepoints) + ":" +
                     std::string(replacement));
      return allow_;
    }

    bool supportsAtomicCommit() const noexcept override { return true; }

  private:
    std::vector<std::string> &log_;
    bool allow_{true};
  };

  class MockLayoutBackend final : public ILayoutBackend {
  public:
    explicit MockLayoutBackend(std::vector<std::string> &log, std::string initial = "us")
        : log_(log), layout_(std::move(initial)) {}

    std::string currentLayout() const override { return layout_; }

    bool switchLayout(std::string_view targetXkbLayout) override {
      log_.push_back("switch:" + std::string(targetXkbLayout));
      layout_ = std::string(targetXkbLayout);
      return true;
    }

    void onLayoutChanged(LayoutCallback /*callback*/) override {}

  private:
    std::vector<std::string> &log_;
    std::string layout_;
  };

} // namespace

TEST(CorrectorTest, StrictOrderingRewriteBeforeLayoutSwitch) {
  std::vector<std::string> log;
  MockInjector injector(log, true);
  MockLayoutBackend layout(log, "us");

  DaemonConfig cfg;
  cfg.mode = OperationMode::Auto;
  cfg.textCorrection = TextCorrectionMode::Full;
  CoreFsm fsm(cfg);
  ReverseCorrector corrector;

  DecisionEvent d;
  d.mode = OperationMode::Auto;
  d.guardVerdict = GuardVerdict::Allow;
  d.token = "prosim";
  d.delimiter = " ";
  d.plannedEdit = "prosím";
  d.activeLayout = "us";
  d.targetLayout = "cze";
  d.generationId = 7;

  const auto outcome = corrector.applyDecision(fsm, d, injector, layout);
  EXPECT_EQ(outcome.status, CorrectionStatus::Applied);
  ASSERT_EQ(log.size(), 2U);
  EXPECT_EQ(log[0], "replace:7:prosím ");
  EXPECT_EQ(log[1], "switch:cze");
  EXPECT_EQ(fsm.state(), FsmState::UndoWindow);
}

TEST(CorrectorTest, RaceAbortPreventsLayoutSwitch) {
  std::vector<std::string> log;
  MockInjector injector(log, false);
  MockLayoutBackend layout(log, "us");

  DaemonConfig cfg;
  cfg.mode = OperationMode::Auto;
  cfg.textCorrection = TextCorrectionMode::Full;
  CoreFsm fsm(cfg);
  ReverseCorrector corrector;

  DecisionEvent d;
  d.mode = OperationMode::Auto;
  d.guardVerdict = GuardVerdict::Allow;
  d.token = "prosim";
  d.delimiter = " ";
  d.plannedEdit = "prosím";
  d.activeLayout = "us";
  d.targetLayout = "cze";

  const auto outcome = corrector.applyDecision(fsm, d, injector, layout);
  EXPECT_EQ(outcome.status, CorrectionStatus::AbortedRace);
  ASSERT_EQ(log.size(), 1U);
  EXPECT_EQ(log[0], "replace:7:prosím ");
  EXPECT_NE(fsm.state(), FsmState::UndoWindow);
  EXPECT_EQ(layout.currentLayout(), "us");
}

TEST(CorrectorTest, ShadowModeNeverMutates) {
  std::vector<std::string> log;
  MockInjector injector(log, true);
  MockLayoutBackend layout(log, "us");

  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  CoreFsm fsm(cfg);
  ReverseCorrector corrector;

  DecisionEvent d;
  d.mode = OperationMode::Shadow;
  d.guardVerdict = GuardVerdict::Allow;
  d.token = "prosim";
  d.delimiter = " ";
  d.plannedEdit = "prosím";
  d.activeLayout = "us";
  d.targetLayout = "cze";

  const auto outcome = corrector.applyDecision(fsm, d, injector, layout);
  EXPECT_EQ(outcome.status, CorrectionStatus::ShadowOnly);
  EXPECT_TRUE(log.empty());
}

TEST(CorrectorTest, OneStepUndoRestoresTokenAndLayoutAndSuppressesRepeat) {
  std::vector<std::string> log;
  MockInjector injector(log, true);
  MockLayoutBackend layout(log, "us");

  DaemonConfig cfg;
  cfg.mode = OperationMode::Auto;
  cfg.textCorrection = TextCorrectionMode::Full;
  CoreFsm fsm(cfg);
  ReverseCorrector corrector;

  DecisionEvent d;
  d.mode = OperationMode::Auto;
  d.guardVerdict = GuardVerdict::Allow;
  d.token = "prosim";
  d.delimiter = " ";
  d.plannedEdit = "prosím";
  d.activeLayout = "us";
  d.targetLayout = "cze";

  ASSERT_EQ(corrector.applyDecision(fsm, d, injector, layout).status, CorrectionStatus::Applied);
  log.clear();

  EXPECT_TRUE(corrector.applyUndo(fsm, injector, layout, 10));
  ASSERT_EQ(log.size(), 2U);
  EXPECT_EQ(log[0], "replace:7:prosim ");
  EXPECT_EQ(log[1], "switch:us");
  EXPECT_EQ(layout.currentLayout(), "us");
  EXPECT_TRUE(fsm.buffer().isSuppressed("prosim"));
}

TEST(CorrectorTest, MismatchOnlyDefaultRewritesPhysicalMismatchAndSwitchesLayout) {
  std::vector<std::string> log;
  MockInjector injector(log, true);
  MockLayoutBackend layout(log, "us");

  DaemonConfig cfg;
  cfg.mode = OperationMode::Auto;
  ASSERT_EQ(cfg.textCorrection, TextCorrectionMode::MismatchOnly);
  CoreFsm fsm(cfg);
  ReverseCorrector corrector;

  DecisionEvent d;
  d.mode = OperationMode::Auto;
  d.guardVerdict = GuardVerdict::Allow;
  d.token = "d2kuji";
  d.delimiter = " ";
  d.plannedEdit = "děkuji";
  d.activeLayout = "us";
  d.targetLayout = "cze";
  d.reasonFeatures = {"czenglish_us_remap", "cz_diacritics_lexicon"};

  const auto outcome = corrector.applyDecision(fsm, d, injector, layout);
  EXPECT_EQ(outcome.status, CorrectionStatus::Applied);
  ASSERT_EQ(log.size(), 2U);
  EXPECT_EQ(log[0], "replace:7:děkuji ");
  EXPECT_EQ(log[1], "switch:cze");
  EXPECT_EQ(fsm.state(), FsmState::UndoWindow);

  log.clear();
  EXPECT_TRUE(corrector.applyUndo(fsm, injector, layout, 10));
  ASSERT_EQ(log.size(), 2U);
  EXPECT_EQ(log[0], "replace:7:d2kuji ");
  EXPECT_EQ(log[1], "switch:us");
  EXPECT_EQ(layout.currentLayout(), "us");
  EXPECT_TRUE(fsm.buffer().isSuppressed("d2kuji"));
}

TEST(CorrectorTest, MismatchOnlyDefaultSkipsPlainAsciiEditButSwitchesLayout) {
  std::vector<std::string> log;
  MockInjector injector(log, true);
  MockLayoutBackend layout(log, "us");

  DaemonConfig cfg;
  cfg.mode = OperationMode::Auto;
  ASSERT_EQ(cfg.textCorrection, TextCorrectionMode::MismatchOnly);
  CoreFsm fsm(cfg);
  ReverseCorrector corrector;

  DecisionEvent d;
  d.mode = OperationMode::Auto;
  d.guardVerdict = GuardVerdict::Allow;
  d.token = "prosim";
  d.delimiter = " ";
  d.plannedEdit = "prosím";
  d.activeLayout = "us";
  d.targetLayout = "cze";
  d.reasonFeatures = {"cz_diacritics_lexicon"};

  const auto outcome = corrector.applyDecision(fsm, d, injector, layout);
  EXPECT_EQ(outcome.status, CorrectionStatus::Applied);
  ASSERT_EQ(log.size(), 1U);
  EXPECT_EQ(log[0], "switch:cze");
  EXPECT_EQ(fsm.state(), FsmState::UndoWindow);
}

TEST(CorrectorTest, MismatchOnlyDefaultReturnsNoOpForPlainAsciiOnSameLayout) {
  std::vector<std::string> log;
  MockInjector injector(log, true);
  MockLayoutBackend layout(log, "cze");

  DaemonConfig cfg;
  cfg.mode = OperationMode::Auto;
  ASSERT_EQ(cfg.textCorrection, TextCorrectionMode::MismatchOnly);
  CoreFsm fsm(cfg);
  ReverseCorrector corrector;

  DecisionEvent d;
  d.mode = OperationMode::Auto;
  d.guardVerdict = GuardVerdict::Allow;
  d.token = "prosim";
  d.delimiter = " ";
  d.plannedEdit = "prosím";
  d.activeLayout = "cze";
  d.targetLayout = "cze";
  d.reasonFeatures = {"cz_diacritics_lexicon"};

  const auto outcome = corrector.applyDecision(fsm, d, injector, layout);
  EXPECT_EQ(outcome.status, CorrectionStatus::NoOp);
  EXPECT_TRUE(log.empty());
}

TEST(CorrectorTest, LayoutOnlyModeSkipsEvenPhysicalMismatchAndSwitchesLayout) {
  std::vector<std::string> log;
  MockInjector injector(log, true);
  MockLayoutBackend layout(log, "us");

  DaemonConfig cfg;
  cfg.mode = OperationMode::Auto;
  cfg.textCorrection = TextCorrectionMode::Off;
  CoreFsm fsm(cfg);
  ReverseCorrector corrector;

  DecisionEvent d;
  d.mode = OperationMode::Auto;
  d.guardVerdict = GuardVerdict::Allow;
  d.token = "d2kuji";
  d.delimiter = " ";
  d.plannedEdit = "děkuji";
  d.activeLayout = "us";
  d.targetLayout = "cze";
  d.reasonFeatures = {"czenglish_us_remap", "cz_diacritics_lexicon"};

  const auto outcome = corrector.applyDecision(fsm, d, injector, layout);
  EXPECT_EQ(outcome.status, CorrectionStatus::Applied);
  ASSERT_EQ(log.size(), 1U);
  EXPECT_EQ(log[0], "switch:cze");
  EXPECT_EQ(fsm.state(), FsmState::UndoWindow);
}

TEST(CorrectorTest, UmbrielEventParser) {
  const auto layoutEvent = UmbrielAdapter::parseUmbrielEventLine(
      R"json({"data":{"current_index":1,"names":["English (US)","Czech (czenglish)"]},"event":"keyboard_layout"})json");
  ASSERT_TRUE(layoutEvent.layout.has_value());
  EXPECT_EQ(*layoutEvent.layout, "cze");

  const auto usEvent = UmbrielAdapter::parseUmbrielEventLine(
      R"json({"data":{"current_index":0,"names":["English (US)","Czech (czenglish)"]},"event":"keyboard_layout"})json");
  ASSERT_TRUE(usEvent.layout.has_value());
  EXPECT_EQ(*usEvent.layout, "us");

  const auto winEvent = UmbrielAdapter::parseUmbrielEventLine(
      R"json({"data":[{"active":false,"id":"w1","app_id":"kitty","title":"Shell"},{"active":true,"id":"w2","app_id":"google-chrome","title":"YouTube"}],"event":"windows"})json");
  ASSERT_TRUE(winEvent.focus.has_value());
  EXPECT_EQ(winEvent.focus->appId, "google-chrome");
  EXPECT_EQ(winEvent.focus->windowId, "w2");
  EXPECT_EQ(winEvent.focus->purpose, ContentPurpose::Normal);

  EXPECT_EQ(UmbrielAdapter::classifyPurpose("kitty"), ContentPurpose::Terminal);
  EXPECT_EQ(UmbrielAdapter::classifyPurpose(".virt-manager-wrapped"), ContentPurpose::Terminal);
  EXPECT_EQ(UmbrielAdapter::classifyPurpose("virt-viewer"), ContentPurpose::Terminal);
  EXPECT_EQ(UmbrielAdapter::classifyPurpose("org.remmina.Remmina"), ContentPurpose::Terminal);
  EXPECT_EQ(UmbrielAdapter::classifyPurpose("outs-local-rdp-53838e29dfb845efa790aa39675a75d2"),
            ContentPurpose::Terminal);
  EXPECT_EQ(UmbrielAdapter::classifyPurpose("rustdesk"), ContentPurpose::Terminal);
  EXPECT_EQ(UmbrielAdapter::classifyPurpose("org.keepassxc.KeePassXC"), ContentPurpose::Password);
  EXPECT_EQ(UmbrielAdapter::classifyPurpose("google-chrome"), ContentPurpose::Normal);
}

TEST(CorrectorTest, WtypeArgvBuilder) {
  const auto argv = WtypeTextInjector::buildArgv(3, "prosím ");
  ASSERT_EQ(argv.size(), 9U);
  EXPECT_EQ(argv[0], "wtype");
  EXPECT_EQ(argv[1], "-k");
  EXPECT_EQ(argv[2], "BackSpace");
  EXPECT_EQ(argv[3], "-k");
  EXPECT_EQ(argv[4], "BackSpace");
  EXPECT_EQ(argv[5], "-k");
  EXPECT_EQ(argv[6], "BackSpace");
  EXPECT_EQ(argv[7], "--");
  EXPECT_EQ(argv[8], "prosím ");
}

TEST(CorrectorTest, EvdevFatalReventsDetection) {
#if defined(__linux__)
  EXPECT_FALSE(EvdevShadowCapture::isFatalPollRevents(0));
  EXPECT_FALSE(EvdevShadowCapture::isFatalPollRevents(POLLIN));
  EXPECT_TRUE(EvdevShadowCapture::isFatalPollRevents(POLLHUP));
  EXPECT_TRUE(EvdevShadowCapture::isFatalPollRevents(POLLERR));
  EXPECT_TRUE(EvdevShadowCapture::isFatalPollRevents(POLLNVAL));
  EXPECT_TRUE(EvdevShadowCapture::isFatalPollRevents(POLLIN | POLLHUP));
  EXPECT_TRUE(EvdevShadowCapture::isFatalPollRevents(POLLIN | POLLERR));
#else
  GTEST_SKIP() << "Linux-only poll revents test";
#endif
}

TEST(CorrectorTest, EvdevRightAltDiacriticsTranslation) {
#if defined(__linux__)
  EvdevShadowCapture capture(LayoutMap(LayoutMap::makeCzenglishProfile()));
  capture.setActiveLayout("cze");

  bool usedRalt = false;
  EXPECT_EQ(capture.translateKeyCode(KEY_T, false, true, &usedRalt), "ť");
  EXPECT_TRUE(usedRalt);
  EXPECT_EQ(capture.translateKeyCode(KEY_D, false, true, &usedRalt), "ď");
  EXPECT_TRUE(usedRalt);
  EXPECT_EQ(capture.translateKeyCode(KEY_N, false, true, &usedRalt), "ň");
  EXPECT_TRUE(usedRalt);
  EXPECT_EQ(capture.translateKeyCode(KEY_O, false, true, &usedRalt), "ó");
  EXPECT_TRUE(usedRalt);
  EXPECT_EQ(capture.translateKeyCode(KEY_T, true, true, &usedRalt), "Ť");
  EXPECT_TRUE(usedRalt);

  capture.setActiveLayout("us");
  EXPECT_EQ(capture.translateKeyCode(KEY_T, false, true, &usedRalt), "t");
  EXPECT_FALSE(usedRalt);
#else
  GTEST_SKIP() << "Linux-only evdev RightAlt test";
#endif
}

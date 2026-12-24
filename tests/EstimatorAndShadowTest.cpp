#include <AutoLayoutLib/Core/Estimator.hpp>
#include <AutoLayoutLib/Core/Fsm.hpp>
#include <chrono>
#include <fstream>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace autolayout::core;
using namespace autolayout::protocol;

namespace {

  LanguageLayoutEstimator loadAssetEstimator() {
    const std::string layoutPath =
        std::string(AUTO_LAYOUT_SOURCE_DIR) + "/assets/layouts/czenglish.json";
    const std::string lexPath =
        std::string(AUTO_LAYOUT_SOURCE_DIR) + "/assets/lang/cz_en_lexicon.json";

    std::ifstream layoutFile(layoutPath);
    EXPECT_TRUE(layoutFile.is_open());
    nlohmann::json layoutJson;
    layoutFile >> layoutJson;

    std::ifstream lexFile(lexPath);
    EXPECT_TRUE(lexFile.is_open());
    nlohmann::json lexJson;
    lexFile >> lexJson;

    return LanguageLayoutEstimator(LayoutMap::fromJson(layoutJson), "us",
                                   LexiconData::fromJson(lexJson));
  }

  std::vector<DecisionEvent> feedWords(CoreFsm &fsm, const std::vector<std::string> &words) {
    std::vector<DecisionEvent> out;
    for (const auto &word : words) {
      std::size_t i = 0;
      while (i < word.size()) {
        const auto lead = static_cast<unsigned char>(word[i]);
        std::size_t len = 1;
        if ((lead & 0xE0U) == 0xC0U) {
          len = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
          len = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
          len = 4;
        }
        KeyStrokeEvent ev;
        ev.utf8 = word.substr(i, len);
        i += len;
        fsm.onKeyStroke(ev);
      }
      KeyStrokeEvent sp;
      sp.utf8 = " ";
      auto step = fsm.onKeyStroke(sp);
      if (step.decision.has_value()) {
        out.push_back(*step.decision);
      }
    }
    return out;
  }

} // namespace

TEST(EstimatorAndShadowTest, CzenglishPhysicalMismatchOnUs) {
  auto est = loadAssetEstimator();

  const auto r1 = est.evaluate("p59li3", {}, "us", Language::Unknown);
  EXPECT_EQ(r1.detectedLang, Language::Cz);
  ASSERT_TRUE(r1.plannedEdit.has_value());
  EXPECT_EQ(*r1.plannedEdit, "příliš");
  EXPECT_EQ(r1.targetLayout, "cze");
  EXPECT_TRUE(r1.shouldSwitchLayout);

  const auto r2 = est.evaluate("6lu1ou4k7", {}, "us", Language::Cz);
  EXPECT_EQ(r2.detectedLang, Language::Cz);
  ASSERT_TRUE(r2.plannedEdit.has_value());
  EXPECT_EQ(*r2.plannedEdit, "žluťoučký");
  EXPECT_TRUE(r2.shouldSwitchLayout);

  const auto r3 = est.evaluate("k;n", {}, "us", Language::Cz);
  ASSERT_TRUE(r3.plannedEdit.has_value());
  EXPECT_EQ(*r3.plannedEdit, "kůň");

  const auto r4 = est.evaluate("d2kuji", {}, "us", Language::Unknown);
  ASSERT_TRUE(r4.plannedEdit.has_value());
  EXPECT_EQ(*r4.plannedEdit, "děkuji");
  EXPECT_TRUE(r4.shouldSwitchLayout);
}

TEST(EstimatorAndShadowTest, CzeNumericMismatchOnCze) {
  auto est = loadAssetEstimator();

  const auto r1 = est.evaluate("ťěšč", {}, "cze", Language::Cz);
  ASSERT_TRUE(r1.plannedEdit.has_value());
  EXPECT_EQ(*r1.plannedEdit, "1234");
  EXPECT_EQ(r1.targetLayout, "us");
  EXPECT_TRUE(r1.shouldSwitchLayout);

  const auto r2 = est.evaluate("č04", {}, "cze", Language::Cz);
  ASSERT_TRUE(r2.plannedEdit.has_value());
  EXPECT_EQ(*r2.plannedEdit, "404");
  EXPECT_EQ(r2.targetLayout, "us");
  EXPECT_TRUE(r2.shouldSwitchLayout);
}

TEST(EstimatorAndShadowTest, CzechDiacriticsAndCasePreservation) {
  auto est = loadAssetEstimator();

  const auto lower = est.evaluate("prosim", {}, "us", Language::Unknown);
  EXPECT_EQ(lower.detectedLang, Language::Cz);
  ASSERT_TRUE(lower.plannedEdit.has_value());
  EXPECT_EQ(*lower.plannedEdit, "prosím");
  EXPECT_TRUE(lower.shouldSwitchLayout);

  const auto cap = est.evaluate("Prosim", {}, "us", Language::Unknown);
  ASSERT_TRUE(cap.plannedEdit.has_value());
  EXPECT_EQ(*cap.plannedEdit, "Prosím");

  const auto remappedCap = est.evaluate("P59li3", {}, "us", Language::Unknown);
  ASSERT_TRUE(remappedCap.plannedEdit.has_value());
  EXPECT_EQ(*remappedCap.plannedEdit, "Příliš");

  const auto thx = est.evaluate("dekuji", {}, "us", Language::Unknown);
  ASSERT_TRUE(thx.plannedEdit.has_value());
  EXPECT_EQ(*thx.plannedEdit, "děkuji");

  const auto still = est.evaluate("jeste", {}, "us", Language::Unknown);
  ASSERT_TRUE(still.plannedEdit.has_value());
  EXPECT_EQ(*still.plannedEdit, "ještě");
}

TEST(EstimatorAndShadowTest, PureEnglishNoFalseSwitches) {
  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  CoreFsm fsm(cfg, loadAssetEstimator());
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});

  const auto decisions =
      feedWords(fsm, {"Please", "review", "this", "pull", "request", "before", "merge"});
  ASSERT_EQ(decisions.size(), 7U);
  for (const auto &d : decisions) {
    EXPECT_EQ(d.targetLayout, "us") << "False switch on word: " << d.token;
    EXPECT_FALSE(d.plannedEdit.has_value()) << "False edit on word: " << d.token;
  }
}

TEST(EstimatorAndShadowTest, CodeSwitchingMixCzEn) {
  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  CoreFsm fsm(cfg, loadAssetEstimator());
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});

  const auto decisions = feedWords(fsm, {"Pouzivam", "Wayland", "a", "NixOS", "pro", "desktop"});
  ASSERT_EQ(decisions.size(), 6U);

  EXPECT_EQ(decisions[0].detectedLang, Language::Cz);
  ASSERT_TRUE(decisions[0].plannedEdit.has_value());
  EXPECT_EQ(*decisions[0].plannedEdit, "Používám");
  EXPECT_EQ(decisions[0].targetLayout, "cze");

  // Single EN technical tokens inside a CZ sentence must not be edited.
  EXPECT_FALSE(decisions[1].plannedEdit.has_value());
  EXPECT_FALSE(decisions[3].plannedEdit.has_value());
  EXPECT_EQ(decisions[2].guardVerdict, GuardVerdict::BlockAmbiguousShort);
}

TEST(EstimatorAndShadowTest, GuardBlocksAdversarialInShadowFsm) {
  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  CoreFsm fsm(cfg, loadAssetEstimator());
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});

  const auto decisions =
      feedWords(fsm, {"https://example.cz/prosim", "snake_case", "camelCase", "ok", "no", "cd",
                      "ls"});
  ASSERT_EQ(decisions.size(), 7U);
  for (const auto &d : decisions) {
    EXPECT_NE(d.guardVerdict, GuardVerdict::Allow) << "Should block: " << d.token;
    EXPECT_FALSE(d.plannedEdit.has_value());
    EXPECT_EQ(d.targetLayout, d.activeLayout);
  }
}

TEST(EstimatorAndShadowTest, PerformanceSanity) {
  auto est = loadAssetEstimator();
  const auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < 1000; ++i) {
    auto r = est.evaluate((i % 2 == 0) ? "prosim" : "review", {}, "us", Language::Unknown);
    (void)r;
  }
  const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - start)
                             .count();
  EXPECT_LT(elapsedMs, 50);
}

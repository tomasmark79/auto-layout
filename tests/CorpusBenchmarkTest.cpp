#include <AutoLayoutLib/Core/Estimator.hpp>
#include <AutoLayoutLib/Core/Fsm.hpp>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <vector>

using namespace autolayout::core;
using namespace autolayout::protocol;

namespace {

  LanguageLayoutEstimator loadFullEstimatorOrBuiltin(bool &loadedFull) {
    const std::string layoutPath =
        std::string(AUTO_LAYOUT_SOURCE_DIR) + "/assets/layouts/czenglish.json";
    const std::string lexPath =
        std::string(AUTO_LAYOUT_SOURCE_DIR) + "/assets/lang/cz_en_lexicon.json";

    std::ifstream layoutFile(layoutPath);
    nlohmann::json layoutJson;
    layoutFile >> layoutJson;

    std::ifstream lexFile(lexPath);
    nlohmann::json lexJson;
    lexFile >> lexJson;

    auto lexicon = LexiconData::fromJson(lexJson);
    const char *dictDir = std::getenv("AUTO_LAYOUT_DICT_DIR");
    if (dictDir != nullptr && dictDir[0] != '\0') {
      lexicon.mergeDictDirectory(dictDir);
      loadedFull = true;
    } else {
      loadedFull = false;
    }
    return LanguageLayoutEstimator(LayoutMap::fromJson(layoutJson), "us", std::move(lexicon));
  }

  std::vector<DecisionEvent> replayText(CoreFsm &fsm, const std::string &text) {
    std::vector<DecisionEvent> out;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
      std::size_t i = 0;
      while (i < line.size()) {
        const auto lead = static_cast<unsigned char>(line[i]);
        std::size_t len = 1;
        if ((lead & 0xE0U) == 0xC0U) {
          len = 2;
        } else if ((lead & 0xF0U) == 0xE0U) {
          len = 3;
        } else if ((lead & 0xF8U) == 0xF0U) {
          len = 4;
        }
        len = std::min(len, line.size() - i);
        KeyStrokeEvent ev;
        ev.utf8 = line.substr(i, len);
        i += len;
        auto step = fsm.onKeyStroke(ev);
        if (step.decision.has_value()) {
          out.push_back(*step.decision);
        }
      }
      KeyStrokeEvent sp;
      sp.utf8 = " ";
      auto endStep = fsm.onKeyStroke(sp);
      if (endStep.decision.has_value()) {
        out.push_back(*endStep.decision);
      }
    }
    return out;
  }

  std::string readFile(const std::string &relativePath) {
    const std::string fullPath = std::string(AUTO_LAYOUT_SOURCE_DIR) + "/" + relativePath;
    std::ifstream file(fullPath);
    EXPECT_TRUE(file.is_open()) << "Missing corpus file: " << fullPath;
    std::ostringstream ss;
    ss << file.rdbuf();
    return ss.str();
  }

} // namespace

TEST(CorpusBenchmarkTest, BecauseTheNeverBecomesTheWithAcute) {
  bool loadedFull = false;
  auto est = loadFullEstimatorOrBuiltin(loadedFull);
  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  CoreFsm fsm(cfg, std::move(est));
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});

  const auto decisions = replayText(fsm, "Because The quick brown fox or at the house");
  for (const auto &d : decisions) {
    EXPECT_FALSE(d.plannedEdit.has_value())
        << "False edit on EN word: " << d.token << " -> " << d.plannedEdit.value_or("");
    EXPECT_EQ(d.targetLayout, "us") << "False switch on EN word: " << d.token;
  }
}

TEST(CorpusBenchmarkTest, CzechTopRowDiacriticWordNeverBecomesDigits) {
  bool loadedFull = false;
  auto est = loadFullEstimatorOrBuiltin(loadedFull);
  if (!loadedFull) {
    GTEST_SKIP() << "AUTO_LAYOUT_DICT_DIR not set";
  }

  const auto r = est.evaluate("šíří", {"prsa"}, "cze", Language::Cz);
  EXPECT_EQ(r.detectedLang, Language::Cz);
  EXPECT_FALSE(r.plannedEdit.has_value());
  EXPECT_FALSE(r.shouldSwitchLayout);
}

TEST(CorpusBenchmarkTest, EnglishAndCzechStoriesMeetAccuracyThresholds) {
  bool loadedFull = false;
  auto est = loadFullEstimatorOrBuiltin(loadedFull);
  if (!loadedFull) {
    GTEST_SKIP() << "AUTO_LAYOUT_DICT_DIR not set";
  }

  const std::string enText = readFile("tests/corpora/en_story.txt");
  const std::string czText = readFile("tests/corpora/cz_story.txt");

  const auto start = std::chrono::steady_clock::now();

  // Scenario A: EN story on US layout
  {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});
    const auto decisions = replayText(fsm, enText);
    ASSERT_GT(decisions.size(), 2000U);

    std::size_t falseEdits = 0;
    std::size_t falseSwitches = 0;
    for (const auto &d : decisions) {
      if (d.plannedEdit.has_value()) {
        ++falseEdits;
      }
      if (d.targetLayout != d.activeLayout) {
        ++falseSwitches;
      }
    }
    const double editRate = static_cast<double>(falseEdits) / static_cast<double>(decisions.size());
    const double switchRate =
        static_cast<double>(falseSwitches) / static_cast<double>(decisions.size());
    EXPECT_LT(editRate, 0.001) << "EN falseEdits=" << falseEdits;
    EXPECT_LT(switchRate, 0.005) << "EN falseSwitches=" << falseSwitches;
  }

  // Scenario B: CZ story on cze layout
  {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});
    fsm.onLayoutChanged("cze");
    const auto decisions = replayText(fsm, czText);
    ASSERT_GT(decisions.size(), 2000U);

    std::size_t falseSwitches = 0;
    for (const auto &d : decisions) {
      if (d.targetLayout != d.activeLayout) {
        ++falseSwitches;
      }
    }
    const double switchRate =
        static_cast<double>(falseSwitches) / static_cast<double>(decisions.size());
    EXPECT_LT(switchRate, 0.005) << "CZ falseSwitches=" << falseSwitches;
  }

  const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                             std::chrono::steady_clock::now() - start)
                             .count();
  EXPECT_LT(elapsedMs, 1000);
}

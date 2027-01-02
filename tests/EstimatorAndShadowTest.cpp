#include <AutoLayoutLib/Core/Estimator.hpp>
#include <AutoLayoutLib/Core/Fsm.hpp>
#include <chrono>
#include <cstdlib>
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
        auto charStep = fsm.onKeyStroke(ev);
        if (charStep.decision.has_value()) {
          out.push_back(*charStep.decision);
        }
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

  // Single Czech diacritic letters and 2-char top-row endings (e.g. from incomplete typing or
  // buffer split like "největ|ší") must never be rewritten to digits or trigger a cze->us switch.
  for (const auto *fragment : {"í", "á", "č", "ř", "š", "ž", "ě", "é", "ý", "ť", "ú", "ů", "ší",
                               "čí", "ří", "ží", "áš", "íš", "ěš"}) {
    const auto rFrag = est.evaluate(fragment, {}, "cze", Language::Cz);
    EXPECT_FALSE(rFrag.plannedEdit.has_value()) << "Unexpected edit for: " << fragment;
    EXPECT_FALSE(rFrag.shouldSwitchLayout) << "Unexpected switch for: " << fragment;
    EXPECT_EQ(rFrag.targetLayout, "cze") << "Unexpected target layout for: " << fragment;
  }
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

  const auto decisions = feedWords(
      fsm, {"https://example.cz/prosim", "snake_case", "camelCase", "ok", "no", "cd", "ls"});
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

TEST(EstimatorAndShadowTest, TokenizerPreservesCzenglishSemicolonAndUrls) {
  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  CoreFsm fsm(cfg, loadAssetEstimator());
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});

  const auto decisions = feedWords(fsm, {"Ahoj,", "k;n", "https://example.cz/test"});
  ASSERT_EQ(decisions.size(), 3U);

  EXPECT_EQ(decisions[0].token, "Ahoj");
  EXPECT_EQ(decisions[0].delimiter, ",");

  EXPECT_EQ(decisions[1].token, "k;n");
  ASSERT_TRUE(decisions[1].plannedEdit.has_value());
  EXPECT_EQ(*decisions[1].plannedEdit, "kůň");
  EXPECT_EQ(decisions[1].targetLayout, "cze");

  EXPECT_EQ(decisions[2].token, "https://example.cz/test");
  EXPECT_EQ(decisions[2].guardVerdict, GuardVerdict::BlockTechnicalToken);
  EXPECT_FALSE(decisions[2].plannedEdit.has_value());
}

TEST(EstimatorAndShadowTest, SentencePunctuationTriggersImmediateCorrectionWithoutTrailingSpace) {
  auto est = loadAssetEstimator();
  const char *dictDir = std::getenv("AUTO_LAYOUT_DICT_DIR");
  if (dictDir != nullptr && dictDir[0] != '\0') {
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
    lexicon.mergeDictDirectory(dictDir);
    est = LanguageLayoutEstimator(LayoutMap::fromJson(layoutJson), "us", std::move(lexicon));
  }

  auto typeRaw = [&](CoreFsm &fsm, const std::string &raw) {
    std::vector<DecisionEvent> out;
    std::size_t i = 0;
    while (i < raw.size()) {
      const auto lead = static_cast<unsigned char>(raw[i]);
      std::size_t len = 1;
      if ((lead & 0xE0U) == 0xC0U) {
        len = 2;
      } else if ((lead & 0xF0U) == 0xE0U) {
        len = 3;
      } else if ((lead & 0xF8U) == 0xF0U) {
        len = 4;
      }
      KeyStrokeEvent ev;
      ev.utf8 = raw.substr(i, std::min(len, raw.size() - i));
      i += len;
      auto step = fsm.onKeyStroke(ev);
      if (step.decision.has_value()) {
        out.push_back(*step.decision);
      }
    }
    return out;
  };

  // Immediate correction on '.' without trailing space: "ody." -> "ódy."
  {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"sticky", "Note", ContentPurpose::Normal, "w1"});
    const auto d = typeRaw(fsm, "ody.");
    ASSERT_EQ(d.size(), 1U);
    EXPECT_EQ(d[0].token, "ody");
    EXPECT_EQ(d[0].delimiter, ".");
    ASSERT_TRUE(d[0].plannedEdit.has_value());
    EXPECT_EQ(*d[0].plannedEdit, "ódy");
  }

  // Immediate correction on '.' for czenglish: "kon94ek." -> "koníček."
  if (dictDir != nullptr && dictDir[0] != '\0') {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"sticky", "Note", ContentPurpose::Normal, "w1"});
    const auto d = typeRaw(fsm, "kon94ek.");
    ASSERT_EQ(d.size(), 1U);
    EXPECT_EQ(d[0].token, "kon94ek");
    EXPECT_EQ(d[0].delimiter, ".");
    ASSERT_TRUE(d[0].plannedEdit.has_value());
    EXPECT_EQ(*d[0].plannedEdit, "koníček");
  }

  // Immediate correction on '!' without trailing space: "prosim!" -> "prosím!"
  {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"sticky", "Note", ContentPurpose::Normal, "w1"});
    const auto d = typeRaw(fsm, "prosim!");
    ASSERT_EQ(d.size(), 1U);
    EXPECT_EQ(d[0].token, "prosim");
    EXPECT_EQ(d[0].delimiter, "!");
    ASSERT_TRUE(d[0].plannedEdit.has_value());
    EXPECT_EQ(*d[0].plannedEdit, "prosím");
  }

  // Technical dot tokens stay intact until whitespace.
  {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"sticky", "Note", ContentPurpose::Normal, "w1"});
    const auto d = typeRaw(fsm, "https://example.cz/test v1.2.3 ");
    ASSERT_EQ(d.size(), 2U);
    EXPECT_EQ(d[0].token, "https://example.cz/test");
    EXPECT_EQ(d[0].guardVerdict, GuardVerdict::BlockTechnicalToken);
    EXPECT_EQ(d[1].token, "v1.2.3");
    EXPECT_EQ(d[1].guardVerdict, GuardVerdict::BlockTechnicalToken);
  }
}

TEST(EstimatorAndShadowTest, FullHunspellDictionaryCoverage) {
  const char *dictDir = std::getenv("AUTO_LAYOUT_DICT_DIR");
  if (dictDir == nullptr || dictDir[0] == '\0') {
    GTEST_SKIP() << "AUTO_LAYOUT_DICT_DIR not set";
  }

  const std::string layoutPath =
      std::string(AUTO_LAYOUT_SOURCE_DIR) + "/assets/layouts/czenglish.json";
  const std::string lexPath =
      std::string(AUTO_LAYOUT_SOURCE_DIR) + "/assets/lang/cz_en_lexicon.json";

  std::ifstream layoutFile(layoutPath);
  ASSERT_TRUE(layoutFile.is_open());
  nlohmann::json layoutJson;
  layoutFile >> layoutJson;

  std::ifstream lexFile(lexPath);
  ASSERT_TRUE(lexFile.is_open());
  nlohmann::json lexJson;
  lexFile >> lexJson;

  auto lexicon = LexiconData::fromJson(lexJson);
  const auto loadStart = std::chrono::steady_clock::now();
  lexicon.mergeDictDirectory(dictDir);
  const auto loadMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::steady_clock::now() - loadStart)
                          .count();
  EXPECT_LT(loadMs, 200);
  EXPECT_GT(lexicon.totalEntryCount(), 100000U);

  LanguageLayoutEstimator est(LayoutMap::fromJson(layoutJson), "us", std::move(lexicon));

  const auto kureci = est.evaluate("Kureci", {}, "us", Language::Unknown);
  EXPECT_EQ(kureci.detectedLang, Language::Cz);
  ASSERT_TRUE(kureci.plannedEdit.has_value());
  EXPECT_EQ(*kureci.plannedEdit, "Kuřecí");

  const auto nozka = est.evaluate("nozka", {}, "us", Language::Cz);
  EXPECT_EQ(nozka.detectedLang, Language::Cz);
  ASSERT_TRUE(nozka.plannedEdit.has_value());
  EXPECT_EQ(*nozka.plannedEdit, "nožka");

  // "konicka" is a Czech homograph (konická / koníčka): detect CZ without guessing wrong edit.
  const auto konicka = est.evaluate("konicka", {}, "us", Language::Cz);
  EXPECT_EQ(konicka.detectedLang, Language::Cz);
  EXPECT_FALSE(konicka.plannedEdit.has_value());

  const auto rolka = est.evaluate("rolka", {}, "us", Language::Cz);
  EXPECT_FALSE(rolka.plannedEdit.has_value());
  EXPECT_NE(rolka.detectedLang, Language::En);

  const auto okno = est.evaluate("okno", {}, "us", Language::Cz);
  EXPECT_EQ(okno.detectedLang, Language::Cz);
  EXPECT_FALSE(okno.plannedEdit.has_value());

  const auto cilime = est.evaluate("c9l9me", {}, "us", Language::Unknown);
  EXPECT_EQ(cilime.detectedLang, Language::Cz);
  ASSERT_TRUE(cilime.plannedEdit.has_value());
  EXPECT_EQ(*cilime.plannedEdit, "cílíme");
  EXPECT_EQ(cilime.targetLayout, "cze");
  EXPECT_TRUE(cilime.shouldSwitchLayout);

  const auto kolibrik = est.evaluate("kolib59k", {}, "us", Language::Unknown);
  EXPECT_EQ(kolibrik.detectedLang, Language::Cz);
  ASSERT_TRUE(kolibrik.plannedEdit.has_value());
  EXPECT_EQ(*kolibrik.plannedEdit, "kolibřík");
  EXPECT_EQ(kolibrik.targetLayout, "cze");
  EXPECT_TRUE(kolibrik.shouldSwitchLayout);

  const auto zluty = est.evaluate("6lut7", {"Jsem"}, "us", Language::Cz);
  EXPECT_EQ(zluty.detectedLang, Language::Cz);
  ASSERT_TRUE(zluty.plannedEdit.has_value());
  EXPECT_EQ(*zluty.plannedEdit, "žlutý");
  EXPECT_EQ(zluty.targetLayout, "cze");
  EXPECT_TRUE(zluty.shouldSwitchLayout);

  const auto konicek = est.evaluate("kon94ek", {"Jsem", "6lut7"}, "us", Language::Cz);
  EXPECT_EQ(konicek.detectedLang, Language::Cz);
  ASSERT_TRUE(konicek.plannedEdit.has_value());
  EXPECT_EQ(*konicek.plannedEdit, "koníček");
  EXPECT_EQ(konicek.targetLayout, "cze");
  EXPECT_TRUE(konicek.shouldSwitchLayout);

  // Out-of-vocabulary czenglish typo must NOT be rewritten blindly.
  const auto oovTypo = est.evaluate("zlutou3k7", {}, "us", Language::Cz);
  EXPECT_EQ(oovTypo.detectedLang, Language::Cz);
  EXPECT_FALSE(oovTypo.plannedEdit.has_value());
  EXPECT_FALSE(oovTypo.shouldSwitchLayout);

  // Bilingual tie-breaker ("pro", "mam") follows sentence context.
  const auto proInCz = est.evaluate("pro", {"potřebná"}, "us", Language::Cz);
  EXPECT_EQ(proInCz.detectedLang, Language::Cz);
  const auto proInEn = est.evaluate("pro", {"review"}, "us", Language::En);
  EXPECT_EQ(proInEn.detectedLang, Language::En);
  const auto mamInCz = est.evaluate("mam", {"ahoj"}, "us", Language::Cz);
  EXPECT_EQ(mamInCz.detectedLang, Language::Cz);
  ASSERT_TRUE(mamInCz.plannedEdit.has_value());
  EXPECT_EQ(*mamInCz.plannedEdit, "mám");

  // Proper nouns must not be rewritten to unrelated lowercase verb/dialect forms.
  const auto praze = est.evaluate("Praze", {"v"}, "cze", Language::Cz);
  EXPECT_FALSE(praze.plannedEdit.has_value());
  EXPECT_FALSE(praze.shouldSwitchLayout);
  EXPECT_NE(praze.detectedLang, Language::En);

  const auto cesko = est.evaluate("Cesko", {}, "cze", Language::Cz);
  EXPECT_TRUE(!cesko.plannedEdit.has_value() || *cesko.plannedEdit != "Čéško");
  EXPECT_FALSE(cesko.shouldSwitchLayout);

  // Pure English sentence stays free of false switches.
  DaemonConfig cfg;
  cfg.mode = OperationMode::Shadow;
  CoreFsm fsm(cfg, std::move(est));
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});
  const auto enDecisions =
      feedWords(fsm, {"Please", "review", "this", "pull", "request", "before", "merge"});
  for (const auto &d : enDecisions) {
    EXPECT_EQ(d.targetLayout, "us") << "False switch on word: " << d.token;
    EXPECT_FALSE(d.plannedEdit.has_value()) << "False edit on word: " << d.token;
  }
}

TEST(EstimatorAndShadowTest, CzechToEnglishLayoutSwitching) {
  auto est = loadAssetEstimator();
  const char *dictDir = std::getenv("AUTO_LAYOUT_DICT_DIR");
  if (dictDir != nullptr && dictDir[0] != '\0') {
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
    lexicon.mergeDictDirectory(dictDir);
    est = LanguageLayoutEstimator(LayoutMap::fromJson(layoutJson), "us", std::move(lexicon));
  }

  // 1) New line after Enter on cze: single clear EN word switches cze -> us.
  {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});
    fsm.onLayoutChanged("cze");
    (void)feedWords(fsm, {"Používám"});

    KeyStrokeEvent enter;
    enter.keysym = 0xff0dU;
    fsm.onKeyStroke(enter);

    const auto afterEnter = feedWords(fsm, {"Hello"});
    ASSERT_EQ(afterEnter.size(), 1U);
    EXPECT_EQ(afterEnter[0].detectedLang, Language::En);
    EXPECT_EQ(afterEnter[0].targetLayout, "us");
  }

  // 2) EN sentence with short words ("this is working") after CZ switches cze -> us.
  {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});
    fsm.onLayoutChanged("cze");

    const auto d = feedWords(fsm, {"Ahoj,", "this", "is", "working"});
    ASSERT_EQ(d.size(), 4U);
    EXPECT_EQ(d[1].targetLayout, "cze"); // First foreign word does not switch immediately.
    EXPECT_EQ(d[3].detectedLang, Language::En);
    EXPECT_EQ(d[3].targetLayout, "us");
  }

  // 3) Single EN word inside a CZ sentence must stay on cze.
  {
    DaemonConfig cfg;
    cfg.mode = OperationMode::Shadow;
    CoreFsm fsm(cfg, est);
    fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});
    fsm.onLayoutChanged("cze");

    const auto d = feedWords(fsm, {"Používám", "Wayland"});
    ASSERT_EQ(d.size(), 2U);
    EXPECT_EQ(d[1].targetLayout, "cze");
  }
}

TEST(EstimatorAndShadowTest, PreventsFalseEnWordEditsAndBilingualCzeToUsSwitches) {
  auto est = loadAssetEstimator();
  const char *dictDir = std::getenv("AUTO_LAYOUT_DICT_DIR");
  if (dictDir != nullptr && dictDir[0] != '\0') {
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
    lexicon.mergeDictDirectory(dictDir);
    est = LanguageLayoutEstimator(LayoutMap::fromJson(layoutJson), "us", std::move(lexicon));
  }

  // English/tech words inside Czech context must not be rewritten via Hunspell diacritics.
  for (const auto *word : {"race", "ram"}) {
    const auto r = est.evaluate(word, {"Jsem"}, "cze", Language::Cz);
    EXPECT_FALSE(r.plannedEdit.has_value()) << "Unexpected edit for EN/tech word: " << word;
  }

  // 2-letter non-curated Hunspell remnants (e.g. "ky" -> "ký") must not be rewritten.
  const auto ky = est.evaluate("ky", {"Jsem"}, "cze", Language::Cz);
  EXPECT_FALSE(ky.plannedEdit.has_value());

  // Curated 2-letter Czech diacritic word ("uz" -> "už") stays active.
  const auto uz = est.evaluate("uz", {"Jsem"}, "cze", Language::Cz);
  ASSERT_TRUE(uz.plannedEdit.has_value());
  EXPECT_EQ(*uz.plannedEdit, "už");

  // Bilingual and 2-letter words must never trigger a false cze -> us switch.
  for (const auto *word : {"Ale", "ten", "pro", "so", "As"}) {
    const auto r = est.evaluate(word, {"this"}, "cze", Language::En);
    EXPECT_FALSE(r.shouldSwitchLayout) << "Unexpected cze->us switch for: " << word;
    EXPECT_EQ(r.targetLayout, "cze") << "Unexpected targetLayout for: " << word;
  }
}

TEST(EstimatorAndShadowTest, TwoPlainCzechWordsOnUsSwitchToCzeAt085Confidence) {
  auto est = loadAssetEstimator();
  DaemonConfig cfg;
  cfg.mode = OperationMode::Auto;
  CoreFsm fsm(cfg, std::move(est));
  fsm.onFocusChanged({"notes", "Notes", ContentPurpose::Normal});
  fsm.onLayoutChanged("us");

  const auto decisions = feedWords(fsm, {"ahoj", "jsem"});
  ASSERT_EQ(decisions.size(), 2U);
  EXPECT_EQ(decisions[0].token, "ahoj");
  EXPECT_EQ(decisions[0].targetLayout, "us");
  EXPECT_FALSE(decisions[0].plannedEdit.has_value());

  EXPECT_EQ(decisions[1].token, "jsem");
  EXPECT_EQ(decisions[1].targetLayout, "cze");
  EXPECT_GE(decisions[1].confidence, 0.85);
  EXPECT_FALSE(decisions[1].plannedEdit.has_value());
}

#include <AutoLayoutLib/Protocol/Contracts.hpp>
#include <fstream>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

using namespace autolayout::protocol;

namespace {

  nlohmann::json readJsonAsset(const std::string &relativePath) {
    const std::string fullPath = std::string(AUTO_LAYOUT_SOURCE_DIR) + "/" + relativePath;
    std::ifstream file(fullPath);
    EXPECT_TRUE(file.is_open()) << "Failed to open " << fullPath;
    nlohmann::json j;
    file >> j;
    return j;
  }

} // namespace

TEST(ProtocolContractsTest, DecisionEventRoundTrip) {
  DecisionEvent original;
  original.txId = 42;
  original.generationId = 9;
  original.token = "prosim";
  original.delimiter = " ";
  original.detectedLang = Language::Cz;
  original.activeLayout = "us";
  original.targetLayout = "cze";
  original.confidence = 0.94;
  original.guardVerdict = GuardVerdict::Allow;
  original.reasonFeatures = {"cz_ngram", "diacritic_candidate"};
  original.plannedEdit = "prosím";
  original.mode = OperationMode::Shadow;

  const nlohmann::json j = original;
  const auto parsed = j.get<DecisionEvent>();

  EXPECT_EQ(parsed.txId, 42U);
  EXPECT_EQ(parsed.generationId, 9U);
  EXPECT_EQ(parsed.token, "prosim");
  EXPECT_EQ(parsed.delimiter, " ");
  EXPECT_EQ(parsed.detectedLang, Language::Cz);
  EXPECT_EQ(parsed.activeLayout, "us");
  EXPECT_EQ(parsed.targetLayout, "cze");
  EXPECT_DOUBLE_EQ(parsed.confidence, 0.94);
  EXPECT_EQ(parsed.guardVerdict, GuardVerdict::Allow);
  EXPECT_EQ(parsed.reasonFeatures.size(), 2U);
  ASSERT_TRUE(parsed.plannedEdit.has_value());
  EXPECT_EQ(*parsed.plannedEdit, "prosím");
  EXPECT_EQ(parsed.mode, OperationMode::Shadow);
}

TEST(ProtocolContractsTest, ControlCommandAndIndicatorRoundTrip) {
  ControlCommand cmd;
  cmd.type = ControlCommandType::SuppressApp;
  cmd.scope = SuppressionScope::Persistent;
  cmd.appId = "kitty";

  const nlohmann::json cmdJson = cmd;
  const auto parsedCmd = cmdJson.get<ControlCommand>();
  EXPECT_EQ(parsedCmd.type, ControlCommandType::SuppressApp);
  ASSERT_TRUE(parsedCmd.scope.has_value());
  EXPECT_EQ(*parsedCmd.scope, SuppressionScope::Persistent);
  ASSERT_TRUE(parsedCmd.appId.has_value());
  EXPECT_EQ(*parsedCmd.appId, "kitty");

  DaemonIndicatorState state;
  state.kind = IndicatorKind::Paused;
  state.mode = OperationMode::Shadow;
  state.remainingPauseSeconds = 600;
  state.offlineOnly = true;

  const nlohmann::json stateJson = state;
  const auto parsedState = stateJson.get<DaemonIndicatorState>();
  EXPECT_EQ(parsedState.kind, IndicatorKind::Paused);
  EXPECT_EQ(parsedState.mode, OperationMode::Shadow);
  ASSERT_TRUE(parsedState.remainingPauseSeconds.has_value());
  EXPECT_EQ(*parsedState.remainingPauseSeconds, 600U);
  EXPECT_TRUE(parsedState.offlineOnly);
}

TEST(ProtocolContractsTest, LoadsDefaultAssets) {
  const auto cfgJson = readJsonAsset("assets/config.default.json");
  const auto cfg = cfgJson.get<DaemonConfig>();
  EXPECT_EQ(cfg.mode, OperationMode::Shadow);
  EXPECT_TRUE(cfg.offlineOnly);
  EXPECT_EQ(cfg.textCorrection, TextCorrectionMode::MismatchOnly);
  EXPECT_EQ(cfg.enLayout, "us");
  EXPECT_EQ(cfg.czLayoutProfile, "czenglish");
  EXPECT_FALSE(cfg.externalProviderEnabled);
  EXPECT_EQ(cfg.pauseDefaultMinutes, 10U);
  EXPECT_EQ(cfg.maxEgressContextWords, 6U);
  EXPECT_FALSE(cfg.persistentBlockedApps.empty());

  for (const auto &[mode, expectedStr] : std::vector<std::pair<TextCorrectionMode, std::string>>{
           {TextCorrectionMode::Off, "off"},
           {TextCorrectionMode::MismatchOnly, "mismatch_only"},
           {TextCorrectionMode::Full, "full"},
       }) {
    DaemonConfig modeCfg = cfg;
    modeCfg.textCorrection = mode;
    const nlohmann::json roundTripJson = modeCfg;
    EXPECT_EQ(roundTripJson.at("text_correction").get<std::string>(), expectedStr);
    EXPECT_EQ(roundTripJson.get<DaemonConfig>().textCorrection, mode);
  }

  nlohmann::json missingFieldJson = cfgJson;
  missingFieldJson.erase("text_correction");
  EXPECT_EQ(missingFieldJson.get<DaemonConfig>().textCorrection, TextCorrectionMode::MismatchOnly);

  const auto layoutJson = readJsonAsset("assets/layouts/czenglish.json");
  const auto profile = layoutJson.get<LayoutProfile>();
  EXPECT_EQ(profile.id, "czenglish");
  EXPECT_EQ(profile.xkbLayout, "cze");
  EXPECT_TRUE(profile.isQwerty);
  EXPECT_EQ(profile.usToLocal.size(), 12U);
  EXPECT_EQ(profile.usToLocal.at("4"), "č");
  EXPECT_EQ(profile.usToLocal.at(";"), "ů");
}

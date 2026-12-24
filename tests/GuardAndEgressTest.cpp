#include <AutoLayoutLib/Core/Guard.hpp>
#include <AutoLayoutLib/Core/Predictor.hpp>
#include <gtest/gtest.h>
#include <memory>

using namespace autolayout::core;
using namespace autolayout::protocol;

namespace {

  class MockExternalPredictor final : public IPredictorProvider {
  public:
    bool isExternal() const noexcept override {
      return true;
    }

    std::optional<std::string> predictNext(const std::vector<std::string> &safeContextWords,
                                           Language /*language*/) override {
      ++callCount;
      lastWords = safeContextWords;
      return "mock";
    }

    int callCount{0};
    std::vector<std::string> lastWords;
  };

} // namespace

TEST(GuardAndEgressTest, BlocksSensitiveContexts) {
  const std::unordered_set<std::string> session;
  const std::unordered_set<std::string> persistent = {"org.keepassxc.KeePassXC"};

  EXPECT_EQ(ContextGuard::evaluateContext({"app", "", ContentPurpose::Password}, false, session,
                                          persistent),
            GuardVerdict::BlockSensitiveField);
  EXPECT_EQ(
      ContextGuard::evaluateContext({"app", "", ContentPurpose::Pin}, false, session, persistent),
      GuardVerdict::BlockSensitiveField);
  EXPECT_EQ(ContextGuard::evaluateContext({"kitty", "", ContentPurpose::Terminal}, false, session,
                                          persistent),
            GuardVerdict::BlockSensitiveField);
  EXPECT_EQ(
      ContextGuard::evaluateContext({"ide", "", ContentPurpose::Code}, false, session, persistent),
      GuardVerdict::BlockSensitiveField);
  EXPECT_EQ(ContextGuard::evaluateContext({"app", "", ContentPurpose::Normal}, true, session,
                                          persistent),
            GuardVerdict::BlockPaused);
  EXPECT_EQ(ContextGuard::evaluateContext({"org.keepassxc.KeePassXC", "", ContentPurpose::Normal},
                                          false, session, persistent),
            GuardVerdict::BlockAppSuppressed);
  EXPECT_EQ(ContextGuard::evaluateContext({"notes", "", ContentPurpose::Normal}, false, session,
                                          persistent),
            GuardVerdict::Allow);
}

TEST(GuardAndEgressTest, BlocksTechnicalAndAmbiguousTokens) {
  EXPECT_EQ(ContextGuard::evaluateToken("https://example.cz/cesta"),
            GuardVerdict::BlockTechnicalToken);
  EXPECT_EQ(ContextGuard::evaluateToken("/home/tomas/.config"), GuardVerdict::BlockTechnicalToken);
  EXPECT_EQ(ContextGuard::evaluateToken("snake_case"), GuardVerdict::BlockTechnicalToken);
  EXPECT_EQ(ContextGuard::evaluateToken("camelCase"), GuardVerdict::BlockTechnicalToken);
  EXPECT_EQ(ContextGuard::evaluateToken("--flag=val"), GuardVerdict::BlockTechnicalToken);
  EXPECT_EQ(ContextGuard::evaluateToken("0x1a2b"), GuardVerdict::BlockTechnicalToken);
  EXPECT_EQ(ContextGuard::evaluateToken("v1.2.3"), GuardVerdict::BlockTechnicalToken);
  EXPECT_EQ(ContextGuard::evaluateToken("user@example.com"), GuardVerdict::BlockTechnicalToken);

  for (const auto *token :
       {"ok", "no", "do", "to", "by", "od", "hi", "cd", "ls", "na", "se", "a", "i", "k", "o", "s",
        "u", "v", "z", "í", "á", "č", "ř", "š", "ž", "ě", "é", "ý", "ť", "ú", "ů"}) {
    EXPECT_EQ(ContextGuard::evaluateToken(token), GuardVerdict::BlockAmbiguousShort)
        << "Token: " << token;
  }

  EXPECT_EQ(ContextGuard::evaluateToken("prosim"), GuardVerdict::Allow);
}

TEST(GuardAndEgressTest, GuardedPredictorEnforcesOfflineAndEgressGate) {
  const std::unordered_set<std::string> session;
  const std::unordered_set<std::string> persistent;
  const FocusContext normalFocus{"notes", "Notes", ContentPurpose::Normal};
  const FocusContext passwordFocus{"browser", "Login", ContentPurpose::Password};
  const FocusContext terminalFocus{"kitty", "Shell", ContentPurpose::Terminal};

  // Offline-only blocks external provider completely.
  {
    auto mock = std::make_shared<MockExternalPredictor>();
    DaemonConfig offlineCfg;
    offlineCfg.offlineOnly = true;
    offlineCfg.externalProviderEnabled = true;
    GuardedPredictor guarded(mock, offlineCfg);

    EXPECT_FALSE(guarded.suggest(normalFocus, {"ahoj", "svete"}, Language::Cz, false, session,
                                 persistent)
                     .has_value());
    EXPECT_EQ(mock->callCount, 0);
  }

  // Even when external provider is enabled, sensitive/terminal/technical-only contexts never egress.
  {
    auto mock = std::make_shared<MockExternalPredictor>();
    DaemonConfig optInCfg;
    optInCfg.offlineOnly = false;
    optInCfg.externalProviderEnabled = true;
    optInCfg.maxEgressContextWords = 4;
    GuardedPredictor guarded(mock, optInCfg);

    EXPECT_FALSE(
        guarded.suggest(passwordFocus, {"tajne"}, Language::Cz, false, session, persistent)
            .has_value());
    EXPECT_FALSE(guarded.suggest(terminalFocus, {"git", "status"}, Language::En, false, session,
                                 persistent)
                     .has_value());
    EXPECT_FALSE(guarded
                     .suggest(normalFocus, {"https://example.cz/secret"}, Language::Cz, false,
                              session, persistent)
                     .has_value());
    EXPECT_EQ(mock->callCount, 0);

    // Trailing safe words after a technical token are forwarded sanitized.
    const auto result =
        guarded.suggest(normalFocus, {"https://example.cz", "napis", "prosim"}, Language::Cz, false,
                        session, persistent);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(mock->callCount, 1);
    const std::vector<std::string> expected = {"napis", "prosim"};
    EXPECT_EQ(mock->lastWords, expected);
  }
}

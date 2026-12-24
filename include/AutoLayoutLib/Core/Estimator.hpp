#pragma once

#include "AutoLayoutLib/Core/LayoutMap.hpp"
#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace autolayout::core {

  struct LexiconData {
    std::unordered_set<std::string> enCommon;
    std::unordered_map<std::string, std::string> czAsciiToDiacritics;
    std::unordered_set<std::string> czDiacriticWords;
    std::unordered_set<std::string> czCommonPlain;
    std::vector<std::string> czSuffixes;
    std::vector<std::string> enSuffixes;

    [[nodiscard]] static LexiconData fromJson(const nlohmann::json &json);
    [[nodiscard]] static LexiconData makeBuiltinMinimal();
  };

  struct EstimationResult {
    protocol::Language detectedLang{protocol::Language::Unknown};
    double czScore{0.0};
    double enScore{0.0};
    double confidence{0.0};
    std::string targetLayout;
    bool shouldSwitchLayout{false};
    std::optional<std::string> plannedEdit;
    std::vector<std::string> reasonFeatures;
  };

  class LanguageLayoutEstimator {
  public:
    LanguageLayoutEstimator(LayoutMap layoutMap, std::string enLayout, LexiconData lexicon);

    [[nodiscard]] static LanguageLayoutEstimator makeDefault();

    [[nodiscard]] const LayoutMap &layoutMap() const noexcept;
    [[nodiscard]] const std::string &enLayout() const noexcept;

    [[nodiscard]] EstimationResult evaluate(std::string_view token,
                                            const std::vector<std::string> &recentWords,
                                            std::string_view activeLayout,
                                            protocol::Language sessionLang) const;

  private:
    [[nodiscard]] double scoreSingleWord(std::string_view word, bool *outIsCzLexicon,
                                         bool *outIsEnLexicon) const;

    LayoutMap layoutMap_;
    std::string enLayout_;
    LexiconData lexicon_;
  };

} // namespace autolayout::core

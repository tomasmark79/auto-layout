#pragma once

#include "AutoLayoutLib/Core/LayoutMap.hpp"
#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <cstddef>
#include <filesystem>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace autolayout::core {

  class SortedFileIndex;

  struct LexiconData {
    std::unordered_set<std::string> enCommon;
    std::unordered_map<std::string, std::string> czAsciiToDiacritics;
    std::unordered_set<std::string> czDiacriticWords;
    std::unordered_set<std::string> czCommonPlain;
    std::vector<std::string> czSuffixes;
    std::vector<std::string> enSuffixes;

    // Optional zero-copy mmap-backed sorted dictionary files.
    std::shared_ptr<const SortedFileIndex> czAsciiToDiacFile;
    std::shared_ptr<const SortedFileIndex> czAmbiguousFile;
    std::shared_ptr<const SortedFileIndex> czPlainFile;
    std::shared_ptr<const SortedFileIndex> czDiacriticFile;
    std::shared_ptr<const SortedFileIndex> enWordsFile;
    std::size_t externalEntryCount{0};

    [[nodiscard]] static LexiconData fromJson(const nlohmann::json &json);
    [[nodiscard]] static LexiconData makeBuiltinMinimal();

    /// Attaches generated Hunspell dictionary files from @p dictDir via zero-copy
    /// mmap binary search. Curated in-memory entries always keep priority.
    void mergeDictDirectory(const std::filesystem::path &dictDir);
    [[nodiscard]] std::size_t totalEntryCount() const noexcept;

    [[nodiscard]] std::optional<std::string> findCzDiacritic(std::string_view lowerAscii) const;
    [[nodiscard]] bool isCzPlain(std::string_view lowerAscii) const;
    [[nodiscard]] bool isCzAmbiguousAscii(std::string_view lowerAscii) const;
    [[nodiscard]] bool isCzDiacriticWord(std::string_view lowerUtf8) const;
    [[nodiscard]] bool isEnWord(std::string_view lowerAscii) const;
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

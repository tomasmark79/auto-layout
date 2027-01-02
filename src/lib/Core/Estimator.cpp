#include "AutoLayoutLib/Core/Estimator.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <fstream>
#include <unordered_map>

#if defined(__unix__)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace autolayout::core {

  class SortedFileIndex {
  public:
    ~SortedFileIndex() {
#if defined(__unix__)
      if (mapped_ != nullptr && size_ > 0) {
        ::munmap(const_cast<char *>(mapped_), size_);
      }
#endif
    }

    SortedFileIndex(const SortedFileIndex &) = delete;
    SortedFileIndex &operator=(const SortedFileIndex &) = delete;
    SortedFileIndex(SortedFileIndex &&) = delete;
    SortedFileIndex &operator=(SortedFileIndex &&) = delete;

    [[nodiscard]] static std::shared_ptr<SortedFileIndex> open(const std::filesystem::path &path) {
      if (!std::filesystem::is_regular_file(path)) {
        return nullptr;
      }

      auto idx = std::shared_ptr<SortedFileIndex>(new SortedFileIndex());
#if defined(__unix__)
      const int fd = ::open(path.c_str(), O_RDONLY);
      if (fd < 0) {
        return nullptr;
      }
      struct stat st{};
      if (::fstat(fd, &st) != 0 || st.st_size <= 0) {
        ::close(fd);
        return nullptr;
      }
      const auto fileSize = static_cast<std::size_t>(st.st_size);
      void *addr = ::mmap(nullptr, fileSize, PROT_READ, MAP_PRIVATE, fd, 0);
      ::close(fd);
      if (addr == MAP_FAILED) {
        return nullptr;
      }
      idx->mapped_ = static_cast<const char *>(addr);
      idx->size_ = fileSize;
      return idx;
#else
      std::ifstream file(path, std::ios::binary | std::ios::ate);
      if (!file.is_open()) {
        return nullptr;
      }
      const auto pos = file.tellg();
      if (pos <= 0) {
        return nullptr;
      }
      idx->buffer_.resize(static_cast<std::size_t>(pos));
      file.seekg(0, std::ios::beg);
      file.read(idx->buffer_.data(), pos);
      idx->mapped_ = idx->buffer_.data();
      idx->size_ = idx->buffer_.size();
      return idx;
#endif
    }

    [[nodiscard]] bool contains(std::string_view key) const noexcept {
      return findLine(key, false).has_value();
    }

    [[nodiscard]] std::optional<std::string_view> findTsv(std::string_view key) const noexcept {
      const auto line = findLine(key, true);
      if (!line.has_value()) {
        return std::nullopt;
      }
      const auto tab = line->find('\t');
      if (tab == std::string_view::npos || tab + 1 >= line->size()) {
        return std::nullopt;
      }
      return line->substr(tab + 1);
    }

  private:
    SortedFileIndex() = default;

    [[nodiscard]] std::optional<std::string_view> findLine(std::string_view key,
                                                           bool isTsv) const noexcept {
      if (mapped_ == nullptr || size_ == 0 || key.empty()) {
        return std::nullopt;
      }

      std::size_t lo = 0;
      std::size_t hi = size_;
      while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;

        std::size_t lineStart = mid;
        while (lineStart > lo && mapped_[lineStart - 1] != '\n') {
          --lineStart;
        }
        std::size_t lineEnd = mid;
        while (lineEnd < hi && mapped_[lineEnd] != '\n') {
          ++lineEnd;
        }

        std::size_t contentEnd = lineEnd;
        if (contentEnd > lineStart && mapped_[contentEnd - 1] == '\r') {
          --contentEnd;
        }

        const std::string_view line(mapped_ + lineStart, contentEnd - lineStart);
        std::string_view lineKey = line;
        if (isTsv) {
          if (const auto tab = line.find('\t'); tab != std::string_view::npos) {
            lineKey = line.substr(0, tab);
          }
        }

        if (lineKey == key) {
          return line;
        }
        if (lineKey < key) {
          lo = (lineEnd < hi) ? (lineEnd + 1) : hi;
        } else {
          hi = lineStart;
        }
      }
      return std::nullopt;
    }

    const char *mapped_{nullptr};
    std::size_t size_{0};
#if !defined(__unix__)
    std::vector<char> buffer_;
#endif
  };

  namespace {

    std::size_t utf8CharLen(unsigned char lead) noexcept {
      if ((lead & 0x80U) == 0U) {
        return 1;
      }
      if ((lead & 0xE0U) == 0xC0U) {
        return 2;
      }
      if ((lead & 0xF0U) == 0xE0U) {
        return 3;
      }
      if ((lead & 0xF8U) == 0xF0U) {
        return 4;
      }
      return 1;
    }

    std::string toLowerUtf8Czech(std::string_view input) {
      static const std::unordered_map<std::string, std::string> kUpperToLower = {
          {"Á", "á"}, {"Č", "č"}, {"Ď", "ď"}, {"É", "é"}, {"Ě", "ě"},
          {"Í", "í"}, {"Ň", "ň"}, {"Ó", "ó"}, {"Ř", "ř"}, {"Š", "š"},
          {"Ť", "ť"}, {"Ú", "ú"}, {"Ů", "ů"}, {"Ý", "ý"}, {"Ž", "ž"},
      };

      std::string out;
      out.reserve(input.size());
      std::size_t i = 0;
      while (i < input.size()) {
        const auto lead = static_cast<unsigned char>(input[i]);
        const std::size_t len = std::min(utf8CharLen(lead), input.size() - i);
        const std::string_view ch = input.substr(i, len);
        if (len == 1) {
          out.push_back(static_cast<char>(std::tolower(lead)));
        } else if (const auto it = kUpperToLower.find(std::string(ch)); it != kUpperToLower.end()) {
          out.append(it->second);
        } else {
          out.append(ch);
        }
        i += len;
      }
      return out;
    }

    std::string toUpperFirstUtf8Czech(std::string_view input) {
      static const std::unordered_map<std::string, std::string> kLowerToUpper = {
          {"á", "Á"}, {"č", "Č"}, {"ď", "Ď"}, {"é", "É"}, {"ě", "Ě"},
          {"í", "Í"}, {"ň", "Ň"}, {"ó", "Ó"}, {"ř", "Ř"}, {"š", "Š"},
          {"ť", "Ť"}, {"ú", "Ú"}, {"ů", "Ů"}, {"ý", "Ý"}, {"ž", "Ž"},
      };

      if (input.empty()) {
        return {};
      }
      const auto lead = static_cast<unsigned char>(input[0]);
      const std::size_t len = std::min(utf8CharLen(lead), input.size());
      const std::string_view first = input.substr(0, len);
      std::string out;
      out.reserve(input.size() + 2);
      if (len == 1) {
        out.push_back(static_cast<char>(std::toupper(lead)));
      } else if (const auto it = kLowerToUpper.find(std::string(first));
                 it != kLowerToUpper.end()) {
        out.append(it->second);
      } else {
        out.append(first);
      }
      out.append(input.substr(len));
      return out;
    }

    bool isFirstCharUpper(std::string_view input) {
      if (input.empty()) {
        return false;
      }
      const auto lead = static_cast<unsigned char>(input[0]);
      if (lead < 0x80U) {
        return std::isupper(lead) != 0;
      }
      static const std::unordered_set<std::string> kUpperCz = {
          "Á", "Č", "Ď", "É", "Ě", "Í", "Ň", "Ó", "Ř", "Š", "Ť", "Ú", "Ů", "Ý", "Ž",
      };
      const std::size_t len = std::min(utf8CharLen(lead), input.size());
      return kUpperCz.contains(std::string(input.substr(0, len)));
    }

    std::string preserveCase(std::string_view orig, std::string_view replacement) {
      if (isFirstCharUpper(orig)) {
        return toUpperFirstUtf8Czech(replacement);
      }
      return std::string(replacement);
    }

    bool containsCzechDiacritic(std::string_view input) {
      static const std::unordered_set<std::string> kCzDiac = {
          "á", "č", "ď", "é", "ě", "í", "ň", "ó", "ř", "š", "ť", "ú", "ů", "ý", "ž",
          "Á", "Č", "Ď", "É", "Ě", "Í", "Ň", "Ó", "Ř", "Š", "Ť", "Ú", "Ů", "Ý", "Ž",
      };
      std::size_t i = 0;
      while (i < input.size()) {
        const auto lead = static_cast<unsigned char>(input[i]);
        const std::size_t len = std::min(utf8CharLen(lead), input.size() - i);
        if (len > 1 && kCzDiac.contains(std::string(input.substr(i, len)))) {
          return true;
        }
        i += len;
      }
      return false;
    }

    std::string stripCzechDiacritics(std::string_view input) {
      static const std::unordered_map<std::string, char> kStrip = {
          {"á", 'a'}, {"č", 'c'}, {"ď", 'd'}, {"é", 'e'}, {"ě", 'e'}, {"í", 'i'},
          {"ň", 'n'}, {"ó", 'o'}, {"ř", 'r'}, {"š", 's'}, {"ť", 't'}, {"ú", 'u'},
          {"ů", 'u'}, {"ý", 'y'}, {"ž", 'z'}, {"Á", 'a'}, {"Č", 'c'}, {"Ď", 'd'},
          {"É", 'e'}, {"Ě", 'e'}, {"Í", 'i'}, {"Ň", 'n'}, {"Ó", 'o'}, {"Ř", 'r'},
          {"Š", 's'}, {"Ť", 't'}, {"Ú", 'u'}, {"Ů", 'u'}, {"Ý", 'y'}, {"Ž", 'z'},
      };
      std::string out;
      out.reserve(input.size());
      std::size_t i = 0;
      while (i < input.size()) {
        const auto lead = static_cast<unsigned char>(input[i]);
        const std::size_t len = std::min(utf8CharLen(lead), input.size() - i);
        if (len == 1) {
          out.push_back(static_cast<char>(std::tolower(lead)));
        } else if (const auto it = kStrip.find(std::string(input.substr(i, len)));
                   it != kStrip.end()) {
          out.push_back(it->second);
        } else {
          out.append(input.substr(i, len));
        }
        i += len;
      }
      return out;
    }

    std::size_t countCodepoints(std::string_view input) noexcept {
      std::size_t count = 0;
      std::size_t i = 0;
      while (i < input.size()) {
        const std::size_t len =
            std::min(utf8CharLen(static_cast<unsigned char>(input[i])), input.size() - i);
        i += len;
        ++count;
      }
      return count;
    }

    bool isAllDigitsOrAsciiPunct(std::string_view s) noexcept {
      if (s.empty()) {
        return false;
      }
      bool hasDigit = false;
      for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isdigit(c) != 0) {
          hasDigit = true;
        } else if (c >= 0x80U || std::isalpha(c) != 0) {
          return false;
        }
      }
      return hasDigit;
    }

    bool containsAsciiLetter(std::string_view s) noexcept {
      for (char ch : s) {
        if (std::isalpha(static_cast<unsigned char>(ch)) != 0) {
          return true;
        }
      }
      return false;
    }

    bool hasNoDigitsOrBrackets(std::string_view s) noexcept {
      for (char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isdigit(c) != 0 || c == '[' || c == ']' || c == ';') {
          return false;
        }
      }
      return true;
    }

    bool endsWith(std::string_view text, std::string_view suffix) noexcept {
      return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
    }

    bool containsEnBigram(std::string_view lowerAscii) noexcept {
      static constexpr const char *kBigrams[] = {"th", "wh", "sh", "gh", "qu", "ee", "oo"};
      for (const char *bg : kBigrams) {
        if (lowerAscii.find(bg) != std::string_view::npos) {
          return true;
        }
      }
      return false;
    }

    bool isEnShortContextWord(std::string_view lowerAscii) {
      static const std::unordered_set<std::string> kEnShort = {
          "is", "it", "in", "on", "of", "at", "am", "we", "he",
          "be", "or", "an", "as", "if", "my", "so", "up", "me",
      };
      return kEnShort.contains(std::string(lowerAscii));
    }

  } // namespace

  LexiconData LexiconData::fromJson(const nlohmann::json &json) {
    LexiconData data;
    if (json.contains("en_common")) {
      for (const auto &w : json["en_common"]) {
        data.enCommon.insert(w.get<std::string>());
      }
    }
    if (json.contains("cz_ascii_to_diacritics")) {
      for (auto it = json["cz_ascii_to_diacritics"].begin();
           it != json["cz_ascii_to_diacritics"].end(); ++it) {
        const std::string key = it.key();
        const std::string val = it.value().get<std::string>();
        data.czAsciiToDiacritics.emplace(key, val);
        data.czDiacriticWords.insert(val);
      }
    }
    if (json.contains("cz_common_plain")) {
      for (const auto &w : json["cz_common_plain"]) {
        data.czCommonPlain.insert(w.get<std::string>());
      }
    }
    if (json.contains("cz_suffixes")) {
      data.czSuffixes = json["cz_suffixes"].get<std::vector<std::string>>();
    }
    if (json.contains("en_suffixes")) {
      data.enSuffixes = json["en_suffixes"].get<std::vector<std::string>>();
    }
    return data;
  }

  LexiconData LexiconData::makeBuiltinMinimal() {
    LexiconData data;
    data.enCommon = {
        "please",   "review",  "this",    "pull",   "request", "before",   "merge",
        "thanks",   "hello",   "world",   "config", "build",   "test",     "commit",
        "branch",   "server",  "client",  "system", "layout",  "keyboard", "window",
        "terminal", "desktop", "wayland", "nixos",  "update",
    };
    data.czAsciiToDiacritics = {
        {"prosim", "prosím"},
        {"dekuji", "děkuji"},
        {"dekuju", "děkuju"},
        {"diky", "díky"},
        {"jeste", "ještě"},
        {"prilis", "příliš"},
        {"zlutoucky", "žluťoučký"},
        {"kun", "kůň"},
        {"pouzivam", "používám"},
        {"dobry", "dobrý"},
        {"dobre", "dobře"},
        {"muzu", "můžu"},
        {"protoze", "protože"},
        {"kdyz", "když"},
        {"takze", "takže"},
        {"uz", "už"},
        {"ted", "teď"},
        {"cestina", "čeština"},
    };
    for (const auto &[ascii, diac] : data.czAsciiToDiacritics) {
      data.czDiacriticWords.insert(diac);
    }
    data.czCommonPlain = {"ahoj", "jsem", "jsou", "ale", "nebo", "tady", "pro", "jak", "kde"};
    data.czSuffixes = {"ost", "eni", "ani", "ove", "ovy", "ova", "eho", "emu", "nout", "ovat"};
    data.enSuffixes = {"tion", "sion", "ment", "ness", "able", "ible", "ing", "ght", "ould"};
    return data;
  }

  void LexiconData::mergeDictDirectory(const std::filesystem::path &dictDir) {
    if (!std::filesystem::is_directory(dictDir)) {
      return;
    }

    czAsciiToDiacFile = SortedFileIndex::open(dictDir / "cz_ascii_to_diacritics.tsv");
    czAmbiguousFile = SortedFileIndex::open(dictDir / "cz_ambiguous_ascii.txt");
    czPlainFile = SortedFileIndex::open(dictDir / "cz_plain.txt");
    czDiacriticFile = SortedFileIndex::open(dictDir / "cz_diacritic_words.txt");
    enWordsFile = SortedFileIndex::open(dictDir / "en_words.txt");

    externalEntryCount = 0;
    const auto statsPath = dictDir / "stats.json";
    if (std::filesystem::is_regular_file(statsPath)) {
      std::ifstream statsFile(statsPath);
      if (statsFile.is_open()) {
        nlohmann::json stats;
        statsFile >> stats;
        externalEntryCount += stats.value("cz_ascii_to_diacritics", std::size_t{0});
        externalEntryCount += stats.value("cz_ambiguous_ascii", std::size_t{0});
        externalEntryCount += stats.value("cz_plain", std::size_t{0});
        externalEntryCount += stats.value("cz_diacritic_words", std::size_t{0});
        externalEntryCount += stats.value("en_words", std::size_t{0});
      }
    }
  }

  std::size_t LexiconData::totalEntryCount() const noexcept {
    return enCommon.size() + czAsciiToDiacritics.size() + czCommonPlain.size() +
           czDiacriticWords.size() + externalEntryCount;
  }

  std::optional<std::string> LexiconData::findCzDiacritic(std::string_view lowerAscii) const {
    if (const auto it = czAsciiToDiacritics.find(std::string(lowerAscii));
        it != czAsciiToDiacritics.end()) {
      return it->second;
    }
    if (czAsciiToDiacFile) {
      if (const auto sv = czAsciiToDiacFile->findTsv(lowerAscii); sv.has_value()) {
        return std::string(*sv);
      }
    }
    return std::nullopt;
  }

  bool LexiconData::isCzPlain(std::string_view lowerAscii) const {
    if (czCommonPlain.contains(std::string(lowerAscii))) {
      return true;
    }
    return czPlainFile && czPlainFile->contains(lowerAscii);
  }

  bool LexiconData::isCzAmbiguousAscii(std::string_view lowerAscii) const {
    return czAmbiguousFile && czAmbiguousFile->contains(lowerAscii);
  }

  bool LexiconData::isCzDiacriticWord(std::string_view lowerUtf8) const {
    if (czDiacriticWords.contains(std::string(lowerUtf8))) {
      return true;
    }
    return czDiacriticFile && czDiacriticFile->contains(lowerUtf8);
  }

  bool LexiconData::isEnWord(std::string_view lowerAscii) const {
    if (enCommon.contains(std::string(lowerAscii))) {
      return true;
    }
    return enWordsFile && enWordsFile->contains(lowerAscii);
  }

  LanguageLayoutEstimator::LanguageLayoutEstimator(LayoutMap layoutMap, std::string enLayout,
                                                   LexiconData lexicon)
      : layoutMap_(std::move(layoutMap)), enLayout_(std::move(enLayout)),
        lexicon_(std::move(lexicon)) {}

  LanguageLayoutEstimator LanguageLayoutEstimator::makeDefault() {
    return LanguageLayoutEstimator(LayoutMap(LayoutMap::makeCzenglishProfile()), "us",
                                   LexiconData::makeBuiltinMinimal());
  }

  const LayoutMap &LanguageLayoutEstimator::layoutMap() const noexcept { return layoutMap_; }

  const std::string &LanguageLayoutEstimator::enLayout() const noexcept { return enLayout_; }

  double LanguageLayoutEstimator::scoreSingleWord(std::string_view word, bool *outIsCzLexicon,
                                                  bool *outIsEnLexicon) const {
    const std::string lower = toLowerUtf8Czech(word);
    const bool isCz = containsCzechDiacritic(lower) ||
                      lexicon_.findCzDiacritic(lower).has_value() || lexicon_.isCzPlain(lower) ||
                      lexicon_.isCzAmbiguousAscii(lower);
    const bool isEn = lexicon_.isEnWord(lower) || isEnShortContextWord(lower);

    if (outIsCzLexicon != nullptr) {
      *outIsCzLexicon = isCz && !isEn;
    }
    if (outIsEnLexicon != nullptr) {
      *outIsEnLexicon = isEn && !isCz;
    }
    return (isCz || isEn) ? 1.0 : 0.0;
  }

  EstimationResult LanguageLayoutEstimator::evaluate(std::string_view token,
                                                     const std::vector<std::string> &recentWords,
                                                     std::string_view activeLayout,
                                                     protocol::Language sessionLang) const {
    EstimationResult res;
    res.targetLayout = std::string(activeLayout);

    if (token.empty()) {
      return res;
    }

    const std::string &czLayout = layoutMap_.profile().xkbLayout;
    const std::string lowerRaw = toLowerUtf8Czech(token);

    // Inspect up to the last 3 words so short EN words (is/it/in/am) do not break EN context.
    int czContextCount = 0;
    int enContextCount = 0;
    const std::size_t window = std::min<std::size_t>(recentWords.size(), 3);
    for (std::size_t i = 0; i < window; ++i) {
      bool wCz = false;
      bool wEn = false;
      (void)scoreSingleWord(recentWords[recentWords.size() - 1 - i], &wCz, &wEn);
      if (wCz) {
        ++czContextCount;
      }
      if (wEn) {
        ++enContextCount;
      }
    }
    const bool prevIsCz = (czContextCount > enContextCount);
    const bool prevIsEn = (enContextCount > czContextCount);

    // 1) Numeric/symbol mismatch typed on Czech layout (e.g. ťěšč -> 1234, č04 -> 404).
    // Require >= 3 codepoints so 1-2 char Czech diacritic endings from the top row (e.g. "í",
    // "ší", "čí", "ří") after a buffer split are never rewritten to digits ("9", "39"), and guard
    // against real Czech top-row diacritic words (e.g. "šíří").
    if (activeLayout == czLayout && countCodepoints(token) >= 3 && containsCzechDiacritic(token) &&
        !lexicon_.isCzDiacriticWord(lowerRaw)) {
      const std::string mappedUs = layoutMap_.mapLocalToUs(token);
      if (mappedUs != token && isAllDigitsOrAsciiPunct(mappedUs)) {
        res.detectedLang = protocol::Language::Unknown;
        res.enScore = 0.0;
        res.czScore = 0.0;
        res.confidence = 0.96;
        res.plannedEdit = mappedUs;
        res.targetLayout = enLayout_;
        res.shouldSwitchLayout = true;
        res.reasonFeatures.emplace_back("cze_numeric_mismatch");
        return res;
      }
    }

    // 2) czenglish physical key mismatch typed on US layout (e.g. p59li3 -> příliš).
    if (activeLayout == enLayout_ && containsAsciiLetter(token)) {
      const std::string mappedLocal = layoutMap_.mapUsToLocal(token);
      if (mappedLocal != token && hasNoDigitsOrBrackets(mappedLocal)) {
        const std::string lowerMapped = toLowerUtf8Czech(mappedLocal);
        const std::string strippedMapped = stripCzechDiacritics(lowerMapped);
        const bool inExactCzDict = lexicon_.isCzDiacriticWord(lowerMapped);
        const auto asciiResolved = lexicon_.findCzDiacritic(strippedMapped);
        const bool inCzDict = inExactCzDict || asciiResolved.has_value();
        const bool longEnoughCzWord =
            countCodepoints(lowerMapped) >= 3 && containsCzechDiacritic(lowerMapped);
        if (inCzDict) {
          const std::string resolved =
              (!inExactCzDict && asciiResolved.has_value()) ? *asciiResolved : lowerMapped;
          res.detectedLang = protocol::Language::Cz;
          res.czScore = 0.95;
          res.enScore = 0.0;
          res.confidence = res.czScore;
          res.plannedEdit = preserveCase(token, resolved);
          res.targetLayout = czLayout;
          res.shouldSwitchLayout = true;
          res.reasonFeatures.emplace_back("czenglish_us_remap");
          res.reasonFeatures.emplace_back("cz_diacritics_lexicon");
          return res;
        }
        if (longEnoughCzWord) {
          // Out-of-vocabulary remap (e.g. typo "zlutou3k7" -> "zlutoušký"):
          // do NOT rewrite blindly or force a layout switch.
          res.detectedLang = protocol::Language::Cz;
          res.czScore = 0.75;
          res.enScore = 0.0;
          res.confidence = 0.75;
          res.plannedEdit.reset();
          res.shouldSwitchLayout = false;
          res.reasonFeatures.emplace_back("czenglish_us_remap_oov");
          return res;
        }
      }
    }

    // 3) Explicit Czech diacritics already present in raw token.
    if (containsCzechDiacritic(token)) {
      res.czScore += 1.0;
      res.reasonFeatures.emplace_back("explicit_cz_diacritics");
    }

    // 4) Lexicon scoring (lowercase ASCII).
    bool matchedLexicon = false;
    bool isCuratedEn = lexicon_.enCommon.contains(lowerRaw);
    bool isCuratedCz = lexicon_.czAsciiToDiacritics.contains(lowerRaw);

    if (const auto diac = lexicon_.findCzDiacritic(lowerRaw); diac.has_value()) {
      res.czScore += isCuratedCz ? 1.15 : 0.90;
      matchedLexicon = true;
      res.reasonFeatures.emplace_back("cz_diacritics_lexicon");
      const std::string candidate = preserveCase(token, *diac);
      if (candidate != token &&
          (isCuratedCz || (countCodepoints(token) >= 3 && !lexicon_.isEnWord(lowerRaw)))) {
        res.plannedEdit = candidate;
      }
    }
    if (!matchedLexicon && lexicon_.isCzAmbiguousAscii(lowerRaw)) {
      res.czScore += 0.85;
      matchedLexicon = true;
      res.reasonFeatures.emplace_back("cz_ambiguous_lexicon");
    }
    if (!matchedLexicon && lexicon_.isCzPlain(lowerRaw)) {
      res.czScore += 0.85;
      matchedLexicon = true;
      res.reasonFeatures.emplace_back("cz_plain_lexicon");
    }
    if (isCuratedEn) {
      res.enScore += 1.15;
      matchedLexicon = true;
      res.reasonFeatures.emplace_back("en_lexicon");
    } else if (lexicon_.isEnWord(lowerRaw)) {
      res.enScore += 1.0;
      matchedLexicon = true;
      res.reasonFeatures.emplace_back("en_lexicon");
    } else if (!matchedLexicon && isEnShortContextWord(lowerRaw)) {
      res.enScore += 0.70;
      matchedLexicon = true;
      res.reasonFeatures.emplace_back("en_short_context");
    }

    // 5) Suffix and bigram fallback when lexicon did not match.
    if (!matchedLexicon && !containsCzechDiacritic(token) && lowerRaw.size() >= 4) {
      for (const auto &suf : lexicon_.czSuffixes) {
        if (endsWith(lowerRaw, suf)) {
          res.czScore += 0.45;
          res.reasonFeatures.emplace_back("cz_suffix");
          break;
        }
      }
      for (const auto &suf : lexicon_.enSuffixes) {
        if (endsWith(lowerRaw, suf)) {
          res.enScore += 0.45;
          res.reasonFeatures.emplace_back("en_suffix");
          break;
        }
      }
      if (containsEnBigram(lowerRaw)) {
        res.enScore += 0.25;
        res.reasonFeatures.emplace_back("en_bigram");
      }
    }

    // 6) Contextual tie-breaker for bilingual tokens (e.g. "pro", "mam").
    if (res.czScore > 0.0 && res.enScore > 0.0) {
      if (prevIsCz || sessionLang == protocol::Language::Cz) {
        res.czScore += 0.25;
        res.reasonFeatures.emplace_back("cz_sentence_context");
      } else if (prevIsEn || sessionLang == protocol::Language::En) {
        res.enScore += 0.25;
        res.reasonFeatures.emplace_back("en_sentence_context");
      }
    }

    // 7) Final language decision and layout-switch hysteresis.
    if (res.czScore > res.enScore && res.czScore >= 0.45) {
      res.detectedLang = protocol::Language::Cz;
      res.confidence = std::min(0.98, res.czScore);
    } else if (res.enScore > res.czScore && res.enScore >= 0.45) {
      res.detectedLang = protocol::Language::En;
      res.confidence = std::min(0.98, res.enScore);
    } else {
      res.detectedLang = protocol::Language::Unknown;
      res.confidence = 0.0;
    }

    // Never propose a Czech diacritic edit when the final decision is not Czech
    // (prevents bugs like "Because The" -> "Because Thé").
    if (res.detectedLang != protocol::Language::Cz) {
      res.plannedEdit.reset();
    }

    if (activeLayout == enLayout_ && res.detectedLang == protocol::Language::Cz) {
      if (res.plannedEdit.has_value() || prevIsCz ||
          (sessionLang == protocol::Language::Cz && res.confidence >= 0.8)) {
        res.targetLayout = czLayout;
        res.shouldSwitchLayout = true;
      }
    } else if (activeLayout == czLayout && res.detectedLang == protocol::Language::En &&
               res.confidence >= 0.85 && res.czScore == 0.0 && countCodepoints(token) >= 3) {
      if (prevIsEn || (recentWords.empty() && sessionLang != protocol::Language::Cz)) {
        res.targetLayout = enLayout_;
        res.shouldSwitchLayout = true;
      }
    }

    return res;
  }

} // namespace autolayout::core

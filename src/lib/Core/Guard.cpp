#include "AutoLayoutLib/Core/Guard.hpp"

#include <algorithm>
#include <cctype>

namespace autolayout::core {

  namespace {

    std::string toLowerAscii(std::string_view input) {
      std::string out;
      out.reserve(input.size());
      for (char ch : input) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
      }
      return out;
    }

    bool startsWith(std::string_view text, std::string_view prefix) noexcept {
      return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
    }

    std::size_t countUtf8Codepoints(std::string_view input) noexcept {
      std::size_t count = 0;
      for (char ch : input) {
        if ((static_cast<unsigned char>(ch) & 0xC0U) != 0x80U) {
          ++count;
        }
      }
      return count;
    }

    bool isVersionToken(std::string_view token) noexcept {
      if (token.size() < 4 || (token[0] != 'v' && token[0] != 'V')) {
        return false;
      }
      if (!std::isdigit(static_cast<unsigned char>(token[1]))) {
        return false;
      }
      bool hasDot = false;
      for (std::size_t i = 1; i < token.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(token[i]);
        if (c == '.') {
          hasDot = true;
        } else if (!std::isdigit(c)) {
          return false;
        }
      }
      return hasDot;
    }

    bool isCamelCaseToken(std::string_view token) noexcept {
      if (token.size() < 2) {
        return false;
      }
      bool hasLower = false;
      bool hasInternalUpper = false;
      for (std::size_t i = 0; i < token.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(token[i]);
        if (std::islower(c)) {
          hasLower = true;
        } else if (i > 0 && std::isupper(c) && hasLower) {
          hasInternalUpper = true;
        }
      }
      return hasLower && hasInternalUpper;
    }

  } // namespace

  bool ContextGuard::isSensitivePurpose(protocol::ContentPurpose purpose) noexcept {
    switch (purpose) {
    case protocol::ContentPurpose::Password:
    case protocol::ContentPurpose::Pin:
    case protocol::ContentPurpose::Terminal:
    case protocol::ContentPurpose::Code:
    case protocol::ContentPurpose::Url:
    case protocol::ContentPurpose::Email:
    case protocol::ContentPurpose::Number: return true;
    case protocol::ContentPurpose::Normal: return false;
    }
    return true;
  }

  bool ContextGuard::isAmbiguousShortToken(std::string_view token) {
    if (countUtf8Codepoints(token) == 1) {
      return true;
    }
    static const std::unordered_set<std::string> kAmbiguous = {
        "ok", "no", "do", "to", "by", "od", "hi", "cd", "ls", "na",
        "se", "a",  "i",  "k",  "o",  "s",  "u",  "v",  "z",
    };
    return kAmbiguous.contains(toLowerAscii(token));
  }

  bool ContextGuard::isTechnicalToken(std::string_view token) {
    if (token.empty()) {
      return false;
    }

    const std::string lower = toLowerAscii(token);

    // URLs
    if (startsWith(lower, "http://") || startsWith(lower, "https://") ||
        startsWith(lower, "ftp://") || startsWith(lower, "file://")) {
      return true;
    }

    // Paths (Unix / relative / home / Windows backslash)
    if (startsWith(token, "/") || startsWith(token, "./") || startsWith(token, "../") ||
        startsWith(token, "~/") || token.find('\\') != std::string_view::npos) {
      return true;
    }

    // CLI flags
    if (startsWith(token, "--") || (token.size() >= 2 && token[0] == '-' &&
                                    std::isalpha(static_cast<unsigned char>(token[1])))) {
      return true;
    }

    // Hex literals and versions
    if (startsWith(lower, "0x") && token.size() > 2) {
      return true;
    }
    if (isVersionToken(token)) {
      return true;
    }

    // Email addresses
    if (const auto atPos = token.find('@'); atPos != std::string_view::npos && atPos > 0) {
      if (token.find('.', atPos) != std::string_view::npos) {
        return true;
      }
    }

    // snake_case identifiers
    if (token.find('_') != std::string_view::npos) {
      return true;
    }

    // camelCase / PascalCase-with-internal-upper identifiers
    if (isCamelCaseToken(token)) {
      return true;
    }

    // Dotted filenames / paths / hostnames with slash or common code extensions
    if (token.find('/') != std::string_view::npos || token.find("::") != std::string_view::npos) {
      return true;
    }

    return false;
  }

  protocol::GuardVerdict
      ContextGuard::evaluateContext(const protocol::FocusContext &focus, bool paused,
                                    const std::unordered_set<std::string> &sessionBlocked,
                                    const std::unordered_set<std::string> &persistentBlocked) {
    if (paused) {
      return protocol::GuardVerdict::BlockPaused;
    }
    if (!focus.appId.empty() &&
        (sessionBlocked.contains(focus.appId) || persistentBlocked.contains(focus.appId))) {
      return protocol::GuardVerdict::BlockAppSuppressed;
    }
    if (isSensitivePurpose(focus.purpose)) {
      return protocol::GuardVerdict::BlockSensitiveField;
    }
    return protocol::GuardVerdict::Allow;
  }

  protocol::GuardVerdict ContextGuard::evaluateToken(std::string_view token) {
    if (isTechnicalToken(token)) {
      return protocol::GuardVerdict::BlockTechnicalToken;
    }
    if (isAmbiguousShortToken(token)) {
      return protocol::GuardVerdict::BlockAmbiguousShort;
    }
    return protocol::GuardVerdict::Allow;
  }

  std::optional<std::vector<std::string>> EgressSanitizer::sanitizeForExternalPredictor(
      const protocol::FocusContext &focus, const std::vector<std::string> &words,
      std::size_t maxWords, bool paused, const std::unordered_set<std::string> &sessionBlocked,
      const std::unordered_set<std::string> &persistentBlocked) {
    const auto ctxVerdict =
        ContextGuard::evaluateContext(focus, paused, sessionBlocked, persistentBlocked);
    if (ctxVerdict != protocol::GuardVerdict::Allow) {
      return std::nullopt;
    }
    if (maxWords == 0) {
      return std::nullopt;
    }

    // Keep only the contiguous trailing slice after the last technical token.
    std::vector<std::string> safe;
    safe.reserve(std::min(words.size(), maxWords));
    for (auto it = words.rbegin(); it != words.rend(); ++it) {
      if (ContextGuard::isTechnicalToken(*it)) {
        break;
      }
      if (!it->empty()) {
        safe.push_back(*it);
        if (safe.size() == maxWords) {
          break;
        }
      }
    }
    std::reverse(safe.begin(), safe.end());
    if (safe.empty()) {
      return std::nullopt;
    }
    return safe;
  }

} // namespace autolayout::core

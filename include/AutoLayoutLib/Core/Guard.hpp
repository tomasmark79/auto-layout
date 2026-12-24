#pragma once

#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace autolayout::core {

  class ContextGuard {
  public:
    [[nodiscard]] static protocol::GuardVerdict
    evaluateContext(const protocol::FocusContext &focus, bool paused,
                    const std::unordered_set<std::string> &sessionBlocked,
                    const std::unordered_set<std::string> &persistentBlocked);

    [[nodiscard]] static protocol::GuardVerdict evaluateToken(std::string_view token);

    [[nodiscard]] static bool isSensitivePurpose(protocol::ContentPurpose purpose) noexcept;
    [[nodiscard]] static bool isAmbiguousShortToken(std::string_view token);
    [[nodiscard]] static bool isTechnicalToken(std::string_view token);
  };

  class EgressSanitizer {
  public:
    /// Sanitizes context words before sending to an opt-in external predictor.
    /// Returns std::nullopt when egress is forbidden (sensitive field, terminal,
    /// code, paused, or suppressed app). Otherwise keeps only trailing safe words
    /// after the last technical token, capped at @p maxWords.
    [[nodiscard]] static std::optional<std::vector<std::string>>
    sanitizeForExternalPredictor(const protocol::FocusContext &focus,
                                 const std::vector<std::string> &words, std::size_t maxWords,
                                 bool paused,
                                 const std::unordered_set<std::string> &sessionBlocked,
                                 const std::unordered_set<std::string> &persistentBlocked);
  };

} // namespace autolayout::core

#pragma once

#include "AutoLayoutLib/Core/Guard.hpp"
#include "AutoLayoutLib/Protocol/Contracts.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace autolayout::core {

  class IPredictorProvider {
  public:
    virtual ~IPredictorProvider() = default;

    [[nodiscard]] virtual bool isExternal() const noexcept = 0;
    [[nodiscard]] virtual std::optional<std::string>
        predictNext(const std::vector<std::string> &safeContextWords,
                    protocol::Language language) = 0;
  };

  class GuardedPredictor {
  public:
    GuardedPredictor(std::shared_ptr<IPredictorProvider> provider,
                     const protocol::DaemonConfig &config)
        : provider_(std::move(provider)), offlineOnly_(config.offlineOnly),
          externalProviderEnabled_(config.externalProviderEnabled),
          maxEgressContextWords_(config.maxEgressContextWords) {}

    [[nodiscard]] std::optional<std::string>
        suggest(const protocol::FocusContext &focus, const std::vector<std::string> &words,
                protocol::Language language, bool paused,
                const std::unordered_set<std::string> &sessionBlocked,
                const std::unordered_set<std::string> &persistentBlocked) const {
      if (!provider_) {
        return std::nullopt;
      }

      if (provider_->isExternal()) {
        if (offlineOnly_ || !externalProviderEnabled_) {
          return std::nullopt;
        }
        const auto sanitized = EgressSanitizer::sanitizeForExternalPredictor(
            focus, words, maxEgressContextWords_, paused, sessionBlocked, persistentBlocked);
        if (!sanitized.has_value()) {
          return std::nullopt;
        }
        return provider_->predictNext(*sanitized, language);
      }

      // Local offline provider: still skip sensitive/paused/suppressed contexts.
      if (ContextGuard::evaluateContext(focus, paused, sessionBlocked, persistentBlocked) !=
          protocol::GuardVerdict::Allow) {
        return std::nullopt;
      }
      return provider_->predictNext(words, language);
    }

  private:
    std::shared_ptr<IPredictorProvider> provider_;
    bool offlineOnly_{true};
    bool externalProviderEnabled_{false};
    std::size_t maxEgressContextWords_{6};
  };

} // namespace autolayout::core

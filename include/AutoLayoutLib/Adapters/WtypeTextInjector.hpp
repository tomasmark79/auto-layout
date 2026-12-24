#pragma once

#include "AutoLayoutLib/Adapters/ITextInjector.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace autolayout::adapters {

  /// Wayland text injector backed by `wtype` (executed via fork/execvp, no shell).
  /// Non-atomic fallback: validates generationId before launching and sets an
  /// injecting flag to prevent echo loops in evdev listeners.
  class WtypeTextInjector final : public ITextInjector {
  public:
    using GenerationValidator = std::function<bool(std::uint64_t)>;

    explicit WtypeTextInjector(GenerationValidator validator = {},
                               std::atomic<bool> *injectingFlag = nullptr);

    [[nodiscard]] static std::vector<std::string> buildArgv(std::size_t deleteCodepoints,
                                                            std::string_view replacement);

    [[nodiscard]] bool replaceSurroundingText(std::size_t deleteCodepoints,
                                              std::string_view replacement,
                                              std::uint64_t expectedGenerationId) override;

    [[nodiscard]] bool supportsAtomicCommit() const noexcept override;

  private:
    GenerationValidator validator_;
    std::atomic<bool> *injectingFlag_{nullptr};
  };

} // namespace autolayout::adapters

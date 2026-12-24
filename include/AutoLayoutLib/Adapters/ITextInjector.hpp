#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace autolayout::adapters {

  class ITextInjector {
  public:
    virtual ~ITextInjector() = default;

    /// Atomically replaces @p deleteCodepoints before the cursor with @p replacement.
    /// Returns false if the adapter aborted (e.g. concurrent user input or unsupported context).
    [[nodiscard]] virtual bool replaceSurroundingText(std::size_t deleteCodepoints,
                                                      std::string_view replacement,
                                                      std::uint64_t expectedGenerationId) = 0;

    /// True if the backend supports atomic replacement without synthetic Backspace races.
    [[nodiscard]] virtual bool supportsAtomicCommit() const noexcept = 0;
  };

} // namespace autolayout::adapters

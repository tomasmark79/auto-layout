#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace autolayout::core {

  struct UndoTransaction {
    std::string origToken;
    std::string replacedToken;
    std::string prevLayout;
    std::string newLayout;
    std::string delimiter;
    std::uint64_t generationId{0};
  };

  class LineBuffer {
  public:
    [[nodiscard]] std::uint64_t generationId() const noexcept;
    [[nodiscard]] const std::string &currentToken() const noexcept;
    [[nodiscard]] const std::vector<std::string> &words() const noexcept;
    [[nodiscard]] const std::optional<UndoTransaction> &undoTransaction() const noexcept;

    void appendUtf8(std::string_view utf8);
    void backspace();
    /// Commits current token into the local sentence window and resets currentToken.
    std::string commitToken();
    /// Clears current token and sentence words and invalidates UndoTransaction.
    void flush();

    void recordUndo(UndoTransaction tx);
    std::optional<UndoTransaction> consumeUndo();
    void invalidateUndo() noexcept;

    void suppressToken(std::string_view token);
    [[nodiscard]] bool isSuppressed(std::string_view token) const;
    void clearSuppressed();

  private:
    std::uint64_t generationId_{0};
    std::string currentToken_;
    std::vector<std::string> words_;
    std::optional<UndoTransaction> undoTx_;
    std::unordered_set<std::string> suppressedTokens_;
  };

} // namespace autolayout::core

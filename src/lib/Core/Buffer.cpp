#include "AutoLayoutLib/Core/Buffer.hpp"

namespace autolayout::core {

  std::uint64_t LineBuffer::generationId() const noexcept {
    return generationId_;
  }

  const std::string &LineBuffer::currentToken() const noexcept {
    return currentToken_;
  }

  const std::vector<std::string> &LineBuffer::words() const noexcept {
    return words_;
  }

  const std::optional<UndoTransaction> &LineBuffer::undoTransaction() const noexcept {
    return undoTx_;
  }

  void LineBuffer::appendUtf8(std::string_view utf8) {
    if (utf8.empty()) {
      return;
    }
    currentToken_.append(utf8);
    ++generationId_;
  }

  void LineBuffer::backspace() {
    if (currentToken_.empty()) {
      return;
    }
    // Remove last UTF-8 codepoint (skip continuation bytes 10xxxxxx).
    while (!currentToken_.empty()) {
      const unsigned char back = static_cast<unsigned char>(currentToken_.back());
      currentToken_.pop_back();
      if ((back & 0xC0U) != 0x80U) {
        break;
      }
    }
    ++generationId_;
  }

  std::string LineBuffer::commitToken() {
    std::string token = std::move(currentToken_);
    currentToken_.clear();
    if (!token.empty()) {
      words_.push_back(token);
      constexpr std::size_t kMaxWindowWords = 32;
      if (words_.size() > kMaxWindowWords) {
        words_.erase(words_.begin());
      }
    }
    ++generationId_;
    return token;
  }

  void LineBuffer::flush() {
    currentToken_.clear();
    words_.clear();
    undoTx_.reset();
    suppressedTokens_.clear();
    ++generationId_;
  }

  void LineBuffer::recordUndo(UndoTransaction tx) {
    undoTx_ = std::move(tx);
  }

  std::optional<UndoTransaction> LineBuffer::consumeUndo() {
    if (!undoTx_.has_value()) {
      return std::nullopt;
    }
    auto tx = std::move(undoTx_);
    undoTx_.reset();
    ++generationId_;
    return tx;
  }

  void LineBuffer::invalidateUndo() noexcept {
    undoTx_.reset();
  }

  void LineBuffer::suppressToken(std::string_view token) {
    if (!token.empty()) {
      suppressedTokens_.emplace(token);
    }
  }

  bool LineBuffer::isSuppressed(std::string_view token) const {
    return suppressedTokens_.contains(std::string(token));
  }

  void LineBuffer::clearSuppressed() {
    suppressedTokens_.clear();
  }

} // namespace autolayout::core

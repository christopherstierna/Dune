#pragma once

#include <cstddef>
#include <expected>
#include <list>
#include <string>
#include <string_view>

#include <Dune/Core/Error.hpp>
#include <Dune/Core/Export.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// Starting at a known extended grapheme boundary in valid UTF-8, return the next byte offset.
/// The end maps to itself. No allocation, normalization, or locale lookup.
[[nodiscard]] DUNE_CORE_API std::size_t NextGrapheme(std::string_view text, std::size_t offset) noexcept;
/// Starting at a known extended grapheme boundary in valid UTF-8, return the previous byte offset.
/// The start maps to itself. No allocation, normalization, or locale lookup.
[[nodiscard]] DUNE_CORE_API std::size_t PreviousGrapheme(std::string_view text, std::size_t offset) noexcept;

/// Directional selection in UTF-8 bytes. The selected interval is [Begin(), End()).
struct TextSelection {
  std::size_t anchor{}; ///< Fixed end when extending a selection.
  std::size_t caret{};  ///< Active end, possibly before the anchor.

  /// Lower byte offset.
  [[nodiscard]] constexpr std::size_t Begin() const noexcept {
    return anchor < caret ? anchor : caret;
  }
  /// Upper byte offset, excluded from the selection.
  [[nodiscard]] constexpr std::size_t End() const noexcept {
    return anchor < caret ? caret : anchor;
  }
  /// True for a collapsed selection.
  [[nodiscard]] constexpr bool Empty() const noexcept {
    return anchor == caret;
  }
  /// Compare both endpoints, including direction.
  [[nodiscard]] constexpr bool operator==(const TextSelection &) const = default;
};

/// Independent inclusive limits. Either history limit set to zero disables history.
struct TextBufferLimits {
  std::size_t bytes = 16 * 1024 * 1024;       ///< Maximum UTF-8 document size.
  std::size_t historyEntries = 256;           ///< Combined undo and redo edit count.
  std::size_t historyBytes = 4 * 1024 * 1024; ///< Combined inserted and removed text bytes in history.
};

/// Owned multiline UTF-8 document. Synchronize shared mutation. No Window or Renderer required.
/// Edit offsets are bytes at extended grapheme boundaries. Invalid ranges return InvalidArgument,
/// malformed UTF-8 returns InvalidData and excess size returns LimitExceeded. Rejections change nothing.
/// Each content change is one undo step. An edit too large to record clears both histories.
class DUNE_CORE_API TextBuffer {
public:
  /// Copy initial text with the caret at byte zero. Throws std::invalid_argument for malformed UTF-8
  /// or std::length_error for excessive size. Use SetText for recoverable loading errors.
  explicit TextBuffer(std::string_view text = {}, TextBufferLimits limits = {});
  /// Copy the document, selection, limits and histories independently.
  TextBuffer(const TextBuffer &) = default;
  /// Transfer the document and histories. The source becomes empty with its original limits.
  TextBuffer(TextBuffer &&source);
  /// Replace all state with a copy or moved value.
  TextBuffer &operator=(TextBuffer other);
  /// Borrow all bytes until the next document change or destruction.
  [[nodiscard]] std::string_view Text() const noexcept {
    return text;
  }
  /// Current directional selection.
  [[nodiscard]] TextSelection Selection() const noexcept {
    return selection;
  }
  /// Borrow the selected substring with the same lifetime as Text().
  [[nodiscard]] std::string_view SelectedText() const noexcept;
  /// True at the start, end or a boundary between extended grapheme clusters.
  [[nodiscard]] bool IsBoundary(std::size_t offset) const noexcept;
  /// Set both endpoints. Reversed selections are allowed. Does not create an undo step.
  [[nodiscard]] std::expected<void, Error> Select(std::size_t anchor, std::size_t caret);
  /// Replace the document, clear history and set the caret to zero. Embedded NUL is preserved.
  [[nodiscard]] std::expected<void, Error> SetText(std::string_view value);
  /// Replace [begin, end) with a copy of value. Collapse at the first boundary at or after insertion.
  [[nodiscard]] std::expected<void, Error> Replace(std::size_t begin, std::size_t end,
                                                   std::string_view value);
  /// Replace the selection or insert at the caret. May borrow from this buffer.
  [[nodiscard]] std::expected<void, Error> Insert(std::string_view value);
  /// Remove [begin, end) using Replace.
  [[nodiscard]] std::expected<void, Error> Erase(std::size_t begin, std::size_t end);
  /// Remove the selection, otherwise the previous grapheme or word. At start this does nothing.
  [[nodiscard]] std::expected<void, Error> Backspace(bool byWord = false);
  /// Remove the selection, otherwise the next grapheme or word. At end this does nothing.
  [[nodiscard]] std::expected<void, Error> DeleteForward(bool byWord = false);
  /// Move backward in logical order by grapheme or word. Without extension collapse a selection to its start.
  void MoveLeft(bool extend = false, bool byWord = false) noexcept;
  /// Move forward in logical order by grapheme or word. Without extension collapse a selection to its end.
  void MoveRight(bool extend = false, bool byWord = false) noexcept;
  /// Whether a prior change is available.
  [[nodiscard]] bool CanUndo() const noexcept {
    return !undo.empty();
  }
  /// Whether an undone change is available.
  [[nodiscard]] bool CanRedo() const noexcept {
    return !redo.empty();
  }
  /// Restore the previous text and selection. Return false when no undo step remains.
  bool Undo();
  /// Reapply the change and its resulting selection. Return false when no redo step remains.
  bool Redo();

private:
  void Swap(TextBuffer &other) noexcept;

  struct Change {
    std::size_t begin;
    std::string removed;
    std::string inserted;
    TextSelection before;
    TextSelection after;
  };

  TextBufferLimits limits;
  std::string text;
  TextSelection selection;
  std::list<Change> undo;
  std::list<Change> redo;
  std::size_t undoBytes{};
};
/// @}
} // namespace dune

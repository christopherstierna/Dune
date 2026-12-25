# TextBuffer · Dune Core

[API index](../README.md) · [TextBuffer guide](../../Modules/TextBuffer.md) · [Core/Editing example](../../../Examples/Core/Editing.cpp)

Link `Dune::Core` and include [`<Dune/Core/TextBuffer.hpp>`](../../../Include/Dune/Core/TextBuffer.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## NextGrapheme

```cpp
std::size_t NextGrapheme(std::string_view text, std::size_t offset) noexcept
```

Starting at a known extended grapheme boundary in valid UTF-8, return the next byte offset. The end maps to itself. No allocation, normalization, or locale lookup.

## PreviousGrapheme

```cpp
std::size_t PreviousGrapheme(std::string_view text, std::size_t offset) noexcept
```

Starting at a known extended grapheme boundary in valid UTF-8, return the previous byte offset. The start maps to itself. No allocation, normalization, or locale lookup.

## TextSelection

```cpp
struct TextSelection
```

Directional selection in UTF-8 bytes. The selected interval is [Begin(), End()).

| Member | Contract |
| --- | --- |
| `std::size_t anchor{}` | Fixed end when extending a selection. |
| `std::size_t caret{}` | Active end, possibly before the anchor. |
| `constexpr std::size_t Begin() const noexcept` | Lower byte offset. |
| `constexpr std::size_t End() const noexcept` | Upper byte offset, excluded from the selection. |
| `constexpr bool Empty() const noexcept` | True for a collapsed selection. |
| `constexpr bool operator==(const TextSelection &) const = default` | Compare both endpoints, including direction. |

## TextBufferLimits

```cpp
struct TextBufferLimits
```

Independent inclusive limits. Either history limit set to zero disables history.

| Member | Contract |
| --- | --- |
| `std::size_t bytes = 16 * 1024 * 1024` | Maximum UTF-8 document size. |
| `std::size_t historyEntries = 256` | Combined undo and redo edit count. |
| `std::size_t historyBytes = 4 * 1024 * 1024` | Combined inserted and removed text bytes in history. |

## TextBuffer

```cpp
class TextBuffer
```

Owned multiline UTF-8 document. Synchronize shared mutation. No Window or Renderer required. Edit offsets are bytes at extended grapheme boundaries. Invalid ranges return InvalidArgument, malformed UTF-8 returns InvalidData and excess size returns LimitExceeded. Rejections change nothing. Each content change is one undo step. An edit too large to record clears both histories.

| Member | Contract |
| --- | --- |
| `explicit TextBuffer(std::string_view text = {}, TextBufferLimits limits = {})` | Copy initial text with the caret at byte zero. Throws std::invalid_argument for malformed UTF-8 or std::length_error for excessive size. Use SetText for recoverable loading errors. |
| `TextBuffer(const TextBuffer &) = default` | Copy the document, selection, limits and histories independently. |
| `TextBuffer(TextBuffer &&source)` | Transfer the document and histories. The source becomes empty with its original limits. |
| `TextBuffer &operator=(TextBuffer other)` | Replace all state with a copy or moved value. |
| `std::string_view Text() const noexcept` | Borrow all bytes until the next document change or destruction. |
| `TextSelection Selection() const noexcept` | Current directional selection. |
| `std::string_view SelectedText() const noexcept` | Borrow the selected substring with the same lifetime as Text(). |
| `bool IsBoundary(std::size_t offset) const noexcept` | True at the start, end or a boundary between extended grapheme clusters. |
| `std::expected<void, Error> Select(std::size_t anchor, std::size_t caret)` | Set both endpoints. Reversed selections are allowed. Does not create an undo step. |
| `std::expected<void, Error> SetText(std::string_view value)` | Replace the document, clear history and set the caret to zero. Embedded NUL is preserved. |
| `std::expected<void, Error> Replace(std::size_t begin, std::size_t end, std::string_view value)` | Replace [begin, end) with a copy of value. Collapse at the first boundary at or after insertion. |
| `std::expected<void, Error> Insert(std::string_view value)` | Replace the selection or insert at the caret. May borrow from this buffer. |
| `std::expected<void, Error> Erase(std::size_t begin, std::size_t end)` | Remove [begin, end) using Replace. |
| `std::expected<void, Error> Backspace(bool byWord = false)` | Remove the selection, otherwise the previous grapheme or word. At start this does nothing. |
| `std::expected<void, Error> DeleteForward(bool byWord = false)` | Remove the selection, otherwise the next grapheme or word. At end this does nothing. |
| `void MoveLeft(bool extend = false, bool byWord = false) noexcept` | Move backward in logical order by grapheme or word. Without extension collapse a selection to its start. |
| `void MoveRight(bool extend = false, bool byWord = false) noexcept` | Move forward in logical order by grapheme or word. Without extension collapse a selection to its end. |
| `bool CanUndo() const noexcept` | Whether a prior change is available. |
| `bool CanRedo() const noexcept` | Whether an undone change is available. |
| `bool Undo()` | Restore the previous text and selection. Return false when no undo step remains. |
| `bool Redo()` | Reapply the change and its resulting selection. Return false when no redo step remains. |

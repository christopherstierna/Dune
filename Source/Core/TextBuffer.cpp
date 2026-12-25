#include "UnicodeData.hpp"
#include "Utf8.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <stdexcept>
#include <utility>

#include <Dune/Core/TextBuffer.hpp>

namespace dune {
namespace {
// TextBuffer validates once at the mutation boundary. A scalar needs at most
// four bytes. Also bound each read in the standalone navigation helpers.
bool Continuation(char byte) noexcept {
  return (byte & 0xc0) == 0x80;
}

std::size_t Before(std::string_view text, std::size_t end) noexcept {
  auto i = end - 1;
  while (i && end - i < 4 && Continuation(text[i])) {
    --i;
  }
  return i;
}

std::size_t After(std::string_view text, std::size_t begin) noexcept {
  auto i = begin + 1;
  while (i < text.size() && i - begin < 4 && Continuation(text[i])) {
    ++i;
  }
  return i;
}

unsigned Scalar(std::string_view text, std::size_t offset) noexcept {
  const auto first = static_cast<unsigned char>(text[offset]);
  if (first < 128) {
    return first;
  }
  unsigned code = first & (first < 0xe0 ? 31 : first < 0xf0 ? 15 : 7);
  const auto end = After(text, offset);
  for (++offset; offset < end; ++offset) {
    code = (code << 6) | (text[offset] & 63);
  }
  return code;
}

// The low ten bits of each range encode grapheme break (5 bits),
// Indic conjunct break (2), extended pictographic (1) and word group (2).
enum class Break { Other, Control, Cr, Extend, L, Lf, Lv, Lvt, T, V, Spacing, Prepend, Regional, Zwj = 17 };
enum class Indic { None, Consonant, Extend, Linker };
enum class Group { Other, Word, Space };

unsigned Properties(unsigned code) noexcept {
  const auto *range = std::upper_bound(std::begin(detail::UnicodeRanges), std::end(detail::UnicodeRanges),
                                       (code << 10) | 1023u);
  return *std::prev(range) & 1023;
}

Break Grapheme(unsigned code, unsigned data) noexcept {
  auto type = static_cast<Break>(data & 31);
  // Every 28th precomposed Hangul syllable has no trailing consonant.
  return type == Break::Lv && (code - 0xac00) % 28 ? Break::Lvt : type;
}

bool IsControl(Break type) noexcept {
  return type == Break::Control || type == Break::Cr || type == Break::Lf;
}

// Test an interior scalar boundary, following the extended grapheme rules
// in UAX #29. Lookbehind never needs to cross a known cluster boundary.
bool BreakAt(std::string_view text, std::size_t offset, std::size_t start = 0) noexcept {
  const auto left = Before(text, offset);
  const auto a = Scalar(text, left);
  const auto b = Scalar(text, offset);
  if (a < 128 && b < 128) {
    return a != '\r' || b != '\n';
  }
  const auto leftData = Properties(a);
  const auto rightData = Properties(b);
  const auto prev = Grapheme(a, leftData);
  const auto next = Grapheme(b, rightData);
  using enum Break;
  if (IsControl(prev) || IsControl(next)) {
    return true;
  }
  if ((prev == L && (next == L || next == V || next == Lv || next == Lvt)) ||
      ((prev == Lv || prev == V) && (next == V || next == T)) || ((prev == Lvt || prev == T) && next == T)) {
    return false;
  }
  if (next == Extend || next == Zwj || next == Spacing || prev == Prepend) {
    return false;
  }

  // GB9c. Unicode 18 joins a consonant to a linker across intervening extenders.
  if (static_cast<Indic>((rightData >> 5) & 3) == Indic::Consonant) {
    for (auto i = offset; i > start;) {
      i = Before(text, i);
      const auto type = static_cast<Indic>((Properties(Scalar(text, i)) >> 5) & 3);
      if (type != Indic::Extend) {
        return type != Indic::Linker;
      }
    }
  }

  // GB11. Pictographs linked by ZWJ, including intervening skin tones.
  if (prev == Zwj && (rightData & 128)) {
    for (auto i = left; i > start;) {
      i = Before(text, i);
      const auto code = Scalar(text, i);
      const auto data = Properties(code);
      if (Grapheme(code, data) != Extend) {
        return !(data & 128);
      }
    }
  }

  // GB12/13. Pair regional indicators from the beginning of their run.
  if (prev == Regional && next == Regional) {
    bool paired = false;
    for (auto i = left; i > start;) {
      i = Before(text, i);
      const auto code = Scalar(text, i);
      if (Grapheme(code, Properties(code)) != Regional) {
        break;
      }
      paired = !paired;
    }
    return paired;
  }
  return true;
}

Group WordGroup(std::string_view text, std::size_t offset) noexcept {
  const auto code = Scalar(text, offset);
  // Keep the apostrophe in contractions, but stop at surrounding quotes.
  if ((code == '\'' || code == 0x2019) && offset) {
    const auto after = NextGrapheme(text, offset);
    const auto before = PreviousGrapheme(text, offset);
    if (after < text.size() && Properties(Scalar(text, before)) >> 8 == 1 &&
        Properties(Scalar(text, after)) >> 8 == 1) {
      return Group::Word;
    }
  }
  return static_cast<Group>(Properties(code) >> 8);
}

std::size_t Backward(std::string_view text, std::size_t offset, bool byWord) noexcept {
  if (!byWord) {
    return PreviousGrapheme(text, offset);
  }
  bool inWord = false;
  while (offset) {
    const auto previous = PreviousGrapheme(text, offset);
    const auto group = WordGroup(text, previous);
    if (group == Group::Other) {
      return inWord ? offset : previous;
    }
    if (group == Group::Space && inWord) {
      break;
    }
    inWord = group == Group::Word;
    offset = previous;
  }
  return offset;
}

std::size_t Forward(std::string_view text, std::size_t offset, bool byWord) noexcept {
  if (!byWord) {
    return NextGrapheme(text, offset);
  }
  while (offset < text.size() && WordGroup(text, offset) == Group::Space) {
    offset = NextGrapheme(text, offset);
  }
  if (offset < text.size() && WordGroup(text, offset) == Group::Other) {
    return NextGrapheme(text, offset);
  }
  while (offset < text.size() && WordGroup(text, offset) == Group::Word) {
    offset = NextGrapheme(text, offset);
  }
  return offset;
}

auto InvalidOffset() {
  return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid UTF-8 grapheme boundary or range" });
}

std::expected<void, Error> Validate(std::string_view value, std::size_t available) {
  if (value.size() > available) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Text buffer size limit exceeded" });
  }
  if (!detail::ValidUtf8(value)) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Malformed UTF-8 in text buffer" });
  }
  return {};
}
} // namespace

std::size_t NextGrapheme(std::string_view text, std::size_t offset) noexcept {
  if (offset >= text.size()) {
    return text.size();
  }
  auto next = After(text, offset);
  while (next < text.size() && !BreakAt(text, next, offset)) {
    next = After(text, next);
  }
  return next;
}

std::size_t PreviousGrapheme(std::string_view text, std::size_t offset) noexcept {
  auto previous = std::min(offset, text.size());
  while (previous) {
    previous = Before(text, previous);
    if (!previous || BreakAt(text, previous)) {
      break;
    }
  }
  return previous;
}

TextBuffer::TextBuffer(std::string_view value, TextBufferLimits options) : limits(options) {
  limits.bytes = std::min(limits.bytes, text.max_size());
  if (auto result = SetText(value); !result) {
    if (result.error().Code() == ErrorCode::LimitExceeded) {
      throw std::length_error(result.error().Message());
    }
    throw std::invalid_argument(result.error().Message());
  }
}

TextBuffer::TextBuffer(TextBuffer &&source) : limits(source.limits) {
  Swap(source);
}

TextBuffer &TextBuffer::operator=(TextBuffer other) {
  Swap(other);
  return *this;
}

void TextBuffer::Swap(TextBuffer &other) noexcept {
  std::swap(limits, other.limits);
  text.swap(other.text);
  std::swap(selection, other.selection);
  undo.swap(other.undo);
  redo.swap(other.redo);
  std::swap(undoBytes, other.undoBytes);
}

std::string_view TextBuffer::SelectedText() const noexcept {
  return Text().substr(selection.Begin(), selection.End() - selection.Begin());
}

bool TextBuffer::IsBoundary(std::size_t offset) const noexcept {
  return !offset || offset == text.size() ||
         (offset < text.size() && !Continuation(text[offset]) && BreakAt(text, offset));
}

std::expected<void, Error> TextBuffer::Select(std::size_t anchor, std::size_t caret) {
  if (!IsBoundary(anchor) || !IsBoundary(caret)) {
    return InvalidOffset();
  }
  selection = { anchor, caret };
  return {};
}

std::expected<void, Error> TextBuffer::SetText(std::string_view value) {
  if (auto result = Validate(value, limits.bytes); !result) {
    return result;
  }
  text.assign(value);
  selection = {};
  undo.clear();
  redo.clear();
  undoBytes = 0;
  return {};
}

std::expected<void, Error> TextBuffer::Replace(std::size_t begin, std::size_t end, std::string_view value) {
  if (begin > end || !IsBoundary(begin) || !IsBoundary(end)) {
    return InvalidOffset();
  }
  const auto removed = end - begin;
  if (auto result = Validate(value, limits.bytes - (text.size() - removed)); !result) {
    return result;
  }
  if (Text().substr(begin, removed) == value) {
    selection = { end, end };
    return {};
  }

  // Allocate the undo record before changing anything. Splicing it into the
  // history after string::replace succeeds cannot allocate or invalidate text.
  std::list<Change> pending;
  if (limits.historyEntries && removed <= limits.historyBytes &&
      value.size() <= limits.historyBytes - removed) {
    pending.push_back({ begin, text.substr(begin, removed), std::string(value), selection, {} });
  }
  const auto inserted = value.size();
  text.replace(begin, removed, value);
  auto caret = begin + inserted;
  // Deletion and insertion can fuse neighboring clusters, e.g. adding a ZWJ.
  while (caret < text.size() && !IsBoundary(caret)) {
    caret = After(text, caret);
  }
  selection = { caret, caret };
  redo.clear();
  if (pending.empty()) {
    undo.clear();
    undoBytes = 0;
  } else {
    const auto bytes = removed + inserted;
    while (undo.size() >= limits.historyEntries || undoBytes > limits.historyBytes - bytes) {
      undoBytes -= undo.front().removed.size() + undo.front().inserted.size();
      undo.pop_front();
    }
    pending.back().after = selection;
    undo.splice(undo.end(), pending);
    undoBytes += bytes;
  }
  return {};
}

std::expected<void, Error> TextBuffer::Insert(std::string_view value) {
  return Replace(selection.Begin(), selection.End(), value);
}

std::expected<void, Error> TextBuffer::Erase(std::size_t begin, std::size_t end) {
  return Replace(begin, end, {});
}

std::expected<void, Error> TextBuffer::Backspace(bool byWord) {
  return Erase(selection.Empty() ? Backward(text, selection.caret, byWord) : selection.Begin(),
               selection.End());
}

std::expected<void, Error> TextBuffer::DeleteForward(bool byWord) {
  return Erase(selection.Begin(),
               selection.Empty() ? Forward(text, selection.caret, byWord) : selection.End());
}

void TextBuffer::MoveLeft(bool extend, bool byWord) noexcept {
  selection.caret =
      !extend && !selection.Empty() ? selection.Begin() : Backward(text, selection.caret, byWord);
  if (!extend) {
    selection.anchor = selection.caret;
  }
}

void TextBuffer::MoveRight(bool extend, bool byWord) noexcept {
  selection.caret = !extend && !selection.Empty() ? selection.End() : Forward(text, selection.caret, byWord);
  if (!extend) {
    selection.anchor = selection.caret;
  }
}

bool TextBuffer::Undo() {
  if (undo.empty()) {
    return false;
  }
  const auto &change = undo.back();
  text.replace(change.begin, change.inserted.size(), change.removed);
  selection = change.before;
  undoBytes -= change.removed.size() + change.inserted.size();
  redo.splice(redo.end(), undo, std::prev(undo.end()));
  return true;
}

bool TextBuffer::Redo() {
  if (redo.empty()) {
    return false;
  }
  const auto &change = redo.back();
  text.replace(change.begin, change.removed.size(), change.inserted);
  selection = change.after;
  undoBytes += change.removed.size() + change.inserted.size();
  undo.splice(undo.end(), redo, std::prev(redo.end()));
  return true;
}
} // namespace dune

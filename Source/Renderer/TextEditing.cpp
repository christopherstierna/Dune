#include "Internal.hpp"

#include <algorithm>
#include <cmath>

#include <Dune/Core/TextBuffer.hpp>

namespace dune {
namespace detail {
TextIndices::TextIndices(std::string_view text) {
  // LayoutText validated and bounded the whole string before shaping it.
  bytes.reserve(text.size() + 1);
  for (unsigned i = 0; i < text.size(); ++i) {
    const auto c = static_cast<unsigned char>(text[i]);
    if ((c & 0xc0) != 0x80) {
      bytes.push_back(i);
      if (c >= 0xf0) {
        bytes.push_back(i);
      }
    }
  }
  bytes.push_back(static_cast<unsigned>(text.size()));
}

std::optional<std::size_t> TextIndices::ToUtf16(std::size_t offset) const {
  auto it = std::lower_bound(bytes.begin(), bytes.end(), offset);
  if (it == bytes.end() || *it != offset) {
    return {};
  }
  return static_cast<std::size_t>(it - bytes.begin());
}

std::optional<std::size_t> TextIndices::ToUtf8(std::size_t index) const {
  if (index >= bytes.size() || (index && bytes[index - 1] == bytes[index])) {
    return {};
  }
  return bytes[index];
}

const TextIndices &TextEngine::Indices() const {
  if (!indices) {
    indices.emplace(source);
  }
  return *indices;
}

const TextGeometry &TextEngine::Geometry() const {
  if (!geometry) {
    auto map = std::make_unique<TextGeometry>(source);
    CollectGeometry(*map);
    map->Finish(source);
    geometry = std::move(map);
  }
  return *geometry;
}

TextGeometry::TextGeometry(std::string_view text) {
  for (std::size_t offset = 0; offset < text.size(); offset = NextGrapheme(text, offset)) {
    boundaries.push_back({ static_cast<unsigned>(offset) });
  }
  boundaries.push_back({ static_cast<unsigned>(text.size()) });
}

std::size_t TextGeometry::Index(std::size_t offset) const {
  if (offset < boundaries.size() && boundaries[offset].byte == offset) {
    return offset;
  }
  const auto it = std::ranges::lower_bound(boundaries, offset, {}, &Boundary::byte);
  return static_cast<std::size_t>(it - boundaries.begin());
}

void TextGeometry::Line(std::size_t start, float origin, float top, float height, float baseline) {
  // A native engine can wrap inside a cluster that Core treats as indivisible.
  // Place its next editable boundary on the following line.
  const auto index = std::min(Index(start), boundaries.size() - 1);
  lines.push_back({ boundaries[index].byte, 0, { origin, top, 0, height }, baseline });
}

void TextGeometry::Edge(std::size_t offset, bool upstream, float x) {
  const auto i = Index(offset);
  if (i < boundaries.size() && boundaries[i].byte == offset && std::isfinite(x)) {
    (upstream ? boundaries[i].before : boundaries[i].after) = x;
  }
}

void TextGeometry::Finish(std::string_view text) {
  stops.reserve(boundaries.size());
  for (std::size_t row = 0; row < lines.size(); ++row) {
    auto &line = lines[row];
    const auto first = Index(line.start);
    auto last = row + 1 < lines.size() ? Index(lines[row + 1].start) : boundaries.size() - 1;
    if (last > first && row + 1 < lines.size()) {
      const auto offset = boundaries[last - 1].byte;
      const auto final = text.substr(offset, boundaries[last].byte - offset);
      if (final == "\n" || final == "\r" || final == "\r\n" || final == "\u2028" || final == "\u2029") {
        --last;
      }
    }
    line.end = boundaries[last].byte;
    firstStop.push_back(stops.size());
    if (first == last) {
      stops.push_back({ line.bounds.x, boundaries[first].byte, false });
    } else {
      auto &begin = boundaries[first].after;
      if (std::isnan(begin)) {
        begin = line.bounds.x;
      }
      stops.push_back({ begin, boundaries[first].byte, false });
      // If the shaper provides only a combined ligature advance, distribute
      // its interior grapheme positions between the known edges.
      auto left = first;
      for (auto right = first + 1; right <= last; ++right) {
        auto &edge = boundaries[right];
        if (std::isnan(edge.before)) {
          if (right < last && std::isnan(edge.after)) {
            continue;
          }
          edge.before = right == last ? boundaries[left].after : edge.after;
        }
        for (auto j = left + 1; j < right; ++j) {
          auto &mid = boundaries[j];
          const auto fraction = static_cast<float>(j - left) / static_cast<float>(right - left);
          mid.before = mid.after = std::lerp(boundaries[left].after, edge.before, fraction);
          stops.push_back({ mid.before, mid.byte, false });
        }
        if (right < last) {
          if (std::isnan(edge.after)) {
            edge.after = edge.before;
          }
          stops.push_back({ edge.after, edge.byte, false });
        }
        if (right == last || std::abs(edge.after - edge.before) > .001f) {
          stops.push_back({ edge.before, edge.byte, true });
        }
        left = right;
      }
    }
    auto rowStops = std::span{ stops }.subspan(firstStop.back());
    std::ranges::sort(rowStops, [](const Stop &a, const Stop &b) {
      if (a.x != b.x) {
        return a.x < b.x;
      }
      return a.byte < b.byte;
    });
    line.bounds.x = rowStops.front().x;
    line.bounds.width = rowStops.back().x - line.bounds.x;
    for (auto index = firstStop.back(); index < stops.size(); ++index) {
      const auto &stop = stops[index];
      auto &edge = boundaries[Index(stop.byte)];
      (stop.upstream ? edge.previousStop : edge.nextStop) = static_cast<unsigned>(index + 1);
    }
  }
  firstStop.push_back(stops.size());
}

std::optional<std::size_t> TextGeometry::Find(TextCaret caret) const {
  const auto i = Index(caret.offset);
  if (i == boundaries.size() || boundaries[i].byte != caret.offset) {
    return {};
  }
  const auto &edge = boundaries[i];
  const auto stop = caret.upstream && edge.previousStop ? edge.previousStop
                    : edge.nextStop                     ? edge.nextStop
                                                        : edge.previousStop;
  if (!stop) {
    return {};
  }
  return stop - 1;
}

std::size_t TextGeometry::Row(std::size_t stop) const {
  return static_cast<std::size_t>(std::upper_bound(firstStop.begin(), firstStop.end(), stop) -
                                  firstStop.begin() - 1);
}
} // namespace detail

std::optional<std::size_t> TextLayout::ToUtf16(std::size_t offset) const {
  return engine->Indices().ToUtf16(offset);
}
std::optional<std::size_t> TextLayout::ToUtf8(std::size_t index) const {
  return engine->Indices().ToUtf8(index);
}
std::span<const TextLine> TextLayout::Lines() const {
  return engine->Geometry().lines;
}

std::optional<TextCaret> TextLayout::HitTestUtf8(Vector2f point) const {
  if (!(point.x >= 0 && point.x < Size().x && point.y >= 0 && point.y < Size().y)) {
    return {};
  }
  const auto &map = engine->Geometry();
  if (map.lines.empty()) {
    return {};
  }
  // Divide interline spacing halfway between consecutive typographic boxes.
  std::size_t row{}, last = map.lines.size() - 1;
  while (row < last) {
    const auto middle = row + (last - row) / 2;
    const auto &box = map.lines[middle].bounds;
    if (point.y < (box.y + box.height + map.lines[middle + 1].bounds.y) * .5f) {
      last = middle;
    } else {
      row = middle + 1;
    }
  }
  const auto begin = map.stops.begin() + map.firstStop[row];
  const auto end = map.stops.begin() + map.firstStop[row + 1];
  auto stop = std::ranges::lower_bound(begin, end, point.x, {}, &detail::TextGeometry::Stop::x);
  if (stop == end || (stop != begin && point.x - (stop - 1)->x < stop->x - point.x)) {
    --stop;
  }
  return TextCaret{ stop->byte, stop->upstream };
}

std::optional<TextCaret> TextLayout::MoveCaret(TextCaret caret, CaretDirection direction) const {
  const auto &map = engine->Geometry();
  const auto index = map.Find(caret);
  if (!index || (direction != CaretDirection::Left && direction != CaretDirection::Right)) {
    return {};
  }
  const auto row = map.Row(*index);
  auto next = *index;
  // Two logical offsets can occupy the same pixel at a bidi transition.
  // Arrow keys should make visible progress even through zero-width glyphs.
  for (;;) {
    if (direction == CaretDirection::Left) {
      if (!next) {
        return caret;
      }
      --next;
    } else if (++next == map.stops.size()) {
      return caret;
    }
    const auto &stop = map.stops[next];
    if (next < map.firstStop[row] || next >= map.firstStop[row + 1] ||
        std::abs(stop.x - map.stops[*index].x) > .001f) {
      return TextCaret{ stop.byte, stop.upstream };
    }
  }
}

std::optional<Rectf> TextLayout::CaretBounds(TextCaret caret) const {
  const auto &map = engine->Geometry();
  const auto index = map.Find(caret);
  if (!index) {
    return {};
  }
  const auto &box = map.lines[map.Row(*index)].bounds;
  return Rectf{ map.stops[*index].x, box.y, 1, box.height };
}

std::optional<std::vector<Rectf>> TextLayout::SelectionRects(std::size_t start, std::size_t end) const {
  const auto &map = engine->Geometry();
  if (!map.Find({ start }) || !map.Find({ end })) {
    return {};
  }
  if (start > end) {
    std::swap(start, end);
  }
  std::vector<Rectf> spans;
  if (start == end) {
    return spans;
  }
  auto lineStart = std::ranges::lower_bound(map.lines, start, {}, &TextLine::end);
  const auto firstRow = static_cast<std::size_t>(lineStart - map.lines.begin());
  for (auto row = firstRow; row < map.lines.size(); ++row) {
    const auto &line = map.lines[row];
    if (end <= line.start) {
      break;
    }
    const auto begin = spans.size();
    const auto first = map.Index(std::max(start, line.start));
    const auto last = map.Index(std::min(end, line.end));
    const auto &box = line.bounds;
    for (auto i = first; i < last; ++i) {
      const auto a = map.boundaries[i].after;
      const auto b = map.boundaries[i + 1].before;
      if (a == b) {
        continue;
      }
      // Append runs in logical order first, avoiding one temporary rectangle
      // per character for long contiguous selections in either direction.
      if (spans.size() > begin && a >= spans.back().x - .001f &&
          a <= spans.back().x + spans.back().width + .001f) {
        auto &span = spans.back();
        const auto right = std::max(span.x + span.width, b);
        span.x = std::min(span.x, b);
        span.width = right - span.x;
      } else {
        spans.push_back({ std::min(a, b), box.y, std::abs(a - b), box.height });
      }
    }
    if (end > line.end && row + 1 < map.lines.size() && line.end < map.lines[row + 1].start) {
      // A selected hard line break remains visible even on an empty line.
      const float x = line.start == line.end ? box.x : map.boundaries[last].before;
      spans.push_back({ x, box.y, 1, box.height });
    }
    // Merge contiguous visual spans only. One logical selection can leave
    // multiple disjoint rectangles on the same line in mixed-direction text.
    std::ranges::sort(std::span{ spans }.subspan(begin), {}, &Rectf::x);
    auto next = begin;
    for (auto i = begin; i < spans.size(); ++i) {
      const auto &span = spans[i];
      if (next > begin && span.x <= spans[next - 1].x + spans[next - 1].width + .001f) {
        auto &previous = spans[next - 1];
        previous.width = std::max(previous.width, span.x + span.width - previous.x);
      } else {
        spans[next++] = span;
      }
    }
    spans.resize(next);
  }
  return spans;
}
} // namespace dune

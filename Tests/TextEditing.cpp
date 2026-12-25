#include "Check.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include <Dune/Renderer/Text.hpp>

namespace {
using namespace dune;

void EmptyDocument() {
  const auto layout = LayoutText("", { .width = 180,
                                       .alignment = TextAlignment::Center,
                                       .height = 96,
                                       .verticalAlignment = VerticalTextAlignment::Bottom });
  CHECK(layout && layout->LineCount() == 1 && layout->Glyphs().empty());
  CHECK(layout->ToUtf16(0) == 0 && !layout->ToUtf16(1));
  CHECK(layout->ToUtf8(0) == 0 && !layout->ToUtf8(1));
  const auto lines = layout->Lines();
  CHECK(lines.size() == 1 && lines[0].start == 0 && lines[0].end == 0);
  const auto caret = layout->CaretBounds({ 0 });
  CHECK(caret && caret->width == 1 && caret->height > 0 && caret->y > 40);
  CHECK(std::abs(caret->x - 90) < 1);
  CHECK(layout->HitTestUtf8({ 10, 0 }) == TextCaret{});
  CHECK(layout->HitTestUtf8({ 179, 95 }) == TextCaret{});
  CHECK(layout->HitTest({ 179, 95 }) == 0);
  CHECK(layout->CharacterPosition(0) && !layout->CharacterPosition(1));
  CHECK(layout->MoveCaret({}, CaretDirection::Left) == TextCaret{});
  CHECK(layout->MoveCaret({}, CaretDirection::Right) == TextCaret{});
  CHECK(layout->SelectionRects(0, 0)->empty());
  const auto image = layout->Rasterize();
  CHECK(image && std::ranges::all_of(image->Pixels(), [](Color c) { return !c.a; }));
}

void Unicode() {
  // Combining accent and ZWJ emoji are each one grapheme with multiple scalar offsets.
  std::string source = "A😀e\u0301👩‍💻";
  const auto count = source.size();
  const auto layout = LayoutText(source, { .width = 320 });
  CHECK(layout);
  source.clear();
  CHECK(layout->ToUtf8(1) == 1 && layout->ToUtf8(3) == 5 && layout->ToUtf8(4) == 6);
  CHECK(layout->ToUtf16(5) == 3 && layout->ToUtf16(8) == 5);
  CHECK(!layout->ToUtf16(2) && !layout->ToUtf8(2));
  CHECK(!layout->ToUtf16(count + 1) && !layout->ToUtf8(100));
  CHECK(!layout->ToUtf16(std::numeric_limits<std::size_t>::max()));
  CHECK(layout->ToUtf8(10) == count && layout->ToUtf16(count) == 10);
  CHECK(layout->CharacterPosition(10) && !layout->CharacterPosition(11));
  CHECK(!layout->CaretBounds({ 6 }) && !layout->CaretBounds({ 12 }));
  CHECK(!layout->SelectionRects(1, 6) && !layout->SelectionRects(0, count + 1));
  CHECK(!layout->MoveCaret({ 2 }, CaretDirection::Right));
  CHECK(!layout->HitTestUtf8({ 320, 0 }) && !layout->HitTestUtf8({ -1, 0 }));
  CHECK(!layout->HitTestUtf8({ 0, std::numeric_limits<float>::quiet_NaN() }));
  CHECK(layout->MoveCaret({ 1 }, CaretDirection::Right)->offset == 5);
  CHECK(layout->MoveCaret({ 5 }, CaretDirection::Right)->offset == 8);
  CHECK(layout->MoveCaret({ 8 }, CaretDirection::Right)->offset == count);
  CHECK(layout->MoveCaret({ count }, CaretDirection::Left)->offset == 8);
  const auto caret = layout->CaretBounds({ 5 });
  CHECK(caret && layout->HitTestUtf8({ caret->x, caret->y + caret->height / 2 })->offset == 5);
  CHECK(TextLayout{ *layout }.Lines().data() == layout->Lines().data());
  CHECK(layout->SelectionRects(8, 1) == layout->SelectionRects(1, 8));
}

void Lines() {
  const auto document = LayoutText("A\r\n\nB\n", { .width = 120, .lineSpacing = 4 });
  CHECK(document && document->LineCount() == 4);
  const auto lines = document->Lines();
  CHECK(lines.size() == 4);
  CHECK(lines[0].start == 0 && lines[0].end == 1);
  CHECK(lines[1].start == 3 && lines[1].end == 3);
  CHECK(lines[2].start == 4 && lines[2].end == 5);
  CHECK(lines[3].start == 6 && lines[3].end == 6);
  CHECK(document->ToUtf16(2) && !document->CaretBounds({ 2 }));
  CHECK(document->MoveCaret({ 1 }, CaretDirection::Right)->offset == 3);
  CHECK(document->MoveCaret({ 3 }, CaretDirection::Left)->offset == 1);
  CHECK(document->SelectionRects(0, 6)->size() == 3);
  for (const auto &line : lines) {
    CHECK(line.bounds.y <= line.baseline && line.bounds.height > 0);
    CHECK(document->CaretBounds({ line.start })->y == line.bounds.y);
  }
  CHECK(document->HitTestUtf8({ 100, lines[3].baseline })->offset == 6);
  const auto separator = LayoutText("X\u2028", { .width = 120 });
  CHECK(separator && separator->Lines().size() == 2);
  CHECK(separator->Lines().back().start == 4 && separator->Lines().back().end == 4);
  CHECK(separator->CaretBounds({ 4 }) && !separator->CaretBounds({ 7 }));
  CHECK(separator->HitTest({ 110, separator->Lines().back().baseline }) == 2);
  CHECK(!separator->CharacterPosition(3));
  CHECK(std::ranges::all_of(separator->Glyphs(), [](const auto &glyph) { return glyph.cluster < 2; }));

  const auto wrapped = LayoutText("hello world this is a long line", { .width = 96 });
  CHECK(wrapped && wrapped->LineCount() > 1 && wrapped->Lines().size() == wrapped->LineCount());
  const auto wrap = wrapped->Lines()[1].start;
  CHECK(wrapped->Lines()[0].end == wrap);
  const auto previous = wrapped->CaretBounds({ wrap, true });
  const auto following = wrapped->CaretBounds({ wrap });
  CHECK(previous && following && following->y > previous->y);
  CHECK(wrapped->MoveCaret({ wrap, true }, CaretDirection::Right) == TextCaret{ wrap });
  CHECK(wrapped->MoveCaret({ wrap }, CaretDirection::Left) == TextCaret{ wrap, true });
  CHECK(wrapped->SelectionRects(0, wrapped->Lines().back().end)->size() == wrapped->LineCount());
}

void Direction() {
  const auto rtl = LayoutText("אבג", { .width = 180 });
  CHECK(rtl && rtl->CaretBounds({ 0 })->x > rtl->CaretBounds({ 6 })->x);
  CHECK(rtl->MoveCaret({ 2 }, CaretDirection::Right)->offset == 0);
  CHECK(rtl->MoveCaret({ 2 }, CaretDirection::Left)->offset == 4);
  const auto mixed = LayoutText("a אבג ab", { .width = 180 });
  CHECK(mixed);
  const auto before = mixed->CaretBounds({ 2, true });
  const auto after = mixed->CaretBounds({ 2 });
  CHECK(before && after && before->x < after->x);
  const auto partial = mixed->SelectionRects(0, 4);
  CHECK(partial && partial->size() == 2);
  CHECK(partial->front().x + partial->front().width < partial->back().x);
  CHECK(mixed->SelectionRects(0, 11)->size() == 1);
  CHECK(mixed->MoveCaret({ 4 }, CaretDirection::Left)->offset == 6);
  CHECK(mixed->MoveCaret({ 6 }, CaretDirection::Right)->offset == 4);
}
} // namespace

int main() {
#if !defined(__APPLE__) && !defined(_WIN32) && !defined(DUNE_TEST_PANGO)
  const auto empty = dune::LayoutText("");
  CHECK(!empty && empty.error().Code() == dune::ErrorCode::Unsupported);
  return 0;
#endif
  EmptyDocument();
  Unicode();
  Lines();
  Direction();
}

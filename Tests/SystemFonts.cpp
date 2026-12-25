#include "Check.hpp"

#include <algorithm>
#include <array>
#include <string>

#include <Dune/Renderer/Text.hpp>

namespace {
using namespace dune;

void TestMatching() {
  const std::array fonts{ SystemFont{ "Example", "Bold" }, SystemFont{ "Example", "Regular" },
                          SystemFont{ "Narrow", "Condensed" }, SystemFont{ "日本語", "標準" } };
  CHECK(FindSystemFont(fonts, "example") == fonts[1]);
  CHECK(FindSystemFont(fonts, "EXAMPLE", "bold") == fonts[0]);
  CHECK(FindSystemFont(fonts, "Narrow") == fonts[2]);
  CHECK(FindSystemFont(fonts, "日本語", "標準") == fonts[3]);
  CHECK(!FindSystemFont(fonts, "Example", "Italic"));
  CHECK(!FindSystemFont(fonts, "Missing"));
  CHECK(!FindSystemFont({}, "Missing"));
}

void TestInvalidFaces() {
  const std::array<std::byte, 12> bytes{};
  const auto conflict = LayoutText("A", { .fontData = bytes, .fontFace = "Regular" });
  CHECK(!conflict && conflict.error().Code() == ErrorCode::InvalidArgument);
  for (const auto invalid : { std::string_view{ "a\0b", 3 }, std::string_view{ "\xff" } }) {
    const auto result = LayoutText("A", { .fontFace = invalid });
    CHECK(!result && result.error().Code() == ErrorCode::InvalidData);
  }
  const auto oversized = LayoutText("A", { .fontFace = std::string(4097, 'x') });
  CHECK(!oversized && oversized.error().Code() == ErrorCode::LimitExceeded);
}

void TestFaceSelection(std::span<const SystemFont> fonts) {
  // Where a familiar pair is installed, check the selected face reaches
  // rasterization rather than falling back to the family's regular weight.
  for (const auto family : { "Helvetica", "Segoe UI", "DejaVu Sans", "Arial" }) {
    const auto normal = FindSystemFont(fonts, family, "Regular");
    const auto bold = FindSystemFont(fonts, family, "Bold");
    if (normal && bold) {
      const auto render = [](const SystemFont &font) {
        const auto label = LayoutText(
            "Hello",
            { .fontName = font.family, .pixelSize = 32, .width = 256, .height = 96, .fontFace = font.style });
        CHECK(label);
        auto image = label->Rasterize();
        CHECK(image);
        return image;
      };
      const auto first = render(*normal);
      const auto second = render(*bold);
      CHECK(!std::ranges::equal(first->Pixels(), second->Pixels()));
      return;
    }
  }
}

void TestDiscovery() {
  auto fonts = SystemFonts();
#if !defined(__APPLE__) && !defined(_WIN32)
  if (!fonts) {
    CHECK(fonts.error().Code() == ErrorCode::Unsupported);
    CHECK(!LayoutText("A"));
    return;
  }
  if (fonts->empty()) {
    return; // A minimal Linux installation can have no fonts.
  }
#endif
  CHECK(fonts && !fonts->empty());
  CHECK(std::ranges::is_sorted(*fonts));
  CHECK(std::ranges::adjacent_find(*fonts) == fonts->end());
  for (const auto &font : *fonts) {
    CHECK(!font.family.empty() && !font.style.empty());
  }
  TestFaceSelection(*fonts);

  auto picked = FindSystemFont(*fonts, fonts->front().family, fonts->front().style);
  CHECK(picked == fonts->front());
  fonts->clear();
  const auto layout = LayoutText("Dune", { .fontName = picked->family, .fontFace = picked->style });
  CHECK(layout && layout->Rasterize());
  const auto missing = LayoutText("A", { .fontName = picked->family, .fontFace = "Dune missing style 732" });
  CHECK(!missing && missing.error().Code() == ErrorCode::Unsupported);
  const auto absent = LayoutText("A", { .fontName = "Dune missing family 732", .fontFace = picked->style });
  CHECK(!absent && absent.error().Code() == ErrorCode::Unsupported);
}
} // namespace

int main() {
  TestMatching();
  TestInvalidFaces();
  TestDiscovery();
}

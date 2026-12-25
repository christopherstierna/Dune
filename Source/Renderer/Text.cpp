#include "../Window/Utf8.hpp"
#include "Internal.hpp"
#include "SystemFonts.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace dune {
namespace {
bool SameName(std::string_view a, std::string_view b) {
  const auto lower = [](unsigned char ch) { return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch; };
  return std::ranges::equal(a, b, {}, lower, lower);
}

// Bound the directory before passing data to a platform font parser. All
// collection offsets, including table offsets, are relative to the file.
std::expected<unsigned, Error> InspectFaces(const TextStyle &style) {
  const auto data = style.fontData;
  const auto invalid = [] {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid or truncated OpenType font directory" });
  };
  if (data.empty()) {
    if (style.faceIndex) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "A face index requires font bytes" });
    }
    return 1u;
  }
  if (data.size() < 12) {
    return invalid();
  }
  const auto u16 = [&](std::size_t offset) {
    return (std::to_integer<unsigned>(data[offset]) << 8) | std::to_integer<unsigned>(data[offset + 1]);
  };
  const auto u32 = [&](std::size_t offset) { return (u16(offset) << 16) | u16(offset + 2); };
  const bool collection = u32(0) == 0x74746366u;
  const unsigned faces = collection ? u32(8) : 1;
  if (!faces || faces > 4096 || (collection && faces > (data.size() - 12) / 4)) {
    return invalid();
  }
  if (style.faceIndex >= faces) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Font collection index is out of range" });
  }
  std::size_t directories{};
  for (unsigned index = 0; index < faces; ++index) {
    const std::size_t base = collection ? u32(12 + 4 * index) : 0;
    if (base > data.size() - 12) {
      return invalid();
    }
    const auto type = u32(base);
    if (type != 0x00010000u && type != 0x4f54544fu && type != 0x74727565u) {
      return invalid();
    }
    const unsigned tables = u16(base + 4);
    directories += tables;
    if (!tables || tables > (data.size() - base - 12) / 16 || directories > 1024 * 1024) {
      return invalid();
    }
    for (unsigned i = 0; i < tables; ++i) {
      const auto record = base + 12 + 16 * i;
      const auto offset = u32(record + 8);
      if (offset > data.size() || u32(record + 12) > data.size() - offset) {
        return invalid();
      }
    }
  }
  return faces;
}

Color Over(Color source, Color background) {
  const unsigned first = source.a * 255;
  const unsigned second = background.a * (255 - source.a);
  const auto alpha = first + second;
  if (!alpha) {
    return Color::Transparent;
  }
  const auto mix = [=](unsigned a, unsigned b) {
    return static_cast<std::uint8_t>((first * a + second * b + alpha / 2) / alpha);
  };
  return { mix(source.r, background.r), mix(source.g, background.g), mix(source.b, background.b),
           static_cast<std::uint8_t>((alpha + 127) / 255) };
}

Color Tint(Color color, unsigned coverage) {
  color.a = static_cast<std::uint8_t>((color.a * coverage + 127) / 255);
  return color;
}

// For each vertical offset in a disk, slide a maximum across its horizontal
// chord. Each row visits every sample at most twice per offset.
void Outline(Image &image, unsigned radius, Color tint) {
  const auto size = image.Size();
  std::vector<std::uint8_t> alpha(image.Pixels().size());
  std::vector<unsigned> queue(size.x);
  const auto pixels = image.Pixels();
  const int range = static_cast<int>(radius);
  for (int dy = -range; dy <= range; ++dy) {
    const unsigned reach = static_cast<unsigned>(std::sqrt(range * range - dy * dy));
    const auto height = static_cast<int>(size.y);
    for (int y = std::max(0, -dy); y < std::min(height, height - dy); ++y) {
      const auto row = pixels.subspan((y + dy) * size.x, size.x);
      unsigned head{}, tail{}, next{};
      for (unsigned x = 0; x < size.x; ++x) {
        while (next < size.x && next <= x + reach) {
          while (head < tail && row[queue[tail - 1]].a <= row[next].a) {
            --tail;
          }
          queue[tail++] = next++;
        }
        while (queue[head] + reach < x) {
          ++head;
        }
        auto &coverage = alpha[y * size.x + x];
        coverage = std::max(coverage, row[queue[head]].a);
      }
    }
  }
  for (std::size_t i = 0; i < pixels.size(); ++i) {
    pixels[i] = Over(pixels[i], Tint(tint, alpha[i]));
  }
}
} // namespace

std::expected<void, Error> detail::FontCatalog::Add(std::string_view family, std::string_view style) {
  if (family.empty() || style.empty() || family.size() > 4096 || style.size() > 4096 || !ValidText(family) ||
      !ValidText(style)) {
    return {}; // Skip names that cannot be passed to LayoutText.
  }
  bytes += family.size() + style.size();
  if (fonts.size() >= 65536 || bytes > 16 * 1024 * 1024) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "System font catalog is too large" });
  }
  fonts.push_back({ std::string(family), std::string(style) });
  return {};
}

std::expected<std::vector<SystemFont>, Error> SystemFonts() {
#if defined(__APPLE__) || defined(_WIN32) || defined(DUNE_RENDERER_PANGO)
  detail::FontCatalog catalog;
  if (auto result = detail::EnumerateFonts(catalog); !result) {
    return std::unexpected(result.error());
  }
  std::ranges::sort(catalog.fonts);
  const auto duplicates = std::ranges::unique(catalog.fonts);
  catalog.fonts.erase(duplicates.begin(), duplicates.end());
  return std::move(catalog.fonts);
#else
  return std::unexpected(Error{ ErrorCode::Unsupported, "System font discovery requires a text backend" });
#endif
}

std::optional<SystemFont> FindSystemFont(std::span<const SystemFont> fonts, std::string_view family,
                                         std::string_view style) {
  const SystemFont *first{};
  for (const auto &font : fonts) {
    if (!SameName(family, font.family)) {
      continue;
    }
    if (!style.empty()) {
      if (SameName(style, font.style)) {
        return font;
      }
    } else {
      if (SameName(font.style, "Regular") || SameName(font.style, "Normal") || SameName(font.style, "Book") ||
          SameName(font.style, "Roman")) {
        return font;
      }
      if (!first) {
        first = &font;
      }
    }
  }
  return first ? std::optional{ *first } : std::nullopt;
}

#if (!defined(__APPLE__) && !defined(_WIN32)) || defined(DUNE_RENDERER_PANGO)
std::expected<std::optional<SystemFont>, Error> PickFont(const Window &) {
  return std::unexpected(Error{ ErrorCode::Unsupported, "No native font dialog. Select from SystemFonts()" });
}
#endif

std::expected<void, Error> detail::CheckAxes(std::span<const FontAxis> axes,
                                             std::span<const FontVariation> settings) {
  for (const auto &[tag, value] : settings) {
    const auto match = std::ranges::find_if(axes, [&](const auto &axis) { return axis.Tag() == tag; });
    if (match == axes.end()) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Font has no requested variation axis" });
    }
    if (value < match->minimum || value > match->maximum) {
      return std::unexpected(
          Error{ ErrorCode::InvalidArgument, "Font coordinate is outside the axis range" });
    }
  }
  return {};
}

std::expected<Image, Error> TextLayout::Rasterize(TextEffects effects) const {
  if (effects.outlineWidth > 32 || !(effects.shadowBlur >= 0 && effects.shadowBlur <= 32)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected text effect radii in [0,32]" });
  }
  auto result = Rasterize();
  if (!result) {
    return result;
  }
  if (effects.outlineWidth && effects.outlineColor.a) {
    Outline(*result, effects.outlineWidth, effects.outlineColor);
  }
  if (effects.shadowColor.a) {
    const auto size = Size();
    auto shadow = effects.shadowBlur > 0 ? result->Blurred(effects.shadowBlur) : *result;
    for (unsigned y = 0; y < size.y; ++y) {
      const auto sy = static_cast<std::int64_t>(y) - effects.shadowOffset.y;
      if (sy < 0 || sy >= size.y) {
        continue;
      }
      for (unsigned x = 0; x < size.x; ++x) {
        const auto sx = static_cast<std::int64_t>(x) - effects.shadowOffset.x;
        if (sx >= 0 && sx < size.x) {
          auto &pixel = result->Pixels()[y * size.x + x];
          pixel = Over(pixel, Tint(effects.shadowColor, shadow.Pixels()[sy * size.x + sx].a));
        }
      }
    }
  }
  return result;
}

std::expected<detail::TextFrame, Error> detail::FitText(double width, double height, const TextStyle &style) {
  const ImageLimits limits;
  if (!(width >= 0 && width <= limits.dimension && height > 0 && height <= limits.dimension)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Measured text exceeds image dimensions" });
  }
  const auto contentHeight = static_cast<unsigned>(std::ceil(height));
  const Size2u size{ style.width ? style.width : std::max(1u, static_cast<unsigned>(std::ceil(width))),
                     style.height ? style.height : contentHeight };
  if (!FitsImageLimits(size, limits)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Text layout exceeds image budget" });
  }
  if (size.y < contentHeight) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Text does not fit the requested height" });
  }

  const auto extra = size.y - contentHeight;
  unsigned top = 0;
  if (style.verticalAlignment == VerticalTextAlignment::Center) {
    top = extra / 2;
  } else if (style.verticalAlignment == VerticalTextAlignment::Bottom) {
    top = extra;
  }
  return TextFrame{ size, contentHeight, top };
}

TextLayout::TextLayout(std::shared_ptr<const detail::TextEngine> engine) : engine(std::move(engine)) {}
Size2u TextLayout::Size() const {
  return engine->bounds.size;
}
FontMetrics TextLayout::Metrics() const {
  return engine->metrics;
}
unsigned TextLayout::FaceCount() const {
  return engine->faceCount;
}
std::span<const FontAxis> TextLayout::Axes() const {
  return engine->axes;
}
std::span<const GlyphMetrics> TextLayout::Glyphs() const {
  return engine->glyphs;
}
std::size_t TextLayout::LineCount() const {
  return engine->LineCount();
}
std::optional<std::size_t> TextLayout::HitTest(Vector2f point) const {
  const auto size = Size();
  if (!(point.x >= 0 && point.x < size.x && point.y >= 0 && point.y < size.y)) {
    return {};
  }
  point.y -= static_cast<float>(engine->bounds.top);
  return engine->HitTest(point);
}
std::optional<Vector2f> TextLayout::CharacterPosition(std::size_t index) const {
  auto position = engine->CharacterPosition(index);
  if (position) {
    position->y += static_cast<float>(engine->bounds.top);
  }
  return position;
}
std::expected<Image, Error> TextLayout::Rasterize() const {
  return engine->Rasterize();
}

std::expected<TextLayout, Error> LayoutText(std::string_view text, TextStyle style) {
  if (!style.fontFace.empty() && !style.fontData.empty()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Installed faces cannot select private font data" });
  }
  if (style.alignment < TextAlignment::Left || style.alignment > TextAlignment::Right ||
      style.verticalAlignment < VerticalTextAlignment::Top ||
      style.verticalAlignment > VerticalTextAlignment::Bottom) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Unknown text alignment" });
  }
  if (!(style.pixelSize > 0 && std::isfinite(style.pixelSize)) ||
      !(style.lineSpacing >= 0 && std::isfinite(style.lineSpacing)) ||
      !std::isfinite(style.letterSpacing.value_or(0))) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Expected a positive em size and finite layout parameters" });
  }
  if (text.size() > 1024 * 1024 || style.fontData.size() > 32 * 1024 * 1024 || style.fontName.size() > 4096 ||
      style.fontFace.size() > 4096 || style.pixelSize > 4096 ||
      !detail::FitsImageLimits({ std::max(1u, style.width), std::max(1u, style.height) }, {}) ||
      style.lineSpacing > 4096 || std::abs(style.letterSpacing.value_or(0)) > 4096) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Text layout exceeds resource limits" });
  }
  if (!detail::ValidText(text) || !detail::ValidText(style.fontFace) ||
      (style.fontData.empty() && (!detail::ValidText(style.fontName) || style.fontName.empty()))) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid UTF-8 text or font name" });
  }
  if (style.variations.size() > 32) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "At most 32 font variation coordinates" });
  }
  for (std::size_t i = 0; i < style.variations.size(); ++i) {
    const auto &coordinate = style.variations[i];
    if (coordinate.tag.size() != 4 || !std::isfinite(coordinate.value) ||
        !std::ranges::all_of(coordinate.tag, [](unsigned char c) { return c >= 32 && c < 127; }) ||
        std::ranges::any_of(style.variations.first(i),
                            [&](const auto &other) { return other.tag == coordinate.tag; })) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument,
                                    "Expected distinct four-byte axis tags and finite coordinates" });
    }
  }
  const auto faces = InspectFaces(style);
  if (!faces) {
    return std::unexpected(faces.error());
  }
#if defined(__APPLE__) || defined(_WIN32) || defined(DUNE_RENDERER_PANGO)
  auto result = detail::ShapeText(text, style);
  if (!result) {
    return std::unexpected(result.error());
  }
  (*result)->source = text;
  (*result)->faceCount = *faces;
  return TextLayout{ std::move(*result) };
#else
  return std::unexpected(
      Error{ ErrorCode::Unsupported, "Text layout requires CoreText, DirectWrite or Pango" });
#endif
}
} // namespace dune

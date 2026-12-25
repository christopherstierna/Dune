#include "Internal.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <tuple>

namespace dune {
namespace {
struct GlyphKey {
  std::weak_ptr<const detail::TextEngine> layout;
  unsigned face, id;

  bool operator<(const GlyphKey &other) const {
    if (layout.owner_before(other.layout)) {
      return true;
    }
    if (other.layout.owner_before(layout)) {
      return false;
    }
    return std::tie(face, id) < std::tie(other.face, other.id);
  }
};

Size2u Validate(Size2u size, unsigned capacity) {
  if (!capacity || capacity > 65536 || !detail::FitsImageLimits(size, {})) {
    throw std::invalid_argument("Invalid glyph atlas dimensions or capacity");
  }
  return size;
}
} // namespace

struct GlyphAtlas::Data {
  Image page;
  unsigned capacity;
  std::map<GlyphKey, Rectu> cells;
  unsigned left{}, top{}, height{};

  Data(Size2u size, unsigned capacity) : page(Validate(size, capacity)), capacity(capacity) {}

  std::expected<Rectu, Error> Insert(GlyphKey key, const detail::TextEngine &engine,
                                     const GlyphMetrics &glyph, Vector2f origin) {
    if (auto it = cells.find(key); it != cells.end()) {
      return it->second;
    }
    const auto pageSize = page.Size();
    const float width = std::ceil(glyph.ink.x + glyph.ink.width) + origin.x + 1;
    const float rows = std::ceil(glyph.ink.y + glyph.ink.height) + origin.y + 1;
    if (cells.size() >= capacity || !(width > 0 && width <= pageSize.x && rows > 0 && rows <= pageSize.y)) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Glyph atlas capacity exceeded" });
    }
    Rectu cell{ left, top, static_cast<unsigned>(width), static_cast<unsigned>(rows) };
    if (cell.x + cell.width > pageSize.x) {
      cell.x = 0;
      cell.y += height;
    }
    if (cell.y + cell.height > pageSize.y) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Glyph atlas page is full" });
    }
    auto mask = engine.Mask(glyph, { cell.width, cell.height }, origin);
    if (!mask) {
      return std::unexpected(mask.error());
    }
    cells.emplace(std::move(key), cell);
    for (unsigned row = 0; row < cell.height; ++row) {
      auto source = mask->Pixels().subspan(row * cell.width, cell.width);
      auto destination = page.Pixels().subspan((cell.y + row) * pageSize.x + cell.x, cell.width);
      std::ranges::transform(source, destination.begin(), [](Color pixel) {
        return pixel.a ? Color{ 255, 255, 255, pixel.a } : Color::Transparent;
      });
    }
    height = cell.y == top ? std::max(height, cell.height) : cell.height;
    left = cell.x + cell.width;
    top = cell.y;
    return cell;
  }
};

GlyphAtlas::GlyphAtlas(Size2u size, unsigned capacity) : data(std::make_unique<Data>(size, capacity)) {}
GlyphAtlas::GlyphAtlas(GlyphAtlas &&) noexcept = default;
GlyphAtlas &GlyphAtlas::operator=(GlyphAtlas &&) noexcept = default;
GlyphAtlas::~GlyphAtlas() = default;
std::size_t GlyphAtlas::GlyphCount() const {
  return data->cells.size();
}
const Image &GlyphAtlas::Page() const {
  return data->page;
}
void GlyphAtlas::Clear() {
  data->left = data->top = data->height = 0;
  data->cells.clear();
  std::ranges::fill(data->page.Pixels(), Color::Transparent);
}

std::expected<std::vector<GlyphPlacement>, Error> GlyphAtlas::Add(const TextLayout &layout) {
  std::vector<GlyphPlacement> placements;
  placements.reserve(layout.Glyphs().size());
  for (const auto &glyph : layout.Glyphs()) {
    if (glyph.ink.Empty()) {
      continue;
    }
    // A one-pixel transparent gutter also isolates adjacent atlas cells.
    const Vector2f origin{ 1 - std::floor(glyph.ink.x), 1 - std::floor(glyph.ink.y) };
    auto cell = data->Insert({ layout.engine, glyph.face, glyph.id }, *layout.engine, glyph, origin);
    if (!cell) {
      return std::unexpected(cell.error());
    }
    placements.push_back(
        { *cell, { std::round(glyph.position.x) - origin.x, std::round(glyph.position.y) - origin.y } });
  }
  return placements;
}
} // namespace dune

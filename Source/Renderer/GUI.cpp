#include "GUI.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <Dune/GUI.hpp>

namespace dune {
namespace {
constexpr std::size_t MaxPixels = 4u * 1024 * 1024;
constexpr std::size_t MaxLayouts = 512;

std::string_view Family(const GUIFont &font) {
  if (!font.family.empty()) {
    return font.family;
  }
#if defined(_WIN32)
  return "Segoe UI";
#elif defined(__APPLE__)
  return "Helvetica Neue";
#else
  return "Sans";
#endif
}

} // namespace

struct detail::GUIResources::Shaped final : GUITextLayout {
  TextLayout layout;
  float scale;
  Shaped(TextLayout layout, float scale) : layout(std::move(layout)), scale(scale) {}
  Size2f Size() const override {
    return { layout.Size().x / scale, layout.Size().y / scale };
  }
  GUICaret Hit(Point2f point) const override {
    auto dimensions = layout.Size();
    const auto pixel = point * scale;
    auto hit = layout
                   .HitTestUtf8({ std::clamp(pixel.x, 0.f, dimensions.x - .5f),
                                  std::clamp(pixel.y, 0.f, dimensions.y - .5f) })
                   .value_or(TextCaret{});
    return { hit.offset, hit.upstream };
  }
  Rectf Logical(Rectf bounds) const {
    return { bounds.x / scale, bounds.y / scale, bounds.width / scale, bounds.height / scale };
  }
  Rectf Caret(GUICaret position) const override {
    return Logical(layout.CaretBounds({ position.offset, position.upstream }).value_or(Rectf{}));
  }
  GUICaret Move(GUICaret position, bool right) const override {
    auto caret = layout.MoveCaret({ position.offset, position.upstream },
                                  right ? CaretDirection::Right : CaretDirection::Left);
    return caret ? GUICaret{ caret->offset, caret->upstream } : position;
  }
  std::vector<Rectf> Selection(std::size_t anchor, std::size_t caret) const override {
    auto rects = layout.SelectionRects(anchor, caret);
    if (!rects) {
      return {};
    }
    for (auto &rect : *rects) {
      rect = Logical(rect);
    }
    return std::move(*rects);
  }
};

namespace {
Rectu Scissor(Rectf r, float scale, Size2u size) {
  // Include pixel centers on the leading edge and exclude centers on the trailing edge.
  auto edge = [scale](float value, unsigned limit) {
    const double pixel = std::ceil(static_cast<double>(value) * scale - .5);
    return static_cast<unsigned>(std::clamp(pixel, 0., static_cast<double>(limit)));
  };
  const unsigned x = edge(r.x, size.x), y = edge(r.y, size.y);
  return { x, y, edge(r.x + r.width, size.x) - x, edge(r.y + r.height, size.y) - y };
}
} // namespace

std::expected<detail::GUIResources::Entry *, Error>
detail::GUIResources::Find(std::string_view text, const GUIFont &font, std::optional<Entry> &temporary) {
  if (font.family.size() > 4096 || text.size() > 1024 * 1024) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "GUI text exceeds layout limits" });
  }
  if (!(font.width >= 0 && font.width <= 1e7f && font.size > 0 && font.size <= 256 && font.scale > 0 &&
        font.scale <= 16)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid GUI font geometry" });
  }
  for (auto it = cache.begin(); it != cache.end(); ++it) {
    if (it->text == text && it->font == font) {
      cache.splice(cache.begin(), cache, it);
      return &cache.front();
    }
  }
  if (temporary && temporary->text == text && temporary->font == font) {
    return &*temporary;
  }
  auto shaped = LayoutText(text, { .fontName = Family(font),
                                   .pixelSize = font.size * font.scale,
                                   .width = static_cast<unsigned>(std::ceil(font.width * font.scale)) });
  if (!shaped) {
    return std::unexpected(shaped.error());
  }
  auto size = shaped->Size();
  const std::size_t cost = static_cast<std::size_t>(size.x) * size.y + text.size() * 4 + font.family.size();
  Entry entry{ std::string(text), font, std::make_shared<Shaped>(std::move(*shaped), font.scale), cost, {} };
  // Keep an oversized run only for this call, including any selection fragments sharing its texture.
  if (cost > MaxPixels) {
    return &temporary.emplace(std::move(entry));
  }
  while (!cache.empty() && (cache.size() >= MaxLayouts || pixels > MaxPixels - cost)) {
    pixels -= cache.back().cost;
    cache.pop_back();
  }
  cache.push_front(std::move(entry));
  pixels += cost;
  return &cache.front();
}

std::expected<void, Error> detail::GUIResources::Render(Renderer &renderer, const GUIFrame &frame) {
  const float scale = frame.scale;
  renderer.SetAntialiasing(true);
  renderer.PushTransform(Transform2D::Scaling({ scale, scale }));
  Rectu current{};
  std::optional<Entry> temporary;
  bool clipped = false;
  for (const auto &draw : frame.draws) {
    if (draw.clip.Empty()) {
      continue;
    }
    if (!std::isfinite(draw.clip.x) || !std::isfinite(draw.clip.y) || !std::isfinite(draw.clip.width) ||
        !std::isfinite(draw.clip.height)) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Nonfinite GUI clip" });
    }
    const Rectu clip = Scissor(draw.clip, scale, renderer.Size());
    if (clip.Empty()) {
      continue;
    }
    if (!clipped || clip != current) {
      if (clipped) {
        renderer.PopClip();
      }
      renderer.PushClip(clip);
      current = clip;
      clipped = true;
    }
    const auto &r = draw.bounds;
    const auto &points = draw.points;
    switch (draw.kind) {
    case GUIDrawKind::Rectangle:
      renderer.FillRect(r, draw.color, draw.radius);
      break;
    case GUIDrawKind::Ellipse:
      renderer.FillEllipse({ r.x + r.width * .5f, r.y + r.height * .5f }, { r.width * .5f, r.height * .5f },
                           draw.color);
      break;
    case GUIDrawKind::Line:
      renderer.DrawLine(points[0], points[1], draw.radius, draw.color);
      break;
    case GUIDrawKind::Bezier:
      renderer.DrawBezier(points[0], points[1], points[2], points[3], draw.radius, draw.color);
      break;
    case GUIDrawKind::Image: {
      auto found = images.find(draw.image);
      if (found == images.end()) {
        return std::unexpected(Error{ ErrorCode::InvalidArgument, "Unbound GUI image key" });
      }
      const auto size = found->second.Size();
      renderer.Draw({ .texture = found->second,
                      .position = { r.x, r.y },
                      .scale = { r.width / size.x, r.height / size.y },
                      .tint = draw.color,
                      .filter = TextureFilter::Linear });
      break;
    }
    case GUIDrawKind::Text: {
      if (draw.font.family.size() > 4096 || draw.text.size() > 1024 * 1024) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "GUI text exceeds layout limits" });
      }
      auto key = draw.font;
      key.scale = scale;
      auto found = Find(draw.text, key, temporary);
      if (!found) {
        return std::unexpected(found.error());
      }
      auto &entry = **found;
      if (!entry.texture) {
        auto raster = entry.shape->layout.Rasterize();
        if (!raster) {
          return std::unexpected(raster.error());
        }
        auto texture = renderer.CreateTexture(*raster);
        if (!texture) {
          return std::unexpected(texture.error());
        }
        entry.texture = std::move(*texture);
      }
      renderer.Draw({ .texture = *entry.texture,
                      .position = { std::round(r.x * scale) / scale, std::round(r.y * scale) / scale },
                      .scale = { 1 / scale, 1 / scale },
                      .tint = draw.color });
      break;
    }
    default:
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Unknown GUI primitive" });
    }
  }
  if (clipped) {
    renderer.PopClip();
  }
  renderer.PopTransform();
  return {};
}

std::expected<std::shared_ptr<const GUITextLayout>, Error> detail::GUIResources::Layout(std::string_view text,
                                                                                        const GUIFont &font) {
  std::optional<Entry> temporary;
  auto entry = Find(text, font, temporary);
  if (!entry) {
    return std::unexpected(entry.error());
  }
  return (*entry)->shape;
}

std::expected<void, Error> Renderer::DrawGUI(const GUIContext &context) {
  if (!context.completedScale) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "DrawGUI requires a completed GUI frame" });
  }
  return DrawGUI(GUIFrame{ .scale = context.completedScale, .draws = context.completedDraws });
}
} // namespace dune

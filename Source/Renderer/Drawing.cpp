#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

#include <Dune/Renderer.hpp>

namespace dune {
Transform2D Camera2D::View(Rectu viewport) const {
  if (viewport.Empty() || !(zoom > 0 && std::isfinite(zoom)) || !std::isfinite(rotation)) {
    throw std::invalid_argument("Invalid camera zoom, rotation or viewport");
  }

  const Vector2f midpoint{ static_cast<float>(viewport.x) + viewport.width * .5f,
                           static_cast<float>(viewport.y) + viewport.height * .5f };
  const auto transform = Transform2D::Translation(midpoint) * Transform2D::Scaling({ zoom, zoom }) *
                         Transform2D::Rotation(-rotation) * Transform2D::Translation(-center);
  if (!transform.Inverse()) {
    throw std::invalid_argument("Non-invertible camera transform");
  }
  return transform;
}

Vector2f Camera2D::ScreenToWorld(Vector2f pixel, Rectu viewport) const {
  return View(viewport).Inverse()->TransformPoint(pixel);
}

Vector2f Camera2D::WorldToScreen(Vector2f world, Rectu viewport) const {
  return View(viewport).TransformPoint(world);
}

SpriteAnimation::SpriteAnimation(std::vector<SpriteFrame> frames) : frames(std::move(frames)) {
  if (this->frames.empty()) {
    throw std::invalid_argument("At least one sprite frame is required");
  }

  // Store exclusive end times, keeping seeking independent of frame rate.
  std::chrono::microseconds total{};
  for (auto &frame : this->frames) {
    if (frame.region.Empty() || frame.duration.count() <= 0 || frame.duration > total.max() - total) {
      throw std::invalid_argument("Invalid sprite frame or duration overflow");
    }
    total += frame.duration;
    frame.duration = total;
  }
}

std::chrono::microseconds SpriteAnimation::Duration() const noexcept {
  return frames.empty() ? std::chrono::microseconds{} : frames.back().duration;
}

Rectu SpriteAnimation::RegionAt(std::chrono::microseconds elapsed, bool loop) const {
  if (frames.empty()) {
    throw std::logic_error("Cannot sample a moved-from animation");
  }
  if (loop) {
    elapsed %= Duration();
    if (elapsed.count() < 0) {
      elapsed += Duration();
    }
  } else if (elapsed >= Duration()) {
    return frames.back().region;
  }

  const auto next = std::ranges::upper_bound(frames, elapsed, {}, &SpriteFrame::duration);
  return next->region;
}

namespace {
void ValidatePoint(Vector2f point) {
  if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
    throw std::invalid_argument("Path coordinates must be finite");
  }
}

void ValidateSegments(unsigned count) {
  if (count == 0 || count > 4096) {
    throw std::invalid_argument("Expected between 1 and 4096 segments");
  }
}

Vector2f CubicPoint(Vector2f start, Vector2f a, Vector2f b, Vector2f end, float t) {
  const float u = 1 - t;
  return start * (u * u * u) + a * (3 * u * u * t) + b * (3 * u * t * t) + end * (t * t * t);
}
} // namespace

Path::Path(Vector2f start) {
  LineTo(start);
}

Path &Path::LineTo(Vector2f end) {
  ValidatePoint(end);
  points.push_back(end);
  return *this;
}

Path &Path::CubicTo(Vector2f first, Vector2f second, Vector2f end, unsigned segments) {
  if (points.empty()) {
    throw std::logic_error("Expected a starting point");
  }
  ValidateSegments(segments);
  ValidatePoint(first);
  ValidatePoint(second);
  ValidatePoint(end);
  const auto start = points.back();
  for (unsigned i = 1; i <= segments; ++i) {
    LineTo(CubicPoint(start, first, second, end, static_cast<float>(i) / static_cast<float>(segments)));
  }
  return *this;
}

Path &Path::Arc(Vector2f center, float radius, float start, float sweep, unsigned segments) {
  ValidateSegments(segments);
  ValidatePoint(center);
  if (!(radius > 0) || !std::isfinite(radius) || !std::isfinite(start) || !std::isfinite(start + sweep)) {
    throw std::invalid_argument("Expected a finite arc and positive radius");
  }
  for (unsigned i = 0; i <= segments; ++i) {
    const float t = static_cast<float>(i) / static_cast<float>(segments);
    const float angle = start + sweep * t;
    const auto point = center + radius * Vector2f{ std::cos(angle), std::sin(angle) };
    if (points.empty() || point != points.back()) {
      LineTo(point);
    }
  }
  return *this;
}

std::span<const Vector2f> Path::Points() const noexcept {
  return points;
}

void Renderer::DrawBezier(Vector2f start, Vector2f first, Vector2f second, Vector2f end, float width,
                          const Paint &paint, unsigned segments) {
  ValidateSegments(segments);
  auto previous = start;
  for (unsigned i = 1; i <= segments; ++i) {
    const auto point =
        CubicPoint(start, first, second, end, static_cast<float>(i) / static_cast<float>(segments));
    DrawLine(previous, point, width, paint);
    previous = point;
  }
}

void Renderer::FillTriangles(std::span<const Vector2f> vertices, std::span<const unsigned> indices,
                             const Paint &paint) {
  if (indices.empty() || indices.size() % 3 != 0 ||
      std::ranges::any_of(indices, [&](unsigned index) { return index >= vertices.size(); })) {
    throw std::invalid_argument("Invalid triangle indices");
  }

  for (std::size_t i = 0; i < indices.size(); i += 3) {
    FillTriangle(vertices[indices[i]], vertices[indices[i + 1]], vertices[indices[i + 2]], paint);
  }
}

void Renderer::FillTriangles(std::span<const Vector2f> vertices, const Paint &paint) {
  if (vertices.empty() || vertices.size() % 3 != 0) {
    throw std::invalid_argument("Expected complete triangles");
  }
  for (std::size_t i = 0; i < vertices.size(); i += 3) {
    FillTriangle(vertices[i], vertices[i + 1], vertices[i + 2], paint);
  }
}

void Renderer::DrawNineSlice(const Texture &texture, Rectu source, SliceInsets insets, Rectf destination,
                             Color tint, TextureFilter filter) {
  if (filter != TextureFilter::Nearest && filter != TextureFilter::Linear) {
    throw std::invalid_argument("Nine-slice panels require nearest or linear filtering");
  }
  const Rectu full{ 0, 0, texture.Size().x, texture.Size().y };
  if (Intersection(source, full) != source || insets.left >= source.width || insets.top >= source.height ||
      insets.right >= source.width - insets.left || insets.bottom >= source.height - insets.top ||
      !(destination.width > insets.left + insets.right && destination.height > insets.top + insets.bottom)) {
    throw std::invalid_argument("Invalid nine-slice rectangle or insets");
  }

  const std::array x{ source.x, source.x + insets.left, source.x + source.width - insets.right,
                      source.x + source.width };
  const std::array y{ source.y, source.y + insets.top, source.y + source.height - insets.bottom,
                      source.y + source.height };
  const std::array u{ destination.x, destination.x + insets.left,
                      destination.x + destination.width - insets.right, destination.x + destination.width };
  const std::array v{ destination.y, destination.y + insets.top,
                      destination.y + destination.height - insets.bottom,
                      destination.y + destination.height };

  for (unsigned row = 0; row < 3; ++row) {
    for (unsigned column = 0; column < 3; ++column) {
      Rectu region{ x[column], y[row], x[column + 1] - x[column], y[row + 1] - y[row] };
      if (region.Empty()) {
        continue;
      }
      Draw(Sprite{
          .texture = texture,
          .source = region,
          .position = { u[column], v[row] },
          .scale = { (u[column + 1] - u[column]) / region.width, (v[row + 1] - v[row]) / region.height },
          .tint = tint,
          .filter = filter });
    }
  }
}
} // namespace dune

#include "Internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace dune::detail {
namespace {
Vector4f Premultiply(Vector4f color) {
  return { color.x * color.w, color.y * color.w, color.z * color.w, color.w };
}

Vector4f Load(Color color) {
  return { color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f };
}

Vector4f ToStraight(Vector4f color) {
  if (color.w <= 0) {
    return {};
  }
  return { color.x / color.w, color.y / color.w, color.z / color.w, color.w };
}

float BlendChannel(float source, float destination, BlendMode mode) {
  switch (mode) {
  case BlendMode::Multiply:
    return source * destination;
  case BlendMode::Screen:
    return source + destination - source * destination;
  case BlendMode::Overlay:
    return destination <= .5f ? 2 * source * destination : 1 - 2 * (1 - source) * (1 - destination);
  case BlendMode::Darken:
    return std::min(source, destination);
  case BlendMode::Lighten:
    return std::max(source, destination);
  case BlendMode::Difference:
    return std::abs(source - destination);
  case BlendMode::Exclusion:
    return source + destination - 2 * source * destination;
  default:
    return source;
  }
}

Color Store(Vector4f color) {
  return { ToByte(color.x), ToByte(color.y), ToByte(color.z), ToByte(color.w) };
}

Color Blend(Vector4f source, Color destination, BlendMode mode, float coverage, bool associated) {
  const auto store = [=](Vector4f value) { return Store(associated ? Premultiply(value) : value); };
  if (mode == BlendMode::DestinationIn || mode == BlendMode::DestinationOut) {
    // Uncovered samples keep the destination, even for an opaque inward mask.
    const float erase = mode == BlendMode::DestinationIn ? 1 - source.w : source.w;
    if (erase <= 0) {
      return destination;
    }
    if (associated) {
      return Store(Load(destination) * (1 - coverage * erase));
    }
    destination.a = ToByte((destination.a / 255.f) * (1 - coverage * erase));
    return destination.a ? destination : Color::Transparent;
  }

  source.w *= coverage;
  if (mode == BlendMode::Replace || (mode == BlendMode::SourceOver && source.w >= 1)) {
    return store(source);
  }
  if (source.w <= 0) {
    return destination;
  }
  const auto backdrop = associated ? ToStraight(Load(destination)) : Load(destination);
  if (mode == BlendMode::Add) {
    auto sum = Premultiply(source) + Premultiply(backdrop);
    sum.w = std::min(sum.w, 1.f);
    return store(ToStraight(sum));
  }
  if (mode == BlendMode::DestinationOver) {
    return store(ToStraight(Premultiply(backdrop) + Premultiply(source) * (1 - backdrop.w)));
  }
  if (mode != BlendMode::SourceOver) {
    // Only the overlap uses the blend function. Hidden RGB under zero
    // destination alpha must never tint the source.
    const auto overlap = [&](float s, float d) {
      return s * (1 - backdrop.w) + BlendChannel(s, d, mode) * backdrop.w;
    };
    source.x = overlap(source.x, backdrop.x);
    source.y = overlap(source.y, backdrop.y);
    source.z = overlap(source.z, backdrop.z);
  }
  return store(ToStraight(Premultiply(source) + Premultiply(backdrop) * (1 - source.w)));
}

Vector2f ToLocal(const DrawCommand &command, Vector2f pixel) {
  const auto m = command.matrix;
  return { m.x * pixel.x + m.z * pixel.y + command.offset.x,
           m.y * pixel.x + m.w * pixel.y + command.offset.y };
}

bool InsidePolygon(std::span<const Vector2f> vertices, Vector2f point) {
  // Half-open vertical tests count shared vertices exactly once.
  bool inside = false;
  auto previous = vertices.back();
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    const auto current = vertices[i];
    if (current.x == ContourHeader) {
      previous = vertices[i + static_cast<unsigned>(current.y)];
      continue;
    }
    if ((current.y > point.y) != (previous.y > point.y)) {
      // Center the edge test at the sample. This preserves the nearby
      // endpoint's precision and uses the same products in either winding.
      const float left = (point.x - current.x) * (previous.y - point.y);
      const float right = (point.y - current.y) * (previous.x - point.x);
      if (previous.y > current.y ? left < right : left > right) {
        inside = !inside;
      }
    }
    previous = current;
  }
  return inside;
}

bool Contains(const DrawCommand &command, Vector2f point, std::span<const Vector2f> vertices) {
  const auto g = command.geometry;
  const Vector2f origin{ g.x, g.y };
  const auto delta = point - origin;
  switch (command.shape) {
  case Shape::Rectangle: {
    if (!(delta.x >= 0 && delta.y >= 0 && delta.x < g.z && delta.y < g.w)) {
      return false;
    }
    if (command.radius == 0) {
      return true;
    }

    const float x = std::max(0.f, command.radius - std::min(delta.x, g.z - delta.x));
    const float y = std::max(0.f, command.radius - std::min(delta.y, g.w - delta.y));
    return x * x + y * y <= command.radius * command.radius;
  }
  case Shape::Ellipse: {
    const auto x = delta.x / g.z;
    const auto y = delta.y / g.w;
    return x * x + y * y <= 1;
  }
  case Shape::Segment: {
    const Vector2f end{ g.z, g.w };
    const auto axis = end - origin;
    if (Dot(delta, axis) <= 0) {
      return Dot(delta, delta) <= command.radius * command.radius;
    }
    const auto tail = point - end;
    if (Dot(tail, axis) >= 0) {
      return Dot(tail, tail) <= command.radius * command.radius;
    }
    const auto line = command.sampling;
    return std::abs(Dot(point, Vector2f{ line.x, line.y }) + line.z) <= command.radius;
  }
  case Shape::Polygon:
    return InsidePolygon(vertices, point);
  case Shape::Stroke: {
    std::size_t i = 0;
    while (i < vertices.size()) {
      const auto low = vertices[i], high = vertices[i + 1], node = vertices[i + 2];
      const auto end = static_cast<std::size_t>(node.x);
      if (point.x < low.x || point.y < low.y || point.x > high.x || point.y > high.y) {
        i = end;
        continue;
      }
      i += 3;
      if (node.y == 0) {
        continue;
      }
      for (; i < end; i += 4) {
        const auto a = vertices[i], b = vertices[i + 1], c = vertices[i + 2], d = vertices[i + 3];
        if (a == c) {
          const auto displacement = point - a;
          if (Dot(displacement, displacement) <= command.radius * command.radius &&
              Dot(displacement, b) >= 0 && Dot(displacement, d) >= 0) {
            return true;
          }
        } else if (Cross(b - a, point - a) >= 0 && Cross(c - b, point - b) >= 0 &&
                   Cross(d - c, point - c) >= 0 && Cross(a - d, point - d) >= 0) {
          return true;
        }
      }
    }
    return false;
  }
  case Shape::Sprite:
    return point.x >= 0 && point.y >= 0 && point.x < g.z && point.y < g.w;
  }
  return false;
}

Vector4f Mix(Vector4f a, Vector4f b, float t) {
  return a + (b - a) * t;
}

int Address(int coordinate, int extent, TextureAddress mode) {
  if (mode == TextureAddress::Clamp) {
    return std::clamp(coordinate, 0, extent - 1);
  }
  const int period = mode == TextureAddress::Repeat ? extent : 2 * extent;
  int index = coordinate % period;
  if (index < 0) {
    index += period;
  }
  return index < extent ? index : period - index - 1;
}

// Linear samples stay premultiplied until both mip levels have been combined.
Vector4f Sample(const DrawCommand &command, Vector2f point, const Image &image) {
  const auto g = command.geometry;
  int width = static_cast<int>(g.z), height = static_cast<int>(g.w);
  if (command.flags & 4) {
    width = static_cast<int>(image.Size().x);
    height = static_cast<int>(image.Size().y);
    point.x *= static_cast<float>(width) / g.z;
    point.y *= static_cast<float>(height) / g.w;
  }
  const auto fetch = [&](int x, int y) {
    x = Address(x, width, command.addressX) + static_cast<int>(g.x);
    y = Address(y, height, command.addressY) + static_cast<int>(g.y);
    const auto value =
        Load(image.Pixels()[static_cast<unsigned>(y) * image.Size().x + static_cast<unsigned>(x)]);
    if (command.flags & 1) {
      return (command.flags & 16) ? value : Premultiply(value);
    }
    return (command.flags & 16) ? ToStraight(value) : value;
  };
  if (!(command.flags & 1)) {
    return fetch(static_cast<int>(std::floor(point.x)), static_cast<int>(std::floor(point.y)));
  }

  const float x = point.x - 0.5f, y = point.y - 0.5f;
  const int left = static_cast<int>(std::floor(x)), top = static_cast<int>(std::floor(y));
  const auto row = [&](int at) {
    return Mix(fetch(left, at), fetch(left + 1, at), x - static_cast<float>(left));
  };
  return Mix(row(top), row(top + 1), y - static_cast<float>(top));
}

Vector4f ShadePixel(const DrawCommand &command, Vector2f point, const Image *source, const Image *next) {
  if (source) {
    const auto uv = command.sampling;
    // Match Metal's single rounding at repeat seams, including negative offsets.
    const Vector2f coord{ std::fma(point.x, uv.z, uv.x), std::fma(point.y, uv.w, uv.y) };
    const auto fetch = [&](Vector2f position) {
      auto value = Sample(command, position, *source);
      return next ? Mix(value, Sample(command, position, *next), command.mipFraction) : value;
    };
    Vector4f sample{};
    if (command.flags & 8) {
      const Vector2f step{ command.gradient.x, command.gradient.y };
      const auto count = static_cast<unsigned>(command.gradient.z);
      for (unsigned i = 0; i < count; ++i) {
        sample += fetch(coord + step * (static_cast<float>(i) - (count - 1) * .5f));
      }
      sample = sample / static_cast<float>(count);
    } else {
      sample = fetch(coord);
    }
    if (command.flags & 1) {
      sample = ToStraight(sample);
    }
    return { sample.x * command.start.x, sample.y * command.start.y, sample.z * command.start.z,
             sample.w * command.start.w };
  }
  if (command.shade == Shade::Solid) {
    return command.start;
  }

  const auto g = command.gradient;
  const auto delta = point - Vector2f{ g.x, g.y };
  const float t =
      command.shade == Shade::Radial ? std::sqrt(Dot(delta, delta)) / g.z : Dot(delta, Vector2f{ g.z, g.w });
  return Mix(command.start, command.end, std::clamp(t, 0.f, 1.f));
}

bool InsideClips(const DrawCommand &command, Vector2f pixel, std::span<const Vector2f> clips) {
  unsigned start{};
  for (auto end : command.clipEnds) {
    if (!end) {
      break;
    }
    if (!InsidePolygon(clips.subspan(start, end - start), pixel)) {
      return false;
    }
    start = end;
  }
  return true;
}

float Coverage(const DrawCommand &command, Vector2f pixel, Vector2f local, std::span<const Vector2f> vertices,
               std::span<const Vector2f> clips) {
  if (!(command.flags & 2)) {
    return InsideClips(command, pixel, clips) && Contains(command, local, vertices) ? 1.f : 0.f;
  }

  constexpr std::array offsets{ Vector2f{ -.25f, -.25f }, Vector2f{ .25f, -.25f }, Vector2f{ -.25f, .25f },
                                Vector2f{ .25f, .25f } };
  float coverage = 0;
  for (auto offset : offsets) {
    if (InsideClips(command, pixel + offset, clips) &&
        Contains(command, ToLocal(command, pixel + offset), vertices)) {
      coverage += .25f;
    }
  }
  return coverage;
}
} // namespace

Image Downsample(const Image &source, bool associated) {
  const auto size = source.Size();
  const auto area = source.Pixels().size();
  constexpr auto limit = RendererCapabilities{}.maxTextureDimension;
  if (!area || size.x > limit || size.y > limit) {
    throw std::invalid_argument("Invalid mipmap source dimensions");
  }
  const Size2u lower{ std::max(1u, size.x / 2), std::max(1u, size.y / 2) };
  Image result{ lower };
  // Work in integer units of 1/lower.x by 1/lower.y input pixels so odd
  // dimensions share boundary texels proportionally. Every box has equal area.
  for (unsigned y = 0; y < lower.y; ++y) {
    const unsigned top = y * size.y, bottom = top + size.y;
    for (unsigned x = 0; x < lower.x; ++x) {
      const unsigned left = x * size.x, right = left + size.x;
      std::uint64_t red{}, green{}, blue{}, alpha{};
      for (unsigned row = top / lower.y; row * lower.y < bottom; ++row) {
        const unsigned h = std::min(bottom, (row + 1) * lower.y) - std::max(top, row * lower.y);
        for (unsigned column = left / lower.x; column * lower.x < right; ++column) {
          const unsigned w = std::min(right, (column + 1) * lower.x) - std::max(left, column * lower.x);
          const auto pixel = source.Pixels()[row * size.x + column];
          const auto sampleArea = static_cast<std::uint64_t>(w) * h;
          const auto weight = associated ? sampleArea : sampleArea * pixel.a;
          alpha += sampleArea * pixel.a;
          red += weight * pixel.r;
          green += weight * pixel.g;
          blue += weight * pixel.b;
        }
      }
      const auto a = static_cast<std::uint8_t>((alpha + area / 2) / area);
      if (a) {
        const auto divisor = associated ? area : alpha;
        const auto channel = [divisor](std::uint64_t value) {
          return static_cast<std::uint8_t>((value + divisor / 2) / divisor);
        };
        result.Pixels()[y * lower.x + x] = { channel(red), channel(green), channel(blue), a };
      }
    }
  }
  return result;
}

void Rasterize(Image &target, const DrawCommand &command, std::span<const Vector2f> vertices,
               const Image *source, const Image *next, std::span<const Vector2f> clipVertices,
               std::span<const Image *const> masks) {
  const auto region = command.region;
  for (unsigned y = region.y; y < region.y + region.height; ++y) {
    auto row = target.Pixels().subspan(y * target.Size().x, target.Size().x);
    for (unsigned x = region.x; x < region.x + region.width; ++x) {
      const Vector2f pixel{ static_cast<float>(x) + .5f, static_cast<float>(y) + .5f };
      const auto local = ToLocal(command, pixel);
      float coverage = Coverage(command, pixel, local, vertices, clipVertices);
      for (auto *mask : masks) {
        coverage *= mask->Pixels()[y * target.Size().x + x].a / 255.f;
      }
      if (coverage > 0) {
        auto color = ShadePixel(command, local, source, next);
        row[x] = Blend(color, row[x], command.blend, coverage, (command.flags & 16) != 0);
      }
    }
  }
}
} // namespace dune::detail

#include "Internal.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace dune::detail {
namespace {
Vector2d Wide(Vector2f point) {
  return { point.x, point.y };
}

Vector2d Normal(Vector2d direction) {
  return { -direction.y, direction.x };
}

void ValidateStroke(std::span<const Vector2f> points, const StrokeStyle &style,
                    const RendererCapabilities &limits) {
  if (points.size() < 2 || points.size() > limits.maxStrokePoints) {
    throw std::invalid_argument("Invalid stroke vertex count");
  }
  if (!(style.width * .5f > 0 && style.width <= 1.e15f) ||
      !(style.miterLimit >= 1 && std::isfinite(style.miterLimit)) || !std::isfinite(style.dashOffset)) {
    throw std::invalid_argument("Invalid stroke width, miter limit or dash offset");
  }
  if ((style.cap != StrokeCap::Butt && style.cap != StrokeCap::Round && style.cap != StrokeCap::Square) ||
      (style.join != StrokeJoin::Miter && style.join != StrokeJoin::Round &&
       style.join != StrokeJoin::Bevel)) {
    throw std::invalid_argument("Unknown stroke cap or join");
  }
  if (style.dashes.size() > limits.maxDashLengths || style.dashes.size() % 2 != 0) {
    throw std::invalid_argument("Expected dash lengths in on/off pairs");
  }

  std::size_t edges{};
  auto previous = points.front();
  for (auto point : points) {
    if (!(std::abs(point.x) <= 1.e15f && std::abs(point.y) <= 1.e15f)) {
      throw std::invalid_argument("Non-finite or excessive stroke coordinate");
    }
    edges += point != previous;
    previous = point;
  }
  if (style.closed && previous != points.front()) {
    ++edges;
  }
  if (edges < (style.closed ? 3u : 1u)) {
    throw std::invalid_argument("Too few distinct stroke vertices");
  }
}

// Carry dash phase across corners. Keep lengths in double even though the
// resulting geometry is single precision, so short dashes on long edges advance.
class DashPattern {
public:
  explicit DashPattern(const StrokeStyle &style) : lengths(style.dashes) {
    if (lengths.empty()) {
      return;
    }
    double period{};
    for (auto length : lengths) {
      if (!(length > 0 && std::isfinite(length))) {
        throw std::invalid_argument("Dash lengths must be positive and finite");
      }
      period += length;
    }
    double phase = std::fmod(style.dashOffset, period);
    if (phase < 0) {
      phase += period;
    }
    while (index + 1 < lengths.size() && phase >= lengths[index]) {
      phase -= lengths[index++];
    }
    remaining = lengths[index] - phase;
    if (remaining <= 0) {
      Advance();
    }
    startsPainted = index % 2 == 0;
  }

  bool Wraps() const {
    return startsPainted && connected;
  }

  void Append(Vector2d start, Vector2d end, std::vector<StrokeGeometry::Segment> &segments, unsigned limit) {
    if (start == end) {
      return;
    }
    const auto delta = end - start;
    const auto length = std::hypot(delta.x, delta.y);
    const auto direction = delta / length;
    double position{};
    while (position < length) {
      const auto step = lengths.empty() ? length : std::min(length - position, remaining);
      const auto next = step >= length - position ? length : position + step;
      if (next <= position) {
        throw std::invalid_argument("Dash length below stroke precision");
      }
      const bool visible = index % 2 == 0;
      if (visible) {
        if (segments.size() == limit) {
          throw std::invalid_argument("Too many stroke segments");
        }
        // Keep shared endpoints identical, including the closing vertex.
        const auto from = position == 0 ? start : start + direction * position;
        const auto to = next == length ? end : start + direction * next;
        segments.push_back({ from, to, direction, connected });
      }
      connected = visible;
      position = next;
      if (!lengths.empty()) {
        remaining -= step;
        if (remaining <= 0) {
          Advance();
        }
      }
    }
  }

private:
  void Advance() {
    index = (index + 1) % lengths.size();
    remaining = lengths[index];
  }

  std::span<const float> lengths;
  std::size_t index{};
  double remaining{};
  bool startsPainted = true;
  bool connected{};
};

class Outline {
public:
  Outline(std::vector<Vector2f> &vertices, double radius) : vertices(vertices), radius(radius) {}

  // Split contiguous runs of the path in half. Store nodes in preorder so a
  // CPU or GPU sample can skip a whole subtree without a traversal stack.
  void Build(std::span<const StrokeGeometry::Segment> segments, const StrokeStyle &style, std::size_t begin,
             std::size_t end) {
    const auto header = vertices.size();
    vertices.resize(header + 3);
    const bool leaf = end - begin <= 4;
    if (leaf) {
      auto previous = segments[begin ? begin - 1 : segments.size() - 1].direction;
      for (auto i = begin; i < end; ++i) {
        const auto &segment = segments[i];
        const auto &next = segments[(i + 1) % segments.size()];
        AddSegment(segment, !segment.connected, !next.connected, style.cap);
        if (segment.connected) {
          Join(segment.start, previous, segment.direction, style);
        }
        previous = segment.direction;
      }
    } else {
      const auto mid = begin + (end - begin) / 2;
      Outline left{ vertices, radius }, right{ vertices, radius };
      left.Build(segments, style, begin, mid);
      right.Build(segments, style, mid, end);
      low = { std::min(left.low.x, right.low.x), std::min(left.low.y, right.low.y) };
      high = { std::max(left.high.x, right.high.x), std::max(left.high.y, right.high.y) };
    }
    vertices[header] = low;
    vertices[header + 1] = high;
    vertices[header + 2] = { static_cast<float>(vertices.size()), leaf ? 1.f : 0.f };
  }

  GeometryBounds Bounds() const {
    return { low, high };
  }

private:
  void AddSegment(const StrokeGeometry::Segment &segment, bool startCap, bool endCap, StrokeCap cap) {
    auto from = segment.start, to = segment.end;
    if (cap == StrokeCap::Square) {
      if (startCap) {
        from -= segment.direction * radius;
      }
      if (endCap) {
        to += segment.direction * radius;
      }
    } else if (cap == StrokeCap::Round) {
      if (startCap) {
        Sector(from, -segment.direction, -segment.direction);
      }
      if (endCap) {
        Sector(to, segment.direction, segment.direction);
      }
    }
    const auto side = Normal(segment.direction) * radius;
    Quad(from - side, to - side, to + side, from + side);
  }

  void Join(Vector2d center, Vector2d incoming, Vector2d outgoing, const StrokeStyle &style) {
    if (style.join == StrokeJoin::Round) {
      if (incoming != outgoing) {
        Sector(center, incoming, -outgoing);
      }
      return;
    }
    // The segment rectangles already cover the inside of a turn. Order the
    // outside normals so either turn direction produces positive winding.
    const auto turn = Cross(incoming, outgoing);
    if (turn == 0) {
      return;
    }
    const auto first = turn > 0 ? -Normal(incoming) : Normal(outgoing);
    const auto second = turn > 0 ? -Normal(outgoing) : Normal(incoming);
    const auto a = center + first * radius;
    const auto b = center + second * radius;
    const auto sum = first + second;
    const auto squared = Dot(sum, sum);
    // Miter length in half-widths is 2 / |first + second|.
    if (style.join == StrokeJoin::Miter && squared > 0 && 2 <= style.miterLimit * std::sqrt(squared)) {
      Quad(center, a, center + sum * (2 * radius / squared), b);
    } else {
      Quad(center, a, b, b);
    }
  }

  Vector2f Include(Vector2d point) {
    if (!(std::abs(point.x) <= 1.e15 && std::abs(point.y) <= 1.e15)) {
      throw std::invalid_argument("Excessive stroke extent");
    }
    const Vector2f value{ static_cast<float>(point.x), static_cast<float>(point.y) };
    low = { std::min(low.x, value.x), std::min(low.y, value.y) };
    high = { std::max(high.x, value.x), std::max(high.y, value.y) };
    return value;
  }

  // Restrict round ends to the outside of their segment. A whole disk can
  // protrude past an adjacent butt cap when the segment is shorter than the radius.
  void Sector(Vector2d center, Vector2d first, Vector2d second) {
    const Vector2d extent{ radius, radius };
    Include(center - extent);
    Include(center + extent);
    const auto origin = Include(center);
    const Vector2f a{ static_cast<float>(first.x), static_cast<float>(first.y) };
    const Vector2f b{ static_cast<float>(second.x), static_cast<float>(second.y) };
    vertices.insert(vertices.end(), { origin, a, origin, b });
  }

  void Quad(Vector2d a, Vector2d b, Vector2d c, Vector2d d) {
    const auto first = Include(a), second = Include(b), third = Include(c), fourth = Include(d);
    // A collapsed piece must never pass all half-plane tests by accident.
    if (Cross(second - first, third - first) + Cross(third - first, fourth - first) > 0) {
      vertices.insert(vertices.end(), { first, second, third, fourth });
    }
  }

  std::vector<Vector2f> &vertices;
  double radius;
  Vector2f low{ 1.e15f, 1.e15f };
  Vector2f high{ -1.e15f, -1.e15f };
};
} // namespace

GeometryBounds StrokeGeometry::Build(std::span<const Vector2f> points, const StrokeStyle &style,
                                     const RendererCapabilities &limits) {
  ValidateStroke(points, style, limits);
  DashPattern pattern{ style };
  segments.clear();
  vertices.clear();
  for (std::size_t i = 1; i < points.size(); ++i) {
    pattern.Append(Wide(points[i - 1]), Wide(points[i]), segments, limits.maxStrokeSegments);
  }
  if (style.closed) {
    pattern.Append(Wide(points.back()), Wide(points.front()), segments, limits.maxStrokeSegments);
  }
  if (segments.empty()) {
    return {};
  }

  segments.front().connected = style.closed && pattern.Wraps();
  Outline outline{ vertices, style.width * .5 };
  outline.Build(segments, style, 0, segments.size());
  return outline.Bounds();
}
} // namespace dune::detail

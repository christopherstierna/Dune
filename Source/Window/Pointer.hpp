#pragma once

#include <algorithm>
#include <cmath>

#include <Dune/Window.hpp>

namespace dune::detail {
// Clamp absolute system positions only when outside the half-open client area.
// Backing scale affects the last reachable point, never the displacement.
inline Point2<double> ConfinedPoint(Point2<double> point, Size2<double> size, double scale) {
  const auto last = [scale](double extent) { return std::max(0., extent - 1. / std::max(1., scale)); };
  if (point.x < 0 || point.x >= size.x) {
    point.x = point.x < 0 ? 0 : last(size.x);
  }
  if (point.y < 0 || point.y >= size.y) {
    point.y = point.y < 0 ? 0 : last(size.y);
  }
  return point;
}

// AppKit has a native title drag, but no public start-resize operation.
// Work from the initial screen-space rectangle, keeping the opposite edge fixed.
inline Rect<double> ResizeFrame(Rect<double> frame, HitTest edge, Vector2<double> delta,
                                Size2<double> minimum, Size2<double> maximum, Size2<double> aspect) {
  const bool left =
      edge == HitTest::ResizeLeft || edge == HitTest::ResizeTopLeft || edge == HitTest::ResizeBottomLeft;
  const bool top =
      edge == HitTest::ResizeTop || edge == HitTest::ResizeTopLeft || edge == HitTest::ResizeTopRight;
  const bool horizontal = edge != HitTest::ResizeTop && edge != HitTest::ResizeBottom;
  const bool vertical = edge != HitTest::ResizeLeft && edge != HitTest::ResizeRight;
  const auto old = frame;
  if (horizontal) {
    frame.width += left ? -delta.x : delta.x;
  }
  if (vertical) {
    frame.height += top ? -delta.y : delta.y;
  }
  minimum.x = std::max(1., minimum.x);
  minimum.y = std::max(1., minimum.y);
  maximum.x = std::max(minimum.x, std::min(32767., maximum.x));
  maximum.y = std::max(minimum.y, std::min(32767., maximum.y));
  frame.width = std::clamp(frame.width, minimum.x, maximum.x);
  frame.height = std::clamp(frame.height, minimum.y, maximum.y);
  if (aspect.x > 0 && aspect.y > 0) {
    const double ratio = aspect.x / aspect.y;
    const auto low = std::max(minimum.y, minimum.x / ratio);
    const auto high = std::min(maximum.y, maximum.x / ratio);
    if (low <= high) {
      const auto useWidth = horizontal && (!vertical || std::abs(delta.x) >= std::abs(delta.y) * ratio);
      frame.height = std::clamp(useWidth ? frame.width / ratio : frame.height, low, high);
      frame.width = frame.height * ratio;
    }
  }
  if (left) {
    frame.x += old.width - frame.width;
  }
  if (top) {
    frame.y += old.height - frame.height;
  }
  return frame;
}
} // namespace dune::detail

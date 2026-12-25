#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

#include <Dune/Window.hpp>

namespace dune::detail {
inline bool ValidDesktop(Recti area) {
  constexpr int limit = std::numeric_limits<int>::max();
  return !area.Empty() && area.x <= limit - (area.width - 1) && area.y <= limit - (area.height - 1);
}

// Use the largest intersection. If a window wandered entirely off screen,
// fall back to the primary output, then the first output.
inline const Monitor *FindMonitor(std::span<const Monitor> monitors, Recti frame) {
  const Monitor *best{};
  std::int64_t largest{};
  for (const auto &monitor : monitors) {
    if (!ValidDesktop(monitor.bounds)) {
      continue;
    }
    const auto overlap = Intersection(frame, monitor.bounds);
    const auto area = overlap ? std::int64_t{ overlap->width } * overlap->height : 0;
    if (!best || area > largest || (area == largest && monitor.primary)) {
      best = &monitor;
      largest = area;
    }
  }
  return best;
}

// Preserve the relative desktop position across mode and scale changes.
// Keep the top-left reachable even if the frame is larger than the monitor.
inline Point2i FitOrigin(Recti bounds, Recti frame, const WindowPlacement *saved = nullptr) {
  const auto fit = [](int start, int span, int extent, double fraction) {
    const auto offset =
        std::clamp(std::round(fraction * span), 0., double(std::max(0, span - std::max(1, extent))));
    return start + static_cast<int>(offset);
  };
  if (!saved) {
    return { bounds.x + std::max(0, bounds.width - frame.width) / 2,
             bounds.y + std::max(0, bounds.height - frame.height) / 2 };
  }
  return { fit(bounds.x, bounds.width, frame.width,
               (double(saved->position.x) - saved->bounds.x) / saved->bounds.width),
           fit(bounds.y, bounds.height, frame.height,
               (double(saved->position.y) - saved->bounds.y) / saved->bounds.height) };
}
} // namespace dune::detail

#pragma once

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Dune/Window.hpp>

namespace dune::detail {
// Accumulate an output's properties in any order. Keep the last complete
// snapshot visible until the compositor signals the end of the next batch.
class WaylandOutput {
public:
  explicit WaylandOutput(std::string_view fallback) {
    Name(fallback);
  }

  void Name(std::string_view name) {
    if (name.size() > 4096) {
      throw std::length_error("Wayland output name exceeds 4096 bytes");
    }
    if (!name.empty()) {
      label = name;
    }
  }

  void Geometry(Point2i position, bool rotated) {
    origin = position;
    swapAxes = rotated;
  }

  void Scale(int value) {
    if (value <= 0 || value > 32767) {
      throw std::runtime_error("Invalid Wayland output scale");
    }
    scale = static_cast<unsigned>(value);
  }

  void Mode(Size2i size, int milliHertz, bool current) {
    if (size.x <= 0 || size.y <= 0) {
      throw std::runtime_error("Invalid Wayland output mode");
    }
    const DisplayMode mode{ { static_cast<unsigned>(size.x), static_cast<unsigned>(size.y) },
                            std::max(milliHertz, 0) / 1000.0 };
    if (current) {
      // Virtual outputs can change resolution continuously while resizing.
      // Keep only the last current mode and explicitly advertised alternatives.
      active = mode;
    } else if (std::ranges::find(alternatives, mode) == alternatives.end()) {
      if (alternatives.size() >= 4096) {
        throw std::length_error("Too many Wayland output modes");
      }
      alternatives.push_back(mode);
    }
  }

  bool Done() {
    if (!active.pixels.x) {
      return false;
    }

    // Core Wayland reports a compositor-space origin and hardware pixels.
    // Estimate logical extents without overflowing exceptional dimensions.
    const auto extent = [this](unsigned pixels) { return static_cast<int>(1 + (pixels - 1) / scale); };
    Recti bounds{ origin.x, origin.y, extent(active.pixels.x), extent(active.pixels.y) };
    if (swapAxes) {
      std::swap(bounds.width, bounds.height);
    }

    Monitor next{ label, bounds, static_cast<float>(scale), active.refreshRate, false, { active } };
    for (const auto &mode : alternatives) {
      if (mode != active) {
        next.modes.push_back(mode);
      }
    }
    if (snapshot && snapshot->bounds == next.bounds && snapshot->scale == next.scale &&
        snapshot->name == next.name && snapshot->modes == next.modes) {
      return false;
    }
    snapshot = std::move(next);
    return true;
  }

  [[nodiscard]] const Monitor *Current() const noexcept {
    return snapshot ? &*snapshot : nullptr;
  }

private:
  std::string label;
  Point2i origin{};
  bool swapAxes{};
  unsigned scale{ 1 };
  DisplayMode active{};
  std::vector<DisplayMode> alternatives;
  std::optional<Monitor> snapshot;
};
} // namespace dune::detail

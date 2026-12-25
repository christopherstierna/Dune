#pragma once

#include <algorithm>
#include <optional>
#include <type_traits>

#include <Dune/Core/Vector.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// A position in the plane.
template <Scalar T> using Point2 = Vector2<T>;
/// Width (x) and height (y).
template <Scalar T> using Size2 = Vector2<T>;
using Point2f = Point2<float>;    ///< Fractional position.
using Point2i = Point2<int>;      ///< Signed position.
using Point2u = Point2<unsigned>; ///< Unsigned position.
using Size2u = Size2<unsigned>;   ///< Pixel dimensions.
using Size2i = Size2<int>;        ///< Signed dimensions.
using Size2f = Size2<float>;      ///< Fractional dimensions.

/// Half-open, axis-aligned rectangle. Nonpositive extents make the rectangle empty.
template <Scalar T> struct Rect {
  T x{};      ///< Left edge, inclusive.
  T y{};      ///< Top edge, inclusive.
  T width{};  ///< Horizontal extent.
  T height{}; ///< Vertical extent.

  /// Whether this rectangle has no interior.
  [[nodiscard]] constexpr bool Empty() const noexcept {
    return !(width > T{} && height > T{});
  }

  /// Test a point without computing a potentially overflowing right or bottom edge.
  [[nodiscard]] constexpr bool Contains(Point2<T> point) const noexcept {
    return !Empty() && point.x >= x && point.y >= y && Inside(point.x, x, width) &&
           Inside(point.y, y, height);
  }

  /// Exact origin and extent comparison.
  constexpr bool operator==(const Rect &) const = default;

private:
  static constexpr bool Inside(T coordinate, T origin, T extent) noexcept {
    if constexpr (std::integral<T>) {
      using Unsigned = std::make_unsigned_t<T>;
      return static_cast<Unsigned>(static_cast<Unsigned>(coordinate) - static_cast<Unsigned>(origin)) <
             static_cast<Unsigned>(extent);
    } else {
      return coordinate - origin < extent;
    }
  }
};

using Rectf = Rect<float>;    ///< Continuous bounds.
using Recti = Rect<int>;      ///< Signed integer bounds.
using Rectu = Rect<unsigned>; ///< Pixel bounds.

/// The shared region, if the rectangles overlap with positive area.
template <Scalar T>
[[nodiscard]] constexpr std::optional<Rect<T>> Intersection(Rect<T> a, Rect<T> b) noexcept {
  const Point2<T> start{ std::max(a.x, b.x), std::max(a.y, b.y) };
  if (!a.Contains(start) || !b.Contains(start)) {
    return std::nullopt;
  }

  // The checks above guarantee that both offsets fit within their extents.
  const auto width = std::min(a.width - (start.x - a.x), b.width - (start.x - b.x));
  const auto height = std::min(a.height - (start.y - a.y), b.height - (start.y - b.y));
  return Rect<T>{ start.x, start.y, static_cast<T>(width), static_cast<T>(height) };
}
/// @}
} // namespace dune

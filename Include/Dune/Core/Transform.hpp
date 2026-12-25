#pragma once

#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

#include <Dune/Core/Geometry.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// Convert degrees to radians in the input precision.
template <std::floating_point T> [[nodiscard]] constexpr T ToRadians(T degrees) noexcept {
  return degrees * (std::numbers::pi_v<T> / T{ 180 });
}

/// Convert radians to degrees in the input precision.
template <std::floating_point T> [[nodiscard]] constexpr T ToDegrees(T radians) noexcept {
  return radians * (T{ 180 } / std::numbers::pi_v<T>);
}

/// Column-vector affine transform. Defaults to identity. Multiplication applies the right operand first.
struct Transform2D {
  float a{ 1 }; ///< x basis, horizontal coordinate.
  float b{};    ///< x basis, vertical coordinate.
  float c{};    ///< y basis, horizontal coordinate.
  float d{ 1 }; ///< y basis, vertical coordinate.
  float tx{};   ///< Horizontal displacement.
  float ty{};   ///< Vertical displacement.

  /// Translate by an offset in destination units.
  [[nodiscard]] static constexpr Transform2D Translation(Vector2f offset) noexcept {
    return { .tx = offset.x, .ty = offset.y };
  }

  /// Stretch each axis about the origin. Negative components mirror that axis.
  [[nodiscard]] static constexpr Transform2D Scaling(Vector2f scale) noexcept {
    return { .a = scale.x, .d = scale.y };
  }

  /// Positive angles turn from x toward y, clockwise in Dune window coordinates.
  [[nodiscard]] static Transform2D Rotation(float radians) noexcept {
    const float cosine = std::cos(radians);
    const float sine = std::sin(radians);
    return { cosine, sine, -sine, cosine };
  }

  /// Apply only the linear part, appropriate for displacements.
  [[nodiscard]] constexpr Vector2f TransformVector(Vector2f value) const noexcept {
    return { a * value.x + c * value.y, b * value.x + d * value.y };
  }

  /// Map a point, including translation.
  [[nodiscard]] constexpr Point2f TransformPoint(Point2f point) const noexcept {
    return TransformVector(point) + Vector2f{ tx, ty };
  }

  /// Compose transformations, applying rhs first.
  [[nodiscard]] constexpr Transform2D operator*(const Transform2D &rhs) const noexcept {
    const auto x = TransformVector({ rhs.a, rhs.b });
    const auto y = TransformVector({ rhs.c, rhs.d });
    const auto origin = TransformPoint({ rhs.tx, rhs.ty });
    return { x.x, x.y, y.x, y.y, origin.x, origin.y };
  }

  /// Append a local transformation.
  constexpr Transform2D &operator*=(const Transform2D &rhs) noexcept {
    return *this = *this * rhs;
  }

  /// Exact coefficient comparison.
  constexpr bool operator==(const Transform2D &) const = default;

  /// Return no value for singular or non-finite transforms, or when an inverse coefficient
  /// exceeds the float range. Double intermediates preserve small determinants.
  [[nodiscard]] std::optional<Transform2D> Inverse() const noexcept {
    const double determinant = static_cast<double>(a) * d - static_cast<double>(c) * b;
    if (determinant == 0 || !std::isfinite(determinant)) {
      return std::nullopt;
    }

    const double x = (static_cast<double>(c) * ty - static_cast<double>(d) * tx) / determinant;
    const double y = (static_cast<double>(b) * tx - static_cast<double>(a) * ty) / determinant;
    for (double coefficient :
         { d / determinant, -b / determinant, -c / determinant, a / determinant, x, y }) {
      if (!(std::abs(coefficient) <= std::numeric_limits<float>::max())) {
        return std::nullopt;
      }
    }

    return Transform2D{ static_cast<float>(d / determinant),
                        static_cast<float>(-b / determinant),
                        static_cast<float>(-c / determinant),
                        static_cast<float>(a / determinant),
                        static_cast<float>(x),
                        static_cast<float>(y) };
  }
};
/// @}
} // namespace dune

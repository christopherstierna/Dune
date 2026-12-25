#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Transform.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// Linear interpolation or extrapolation with endpoints at 0 and 1.
template <std::floating_point T>
[[nodiscard]] constexpr T Lerp(T a, T b, std::type_identity_t<T> t) noexcept {
  return std::lerp(a, b, t);
}

/// Component-wise interpolation along a straight line.
template <std::floating_point T, std::size_t N>
[[nodiscard]] constexpr Vector<T, N> Lerp(Vector<T, N> a, Vector<T, N> b,
                                          std::type_identity_t<T> t) noexcept {
  for (std::size_t i = 0; i < N; ++i) {
    a[i] = Lerp(a[i], b[i], t);
  }
  return a;
}

/// Interpolate origin and extents independently.
template <std::floating_point T>
[[nodiscard]] constexpr Rect<T> Lerp(Rect<T> a, Rect<T> b, std::type_identity_t<T> t) noexcept {
  return { Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.width, b.width, t), Lerp(a.height, b.height, t) };
}

/// Interpolate affine coefficients. This may introduce shear or a singular midpoint.
/// To preserve rigidity, interpolate the angle and translation separately.
[[nodiscard]] constexpr Transform2D Lerp(Transform2D a, Transform2D b, float t) noexcept {
  return { Lerp(a.a, b.a, t), Lerp(a.b, b.b, t),   Lerp(a.c, b.c, t),
           Lerp(a.d, b.d, t), Lerp(a.tx, b.tx, t), Lerp(a.ty, b.ty, t) };
}

/// Interpolate encoded sRGB bytes with straight alpha. Round and saturate each channel.
[[nodiscard]] inline Color Lerp(Color a, Color b, float t) noexcept {
  const auto channel = [t](std::uint8_t first, std::uint8_t last) {
    return detail::ToByte(Lerp(first / 255.0f, last / 255.0f, t));
  };
  return { channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a) };
}

/// Interpolate in linear light with straight alpha before re-encoding.
[[nodiscard]] inline Color LerpLinear(Color a, Color b, float t) noexcept {
  const auto first = ToLinear(a);
  const auto last = ToLinear(b);
  return ToSRGB({ Lerp(first.r, last.r, t), Lerp(first.g, last.g, t), Lerp(first.b, last.b, t),
                  Lerp(first.a, last.a, t) });
}

/// Interpolate after restricting a finite parameter to [0,1].
template <class T, std::floating_point F> [[nodiscard]] constexpr T LerpClamped(const T &a, const T &b, F t) {
  return Lerp(a, b, std::clamp(t, F{}, F{ 1 }));
}

/// Recover the interpolation parameter. Equal endpoints have no unique result.
template <std::floating_point T>
[[nodiscard]] constexpr std::optional<T> InverseLerp(T a, T b, T value) noexcept {
  if (a == b) {
    return std::nullopt;
  }
  // Avoid an overflowing difference when opposite-sign inputs approach the type's range.
  const auto overflows = [a](T other) {
    return (a < 0 && other > std::numeric_limits<T>::max() + a) ||
           (a > 0 && other < std::numeric_limits<T>::lowest() + a);
  };
  if (overflows(b) || overflows(value)) {
    return (value / 2 - a / 2) / (b / 2 - a / 2);
  }
  return (value - a) / (b - a);
}

/// Clamped cubic easing with zero velocity at each endpoint.
template <std::floating_point T> [[nodiscard]] constexpr T Smoothstep(T t) noexcept {
  t = std::clamp(t, T{}, T{ 1 });
  return t * t * (3 - 2 * t);
}

/// Clamped quintic easing with zero endpoint velocity and acceleration.
template <std::floating_point T> [[nodiscard]] constexpr T Smootherstep(T t) noexcept {
  t = std::clamp(t, T{}, T{ 1 });
  return t * t * t * (t * (t * 6 - 15) + 10);
}

/// Standard time remappings. All take a normalized time.
enum class Easing {
  Linear,       ///< Constant rate.
  QuadraticIn,  ///< Constant acceleration.
  QuadraticOut, ///< Constant deceleration.
  CubicIn,      ///< Cubic acceleration.
  CubicOut,     ///< Cubic deceleration.
  SineInOut,    ///< Half cosine.
  Smooth,       ///< Cubic smoothstep.
  Smoother      ///< Quintic smootherstep.
};

/// Apply a standard easing to a finite time, clamped to [0,1].
[[nodiscard]] inline double Ease(Easing easing, double t) noexcept {
  t = std::clamp(t, 0.0, 1.0);
  const double remaining = 1 - t;
  switch (easing) {
  case Easing::QuadraticIn:
    return t * t;
  case Easing::QuadraticOut:
    return 1 - remaining * remaining;
  case Easing::CubicIn:
    return t * t * t;
  case Easing::CubicOut:
    return 1 - remaining * remaining * remaining;
  case Easing::SineInOut:
    return (1 - std::cos(std::numbers::pi * t)) / 2;
  case Easing::Smooth:
    return Smoothstep(t);
  case Easing::Smoother:
    return Smootherstep(t);
  case Easing::Linear:
    return t;
  }
  return t;
}

/// Cubic Bézier timing curve from (0,0) to (1,1). Vertical control values can overshoot.
class CubicBezierEasing {
public:
  /// @throws std::invalid_argument for non-finite controls or x outside [0,1].
  CubicBezierEasing(Vector2d first, Vector2d second) : first(first), second(second) {
    if (!Valid(first) || !Valid(second)) {
      throw std::invalid_argument("Bézier controls must be finite with x in [0,1]");
    }
  }

  /// Invert the monotone x coordinate by bisection and return y at that parameter.
  [[nodiscard]] double operator()(double time) const noexcept {
    if (time <= 0 || time >= 1 || !std::isfinite(time)) {
      return std::clamp(time, 0.0, 1.0);
    }

    double low = 0;
    double high = 1;
    for (int step = 0; step < 48; ++step) {
      const double mid = (low + high) / 2;
      const double x = Coordinate(first.x, second.x, mid);
      if (x == time) {
        return Coordinate(first.y, second.y, mid);
      }
      if (x < time) {
        low = mid;
      } else {
        high = mid;
      }
    }
    return Coordinate(first.y, second.y, (low + high) / 2);
  }

private:
  [[nodiscard]] static bool Valid(Vector2d point) noexcept {
    return point.x >= 0 && point.x <= 1 && std::isfinite(point.y);
  }

  [[nodiscard]] static constexpr double Coordinate(double a, double b, double t) noexcept {
    const double s = 1 - t;
    return (3 * s * s * t) * a + (3 * s * t * t) * b + t * t * t;
  }

  Vector2d first;
  Vector2d second;
};
/// @}
} // namespace dune

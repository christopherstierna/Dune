#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <numbers>
#include <optional>
#include <random>

#include <Dune/Core/Vector.hpp>

namespace dune {
/// @addtogroup Math
/// @{

/// Unsigned angle in [0,pi] radians, absent if either direction is undefined.
/// The half-angle formula preserves accuracy near parallel and opposite directions.
template <std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<T> AngleBetween(Vector<T, N> a, Vector<T, N> b) noexcept {
  const auto first = Normalize(a);
  const auto second = Normalize(b);
  if (!first || !second) {
    return std::nullopt;
  }
  return 2 * std::atan2(Length(*first - *second), Length(*first + *second));
}

/// Orthogonal projection onto a line through zero. Reject a zero axis, non-finite inputs
/// and unrepresentable result components.
template <std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<Vector<T, N>> Project(Vector<T, N> value, Vector<T, N> axis) noexcept {
  const auto unit = Normalize(axis);
  if (!unit) {
    return std::nullopt;
  }
  const T along = Dot(value, *unit);
  if (std::isfinite(along)) {
    return *unit * along;
  }
  // The scalar projection may exceed T even when each result component fits.
  T scale{};
  for (std::size_t i = 0; i < N; ++i) {
    if (!std::isfinite(value[i])) {
      return std::nullopt;
    }
    scale = std::max(scale, std::abs(value[i]));
  }
  const auto projected = (*unit * Dot(value / scale, *unit)) * scale;
  for (std::size_t i = 0; i < N; ++i) {
    if (!std::isfinite(projected[i])) {
      return std::nullopt;
    }
  }
  return projected;
}

/// Reflect an incident vector about a surface with unit-length normal.
template <std::floating_point T, std::size_t N>
[[nodiscard]] constexpr Vector<T, N> Reflect(Vector<T, N> incident, Vector<T, N> normal) noexcept {
  return incident - normal * (2 * Dot(incident, normal));
}

/// Refract a unit incident direction through a surface with opposing unit normal.
/// The index ratio is incident over transmitted. Invalid ratios and total internal reflection yield no value.
template <std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<Vector<T, N>> Refract(Vector<T, N> incident, Vector<T, N> normal,
                                                  std::type_identity_t<T> ratio) noexcept {
  if (!(ratio > 0 && std::isfinite(ratio))) {
    return std::nullopt;
  }
  // Scale only the tangential component. Squaring the ratio first can overflow
  // even when normal incidence leaves the transmitted direction unchanged.
  const T cosine = std::clamp(-Dot(incident, normal), T{}, T{ 1 });
  const auto tangent = (incident + normal * cosine) * ratio;
  const T discriminant = 1 - Dot(tangent, tangent);
  if (!(discriminant >= 0)) {
    return std::nullopt;
  }
  return tangent - normal * std::sqrt(discriminant);
}

/// Nearest point on the closed segment [a,b]. A point segment returns a.
template <std::floating_point T, std::size_t N>
[[nodiscard]] Vector<T, N> ClosestPointOnSegment(Vector<T, N> point, Vector<T, N> a,
                                                 Vector<T, N> b) noexcept {
  auto segment = b - a;
  auto offset = point - a;
  T length = Length(segment);
  if (!std::isfinite(length) || !std::isfinite(Length(offset))) {
    // Scale before subtraction when endpoints span opposite extremes.
    const T divisor = 4 * static_cast<T>(N);
    segment = b / divisor - a / divisor;
    offset = point / divisor - a / divisor;
    length = Length(segment);
  }
  const auto direction = Normalize(segment);
  if (!direction) {
    return a;
  }
  const T along = Dot(offset, *direction);
  if (along <= 0) {
    return a;
  }
  if (along >= length) {
    return b;
  }
  const T t = along / length;
  for (std::size_t i = 0; i < N; ++i) {
    point[i] = std::lerp(a[i], b[i], t);
  }
  return point;
}

/// Weights of point in the triangle (a,b,c). Negative weights indicate an exterior point.
/// Collinear vertices or an unrepresentable result produce no value.
template <std::floating_point T>
[[nodiscard]] std::optional<Vector3<T>> Barycentric(Vector2<T> point, Vector2<T> a, Vector2<T> b,
                                                    Vector2<T> c) noexcept {
  // Independent, exact binary scales preserve area ratios even when one
  // dimension of the triangle is very small and the other very large.
  for (std::size_t i = 0; i < 2; ++i) {
    const T largest = std::max({ std::abs(a[i]), std::abs(b[i]), std::abs(c[i]), std::abs(point[i]) });
    if (largest == 0 || !std::isfinite(largest)) {
      return std::nullopt;
    }
    int exponent{};
    std::frexp(largest, &exponent);
    a[i] = std::ldexp(a[i], -exponent);
    b[i] = std::ldexp(b[i], -exponent);
    c[i] = std::ldexp(c[i], -exponent);
    point[i] = std::ldexp(point[i], -exponent);
  }
  const T area = Cross(b - a, c - a);
  if (area == 0 || !std::isfinite(area)) {
    return std::nullopt;
  }
  const T second = Cross(point - a, c - a) / area;
  const T third = Cross(b - a, point - a) / area;
  const T first = 1 - second - third;
  if (!(std::isfinite(first) && std::isfinite(second) && std::isfinite(third))) {
    return std::nullopt;
  }
  return Vector3<T>{ first, second, third };
}

/// Sample uniformly by area on the unit disk with a caller-owned random engine.
template <std::floating_point T = float, std::uniform_random_bit_generator Engine>
[[nodiscard]] Vector2<T> SampleDisk(Engine &engine) {
  std::uniform_real_distribution<T> unit;
  const T radius = std::sqrt(unit(engine));
  const T angle = 2 * std::numbers::pi_v<T> * unit(engine);
  return { radius * std::cos(angle), radius * std::sin(angle) };
}

/// Sample uniformly over the unit sphere's surface with a caller-owned random engine.
template <std::floating_point T = float, std::uniform_random_bit_generator Engine>
[[nodiscard]] Vector3<T> SampleSphere(Engine &engine) {
  std::uniform_real_distribution<T> unit;
  const T z = 2 * unit(engine) - 1;
  const T radius = std::sqrt(std::max(T{}, 1 - z * z));
  const T angle = 2 * std::numbers::pi_v<T> * unit(engine);
  return { radius * std::cos(angle), radius * std::sin(angle), z };
}
/// @}
} // namespace dune

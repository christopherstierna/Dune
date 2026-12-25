#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

#include <Dune/Math/Matrix.hpp>

namespace dune {
/// @addtogroup Math
/// @{

/// Hamilton quaternion in scalar-first order. The default rotation is identity.
/// For rotation operations supply unit quaternions, normalizing after repeated composition.
template <std::floating_point T> struct Quaternion {
  T w{ 1 }; ///< Real part.
  T x{};    ///< i component.
  T y{};    ///< j component.
  T z{};    ///< k component.

  /// Exact coefficient comparison. Opposite signs describe the same rotation but compare unequal.
  constexpr bool operator==(const Quaternion &) const = default;
};
using Quaternionf = Quaternion<float>;  ///< Single-precision quaternion.
using Quaterniond = Quaternion<double>; ///< Double-precision quaternion.

/// Hamilton product. For unit rotations, apply b and then a.
template <std::floating_point T>
[[nodiscard]] constexpr Quaternion<T> operator*(Quaternion<T> a, Quaternion<T> b) noexcept {
  return { a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z, a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
           a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x, a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w };
}

/// Conjugation is inversion for unit quaternions.
template <std::floating_point T> [[nodiscard]] constexpr Quaternion<T> Conjugate(Quaternion<T> q) noexcept {
  return { q.w, -q.x, -q.y, -q.z };
}

/// Return no value for a zero or non-finite quaternion.
template <std::floating_point T>
[[nodiscard]] std::optional<Quaternion<T>> Normalize(Quaternion<T> q) noexcept {
  const auto unit = Normalize(Vector4<T>{ q.w, q.x, q.y, q.z });
  if (!unit) {
    return std::nullopt;
  }
  return Quaternion<T>{ unit->x, unit->y, unit->z, unit->w };
}

/// Right-handed rotation about a nonzero axis. Reject non-finite parameters.
template <std::floating_point T>
[[nodiscard]] std::optional<Quaternion<T>> AxisAngle(Vector3<T> axis,
                                                     std::type_identity_t<T> radians) noexcept {
  const auto unit = Normalize(axis);
  if (!unit || !std::isfinite(radians)) {
    return std::nullopt;
  }
  const auto vector = *unit * std::sin(radians / 2);
  return Quaternion<T>{ std::cos(radians / 2), vector.x, vector.y, vector.z };
}

/// Rotate a vector with a unit quaternion.
template <std::floating_point T>
[[nodiscard]] constexpr Vector3<T> Rotate(Quaternion<T> rotation, Vector3<T> value) noexcept {
  const Vector3<T> imaginary{ rotation.x, rotation.y, rotation.z };
  const auto twice = Cross(imaginary, value) * T{ 2 };
  return value + rotation.w * twice + Cross(imaginary, twice);
}

/// Convert a unit rotation to a homogeneous 4 by 4 matrix.
template <std::floating_point T> [[nodiscard]] constexpr Matrix4<T> Rotation(Quaternion<T> q) noexcept {
  const auto x = Rotate(q, { 1, 0, 0 });
  const auto y = Rotate(q, { 0, 1, 0 });
  const auto z = Rotate(q, { 0, 0, 1 });
  return { x.x, y.x, z.x, 0, x.y, y.y, z.y, 0, x.z, y.z, z.z, 0, 0, 0, 0, 1 };
}

/// Fixed-axis rotations about X, then Y, then Z in radians.
template <std::floating_point T> [[nodiscard]] Quaternion<T> FromEuler(Vector3<T> radians) noexcept {
  const Quaternion<T> x{ std::cos(radians.x / 2), std::sin(radians.x / 2), 0, 0 };
  const Quaternion<T> y{ std::cos(radians.y / 2), 0, std::sin(radians.y / 2), 0 };
  const Quaternion<T> z{ std::cos(radians.z / 2), 0, 0, std::sin(radians.z / 2) };
  return z * y * x;
}

/// Recover fixed-axis XYZ radians from a unit quaternion. At gimbal lock choose Z = 0.
template <std::floating_point T> [[nodiscard]] Vector3<T> ToEuler(Quaternion<T> q) noexcept {
  const auto m = Rotation(q);
  const T horizontal = std::hypot(m(0, 0), m(1, 0));
  const T pitch = std::atan2(-m(2, 0), horizontal);
  if (horizontal <= std::numeric_limits<T>::epsilon() * 8) {
    return { std::atan2(-m(1, 2), m(1, 1)), pitch, 0 };
  }
  return { std::atan2(m(2, 1), m(2, 2)), pitch, std::atan2(m(1, 0), m(0, 0)) };
}

/// Shortest-arc spherical interpolation of unit rotations. Clamp t to [0,1].
/// Requires finite inputs. Near coincident rotations use normalized linear interpolation.
template <std::floating_point T>
[[nodiscard]] Quaternion<T> Slerp(Quaternion<T> first, Quaternion<T> last,
                                  std::type_identity_t<T> t) noexcept {
  t = std::clamp(t, T{}, T{ 1 });
  const Vector4<T> a{ first.w, first.x, first.y, first.z };
  Vector4<T> b{ last.w, last.x, last.y, last.z };
  T cosine = Dot(a, b);
  if (cosine < 0) {
    cosine = -cosine;
    b = -b;
  }

  T left = 1 - t;
  T right = t;
  if (cosine < T{ 1 } - std::numeric_limits<T>::epsilon() * 16) {
    const T angle = std::acos(cosine);
    const T denominator = std::sin(angle);
    left = std::sin(left * angle) / denominator;
    right = std::sin(right * angle) / denominator;
  }

  auto q = a * left + b * right;
  q /= std::sqrt(Dot(q, q));
  return { q.x, q.y, q.z, q.w };
}
/// @}
} // namespace dune

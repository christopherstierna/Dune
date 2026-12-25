#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

#include <Dune/Math/Projection.hpp>
#include <Dune/Math/Quaternion.hpp>

namespace dune {
/// @addtogroup Math
/// @{

/// Half-line parameterized as origin + direction * t, t >= 0. Unit direction makes t a distance.
template <std::floating_point T, std::size_t N = 3> struct Ray {
  Vector<T, N> origin;    ///< Starting point.
  Vector<T, N> direction; ///< Nonzero direction.
  /// Evaluate the ray at a nonnegative parameter.
  [[nodiscard]] constexpr Vector<T, N> At(T t) const noexcept {
    return origin + direction * t;
  }
};

/// Closed interval of ray parameters within a solid object.
template <std::floating_point T> struct RayInterval {
  T enter{}; ///< Zero when starting inside the volume.
  T exit{};  ///< Last intersection. Tangent hits have equal endpoints.
};

/// Closed bounds, including the upper face. A zero extent is a valid degenerate axis.
/// This differs from the half-open pixel regions represented by Rect.
template <Scalar T, std::size_t N = 3> struct AxisAlignedBox {
  Vector<T, N> minimum; ///< Component-wise lower bound.
  Vector<T, N> maximum; ///< Component-wise upper bound.

  /// Reject reversed bounds and non-finite floating point components.
  [[nodiscard]] constexpr bool Valid() const noexcept {
    for (std::size_t i = 0; i < N; ++i) {
      if (minimum[i] > maximum[i]) {
        return false;
      }
      if constexpr (std::floating_point<T>) {
        if (!std::isfinite(minimum[i]) || !std::isfinite(maximum[i])) {
          return false;
        }
      }
    }
    return true;
  }

  /// Test a point against every closed interval.
  [[nodiscard]] constexpr bool Contains(const Vector<T, N> &point) const noexcept {
    for (std::size_t i = 0; i < N; ++i) {
      if (!(point[i] >= minimum[i] && point[i] <= maximum[i])) {
        return false;
      }
    }
    return Valid();
  }
};

/// True for overlapping or touching boxes. Invalid boxes never intersect.
template <Scalar T, std::size_t N>
[[nodiscard]] constexpr bool Intersects(const AxisAlignedBox<T, N> &a,
                                        const AxisAlignedBox<T, N> &b) noexcept {
  for (std::size_t i = 0; i < N; ++i) {
    if (a.maximum[i] < b.minimum[i] || b.maximum[i] < a.minimum[i]) {
      return false;
    }
  }
  return a.Valid() && b.Valid();
}

/// Clamp a point to the nearest point of a closed volume. Invalid bounds return no point.
template <Scalar T, std::size_t N>
[[nodiscard]] constexpr std::optional<Vector<T, N>> ClosestPoint(Vector<T, N> point,
                                                                 const AxisAlignedBox<T, N> &box) noexcept {
  if (!box.Valid()) {
    return std::nullopt;
  }
  for (std::size_t i = 0; i < N; ++i) {
    point[i] = std::clamp(point[i], box.minimum[i], box.maximum[i]);
  }
  return point;
}

/// Intersect the ray with successive axis-aligned slabs. Parallel rays on a face are inside that slab.
/// Invalid inputs, misses and hits outside the representable parameter range return no interval.
template <std::floating_point T, std::size_t N>
[[nodiscard]] constexpr std::optional<RayInterval<T>> Intersection(const Ray<T, N> &ray,
                                                                   const AxisAlignedBox<T, N> &box) noexcept {
  if (!box.Valid()) {
    return std::nullopt;
  }

  RayInterval<T> interval{ 0, std::numeric_limits<T>::infinity() };
  for (std::size_t i = 0; i < N; ++i) {
    const T origin = ray.origin[i];
    const T direction = ray.direction[i];
    if (!std::isfinite(origin) || !std::isfinite(direction)) {
      return std::nullopt;
    }
    if (direction == 0) {
      if (origin < box.minimum[i] || origin > box.maximum[i]) {
        return std::nullopt;
      }
      continue;
    }

    const T first = (box.minimum[i] - origin) / direction;
    const T second = (box.maximum[i] - origin) / direction;
    interval.enter = std::max(interval.enter, std::min(first, second));
    interval.exit = std::min(interval.exit, std::max(first, second));
    if (interval.enter > interval.exit) {
      return std::nullopt;
    }
  }
  if (!std::isfinite(interval.exit)) {
    return std::nullopt;
  }
  return interval;
}

/// A closed three-dimensional box in its own orthonormal coordinate frame.
template <std::floating_point T> struct OrientedBox {
  Vector3<T> center;         ///< World-space center.
  Vector3<T> halfSize;       ///< Nonnegative distance from center to each pair of faces.
  Quaternion<T> orientation; ///< Unit quaternion from local to world space.

  /// Return whether a world point lies on or inside the box.
  [[nodiscard]] constexpr bool Contains(Vector3<T> point) const noexcept {
    const auto local = Rotate(Conjugate(orientation), point - center);
    return AxisAlignedBox<T>{ -halfSize, halfSize }.Contains(local);
  }
};

/// Transform a ray to the box's local coordinates and intersect its six faces.
template <std::floating_point T>
[[nodiscard]] constexpr std::optional<RayInterval<T>> Intersection(const Ray<T> &ray,
                                                                   const OrientedBox<T> &box) noexcept {
  const auto inverse = Conjugate(box.orientation);
  const Ray<T> local{ Rotate(inverse, ray.origin - box.center), Rotate(inverse, ray.direction) };
  return Intersection(local, AxisAlignedBox<T>{ -box.halfSize, box.halfSize });
}

/// Nearest point on or inside a closed box with a unit orientation.
/// Invalid extents and non-finite local coordinates yield no point.
template <std::floating_point T>
[[nodiscard]] constexpr std::optional<Vector3<T>> ClosestPoint(Vector3<T> point,
                                                               const OrientedBox<T> &box) noexcept {
  const auto local = Rotate(Conjugate(box.orientation), point - box.center);
  for (std::size_t i = 0; i < 3; ++i) {
    if (!std::isfinite(local[i])) {
      return std::nullopt;
    }
  }
  const auto nearest = ClosestPoint(local, AxisAlignedBox<T>{ -box.halfSize, box.halfSize });
  if (!nearest) {
    return std::nullopt;
  }
  return *nearest == local ? point : box.center + Rotate(box.orientation, *nearest);
}

/// Test both sets of face normals and all nine edge pairs for a separating axis.
/// Supply unit orientations and finite inputs with representable projections.
/// Touching counts as overlap. A nonnegative tolerance allows that much gap
/// on each axis in world units. Invalid extents or tolerance return false.
template <std::floating_point T>
[[nodiscard]] bool Intersects(const OrientedBox<T> &a, const OrientedBox<T> &b,
                              std::type_identity_t<T> tolerance = 0) noexcept {
  if (!(tolerance >= 0 && std::isfinite(tolerance)) ||
      !AxisAlignedBox<T>{ -a.halfSize, a.halfSize }.Valid() ||
      !AxisAlignedBox<T>{ -b.halfSize, b.halfSize }.Valid()) {
    return false;
  }
  const auto axes = [](Quaternion<T> q) {
    return std::array{ Rotate(q, { 1, 0, 0 }), Rotate(q, { 0, 1, 0 }), Rotate(q, { 0, 0, 1 }) };
  };
  const auto first = axes(a.orientation);
  const auto second = axes(b.orientation);
  const auto offset = b.center - a.center;
  const auto overlaps = [&](Vector3<T> axis) {
    T radiusA{}, radiusB{};
    for (std::size_t i = 0; i < 3; ++i) {
      radiusA += a.halfSize[i] * std::abs(Dot(first[i], axis));
      radiusB += b.halfSize[i] * std::abs(Dot(second[i], axis));
    }
    const T gap = std::abs(Dot(offset, axis)) - (radiusA + radiusB);
    return gap <= 0 || (tolerance > 0 && gap <= tolerance * Length(axis));
  };
  for (std::size_t i = 0; i < 3; ++i) {
    if (!overlaps(first[i]) || !overlaps(second[i])) {
      return false;
    }
  }
  for (const auto &x : first) {
    for (const auto &y : second) {
      // Parallel edges give the zero vector, which can never separate.
      if (!overlaps(Cross(x, y))) {
        return false;
      }
    }
  }
  return true;
}

/// Oriented plane satisfying Dot(normal, point) + offset = 0.
template <std::floating_point T> struct Plane {
  Vector3<T> normal; ///< Unit normal toward the positive half-space.
  T offset{};        ///< Signed distance from the origin to the plane along the negative normal.

  /// Positive in the half-space facing the normal.
  [[nodiscard]] constexpr T SignedDistance(Vector3<T> point) const noexcept {
    return Dot(normal, point) + offset;
  }
};

/// Ray parameter at a unique plane hit. Parallel and coplanar rays have no unique hit.
template <std::floating_point T>
[[nodiscard]] constexpr std::optional<T> Intersection(const Ray<T> &ray, const Plane<T> &plane) noexcept {
  const T denominator = Dot(ray.direction, plane.normal);
  if (denominator == 0) {
    return std::nullopt;
  }
  const T t = -plane.SignedDistance(ray.origin) / denominator;
  if (t < 0 || !std::isfinite(t)) {
    return std::nullopt;
  }
  return t;
}

/// Convex viewing volume. Inside points have nonnegative distance to all six planes.
template <std::floating_point T> struct Frustum {
  std::array<Plane<T>, 6> planes; ///< Inward-facing planes in left, right, bottom, top, near, far order.

  /// Include points up to a nonnegative tolerance outside each plane, in world units.
  [[nodiscard]] constexpr bool Contains(Vector3<T> point, T tolerance = 0) const noexcept {
    for (const auto &plane : planes) {
      if (!(plane.SignedDistance(point) >= -tolerance)) {
        return false;
      }
    }
    return true;
  }

  /// Conservative culling test. False guarantees disjointness. True can include near misses
  /// at frustum corners because only the six frustum face normals are checked.
  [[nodiscard]] constexpr bool MayIntersect(const AxisAlignedBox<T> &box) const noexcept {
    if (!box.Valid()) {
      return false;
    }
    for (const auto &plane : planes) {
      Vector3<T> support;
      for (std::size_t i = 0; i < 3; ++i) {
        support[i] = plane.normal[i] >= 0 ? box.maximum[i] : box.minimum[i];
      }
      if (plane.SignedDistance(support) < 0) {
        return false;
      }
    }
    return true;
  }
};

/// Extract clip inequalities from projection * view using the projection's depth interval.
/// Reject degenerate planes, including a far plane at infinity.
template <std::floating_point T>
[[nodiscard]] std::optional<Frustum<T>> ExtractFrustum(const Matrix4<T> &matrix,
                                                       ClipDepth depth = ClipDepth::MinusOneToOne) noexcept {
  const auto row = [&matrix](std::size_t i) {
    return Vector4<T>{ matrix(i, 0), matrix(i, 1), matrix(i, 2), matrix(i, 3) };
  };
  const auto x = row(0);
  const auto y = row(1);
  const auto z = row(2);
  const auto w = row(3);

  // Convert -w <= x,y,z <= w, or 0 <= z <= w, into six world-space half-spaces.
  const std::array coefficients{
    w + x, w - x, w + y, w - y, depth == ClipDepth::ZeroToOne ? z : w + z, w - z
  };
  Frustum<T> frustum;
  for (std::size_t i = 0; i < coefficients.size(); ++i) {
    const auto &plane = coefficients[i];
    const Vector3<T> normal{ plane.x, plane.y, plane.z };
    const T length = Length(normal);
    if (length == 0 || !std::isfinite(length) || !std::isfinite(plane.w / length)) {
      return std::nullopt;
    }
    frustum.planes[i] = { normal / length, plane.w / length };
  }
  return frustum;
}
/// @}
} // namespace dune

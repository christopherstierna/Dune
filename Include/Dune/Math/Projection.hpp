#pragma once

#include <cmath>
#include <numbers>
#include <optional>

#include <Dune/Core/Transform.hpp>
#include <Dune/Math/Matrix.hpp>

namespace dune {
/// @addtogroup Math
/// @{

/// Direction of the viewing axis in camera space.
enum class Handedness {
  Right, ///< Points in front have negative z.
  Left   ///< Points in front have positive z.
};

/// Normalized z interval after perspective division.
enum class ClipDepth {
  MinusOneToOne, ///< Near maps to -1, far to +1.
  ZeroToOne      ///< Near maps to zero, far to +1.
};

/// Conventions shared by projection matrices and camera-space calculations.
struct ProjectionConvention {
  Handedness handedness{ Handedness::Right };  ///< Direction in front of the camera.
  ClipDepth depth{ ClipDepth::MinusOneToOne }; ///< Target depth interval.
};

/// Lift an affine Core transform to a homogeneous 3 by 3 matrix.
[[nodiscard]] constexpr Matrix3f ToMatrix(Transform2D transform) noexcept {
  return { transform.a, transform.c, transform.tx, transform.b, transform.d, transform.ty, 0, 0, 1 };
}

/// Construct a homogeneous translation matrix.
template <Scalar T> [[nodiscard]] constexpr Matrix4<T> Translation(Vector3<T> offset) noexcept {
  auto matrix = Matrix4<T>::Identity();
  matrix(0, 3) = offset.x;
  matrix(1, 3) = offset.y;
  matrix(2, 3) = offset.z;
  return matrix;
}

/// Construct a homogeneous, axis-aligned scaling matrix.
template <Scalar T> [[nodiscard]] constexpr Matrix4<T> Scaling(Vector3<T> factors) noexcept {
  auto matrix = Matrix4<T>::Identity();
  matrix(0, 0) = factors.x;
  matrix(1, 1) = factors.y;
  matrix(2, 2) = factors.z;
  return matrix;
}

namespace detail {
template <std::floating_point T>
[[nodiscard]] constexpr std::optional<Matrix4<T>> CheckedProjection(const Matrix4<T> &matrix) noexcept {
  for (const T coefficient : matrix.elements) {
    if (!std::isfinite(coefficient)) {
      return std::nullopt;
    }
  }
  if (matrix(0, 0) == 0 || matrix(1, 1) == 0 || matrix(2, 2) == 0) {
    return std::nullopt;
  }
  return matrix;
}
} // namespace detail

/// Symmetric perspective projection. Positive distances are measured along the viewing axis.
/// Return no matrix unless 0 < vertical field of view < pi, aspect (width/height) is positive,
/// 0 < nearDistance < farDistance and finite, nondegenerate coefficients can be represented.
template <std::floating_point T>
[[nodiscard]] std::optional<Matrix4<T>> Perspective(T verticalRadians, T aspect, T nearDistance,
                                                    T farDistance,
                                                    ProjectionConvention convention = {}) noexcept {
  if (!(verticalRadians > 0 && verticalRadians < std::numbers::pi_v<T> && aspect > 0 && nearDistance > 0 &&
        farDistance > nearDistance && std::isfinite(farDistance))) {
    return std::nullopt;
  }

  const T direction = convention.handedness == Handedness::Right ? T{ -1 } : T{ 1 };
  const T depthSpan = convention.depth == ClipDepth::MinusOneToOne ? T{ 2 } : T{ 1 };
  const T range = farDistance - nearDistance;
  const T focalLength = 1 / std::tan(verticalRadians / 2);

  Matrix4<T> matrix;
  matrix(0, 0) = focalLength / aspect;
  matrix(1, 1) = focalLength;
  matrix(2, 2) = direction * (1 + depthSpan * (nearDistance / range));
  matrix(2, 3) = -nearDistance * (depthSpan * (farDistance / range));
  matrix(3, 2) = direction;
  if (matrix(2, 3) == 0) {
    return std::nullopt;
  }
  return detail::CheckedProjection(matrix);
}

/// Orthographic projection with nearDistance < farDistance, measured along the viewing axis.
/// An inverted top/bottom pair selects y-down coordinates. Reject empty or non-finite bounds.
template <std::floating_point T>
[[nodiscard]] constexpr std::optional<Matrix4<T>>
Orthographic(T left, T right, T bottom, T top, T nearDistance, T farDistance,
             ProjectionConvention convention = {}) noexcept {
  if (left == right || top == bottom || !(farDistance > nearDistance)) {
    return std::nullopt;
  }

  const T direction = convention.handedness == Handedness::Right ? T{ -1 } : T{ 1 };
  const T depthSpan = convention.depth == ClipDepth::MinusOneToOne ? T{ 2 } : T{ 1 };
  const T range = farDistance - nearDistance;

  auto matrix = Matrix4<T>::Identity();
  matrix(0, 0) = 2 / (right - left);
  matrix(1, 1) = 2 / (top - bottom);
  matrix(2, 2) = direction * depthSpan / range;
  matrix(0, 3) = -1 - 2 * (left / (right - left));
  matrix(1, 3) = -1 - 2 * (bottom / (top - bottom));
  matrix(2, 3) = 1 - depthSpan * (farDistance / range);
  return detail::CheckedProjection(matrix);
}

/// World-to-camera view matrix. Reject coincident eye and target, a parallel or zero up
/// direction and non-finite bases. A valid up vector need not be normalized.
template <std::floating_point T>
[[nodiscard]] std::optional<Matrix4<T>> LookAt(Vector3<T> eye, Vector3<T> target, Vector3<T> up,
                                               Handedness handedness = Handedness::Right) noexcept {
  const auto z = Normalize(handedness == Handedness::Right ? eye - target : target - eye);
  const auto upDirection = Normalize(up);
  if (!z || !upDirection) {
    return std::nullopt;
  }

  const auto right = Cross(*upDirection, *z);
  if (Length(right) <= std::numeric_limits<T>::epsilon() * 8) {
    return std::nullopt;
  }
  const auto x = *Normalize(right);
  const auto y = Cross(*z, x);
  const Vector3<T> shift{ -Dot(x, eye), -Dot(y, eye), -Dot(*z, eye) };
  if (!(std::isfinite(shift.x) && std::isfinite(shift.y) && std::isfinite(shift.z))) {
    return std::nullopt;
  }

  return Matrix4<T>{ x.x, x.y, x.z, shift.x, y.x, y.y, y.z, shift.y, z->x, z->y, z->z, shift.z, 0, 0, 0, 1 };
}

/// Apply a homogeneous transform and divide by w. For unprojection pass the inverse matrix.
/// Returns no point at infinity or when the output is not finite. No clipping is performed.
template <std::floating_point T>
[[nodiscard]] constexpr std::optional<Vector3<T>> TransformPoint(const Matrix4<T> &matrix,
                                                                 Vector3<T> point) noexcept {
  const auto result = matrix * Vector4<T>{ point.x, point.y, point.z, T{ 1 } };
  if (result.w == 0 || !std::isfinite(result.w)) {
    return std::nullopt;
  }
  const auto cartesian = Vector3<T>{ result.x, result.y, result.z } / result.w;
  if (!(std::isfinite(cartesian.x) && std::isfinite(cartesian.y) && std::isfinite(cartesian.z))) {
    return std::nullopt;
  }
  return cartesian;
}
/// @}
} // namespace dune

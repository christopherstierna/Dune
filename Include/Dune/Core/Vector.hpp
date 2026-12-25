#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <optional>
#include <type_traits>
#include <utility>

namespace dune {
/// @addtogroup Core
/// @{

/// Arithmetic coordinate types other than bool. Integral operations follow C++ overflow rules.
template <class T>
concept Scalar = (std::integral<T> || std::floating_point<T>) && !std::same_as<T, bool> &&
                 std::same_as<T, std::remove_cv_t<T>>;

/// Fixed-size Euclidean vector. Indices must be less than N. The first four dimensions
/// have named components for the common cases N = 2, 3 and 4.
template <Scalar T, std::size_t N>
  requires(N > 0)
struct Vector {
  std::array<T, N> elements{}; ///< Components in ascending index order.

  /// Mutable coordinate access.
  constexpr T &operator[](std::size_t index) noexcept {
    return elements[index];
  }
  /// Read-only coordinate access.
  constexpr const T &operator[](std::size_t index) const noexcept {
    return elements[index];
  }
  /// Exact component comparison.
  constexpr bool operator==(const Vector &) const = default;
};

/// Two-component specialization.
template <Scalar T> struct Vector<T, 2> {
  T x{}; ///< First component.
  T y{}; ///< Second component.

  /// Coordinate index in [0,2).
  constexpr const T &operator[](std::size_t index) const noexcept {
    return index == 0 ? x : y;
  }
  /// Mutable coordinate access.
  constexpr T &operator[](std::size_t index) noexcept {
    return index == 0 ? x : y;
  }
  /// Exact component comparison.
  constexpr bool operator==(const Vector &) const = default;
};

/// Three-component specialization.
template <Scalar T> struct Vector<T, 3> {
  T x{}; ///< First component.
  T y{}; ///< Second component.
  T z{}; ///< Third component.

  /// Coordinate index in [0,3).
  constexpr const T &operator[](std::size_t index) const noexcept {
    return index == 0 ? x : index == 1 ? y : z;
  }
  /// Mutable coordinate access.
  constexpr T &operator[](std::size_t index) noexcept {
    return index == 0 ? x : index == 1 ? y : z;
  }
  /// Exact component comparison.
  constexpr bool operator==(const Vector &) const = default;
};

/// Four-component specialization, also useful for homogeneous coordinates.
template <Scalar T> struct Vector<T, 4> {
  T x{}; ///< First component.
  T y{}; ///< Second component.
  T z{}; ///< Third component.
  T w{}; ///< Fourth component.

  /// Coordinate index in [0,4).
  constexpr const T &operator[](std::size_t index) const noexcept {
    return index < 2 ? (index == 0 ? x : y) : (index == 2 ? z : w);
  }
  /// Mutable coordinate access.
  constexpr T &operator[](std::size_t index) noexcept {
    return index < 2 ? (index == 0 ? x : y) : (index == 2 ? z : w);
  }
  /// Exact component comparison.
  constexpr bool operator==(const Vector &) const = default;
};

/// Two coordinates of type T.
template <Scalar T> using Vector2 = Vector<T, 2>;
/// Three coordinates of type T.
template <Scalar T> using Vector3 = Vector<T, 3>;
/// Four coordinates of type T.
template <Scalar T> using Vector4 = Vector<T, 4>;

using Vector2f = Vector2<float>;    ///< Single-precision pair.
using Vector2d = Vector2<double>;   ///< Double-precision pair.
using Vector2i = Vector2<int>;      ///< Signed integer pair.
using Vector2u = Vector2<unsigned>; ///< Unsigned integer pair.
using Vector3f = Vector3<float>;    ///< Single-precision triple.
using Vector3d = Vector3<double>;   ///< Double-precision triple.
using Vector3i = Vector3<int>;      ///< Signed integer triple.
using Vector3u = Vector3<unsigned>; ///< Unsigned integer triple.
using Vector4f = Vector4<float>;    ///< Single-precision quadruple.
using Vector4d = Vector4<double>;   ///< Double-precision quadruple.
using Vector4i = Vector4<int>;      ///< Signed integer quadruple.
using Vector4u = Vector4<unsigned>; ///< Unsigned integer quadruple.

/// Component-wise addition.
template <Scalar T, std::size_t N>
constexpr Vector<T, N> &operator+=(Vector<T, N> &a, const Vector<T, N> &b) noexcept {
  for (std::size_t i = 0; i < N; ++i) {
    a[i] += b[i];
  }
  return a;
}

/// Component-wise subtraction.
template <Scalar T, std::size_t N>
constexpr Vector<T, N> &operator-=(Vector<T, N> &a, const Vector<T, N> &b) noexcept {
  for (std::size_t i = 0; i < N; ++i) {
    a[i] -= b[i];
  }
  return a;
}

/// Scale all coordinates.
template <Scalar T, std::size_t N>
constexpr Vector<T, N> &operator*=(Vector<T, N> &a, std::type_identity_t<T> factor) noexcept {
  for (std::size_t i = 0; i < N; ++i) {
    a[i] *= factor;
  }
  return a;
}

/// Divide by a nonzero scalar. Integral quotients truncate toward zero.
template <Scalar T, std::size_t N>
constexpr Vector<T, N> &operator/=(Vector<T, N> &a, std::type_identity_t<T> divisor) noexcept {
  for (std::size_t i = 0; i < N; ++i) {
    a[i] /= divisor;
  }
  return a;
}

/// Vector sum.
template <Scalar T, std::size_t N>
[[nodiscard]] constexpr Vector<T, N> operator+(Vector<T, N> a, const Vector<T, N> &b) noexcept {
  return a += b;
}

/// Vector difference.
template <Scalar T, std::size_t N>
[[nodiscard]] constexpr Vector<T, N> operator-(Vector<T, N> a, const Vector<T, N> &b) noexcept {
  return a -= b;
}

/// Opposite vector.
template <Scalar T, std::size_t N>
  requires std::is_signed_v<T>
[[nodiscard]] constexpr Vector<T, N> operator-(Vector<T, N> a) noexcept {
  return a *= T{ -1 };
}

/// Scalar product with a vector.
template <Scalar T, std::size_t N>
[[nodiscard]] constexpr Vector<T, N> operator*(Vector<T, N> a, std::type_identity_t<T> factor) noexcept {
  return a *= factor;
}

/// Scalar product with a vector.
template <Scalar T, std::size_t N>
[[nodiscard]] constexpr Vector<T, N> operator*(std::type_identity_t<T> factor, Vector<T, N> a) noexcept {
  return a *= factor;
}

/// Divide by a nonzero scalar.
template <Scalar T, std::size_t N>
[[nodiscard]] constexpr Vector<T, N> operator/(Vector<T, N> a, std::type_identity_t<T> divisor) noexcept {
  return a /= divisor;
}

/// Inner product accumulated in the coordinate type.
template <Scalar T, std::size_t N>
[[nodiscard]] constexpr T Dot(const Vector<T, N> &a, const Vector<T, N> &b) noexcept {
  T sum{};
  for (std::size_t i = 0; i < N; ++i) {
    sum += a[i] * b[i];
  }
  return sum;
}

/// Signed area of the parallelogram spanned by a and b.
template <Scalar T> [[nodiscard]] constexpr T Cross(Vector2<T> a, Vector2<T> b) noexcept {
  return a.x * b.y - a.y * b.x;
}

/// Right-handed vector product.
template <Scalar T> [[nodiscard]] constexpr Vector3<T> Cross(Vector3<T> a, Vector3<T> b) noexcept {
  return { static_cast<T>(a.y * b.z - a.z * b.y), static_cast<T>(a.z * b.x - a.x * b.z),
           static_cast<T>(a.x * b.y - a.y * b.x) };
}

/// Euclidean length. Integral coordinates promote to double.
template <Scalar T, std::size_t N> [[nodiscard]] auto Length(const Vector<T, N> &value) noexcept {
  using Real = std::conditional_t<std::integral<T>, double, T>;
  Real length = std::abs(static_cast<Real>(value[0]));
  for (std::size_t i = 1; i < N; ++i) {
    length = std::hypot(length, static_cast<Real>(value[i]));
  }
  return length;
}

/// Euclidean distance. Convert integer differences without signed overflow or unsigned wraparound.
template <Scalar T, std::size_t N>
[[nodiscard]] auto Distance(const Vector<T, N> &a, const Vector<T, N> &b) noexcept {
  if constexpr (std::integral<T>) {
    using Unsigned = std::make_unsigned_t<T>;
    Vector<double, N> difference;
    for (std::size_t i = 0; i < N; ++i) {
      auto larger = static_cast<Unsigned>(std::max(a[i], b[i]));
      auto smaller = static_cast<Unsigned>(std::min(a[i], b[i]));
      difference[i] = static_cast<double>(static_cast<Unsigned>(larger - smaller));
    }
    return Length(difference);
  } else {
    return Length(a - b);
  }
}

/// Unit direction, or no value for a zero or non-finite vector. Scaling avoids
/// overflow of the squared length and preserves tiny nonzero directions.
template <std::floating_point T, std::size_t N>
[[nodiscard]] std::optional<Vector<T, N>> Normalize(Vector<T, N> value) noexcept {
  T scale{};
  for (std::size_t i = 0; i < N; ++i) {
    if (!std::isfinite(value[i])) {
      return std::nullopt;
    }
    scale = std::max(scale, std::abs(value[i]));
  }
  if (scale == T{}) {
    return std::nullopt;
  }

  value /= scale;
  return value / std::sqrt(Dot(value, value));
}
/// @}
} // namespace dune

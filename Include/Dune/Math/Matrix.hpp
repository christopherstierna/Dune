#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

#include <Dune/Core/Vector.hpp>

namespace dune {
/// @addtogroup Math
/// @{

/// Row-major storage with column-vector multiplication. Indices are zero-based and unchecked.
/// Default construction produces zero. For example, Matrix2f{1,2,3,4} has first row (1,2).
template <Scalar T, std::size_t Rows, std::size_t Columns>
  requires(Rows > 0 && Columns > 0 && Rows <= std::numeric_limits<std::size_t>::max() / Columns)
struct Matrix {
  std::array<T, Rows * Columns> elements{}; ///< Contiguous rows in ascending order.

  /// Mutable element. Requires row < Rows and column < Columns.
  [[nodiscard]] constexpr T &operator()(std::size_t row, std::size_t column) noexcept {
    return elements[row * Columns + column];
  }
  /// Constant element. Requires row < Rows and column < Columns.
  [[nodiscard]] constexpr const T &operator()(std::size_t row, std::size_t column) const noexcept {
    return elements[row * Columns + column];
  }
  /// Multiplicative identity for square matrices.
  [[nodiscard]] static constexpr Matrix Identity() noexcept
    requires(Rows == Columns)
  {
    Matrix result;
    for (std::size_t i = 0; i < Rows; ++i) {
      result(i, i) = T{ 1 };
    }
    return result;
  }

  /// Exact element-wise equality.
  constexpr bool operator==(const Matrix &) const = default;
};

/// Square two-dimensional matrix.
template <Scalar T> using Matrix2 = Matrix<T, 2, 2>;
/// Square three-dimensional matrix.
template <Scalar T> using Matrix3 = Matrix<T, 3, 3>;
/// Square four-dimensional matrix.
template <Scalar T> using Matrix4 = Matrix<T, 4, 4>;
using Matrix2f = Matrix2<float>;  ///< Single-precision 2 by 2 matrix.
using Matrix3f = Matrix3<float>;  ///< Single-precision 3 by 3 matrix.
using Matrix4f = Matrix4<float>;  ///< Single-precision 4 by 4 matrix.
using Matrix2d = Matrix2<double>; ///< Double-precision 2 by 2 matrix.
using Matrix3d = Matrix3<double>; ///< Double-precision 3 by 3 matrix.
using Matrix4d = Matrix4<double>; ///< Double-precision 4 by 4 matrix.

/// Component-wise sum.
template <Scalar T, std::size_t R, std::size_t C>
[[nodiscard]] constexpr Matrix<T, R, C> operator+(Matrix<T, R, C> a, const Matrix<T, R, C> &b) noexcept {
  for (std::size_t i = 0; i < R * C; ++i) {
    a.elements[i] += b.elements[i];
  }
  return a;
}

/// Component-wise difference.
template <Scalar T, std::size_t R, std::size_t C>
[[nodiscard]] constexpr Matrix<T, R, C> operator-(Matrix<T, R, C> a, const Matrix<T, R, C> &b) noexcept {
  for (std::size_t i = 0; i < R * C; ++i) {
    a.elements[i] -= b.elements[i];
  }
  return a;
}

/// Multiply each element by a scalar.
template <Scalar T, std::size_t R, std::size_t C>
[[nodiscard]] constexpr Matrix<T, R, C> operator*(Matrix<T, R, C> a,
                                                  std::type_identity_t<T> factor) noexcept {
  for (auto &entry : a.elements) {
    entry *= factor;
  }
  return a;
}

/// Matrix product. In a composition, the right operand is applied first.
template <Scalar T, std::size_t R, std::size_t K, std::size_t C>
[[nodiscard]] constexpr Matrix<T, R, C> operator*(const Matrix<T, R, K> &a,
                                                  const Matrix<T, K, C> &b) noexcept {
  Matrix<T, R, C> result;
  for (std::size_t row = 0; row < R; ++row) {
    for (std::size_t k = 0; k < K; ++k) {
      for (std::size_t column = 0; column < C; ++column) {
        result(row, column) += a(row, k) * b(k, column);
      }
    }
  }
  return result;
}

/// Apply a matrix to a column vector.
template <Scalar T, std::size_t R, std::size_t C>
[[nodiscard]] constexpr Vector<T, R> operator*(const Matrix<T, R, C> &matrix,
                                               const Vector<T, C> &value) noexcept {
  Vector<T, R> result;
  for (std::size_t row = 0; row < R; ++row) {
    for (std::size_t column = 0; column < C; ++column) {
      result[row] += matrix(row, column) * value[column];
    }
  }
  return result;
}

/// Exchange rows and columns.
template <Scalar T, std::size_t R, std::size_t C>
[[nodiscard]] constexpr Matrix<T, C, R> Transpose(const Matrix<T, R, C> &matrix) noexcept {
  Matrix<T, C, R> result;
  for (std::size_t row = 0; row < R; ++row) {
    for (std::size_t column = 0; column < C; ++column) {
      result(column, row) = matrix(row, column);
    }
  }
  return result;
}

/// Sum of the diagonal.
template <Scalar T, std::size_t N> [[nodiscard]] constexpr T Trace(const Matrix<T, N, N> &matrix) noexcept {
  T result{};
  for (std::size_t i = 0; i < N; ++i) {
    result += matrix(i, i);
  }
  return result;
}

namespace detail {
// Some C++23 standard libraries do not yet support constexpr std::abs for floating-point values.
template <std::floating_point T> [[nodiscard]] constexpr T Magnitude(T value) noexcept {
  return value < 0 ? -value : value;
}

template <std::floating_point T, std::size_t N>
constexpr void SwapRows(Matrix<T, N, N> &matrix, std::size_t a, std::size_t b) noexcept {
  for (std::size_t column = 0; column < N; ++column) {
    std::swap(matrix(a, column), matrix(b, column));
  }
}
} // namespace detail

/// Determinant by Gaussian elimination with partial pivoting, O(N³).
/// Intermediates and the result use the coordinate type. Extremely scaled products may overflow.
template <std::floating_point T, std::size_t N>
[[nodiscard]] constexpr T Determinant(Matrix<T, N, N> matrix) noexcept {
  T determinant{ 1 };
  for (std::size_t i = 0; i < N; ++i) {
    auto pivot = i;
    for (std::size_t row = i + 1; row < N; ++row) {
      if (detail::Magnitude(matrix(row, i)) > detail::Magnitude(matrix(pivot, i))) {
        pivot = row;
      }
    }
    if (matrix(pivot, i) == T{}) {
      return T{};
    }
    if (pivot != i) {
      detail::SwapRows(matrix, i, pivot);
      determinant = -determinant;
    }

    determinant *= matrix(i, i);
    for (std::size_t row = i + 1; row < N; ++row) {
      const T factor = matrix(row, i) / matrix(i, i);
      for (std::size_t column = i + 1; column < N; ++column) {
        matrix(row, column) -= factor * matrix(i, column);
      }
    }
  }
  return determinant;
}

/// Gauss-Jordan inverse with scaled partial pivoting, O(N³), using fixed-size storage.
/// Reject non-finite results or pivots at most tolerance times their original row scale.
/// Set tolerance to zero to accept every nonzero pivot. Ill-conditioned results can lose precision.
template <std::floating_point T, std::size_t N>
[[nodiscard]] constexpr std::optional<Matrix<T, N, N>>
Inverse(Matrix<T, N, N> matrix,
        std::type_identity_t<T> tolerance = std::numeric_limits<T>::epsilon() * N) noexcept {
  if (!(tolerance >= T{})) {
    return std::nullopt;
  }

  std::array<T, N> scales{};
  for (std::size_t row = 0; row < N; ++row) {
    for (std::size_t column = 0; column < N; ++column) {
      if (!std::isfinite(matrix(row, column))) {
        return std::nullopt;
      }
      scales[row] = std::max(scales[row], detail::Magnitude(matrix(row, column)));
    }
    if (scales[row] == T{}) {
      return std::nullopt;
    }
  }

  auto inverse = Matrix<T, N, N>::Identity();
  for (std::size_t i = 0; i < N; ++i) {
    auto pivot = i;
    T bestRatio{};
    for (std::size_t row = i; row < N; ++row) {
      const T ratio = detail::Magnitude(matrix(row, i)) / scales[row];
      if (ratio > bestRatio) {
        bestRatio = ratio;
        pivot = row;
      }
    }
    if (bestRatio <= tolerance) {
      return std::nullopt;
    }
    if (pivot != i) {
      detail::SwapRows(matrix, i, pivot);
      detail::SwapRows(inverse, i, pivot);
      std::swap(scales[i], scales[pivot]);
    }

    const T divisor = matrix(i, i);
    for (std::size_t column = 0; column < N; ++column) {
      matrix(i, column) /= divisor;
      inverse(i, column) /= divisor;
    }

    for (std::size_t row = 0; row < N; ++row) {
      if (row == i) {
        continue;
      }
      const T factor = matrix(row, i);
      for (std::size_t column = 0; column < N; ++column) {
        matrix(row, column) -= factor * matrix(i, column);
        inverse(row, column) -= factor * inverse(i, column);
      }
    }
  }

  for (T value : inverse.elements) {
    if (!std::isfinite(value)) {
      return std::nullopt;
    }
  }
  return inverse;
}
/// @}
} // namespace dune

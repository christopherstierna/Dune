# Matrix · Dune Math

[API index](../README.md) · [Math guide](../../Modules/Math.md) · [Math/Projection example](../../../Examples/Math/Projection.cpp)

Link `Dune::Math` and include [`<Dune/Math/Matrix.hpp>`](../../../Include/Dune/Math/Matrix.hpp). These templates use Core values. Angles are radians, vectors are columns and matrices use row-major storage. Check optional results before using degenerate geometry.

## Matrix

```cpp
template <Scalar T, std::size_t Rows, std::size_t Columns> requires(Rows > 0 && Columns > 0 && Rows <= std::numeric_limits<std::size_t>::max() / Columns) struct Matrix
```

Row-major storage with column-vector multiplication. Indices are zero-based and unchecked. Default construction produces zero. For example, Matrix2f{1,2,3,4} has first row (1,2).

| Member | Contract |
| --- | --- |
| `std::array<T, Rows * Columns> elements{}` | Contiguous rows in ascending order. |
| `constexpr T &operator()(std::size_t row, std::size_t column) noexcept` | Mutable element. Requires row &lt; Rows and column &lt; Columns. |
| `constexpr const T &operator()(std::size_t row, std::size_t column) const noexcept` | Constant element. Requires row &lt; Rows and column &lt; Columns. |
| `static constexpr Matrix Identity() noexcept requires(Rows == Columns)` | Multiplicative identity for square matrices. |
| `constexpr bool operator==(const Matrix &) const = default` | Exact element-wise equality. |

## Matrix2

```cpp
template <Scalar T> using Matrix2 = Matrix<T, 2, 2>
```

Square two-dimensional matrix.

## Matrix3

```cpp
template <Scalar T> using Matrix3 = Matrix<T, 3, 3>
```

Square three-dimensional matrix.

## Matrix4

```cpp
template <Scalar T> using Matrix4 = Matrix<T, 4, 4>
```

Square four-dimensional matrix.

## Matrix2f

```cpp
using Matrix2f = Matrix2<float>
```

Single-precision 2 by 2 matrix.

## Matrix3f

```cpp
using Matrix3f = Matrix3<float>
```

Single-precision 3 by 3 matrix.

## Matrix4f

```cpp
using Matrix4f = Matrix4<float>
```

Single-precision 4 by 4 matrix.

## Matrix2d

```cpp
using Matrix2d = Matrix2<double>
```

Double-precision 2 by 2 matrix.

## Matrix3d

```cpp
using Matrix3d = Matrix3<double>
```

Double-precision 3 by 3 matrix.

## Matrix4d

```cpp
using Matrix4d = Matrix4<double>
```

Double-precision 4 by 4 matrix.

## Operator plus

```cpp
template <Scalar T, std::size_t R, std::size_t C> constexpr Matrix<T, R, C> operator+(Matrix<T, R, C> a, const Matrix<T, R, C> &b) noexcept
```

Component-wise sum.

## Operator minus

```cpp
template <Scalar T, std::size_t R, std::size_t C> constexpr Matrix<T, R, C> operator-(Matrix<T, R, C> a, const Matrix<T, R, C> &b) noexcept
```

Component-wise difference.

## Operator multiply

```cpp
template <Scalar T, std::size_t R, std::size_t C> constexpr Matrix<T, R, C> operator*(Matrix<T, R, C> a, std::type_identity_t<T> factor) noexcept
```

Multiply each element by a scalar.

```cpp
template <Scalar T, std::size_t R, std::size_t K, std::size_t C> constexpr Matrix<T, R, C> operator*(const Matrix<T, R, K> &a, const Matrix<T, K, C> &b) noexcept
```

Matrix product. In a composition, the right operand is applied first.

```cpp
template <Scalar T, std::size_t R, std::size_t C> constexpr Vector<T, R> operator*(const Matrix<T, R, C> &matrix, const Vector<T, C> &value) noexcept
```

Apply a matrix to a column vector.

## Transpose

```cpp
template <Scalar T, std::size_t R, std::size_t C> constexpr Matrix<T, C, R> Transpose(const Matrix<T, R, C> &matrix) noexcept
```

Exchange rows and columns.

## Trace

```cpp
template <Scalar T, std::size_t N> constexpr T Trace(const Matrix<T, N, N> &matrix) noexcept
```

Sum of the diagonal.

## Determinant

```cpp
template <std::floating_point T, std::size_t N> constexpr T Determinant(Matrix<T, N, N> matrix) noexcept
```

Determinant by Gaussian elimination with partial pivoting, O(N³). Intermediates and the result use the coordinate type. Extremely scaled products may overflow.

## Inverse

```cpp
template <std::floating_point T, std::size_t N> constexpr std::optional<Matrix<T, N, N>> Inverse(Matrix<T, N, N> matrix, std::type_identity_t<T> tolerance = std::numeric_limits<T>::epsilon() * N) noexcept
```

Gauss-Jordan inverse with scaled partial pivoting, O(N³), using fixed-size storage. Reject non-finite results or pivots at most tolerance times their original row scale. Set tolerance to zero to accept every nonzero pivot. Ill-conditioned results can lose precision.

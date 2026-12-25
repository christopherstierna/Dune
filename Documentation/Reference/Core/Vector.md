# Vector · Dune Core

[API index](../README.md) · [Values guide](../../Modules/Values.md) · [Math/Projection example](../../../Examples/Math/Projection.cpp)

Link `Dune::Core` and include [`<Dune/Core/Vector.hpp>`](../../../Include/Dune/Core/Vector.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## Scalar

```cpp
template <class T> concept Scalar = (std::integral<T> || std::floating_point<T>) && !std::same_as<T, bool> && std::same_as<T, std::remove_cv_t<T>>
```

Arithmetic coordinate types other than bool. Integral operations follow C++ overflow rules.

## Vector

```cpp
template <Scalar T, std::size_t N> requires(N > 0) struct Vector
```

Fixed-size Euclidean vector. Indices must be less than N. The first four dimensions have named components for the common cases N = 2, 3 and 4.

| Member | Contract |
| --- | --- |
| `std::array<T, N> elements{}` | Components in ascending index order. |
| `constexpr T &operator[](std::size_t index) noexcept` | Mutable coordinate access. |
| `constexpr const T &operator[](std::size_t index) const noexcept` | Read-only coordinate access. |
| `constexpr bool operator==(const Vector &) const = default` | Exact component comparison. |

```cpp
template <Scalar T> struct Vector<T, 2>
```

Two-component specialization.

| Member | Contract |
| --- | --- |
| `T x{}` | First component. |
| `T y{}` | Second component. |
| `constexpr const T &operator[](std::size_t index) const noexcept` | Coordinate index in [0,2). |
| `constexpr T &operator[](std::size_t index) noexcept` | Mutable coordinate access. |
| `constexpr bool operator==(const Vector &) const = default` | Exact component comparison. |

```cpp
template <Scalar T> struct Vector<T, 3>
```

Three-component specialization.

| Member | Contract |
| --- | --- |
| `T x{}` | First component. |
| `T y{}` | Second component. |
| `T z{}` | Third component. |
| `constexpr const T &operator[](std::size_t index) const noexcept` | Coordinate index in [0,3). |
| `constexpr T &operator[](std::size_t index) noexcept` | Mutable coordinate access. |
| `constexpr bool operator==(const Vector &) const = default` | Exact component comparison. |

```cpp
template <Scalar T> struct Vector<T, 4>
```

Four-component specialization, also useful for homogeneous coordinates.

| Member | Contract |
| --- | --- |
| `T x{}` | First component. |
| `T y{}` | Second component. |
| `T z{}` | Third component. |
| `T w{}` | Fourth component. |
| `constexpr const T &operator[](std::size_t index) const noexcept` | Coordinate index in [0,4). |
| `constexpr T &operator[](std::size_t index) noexcept` | Mutable coordinate access. |
| `constexpr bool operator==(const Vector &) const = default` | Exact component comparison. |

## Vector2

```cpp
template <Scalar T> using Vector2 = Vector<T, 2>
```

Two coordinates of type T.

## Vector3

```cpp
template <Scalar T> using Vector3 = Vector<T, 3>
```

Three coordinates of type T.

## Vector4

```cpp
template <Scalar T> using Vector4 = Vector<T, 4>
```

Four coordinates of type T.

## Vector2f

```cpp
using Vector2f = Vector2<float>
```

Single-precision pair.

## Vector2d

```cpp
using Vector2d = Vector2<double>
```

Double-precision pair.

## Vector2i

```cpp
using Vector2i = Vector2<int>
```

Signed integer pair.

## Vector2u

```cpp
using Vector2u = Vector2<unsigned>
```

Unsigned integer pair.

## Vector3f

```cpp
using Vector3f = Vector3<float>
```

Single-precision triple.

## Vector3d

```cpp
using Vector3d = Vector3<double>
```

Double-precision triple.

## Vector3i

```cpp
using Vector3i = Vector3<int>
```

Signed integer triple.

## Vector3u

```cpp
using Vector3u = Vector3<unsigned>
```

Unsigned integer triple.

## Vector4f

```cpp
using Vector4f = Vector4<float>
```

Single-precision quadruple.

## Vector4d

```cpp
using Vector4d = Vector4<double>
```

Double-precision quadruple.

## Vector4i

```cpp
using Vector4i = Vector4<int>
```

Signed integer quadruple.

## Vector4u

```cpp
using Vector4u = Vector4<unsigned>
```

Unsigned integer quadruple.

## Operator plus assign

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> &operator+=(Vector<T, N> &a, const Vector<T, N> &b) noexcept
```

Component-wise addition.

## Operator minus assign

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> &operator-=(Vector<T, N> &a, const Vector<T, N> &b) noexcept
```

Component-wise subtraction.

## Operator multiply assign

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> &operator*=(Vector<T, N> &a, std::type_identity_t<T> factor) noexcept
```

Scale all coordinates.

## Operator divide assign

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> &operator/=(Vector<T, N> &a, std::type_identity_t<T> divisor) noexcept
```

Divide by a nonzero scalar. Integral quotients truncate toward zero.

## Operator plus

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> operator+(Vector<T, N> a, const Vector<T, N> &b) noexcept
```

Vector sum.

## Operator minus

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> operator-(Vector<T, N> a, const Vector<T, N> &b) noexcept
```

Vector difference.

```cpp
template <Scalar T, std::size_t N> requires std::is_signed_v<T> constexpr Vector<T, N> operator-(Vector<T, N> a) noexcept
```

Opposite vector.

## Operator multiply

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> operator*(Vector<T, N> a, std::type_identity_t<T> factor) noexcept
```

Scalar product with a vector.

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> operator*(std::type_identity_t<T> factor, Vector<T, N> a) noexcept
```

Scalar product with a vector.

## Operator divide

```cpp
template <Scalar T, std::size_t N> constexpr Vector<T, N> operator/(Vector<T, N> a, std::type_identity_t<T> divisor) noexcept
```

Divide by a nonzero scalar.

## Dot

```cpp
template <Scalar T, std::size_t N> constexpr T Dot(const Vector<T, N> &a, const Vector<T, N> &b) noexcept
```

Inner product accumulated in the coordinate type.

## Cross

```cpp
template <Scalar T> constexpr T Cross(Vector2<T> a, Vector2<T> b) noexcept
```

Signed area of the parallelogram spanned by a and b.

```cpp
template <Scalar T> constexpr Vector3<T> Cross(Vector3<T> a, Vector3<T> b) noexcept
```

Right-handed vector product.

## Length

```cpp
template <Scalar T, std::size_t N> auto Length(const Vector<T, N> &value) noexcept
```

Euclidean length. Integral coordinates promote to double.

## Distance

```cpp
template <Scalar T, std::size_t N> auto Distance(const Vector<T, N> &a, const Vector<T, N> &b) noexcept
```

Euclidean distance. Convert integer differences without signed overflow or unsigned wraparound.

## Normalize

```cpp
template <std::floating_point T, std::size_t N> std::optional<Vector<T, N>> Normalize(Vector<T, N> value) noexcept
```

Unit direction, or no value for a zero or non-finite vector. Scaling avoids overflow of the squared length and preserves tiny nonzero directions.

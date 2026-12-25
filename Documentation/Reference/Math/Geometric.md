# Geometric · Dune Math

[API index](../README.md) · [Math guide](../../Modules/Math.md) · [Math/Projection example](../../../Examples/Math/Projection.cpp)

Link `Dune::Math` and include [`<Dune/Math/Geometric.hpp>`](../../../Include/Dune/Math/Geometric.hpp). These templates use Core values. Angles are radians, vectors are columns and matrices use row-major storage. Check optional results before using degenerate geometry.

## AngleBetween

```cpp
template <std::floating_point T, std::size_t N> std::optional<T> AngleBetween(Vector<T, N> a, Vector<T, N> b) noexcept
```

Unsigned angle in [0,pi] radians, absent if either direction is undefined. The half-angle formula preserves accuracy near parallel and opposite directions.

## Project

```cpp
template <std::floating_point T, std::size_t N> std::optional<Vector<T, N>> Project(Vector<T, N> value, Vector<T, N> axis) noexcept
```

Orthogonal projection onto a line through zero. Reject a zero axis, non-finite inputs and unrepresentable result components.

## Reflect

```cpp
template <std::floating_point T, std::size_t N> constexpr Vector<T, N> Reflect(Vector<T, N> incident, Vector<T, N> normal) noexcept
```

Reflect an incident vector about a surface with unit-length normal.

## Refract

```cpp
template <std::floating_point T, std::size_t N> std::optional<Vector<T, N>> Refract(Vector<T, N> incident, Vector<T, N> normal, std::type_identity_t<T> ratio) noexcept
```

Refract a unit incident direction through a surface with opposing unit normal. The index ratio is incident over transmitted. Invalid ratios and total internal reflection yield no value.

## ClosestPointOnSegment

```cpp
template <std::floating_point T, std::size_t N> Vector<T, N> ClosestPointOnSegment(Vector<T, N> point, Vector<T, N> a, Vector<T, N> b) noexcept
```

Nearest point on the closed segment [a,b]. A point segment returns a.

## Barycentric

```cpp
template <std::floating_point T> std::optional<Vector3<T>> Barycentric(Vector2<T> point, Vector2<T> a, Vector2<T> b, Vector2<T> c) noexcept
```

Weights of point in the triangle (a,b,c). Negative weights indicate an exterior point. Collinear vertices or an unrepresentable result produce no value.

## SampleDisk

```cpp
template <std::floating_point T = float, std::uniform_random_bit_generator Engine> Vector2<T> SampleDisk(Engine &engine)
```

Sample uniformly by area on the unit disk with a caller-owned random engine.

## SampleSphere

```cpp
template <std::floating_point T = float, std::uniform_random_bit_generator Engine> Vector3<T> SampleSphere(Engine &engine)
```

Sample uniformly over the unit sphere's surface with a caller-owned random engine.

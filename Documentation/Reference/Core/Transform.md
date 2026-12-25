# Transform · Dune Core

[API index](../README.md) · [Values guide](../../Modules/Values.md) · [Renderer/Window example](../../../Examples/Renderer/Window.cpp)

Link `Dune::Core` and include [`<Dune/Core/Transform.hpp>`](../../../Include/Dune/Core/Transform.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## ToRadians

```cpp
template <std::floating_point T> constexpr T ToRadians(T degrees) noexcept
```

Convert degrees to radians in the input precision.

## ToDegrees

```cpp
template <std::floating_point T> constexpr T ToDegrees(T radians) noexcept
```

Convert radians to degrees in the input precision.

## Transform2D

```cpp
struct Transform2D
```

Column-vector affine transform. Defaults to identity. Multiplication applies the right operand first.

| Member | Contract |
| --- | --- |
| `float a{ 1 }` | x basis, horizontal coordinate. |
| `float b{}` | x basis, vertical coordinate. |
| `float c{}` | y basis, horizontal coordinate. |
| `float d{ 1 }` | y basis, vertical coordinate. |
| `float tx{}` | Horizontal displacement. |
| `float ty{}` | Vertical displacement. |
| `static constexpr Transform2D Translation(Vector2f offset) noexcept` | Translate by an offset in destination units. |
| `static constexpr Transform2D Scaling(Vector2f scale) noexcept` | Stretch each axis about the origin. Negative components mirror that axis. |
| `static Transform2D Rotation(float radians) noexcept` | Positive angles turn from x toward y, clockwise in Dune window coordinates. |
| `constexpr Vector2f TransformVector(Vector2f value) const noexcept` | Apply only the linear part, appropriate for displacements. |
| `constexpr Point2f TransformPoint(Point2f point) const noexcept` | Map a point, including translation. |
| `constexpr Transform2D operator*(const Transform2D &rhs) const noexcept` | Compose transformations, applying rhs first. |
| `constexpr Transform2D &operator*=(const Transform2D &rhs) noexcept` | Append a local transformation. |
| `constexpr bool operator==(const Transform2D &) const = default` | Exact coefficient comparison. |
| `std::optional<Transform2D> Inverse() const noexcept` | Return no value for singular or non-finite transforms, or when an inverse coefficient exceeds the float range. Double intermediates preserve small determinants. |

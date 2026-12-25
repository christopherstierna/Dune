# Geometry · Dune Core

[API index](../README.md) · [Values guide](../../Modules/Values.md) · [Renderer/TextureSampling example](../../../Examples/Renderer/TextureSampling.cpp)

Link `Dune::Core` and include [`<Dune/Core/Geometry.hpp>`](../../../Include/Dune/Core/Geometry.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## Point2

```cpp
template <Scalar T> using Point2 = Vector2<T>
```

A position in the plane.

## Size2

```cpp
template <Scalar T> using Size2 = Vector2<T>
```

Width (x) and height (y).

## Point2f

```cpp
using Point2f = Point2<float>
```

Fractional position.

## Point2i

```cpp
using Point2i = Point2<int>
```

Signed position.

## Point2u

```cpp
using Point2u = Point2<unsigned>
```

Unsigned position.

## Size2u

```cpp
using Size2u = Size2<unsigned>
```

Pixel dimensions.

## Size2i

```cpp
using Size2i = Size2<int>
```

Signed dimensions.

## Size2f

```cpp
using Size2f = Size2<float>
```

Fractional dimensions.

## Rect

```cpp
template <Scalar T> struct Rect
```

Half-open, axis-aligned rectangle. Nonpositive extents make the rectangle empty.

| Member | Contract |
| --- | --- |
| `T x{}` | Left edge, inclusive. |
| `T y{}` | Top edge, inclusive. |
| `T width{}` | Horizontal extent. |
| `T height{}` | Vertical extent. |
| `constexpr bool Empty() const noexcept` | Whether this rectangle has no interior. |
| `constexpr bool Contains(Point2<T> point) const noexcept` | Test a point without computing a potentially overflowing right or bottom edge. |
| `constexpr bool operator==(const Rect &) const = default` | Exact origin and extent comparison. |

## Rectf

```cpp
using Rectf = Rect<float>
```

Continuous bounds.

## Recti

```cpp
using Recti = Rect<int>
```

Signed integer bounds.

## Rectu

```cpp
using Rectu = Rect<unsigned>
```

Pixel bounds.

## Intersection

```cpp
template <Scalar T> constexpr std::optional<Rect<T>> Intersection(Rect<T> a, Rect<T> b) noexcept
```

The shared region, if the rectangles overlap with positive area.

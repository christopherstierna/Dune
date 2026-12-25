# Interpolation · Dune Core

[API index](../README.md) · [Values guide](../../Modules/Values.md) · [Animation/Keyframes example](../../../Examples/Animation/Keyframes.cpp)

Link `Dune::Core` and include [`<Dune/Core/Interpolation.hpp>`](../../../Include/Dune/Core/Interpolation.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## Lerp

```cpp
template <std::floating_point T> constexpr T Lerp(T a, T b, std::type_identity_t<T> t) noexcept
```

Linear interpolation or extrapolation with endpoints at 0 and 1.

```cpp
template <std::floating_point T, std::size_t N> constexpr Vector<T, N> Lerp(Vector<T, N> a, Vector<T, N> b, std::type_identity_t<T> t) noexcept
```

Component-wise interpolation along a straight line.

```cpp
template <std::floating_point T> constexpr Rect<T> Lerp(Rect<T> a, Rect<T> b, std::type_identity_t<T> t) noexcept
```

Interpolate origin and extents independently.

```cpp
constexpr Transform2D Lerp(Transform2D a, Transform2D b, float t) noexcept
```

Interpolate affine coefficients. This may introduce shear or a singular midpoint. To preserve rigidity, interpolate the angle and translation separately.

```cpp
inline Color Lerp(Color a, Color b, float t) noexcept
```

Interpolate encoded sRGB bytes with straight alpha. Round and saturate each channel.

## LerpLinear

```cpp
inline Color LerpLinear(Color a, Color b, float t) noexcept
```

Interpolate in linear light with straight alpha before re-encoding.

## LerpClamped

```cpp
template <class T, std::floating_point F> constexpr T LerpClamped(const T &a, const T &b, F t)
```

Interpolate after restricting a finite parameter to [0,1].

## InverseLerp

```cpp
template <std::floating_point T> constexpr std::optional<T> InverseLerp(T a, T b, T value) noexcept
```

Recover the interpolation parameter. Equal endpoints have no unique result.

## Smoothstep

```cpp
template <std::floating_point T> constexpr T Smoothstep(T t) noexcept
```

Clamped cubic easing with zero velocity at each endpoint.

## Smootherstep

```cpp
template <std::floating_point T> constexpr T Smootherstep(T t) noexcept
```

Clamped quintic easing with zero endpoint velocity and acceleration.

## Easing

```cpp
enum class Easing
```

Standard time remappings. All take a normalized time.

| Enumerator | Contract |
| --- | --- |
| `Linear` | Constant rate. |
| `QuadraticIn` | Constant acceleration. |
| `QuadraticOut` | Constant deceleration. |
| `CubicIn` | Cubic acceleration. |
| `CubicOut` | Cubic deceleration. |
| `SineInOut` | Half cosine. |
| `Smooth` | Cubic smoothstep. |
| `Smoother` | Quintic smootherstep. |

## Ease

```cpp
inline double Ease(Easing easing, double t) noexcept
```

Apply a standard easing to a finite time, clamped to [0,1].

## CubicBezierEasing

```cpp
class CubicBezierEasing
```

Cubic Bézier timing curve from (0,0) to (1,1). Vertical control values can overshoot.

| Member | Contract |
| --- | --- |
| `CubicBezierEasing(Vector2d first, Vector2d second)` | Throws std::invalid_argument for non-finite controls or x outside [0,1]. |
| `double operator()(double time) const noexcept` | Invert the monotone x coordinate by bisection and return y at that parameter. |

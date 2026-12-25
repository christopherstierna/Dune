# Quaternion · Dune Math

[API index](../README.md) · [Math guide](../../Modules/Math.md) · [Math/Projection example](../../../Examples/Math/Projection.cpp)

Link `Dune::Math` and include [`<Dune/Math/Quaternion.hpp>`](../../../Include/Dune/Math/Quaternion.hpp). These templates use Core values. Angles are radians, vectors are columns and matrices use row-major storage. Check optional results before using degenerate geometry.

## Quaternion

```cpp
template <std::floating_point T> struct Quaternion
```

Hamilton quaternion in scalar-first order. The default rotation is identity. For rotation operations supply unit quaternions, normalizing after repeated composition.

| Member | Contract |
| --- | --- |
| `T w{ 1 }` | Real part. |
| `T x{}` | i component. |
| `T y{}` | j component. |
| `T z{}` | k component. |
| `constexpr bool operator==(const Quaternion &) const = default` | Exact coefficient comparison. Opposite signs describe the same rotation but compare unequal. |

## Quaternionf

```cpp
using Quaternionf = Quaternion<float>
```

Single-precision quaternion.

## Quaterniond

```cpp
using Quaterniond = Quaternion<double>
```

Double-precision quaternion.

## Operator multiply

```cpp
template <std::floating_point T> constexpr Quaternion<T> operator*(Quaternion<T> a, Quaternion<T> b) noexcept
```

Hamilton product. For unit rotations, apply b and then a.

## Conjugate

```cpp
template <std::floating_point T> constexpr Quaternion<T> Conjugate(Quaternion<T> q) noexcept
```

Conjugation is inversion for unit quaternions.

## Normalize

```cpp
template <std::floating_point T> std::optional<Quaternion<T>> Normalize(Quaternion<T> q) noexcept
```

Return no value for a zero or non-finite quaternion.

## AxisAngle

```cpp
template <std::floating_point T> std::optional<Quaternion<T>> AxisAngle(Vector3<T> axis, std::type_identity_t<T> radians) noexcept
```

Right-handed rotation about a nonzero axis. Reject non-finite parameters.

## Rotate

```cpp
template <std::floating_point T> constexpr Vector3<T> Rotate(Quaternion<T> rotation, Vector3<T> value) noexcept
```

Rotate a vector with a unit quaternion.

## Rotation

```cpp
template <std::floating_point T> constexpr Matrix4<T> Rotation(Quaternion<T> q) noexcept
```

Convert a unit rotation to a homogeneous 4 by 4 matrix.

## FromEuler

```cpp
template <std::floating_point T> Quaternion<T> FromEuler(Vector3<T> radians) noexcept
```

Fixed-axis rotations about X, then Y, then Z in radians.

## ToEuler

```cpp
template <std::floating_point T> Vector3<T> ToEuler(Quaternion<T> q) noexcept
```

Recover fixed-axis XYZ radians from a unit quaternion. At gimbal lock choose Z = 0.

## Slerp

```cpp
template <std::floating_point T> Quaternion<T> Slerp(Quaternion<T> first, Quaternion<T> last, std::type_identity_t<T> t) noexcept
```

Shortest-arc spherical interpolation of unit rotations. Clamp t to [0,1]. Requires finite inputs. Near coincident rotations use normalized linear interpolation.

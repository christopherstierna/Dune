# Projection · Dune Math

[API index](../README.md) · [Math guide](../../Modules/Math.md) · [Math/Projection example](../../../Examples/Math/Projection.cpp)

Link `Dune::Math` and include [`<Dune/Math/Projection.hpp>`](../../../Include/Dune/Math/Projection.hpp). These templates use Core values. Angles are radians, vectors are columns and matrices use row-major storage. Check optional results before using degenerate geometry.

## Handedness

```cpp
enum class Handedness
```

Direction of the viewing axis in camera space.

| Enumerator | Contract |
| --- | --- |
| `Right` | Points in front have negative z. |
| `Left` | Points in front have positive z. |

## ClipDepth

```cpp
enum class ClipDepth
```

Normalized z interval after perspective division.

| Enumerator | Contract |
| --- | --- |
| `MinusOneToOne` | Near maps to -1, far to +1. |
| `ZeroToOne` | Near maps to zero, far to +1. |

## ProjectionConvention

```cpp
struct ProjectionConvention
```

Conventions shared by projection matrices and camera-space calculations.

| Member | Contract |
| --- | --- |
| `Handedness handedness{ Handedness::Right }` | Direction in front of the camera. |
| `ClipDepth depth{ ClipDepth::MinusOneToOne }` | Target depth interval. |

## ToMatrix

```cpp
constexpr Matrix3f ToMatrix(Transform2D transform) noexcept
```

Lift an affine Core transform to a homogeneous 3 by 3 matrix.

## Translation

```cpp
template <Scalar T> constexpr Matrix4<T> Translation(Vector3<T> offset) noexcept
```

Construct a homogeneous translation matrix.

## Scaling

```cpp
template <Scalar T> constexpr Matrix4<T> Scaling(Vector3<T> factors) noexcept
```

Construct a homogeneous, axis-aligned scaling matrix.

## Perspective

```cpp
template <std::floating_point T> std::optional<Matrix4<T>> Perspective(T verticalRadians, T aspect, T nearDistance, T farDistance, ProjectionConvention convention = {}) noexcept
```

Symmetric perspective projection. Positive distances are measured along the viewing axis. Return no matrix unless 0 &lt; vertical field of view &lt; pi, aspect (width/height) is positive, 0 &lt; nearDistance &lt; farDistance and finite, nondegenerate coefficients can be represented.

## Orthographic

```cpp
template <std::floating_point T> constexpr std::optional<Matrix4<T>> Orthographic(T left, T right, T bottom, T top, T nearDistance, T farDistance, ProjectionConvention convention = {}) noexcept
```

Orthographic projection with nearDistance &lt; farDistance, measured along the viewing axis. An inverted top/bottom pair selects y-down coordinates. Reject empty or non-finite bounds.

## LookAt

```cpp
template <std::floating_point T> std::optional<Matrix4<T>> LookAt(Vector3<T> eye, Vector3<T> target, Vector3<T> up, Handedness handedness = Handedness::Right) noexcept
```

World-to-camera view matrix. Reject coincident eye and target, a parallel or zero up direction and non-finite bases. A valid up vector need not be normalized.

## TransformPoint

```cpp
template <std::floating_point T> constexpr std::optional<Vector3<T>> TransformPoint(const Matrix4<T> &matrix, Vector3<T> point) noexcept
```

Apply a homogeneous transform and divide by w. For unprojection pass the inverse matrix. Returns no point at infinity or when the output is not finite. No clipping is performed.

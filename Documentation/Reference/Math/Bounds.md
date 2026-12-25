# Bounds · Dune Math

[API index](../README.md) · [Math guide](../../Modules/Math.md) · [Math/Projection example](../../../Examples/Math/Projection.cpp)

Link `Dune::Math` and include [`<Dune/Math/Bounds.hpp>`](../../../Include/Dune/Math/Bounds.hpp). These templates use Core values. Angles are radians, vectors are columns and matrices use row-major storage. Check optional results before using degenerate geometry.

## Ray

```cpp
template <std::floating_point T, std::size_t N = 3> struct Ray
```

Half-line parameterized as origin + direction * t, t &gt;= 0. Unit direction makes t a distance.

| Member | Contract |
| --- | --- |
| `Vector<T, N> origin` | Starting point. |
| `Vector<T, N> direction` | Nonzero direction. |
| `constexpr Vector<T, N> At(T t) const noexcept` | Evaluate the ray at a nonnegative parameter. |

## RayInterval

```cpp
template <std::floating_point T> struct RayInterval
```

Closed interval of ray parameters within a solid object.

| Member | Contract |
| --- | --- |
| `T enter{}` | Zero when starting inside the volume. |
| `T exit{}` | Last intersection. Tangent hits have equal endpoints. |

## AxisAlignedBox

```cpp
template <Scalar T, std::size_t N = 3> struct AxisAlignedBox
```

Closed bounds, including the upper face. A zero extent is a valid degenerate axis. This differs from the half-open pixel regions represented by Rect.

| Member | Contract |
| --- | --- |
| `Vector<T, N> minimum` | Component-wise lower bound. |
| `Vector<T, N> maximum` | Component-wise upper bound. |
| `constexpr bool Valid() const noexcept` | Reject reversed bounds and non-finite floating point components. |
| `constexpr bool Contains(const Vector<T, N> &point) const noexcept` | Test a point against every closed interval. |

## Intersects

```cpp
template <Scalar T, std::size_t N> constexpr bool Intersects(const AxisAlignedBox<T, N> &a, const AxisAlignedBox<T, N> &b) noexcept
```

True for overlapping or touching boxes. Invalid boxes never intersect.

```cpp
template <std::floating_point T> bool Intersects(const OrientedBox<T> &a, const OrientedBox<T> &b, std::type_identity_t<T> tolerance = 0) noexcept
```

Test both sets of face normals and all nine edge pairs for a separating axis. Supply unit orientations and finite inputs with representable projections. Touching counts as overlap. A nonnegative tolerance allows that much gap on each axis in world units. Invalid extents or tolerance return false.

## ClosestPoint

```cpp
template <Scalar T, std::size_t N> constexpr std::optional<Vector<T, N>> ClosestPoint(Vector<T, N> point, const AxisAlignedBox<T, N> &box) noexcept
```

Clamp a point to the nearest point of a closed volume. Invalid bounds return no point.

```cpp
template <std::floating_point T> constexpr std::optional<Vector3<T>> ClosestPoint(Vector3<T> point, const OrientedBox<T> &box) noexcept
```

Nearest point on or inside a closed box with a unit orientation. Invalid extents and non-finite local coordinates yield no point.

## Intersection

```cpp
template <std::floating_point T, std::size_t N> constexpr std::optional<RayInterval<T>> Intersection(const Ray<T, N> &ray, const AxisAlignedBox<T, N> &box) noexcept
```

Intersect the ray with successive axis-aligned slabs. Parallel rays on a face are inside that slab. Invalid inputs, misses and hits outside the representable parameter range return no interval.

```cpp
template <std::floating_point T> constexpr std::optional<RayInterval<T>> Intersection(const Ray<T> &ray, const OrientedBox<T> &box) noexcept
```

Transform a ray to the box's local coordinates and intersect its six faces.

```cpp
template <std::floating_point T> constexpr std::optional<T> Intersection(const Ray<T> &ray, const Plane<T> &plane) noexcept
```

Ray parameter at a unique plane hit. Parallel and coplanar rays have no unique hit.

## OrientedBox

```cpp
template <std::floating_point T> struct OrientedBox
```

A closed three-dimensional box in its own orthonormal coordinate frame.

| Member | Contract |
| --- | --- |
| `Vector3<T> center` | World-space center. |
| `Vector3<T> halfSize` | Nonnegative distance from center to each pair of faces. |
| `Quaternion<T> orientation` | Unit quaternion from local to world space. |
| `constexpr bool Contains(Vector3<T> point) const noexcept` | Return whether a world point lies on or inside the box. |

## Plane

```cpp
template <std::floating_point T> struct Plane
```

Oriented plane satisfying Dot(normal, point) + offset = 0.

| Member | Contract |
| --- | --- |
| `Vector3<T> normal` | Unit normal toward the positive half-space. |
| `T offset{}` | Signed distance from the origin to the plane along the negative normal. |
| `constexpr T SignedDistance(Vector3<T> point) const noexcept` | Positive in the half-space facing the normal. |

## Frustum

```cpp
template <std::floating_point T> struct Frustum
```

Convex viewing volume. Inside points have nonnegative distance to all six planes.

| Member | Contract |
| --- | --- |
| `std::array<Plane<T>, 6> planes` | Inward-facing planes in left, right, bottom, top, near, far order. |
| `constexpr bool Contains(Vector3<T> point, T tolerance = 0) const noexcept` | Include points up to a nonnegative tolerance outside each plane, in world units. |
| `constexpr bool MayIntersect(const AxisAlignedBox<T> &box) const noexcept` | Conservative culling test. False guarantees disjointness. True can include near misses at frustum corners because only the six frustum face normals are checked. |

## ExtractFrustum

```cpp
template <std::floating_point T> std::optional<Frustum<T>> ExtractFrustum(const Matrix4<T> &matrix, ClipDepth depth = ClipDepth::MinusOneToOne) noexcept
```

Extract clip inequalities from projection * view using the projection's depth interval. Reject degenerate planes, including a far plane at infinity.

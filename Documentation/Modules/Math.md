# Extended mathematics

Enable `DUNE_MATH=ON`, link `Dune::Math` and include `<Dune/Math.hpp>`. This header-only target inherits the [Core value types](Values.md) and C++23 requirement. Math uses fixed-size values, no device state and no global random engine. Functions work on independent copies or const references. The only state consumed by the random helpers is the engine passed by the caller. For complex arithmetic use the standard library's `std::complex<T>` directly.

## Matrices and transforms

[Matrix.hpp](../../Include/Dune/Math/Matrix.hpp) stores `Matrix<T, Rows, Columns>` in a contiguous row-major array. Index with `m(row, column)`, starting at zero. Values default to zero. A square matrix's `Identity()` creates a diagonal of ones. Vectors are columns. In `projection * view * model * point` the model acts first. A graphics API expecting column-major memory may need a transpose before upload.

```cpp
const auto model = dune::Translation(dune::Vector3d{ 2, 1, 0 }) *
                   dune::Scaling(dune::Vector3d{ 3, 3, 3 });
const auto world = dune::TransformPoint(model, { 1, 2, 0 }); // (5, 7, 0)
```

`TransformPoint` adds a homogeneous component of one and divides the result by w. A zero w or non-finite output returns no point. To transform a direction, multiply a four-vector with w equal to zero. For a 2D affine transform, `ToMatrix` produces the corresponding 3 × 3 matrix.

`Determinant` uses partial pivoting. `Inverse` uses scaled partial pivoting and rejects a pivot when its magnitude relative to the original row maximum is at most `N * epsilon` by default. Override the tolerance only after considering input precision. Both take cubic time with stack storage quadratic in N, intended for small fixed-size graphics and simulation matrices. Inversion can return no matrix for non-finite, singular or ill-conditioned input. A finite result still carries rounding error. Products can overflow in extreme ranges. Prefer double precision when composing many operations and compare with scale-appropriate tolerances.

## Rotations and projection

[Quaternion.hpp](../../Include/Dune/Math/Quaternion.hpp) uses scalar-first Hamilton quaternions (w,x,y,z), with identity (1,0,0,0). Angles are radians, positive by the right-hand rule. `AxisAngle` normalizes a nonzero axis. `FromEuler` applies rotations around fixed X, Y, Z axes in that order. `ToEuler` selects zero Z at gimbal lock. A recovered angle triple need only represent the same orientation. Rotations use unit quaternions. Normalize after repeated products. `Slerp` chooses the shorter arc by accounting for the equivalent signs of a rotation, and clamps interpolation to [0,1].

[Projection.hpp](../../Include/Dune/Math/Projection.hpp) uses a shared convention for perspective and orthographic matrices.

| Convention | Default | Alternative |
| --- | --- | --- |
| Viewing direction | `Handedness::Right` looks toward negative z | `Handedness::Left` looks toward positive z |
| Normalized depth | `ClipDepth::MinusOneToOne` maps near to -1 | `ClipDepth::ZeroToOne` maps near to 0 |
| Far plane | +1 | +1 |

Pass the same handedness to `LookAt` and projection construction. `LookAt` takes world-space eye, target and up direction. It rejects a coincident eye and target, and up directions parallel or almost parallel to the viewing direction. Perspective uses vertical field of view, width divided by height, and positive near and far distances. Orthographic bounds are left, right, bottom, top, near and far. To select a top-left origin, use a bottom coordinate greater than the top coordinate. To map an ordinary y-up normalized position into window pixels use `(x + 1) * width / 2` and `(1 - y) * height / 2`. To unproject, reverse the viewport mapping, supply normalized depth, then use `TransformPoint` with the inverse view-projection matrix.

## Geometry and sampling

[Geometric.hpp](../../Include/Dune/Math/Geometric.hpp) provides angles, projection onto a direction, reflection, refraction, segment closest points and planar barycentric coordinates. Use finite inputs. Segment projection rescales endpoint differences that overflow. Barycentric coordinates use a separate power-of-two scale on each axis before area calculations. Rounding can still obscure extremely thin triangles. Reflection and refraction expect unit normals. Refraction expects a unit ray pointing into the surface, and returns no direction on total internal reflection. Negative barycentric weights place the point outside the triangle. Collinear vertices have no unique weights. `SampleDisk` samples by area and `SampleSphere` samples the surface. Both consume a standard uniform random bit generator. Standard distribution outputs may vary across C++ libraries.

[Bounds.hpp](../../Include/Dune/Math/Bounds.hpp) uses closed intervals for solid geometry. Touching boxes intersect. Axis-aligned bounds and rays support arbitrary positive dimensions. Oriented boxes use a unit quaternion and nonnegative half-extents in 3D. A ray hit parameter measures distance only for a unit direction. Parallel rays on a box face can hit the box. A plane hit requires a unique nonnegative parameter. `ClosestPoint(point, box)` clamps in box coordinates. `Intersects(a, b, tolerance)` checks each oriented box’s three face normals and the nine possible cross products of edge directions. The optional tolerance permits a gap on each separating axis, measured in world units. It defaults to zero. Use a small positive tolerance for nearly touching rotated faces. Calculations assume representable differences and projections. [Projection.cpp](../../Examples/Math/Projection.cpp) casts a ray through a projected point and prints where it enters a box.

Use `ExtractFrustum(projection * view, depth)` with the same depth convention as the projection. The planes face inward. A point on a plane is included, with an optional tolerance in world units. `MayIntersect` conservatively tests a box against those six planes and can keep extra geometry near corners. Extraction needs six finite planes, so an unrepresentable far plane can fail. The [projection example](../../Examples/Math/Projection.cpp) checks visibility and projects a point.

## Extending and verifying

Constrain operations by the numeric properties they need. Integer matrix multiplication and dot products require representable intermediates. Division-dependent algorithms should constrain floating-point types. Keep universal values in Core only when other modules need them. Add compile-time dimension checks, degenerate inputs, known solutions and round-trip tests in [Math.cpp](../../Tests/Math.cpp). Verify both handedness and depth choices for camera changes.

```sh
cmake -S . -B Build/Math -DDUNE_MATH=ON -DDUNE_BUILD_TESTS=ON -DDUNE_BUILD_EXAMPLES=ON
cmake --build Build/Math --target MathTest ValuesTest DuneMathProjection
ctest --test-dir Build/Math -R '^(Math|Values)$' --output-on-failure
```

# Core values and animation

Link `Dune::Core` and include `<Dune/Core.hpp>` or just the relevant header below. These facilities work with the display disconnected, with every optional module disabled. [Math](Math.md) extends the same coordinate types. See the [architecture](../Architecture/Overview.md) for the dependency graph.

## Coordinates and geometry

[Vector.hpp](../../Include/Dune/Core/Vector.hpp) provides `Vector<T, N>` for non-boolean arithmetic types and positive dimensions. The two-, three- and four-coordinate specializations expose named members. Index each value with `v[i]` in the range [0, N). Only the general form has an array. Avoid pointer arithmetic across the named members.

`Dot`, `Cross` and arithmetic operators compute in the coordinate type. Choose a type large enough for intermediate products. Scalar multiplication and division convert the scalar to that type. Keep divisors nonzero. `Length` and `Distance` promote integral inputs to double. Floating-point `Normalize` returns an optional direction, empty for zero and non-finite vectors. It scales by the largest magnitude before squaring to handle extreme lengths.

[Geometry.hpp](../../Include/Dune/Core/Geometry.hpp) uses aliases for positions and sizes. In `Size2u`, x is width and y is height. A `Rect<T>` includes its top and left edges, so neighboring non-overlapping tiles never contain the same point. Nonpositive width or height makes a rectangle empty. `Intersection` returns no value for an empty overlap. Integer membership and overlap tests avoid overflowing at the edge of the coordinate range.

[Transform.hpp](../../Include/Dune/Core/Transform.hpp) maps a point to `(a*x + c*y + tx, b*x + d*y + ty)`. `TransformVector` leaves out translation. Products act from right to left on column vectors. Positive radians turn clockwise on a y-down window. `Inverse()` uses double intermediates and reports singular or out-of-range inverses with `std::nullopt`. Nearly singular transforms can magnify errors. To rotate around an arbitrary center, translate that point to the origin first.

```cpp
const dune::Vector2f center{ 100, 50 };
const auto turn = dune::Transform2D::Translation(center) *
                  dune::Transform2D::Rotation(dune::ToRadians(90.0f)) *
                  dune::Transform2D::Translation(-center);
const auto result = turn.TransformPoint({ 110, 50 }); // Approximately (100, 60).
```

## Color and interpolation

[Color.hpp](../../Include/Dune/Core/Color.hpp) stores straight alpha and encoded sRGB bytes. `ToRGBA()` produces the number 0xRRGGBBAA in any host byte order. `ToLinear` decodes RGB into floating-point values, with alpha normalized independently. `ToSRGB` encodes, rounds and saturates to bytes. NaN channels become zero.

[Interpolation.hpp](../../Include/Dune/Core/Interpolation.hpp) has no playback state. `Lerp` extrapolates, while `LerpClamped` limits progress to [0,1]. Inputs should be finite. For black and white, the encoded midpoint is byte 128. `LerpLinear` computes the optical midpoint in linear light and encodes it to 188. Both interpolate alpha separately and preserve the RGB contribution from fully transparent endpoints. For a fade without a hue shift, keep the same RGB at both ends.

`InverseLerp` returns no value for equal endpoints. `Smoothstep`, `Smootherstep` and `Ease` map normalized time to progress. A `CubicBezierEasing` object accepts two control points with x in [0,1] and any finite y. It solves the x-coordinate by bisection. Apply its output to `Lerp` to allow overshoot. Affine interpolation blends coefficients and may collapse a shape halfway through a half-turn. Interpolate angles explicitly for rigid rotations.

## Playback

[Animation.hpp](../../Include/Dune/Core/Animation.hpp) uses fractional seconds and accepts standard chrono durations. A `Tween<T>` owns two values, a positive duration and an easing curve. Sample it without maintaining a cursor. A `Timeline<T>` owns a vector of keyframes and a playhead. The first time must be zero and subsequent times must strictly increase. Invalid construction throws `std::invalid_argument`. Each easing applies from that keyframe to the next.

```cpp
using namespace std::chrono_literals;
dune::Timeline<float> opacity{ {
    { 0s, 0.0f, dune::Easing::Smooth },
    { 1s, 1.0f },
    { 2s, 0.0f }
} };
opacity.Advance(500ms);
const float half = opacity.Value();
```

Advance by a frame timer's delta or seek directly. Negative deltas rewind. Non-looping tracks clamp to both endpoints. Looping tracks wrap into [0, duration), including negative offsets. `Value()` uses binary search and performs no internal allocation. Core value types and cursors have independent state. Synchronize concurrent mutation of the same cursor. The [keyframes example](../../Examples/Animation/Keyframes.cpp) prints nine samples over one cycle.

## Extension and tests

Add an overload of `Lerp` in the owning namespace of an interpolable type. Test extrapolation, endpoint preservation and any invalid input rules before using the type with timelines. Keep stateful playback separate from mathematical evaluation. Extend [Values.cpp](../../Tests/Values.cpp), then build `ValuesTest` and `DuneAnimationKeyframes` with tests and examples enabled. Run `ctest --test-dir Build/Debug -R '^Values$' --output-on-failure` for that build tree.

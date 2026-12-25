# Animation · Dune Core

[API index](../README.md) · [Values guide](../../Modules/Values.md) · [Animation/Keyframes example](../../../Examples/Animation/Keyframes.cpp)

Link `Dune::Core` and include [`<Dune/Core/Animation.hpp>`](../../../Include/Dune/Core/Animation.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## AnimationTime

```cpp
using AnimationTime = std::chrono::duration<double>
```

Time relative to the beginning of an animation, expressed in seconds.

## Tween

```cpp
template <class T> class Tween
```

Immutable two-endpoint interpolation, sampled using an external clock.

| Member | Contract |
| --- | --- |
| `Tween(T from, T to, AnimationTime duration, Easing easing = Easing::Linear)` | Own both values. Throws std::invalid_argument unless duration is positive and finite. |
| `T Sample(AnimationTime elapsed) const` | Clamp to the start or end value outside the duration. NaN is invalid. |

## Keyframe

```cpp
template <class T> struct Keyframe
```

One animation value and the easing for the interval that follows it.

| Member | Contract |
| --- | --- |
| `AnimationTime time` | Offset from the start of the animation. |
| `T value` | Value reached at this time. |
| `Easing easing{ Easing::Linear }` | Ignored on the last keyframe. |

## Timeline

```cpp
template <class T> class Timeline
```

Owned, single-track playback cursor. A looping timeline covers [0,duration). Instances are independent. Synchronize concurrent mutation of the same instance.

| Member | Contract |
| --- | --- |
| `explicit Timeline(std::vector<Keyframe<T>> frames, bool loop = false)` | Require at least two finite, strictly increasing times starting at zero. Throws std::invalid_argument if those requirements are violated. |
| `AnimationTime Position() const noexcept` | Current playhead relative to the first keyframe. |
| `AnimationTime Duration() const noexcept` | Time spanned by one pass, zero on an empty moved-from track. |
| `bool Finished() const noexcept` | Non-looping tracks finish on their final keyframe. |
| `void Seek(AnimationTime time)` | Clamp a non-looping cursor or wrap a looping one, including negative offsets. Throws std::invalid_argument for a non-finite time. |
| `void Advance(AnimationTime delta)` | Move the playhead by a signed duration. The resulting time must be finite. |
| `T Value() const` | Sample the current interval. O(log N) search with no internal allocations. Throws std::logic_error on an empty moved-from track. |

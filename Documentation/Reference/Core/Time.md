# Time · Dune Core

[API index](../README.md) · [Core guide](../../Modules/Core.md) · [Core/Simulation example](../../../Examples/Core/Simulation.cpp)

Link `Dune::Core` and include [`<Dune/Core/Time.hpp>`](../../../Include/Dune/Core/Time.hpp). Values own their storage unless marked as views. Synchronize shared mutation. File and path operations are synchronous and need no display.

## Clock

```cpp
using Clock = std::chrono::steady_clock
```

Wall-independent clock used by events and frame intervals.

## Seconds

```cpp
using Seconds = std::chrono::duration<double>
```

Fractional seconds. Accepts integral chrono durations without truncation.

## CaptureStamp

See [matching camera frames to audio blocks](../../Modules/Devices.md#match-a-video-frame-to-audio) and [the synchronization demo](../../../Examples/Media/Sync.cpp).

```cpp
struct CaptureStamp
```

Position in a capture stream on the same monotonic clock as application events. Sequence numbers belong to one stream. Never compare them across devices.

| Member | Contract |
| --- | --- |
| `Clock::time_point time{}` | First audio sample in a block or one video frame, in Core clock units. |
| `std::uint64_t sequence{}` | Zero-based audio frame or video frame index, including known losses. |
| `bool estimated{ true }` | True when timing is inferred from arrival rather than a device timestamp. |
| `bool discontinuity{}` | First delivery, gap, clock reset or stream restart. Discard earlier matches. |

## Stopwatch

```cpp
class Stopwatch
```

Accumulates elapsed time from construction or the last restart.

| Member | Contract |
| --- | --- |
| `Seconds Elapsed() const noexcept` | Time since the current interval began. |
| `Seconds Restart() noexcept` | Start a new interval and return the duration of the previous one. |

## FrameTimer

See [the paced window animation](../../../Examples/Window/Animation.cpp) for timed event waits.

```cpp
class FrameTimer
```

Single-thread frame timer. Call Tick once per frame on the thread to pace.

| Member | Contract |
| --- | --- |
| `explicit FrameTimer(unsigned maximumFramesPerSecond = 0) noexcept` | Zero disables pacing, otherwise sleep for any remaining frame budget. |
| `void SetLimit(unsigned maximumFramesPerSecond) noexcept` | Change pacing on the next Tick. Zero disables pacing. |
| `Seconds Tick()` | Wait as necessary and measure the interval since construction or the preceding Tick. |
| `Seconds Delta() const noexcept` | Duration measured on the last Tick, initially zero. |
| `double FramesPerSecond() const noexcept` | Instantaneous frame rate, or zero when no time has elapsed. |

## FixedStepResult

```cpp
struct FixedStepResult
```

One frame of work from FixedStepAccumulator. The application executes the steps.

| Member | Contract |
| --- | --- |
| `unsigned steps{}` | Number of complete simulation updates to run now. |
| `double interpolation{}` | Remainder in [0,1) for blending the last two simulation states. |
| `Seconds dropped{}` | Scaled time discarded by the elapsed and step limits in this call. |

## FixedStepAccumulator

See [fixed-step simulation](../../Modules/Core.md#fixed-step-simulation) and [the replay at two frame rates](../../../Examples/Core/Simulation.cpp).

```cpp
class FixedStepAccumulator
```

Single-thread accumulator driven by caller-supplied intervals. Does not read the clock or sleep.

| Member | Contract |
| --- | --- |
| `explicit FixedStepAccumulator(Seconds step = Seconds{ 1.0 / 60 }, unsigned maximumSteps = 8, Seconds maximumElapsed = Seconds{ 0.25 })` | Throws std::invalid_argument unless both durations are finite and positive and maximumSteps is nonzero. |
| `FixedStepResult Advance(Seconds elapsed)` | Scale elapsed, clamp it to maximumElapsed, then return at most maximumSteps whole steps. Discard excess whole steps, retaining the fractional step. Paused calls retain only prior progress. Throws std::invalid_argument for negative or nonfinite elapsed. Throws std::overflow_error on scaling overflow. |
| `Seconds Step() const noexcept` | Duration to use for every simulation update. |
| `void Reset() noexcept` | Clear accumulated time without changing the limits, pause state or time scale. |
| `void SetPaused(bool enabled) noexcept` | Pause or resume without catching up on intervals supplied while paused. |
| `bool Paused() const noexcept` | Whether accumulation is paused. |
| `void SetTimeScale(double factor)` | Multiply future intervals by this factor. Zero freezes progress independently of pausing. Throws std::invalid_argument for negative or nonfinite factors. |
| `double TimeScale() const noexcept` | Current playback speed, initially 1. |

## TimerMode

```cpp
enum class TimerMode
```

Behavior when a Timer reaches its duration.

| Enumerator | Contract |
| --- | --- |
| `Countdown` | Expire once and stay finished until reset. |
| `Repeating` | Restart on each expiration and retain partial progress. |

## Timer

```cpp
class Timer
```

Caller-driven timer. No worker, callback or wall clock is involved. Synchronize shared mutation.

| Member | Contract |
| --- | --- |
| `explicit Timer(Seconds duration, TimerMode mode = TimerMode::Countdown)` | Start at the full duration. Throws std::invalid_argument for a nonpositive or nonfinite duration or invalid mode. |
| `std::uint64_t Advance(Seconds elapsed)` | Return the number of expirations in this interval, including exact boundaries. A completed countdown or a paused timer returns zero. Failure leaves progress unchanged. Throws std::invalid_argument for negative or nonfinite elapsed. Throws std::overflow_error on scaling or count overflow. |
| `Seconds Remaining() const noexcept` | Time until the next expiration in timer units. Zero for a completed countdown. |
| `bool Finished() const noexcept` | True only after a countdown expires. |
| `void Reset() noexcept` | Restart at the full duration, preserving the pause state and time scale. |
| `void SetPaused(bool enabled) noexcept` | Pause or resume without accumulating time supplied during the pause. |
| `bool Paused() const noexcept` | Whether the timer is paused. |
| `void SetTimeScale(double factor)` | Multiply future intervals by this factor. Zero freezes progress independently of pausing. Throws std::invalid_argument for negative or nonfinite factors. |
| `double TimeScale() const noexcept` | Current playback speed, initially 1. |

## FrameStatistics

```cpp
class FrameStatistics
```

Moving window of frame intervals, independent of FrameTimer pacing. Synchronize shared mutation.

| Member | Contract |
| --- | --- |
| `explicit FrameStatistics(std::size_t capacity = 120)` | Reserve storage for the latest capacity samples. Throws std::invalid_argument outside [1,65536]. |
| `void Add(Seconds elapsed)` | Record a frame interval, replacing the oldest sample when full. Throws std::invalid_argument for negative or nonfinite intervals. |
| `std::size_t Count() const noexcept` | Number of retained samples, including zero-length frames. |
| `double AverageFramesPerSecond() const noexcept` | Frames divided by their total duration. Returns zero for empty or all-zero samples. Linear time. |
| `std::optional<Seconds> Percentile(double percentile) const` | Nearest-rank percentile in [0,100], with 0 selecting the minimum. Empty for no samples. Uses a temporary copy. Throws std::invalid_argument for nonfinite or out-of-range percentiles. |
| `void Clear() noexcept` | Discard all samples, retaining the configured capacity. |

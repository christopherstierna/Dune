#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <Dune/Core/Export.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// Wall-independent clock used by events and frame intervals.
using Clock = std::chrono::steady_clock;
/// Fractional seconds. Accepts integral chrono durations without truncation.
using Seconds = std::chrono::duration<double>;

/// Position in a capture stream on the same monotonic clock as application events.
/// Sequence numbers belong to one stream. Never compare them across devices.
struct CaptureStamp {
  Clock::time_point time{}; ///< First audio sample in a block or one video frame, in Core clock units.
  std::uint64_t sequence{}; ///< Zero-based audio frame or video frame index, including known losses.
  bool estimated{ true };   ///< True when timing is inferred from arrival rather than a device timestamp.
  bool discontinuity{};     ///< First delivery, gap, clock reset or stream restart. Discard earlier matches.
};

/// Accumulates elapsed time from construction or the last restart.
class Stopwatch {
public:
  /// Time since the current interval began.
  [[nodiscard]] Seconds Elapsed() const noexcept {
    return Clock::now() - start;
  }

  /// Start a new interval and return the duration of the previous one.
  Seconds Restart() noexcept {
    const auto now = Clock::now();
    const auto previous = now - start;
    start = now;
    return previous;
  }

private:
  Clock::time_point start = Clock::now();
};

/// Single-thread frame timer. Call Tick once per frame on the thread to pace.
class DUNE_CORE_API FrameTimer {
public:
  /// Zero disables pacing, otherwise sleep for any remaining frame budget.
  explicit FrameTimer(unsigned maximumFramesPerSecond = 0) noexcept;
  /// Change pacing on the next Tick. Zero disables pacing.
  void SetLimit(unsigned maximumFramesPerSecond) noexcept;
  /// Wait as necessary and measure the interval since construction or the preceding Tick.
  Seconds Tick();
  /// Duration measured on the last Tick, initially zero.
  [[nodiscard]] Seconds Delta() const noexcept {
    return delta;
  }
  /// Instantaneous frame rate, or zero when no time has elapsed.
  [[nodiscard]] double FramesPerSecond() const noexcept {
    return delta.count() > 0 ? 1.0 / delta.count() : 0.0;
  }

private:
  Clock::time_point previous = Clock::now();
  Clock::duration budget{};
  Seconds delta{};
};

/// One frame of work from FixedStepAccumulator. The application executes the steps.
struct FixedStepResult {
  unsigned steps{};       ///< Number of complete simulation updates to run now.
  double interpolation{}; ///< Remainder in [0,1) for blending the last two simulation states.
  Seconds dropped{};      ///< Scaled time discarded by the elapsed and step limits in this call.
};

/// Single-thread accumulator driven by caller-supplied intervals. Does not read the clock or sleep.
class DUNE_CORE_API FixedStepAccumulator {
public:
  /// @throws std::invalid_argument unless both durations are finite and positive and maximumSteps is nonzero.
  explicit FixedStepAccumulator(Seconds step = Seconds{ 1.0 / 60 }, unsigned maximumSteps = 8,
                                Seconds maximumElapsed = Seconds{ 0.25 });
  /// Scale elapsed, clamp it to maximumElapsed, then return at most maximumSteps whole steps.
  /// Discard excess whole steps, retaining the fractional step. Paused calls retain only prior progress.
  /// @throws std::invalid_argument for negative or nonfinite elapsed. Throws std::overflow_error on scaling
  /// overflow.
  [[nodiscard]] FixedStepResult Advance(Seconds elapsed);
  /// Duration to use for every simulation update.
  [[nodiscard]] Seconds Step() const noexcept {
    return step;
  }
  /// Clear accumulated time without changing the limits, pause state or time scale.
  void Reset() noexcept;
  /// Pause or resume without catching up on intervals supplied while paused.
  void SetPaused(bool enabled) noexcept {
    paused = enabled;
  }
  /// Whether accumulation is paused.
  [[nodiscard]] bool Paused() const noexcept {
    return paused;
  }
  /// Multiply future intervals by this factor. Zero freezes progress independently of pausing.
  /// @throws std::invalid_argument for negative or nonfinite factors.
  void SetTimeScale(double factor);
  /// Current playback speed, initially 1.
  [[nodiscard]] double TimeScale() const noexcept {
    return scale;
  }

private:
  Seconds step;
  unsigned maximumSteps;
  Seconds maximumElapsed;
  double fraction{};
  double correction{};
  double rounding{};
  double scale = 1;
  bool paused{};
};

/// Behavior when a Timer reaches its duration.
enum class TimerMode {
  Countdown, ///< Expire once and stay finished until reset.
  Repeating  ///< Restart on each expiration and retain partial progress.
};

/// Caller-driven timer. No worker, callback or wall clock is involved. Synchronize shared mutation.
class DUNE_CORE_API Timer {
public:
  /// Start at the full duration. Throws std::invalid_argument for a nonpositive or nonfinite duration or
  /// invalid mode.
  explicit Timer(Seconds duration, TimerMode mode = TimerMode::Countdown);
  /// Return the number of expirations in this interval, including exact boundaries.
  /// A completed countdown or a paused timer returns zero. Failure leaves progress unchanged.
  /// @throws std::invalid_argument for negative or nonfinite elapsed. Throws std::overflow_error on scaling
  /// or count overflow.
  [[nodiscard]] std::uint64_t Advance(Seconds elapsed);
  /// Time until the next expiration in timer units. Zero for a completed countdown.
  [[nodiscard]] Seconds Remaining() const noexcept {
    return duration * (1 - fraction);
  }
  /// True only after a countdown expires.
  [[nodiscard]] bool Finished() const noexcept {
    return fraction == 1;
  }
  /// Restart at the full duration, preserving the pause state and time scale.
  void Reset() noexcept;
  /// Pause or resume without accumulating time supplied during the pause.
  void SetPaused(bool enabled) noexcept {
    paused = enabled;
  }
  /// Whether the timer is paused.
  [[nodiscard]] bool Paused() const noexcept {
    return paused;
  }
  /// Multiply future intervals by this factor. Zero freezes progress independently of pausing.
  /// @throws std::invalid_argument for negative or nonfinite factors.
  void SetTimeScale(double factor);
  /// Current playback speed, initially 1.
  [[nodiscard]] double TimeScale() const noexcept {
    return scale;
  }

private:
  Seconds duration;
  TimerMode mode;
  double fraction{};
  double correction{};
  double rounding{};
  double scale = 1;
  bool paused{};
};

/// Moving window of frame intervals, independent of FrameTimer pacing. Synchronize shared mutation.
class DUNE_CORE_API FrameStatistics {
public:
  /// Reserve storage for the latest capacity samples. Throws std::invalid_argument outside [1,65536].
  explicit FrameStatistics(std::size_t capacity = 120);
  /// Record a frame interval, replacing the oldest sample when full.
  /// @throws std::invalid_argument for negative or nonfinite intervals.
  void Add(Seconds elapsed);
  /// Number of retained samples, including zero-length frames.
  [[nodiscard]] std::size_t Count() const noexcept {
    return samples.size();
  }
  /// Frames divided by their total duration. Returns zero for empty or all-zero samples. Linear time.
  [[nodiscard]] double AverageFramesPerSecond() const noexcept;
  /// Nearest-rank percentile in [0,100], with 0 selecting the minimum. Empty for no samples.
  /// Uses a temporary copy. Throws std::invalid_argument for nonfinite or out-of-range percentiles.
  [[nodiscard]] std::optional<Seconds> Percentile(double percentile) const;
  /// Discard all samples, retaining the configured capacity.
  void Clear() noexcept;

private:
  std::size_t capacity;
  std::size_t next{};
  std::vector<Seconds> samples;
};
/// @}
} // namespace dune

#pragma once

#include <chrono>

#include <Dune/Core/Export.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// Wall-independent clock used by events and frame intervals.
using Clock = std::chrono::steady_clock;
/// Fractional seconds. Accepts integral chrono durations without truncation.
using Seconds = std::chrono::duration<double>;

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
/// @}
} // namespace dune

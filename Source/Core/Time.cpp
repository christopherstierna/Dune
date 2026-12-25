#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <thread>

#include <Dune/Core/Time.hpp>

namespace dune {
FrameTimer::FrameTimer(unsigned maximumFramesPerSecond) noexcept {
  SetLimit(maximumFramesPerSecond);
}

void FrameTimer::SetLimit(unsigned maximumFramesPerSecond) noexcept {
  budget = maximumFramesPerSecond
               ? std::chrono::ceil<Clock::duration>(Seconds{ 1.0 / maximumFramesPerSecond })
               : Clock::duration::zero();
}

Seconds FrameTimer::Tick() {
  const auto deadline = previous + budget;
  auto now = Clock::now();
  if (now < deadline) {
    std::this_thread::sleep_until(deadline);
    now = Clock::now();
  }

  delta = now - previous;
  previous = now;
  return delta;
}

namespace {
bool Positive(Seconds value) {
  return std::isfinite(value.count()) && value > Seconds::zero();
}

void ValidateInterval(double value) {
  if (!std::isfinite(value) || value < 0) {
    throw std::invalid_argument("Time interval or scale must be finite and nonnegative");
  }
}

Seconds Scaled(Seconds elapsed, double scale, bool paused) {
  ValidateInterval(elapsed.count());
  if (paused) {
    return {};
  }
  const auto scaled = elapsed * scale;
  if (!std::isfinite(scaled.count())) {
    throw std::overflow_error("Scaled time interval overflow");
  }
  return scaled;
}

struct Progress {
  double periods;
  double fraction;
  double correction;
  double rounding;
};

// Work in cycles so the period itself can be arbitrarily large. Separate
// whole periods before adding partial progress, even after a long stall.
Progress SplitPeriods(Seconds elapsed, Seconds period, double fraction, double correction, double rounding) {
  if (elapsed == Seconds::zero()) {
    return { 0, fraction, correction, rounding };
  }
  const double cycles = elapsed / period;
  double whole{};
  double partial = std::modf(cycles, &whole);
  if (cycles >= 0x1p52) {
    // At this magnitude a double cannot retain any sub-cycle bits.
    const double tail = std::fmod(elapsed.count(), period.count());
    whole = std::round((elapsed.count() - tail) / period.count());
    partial = tail / period.count();
  }

  // Compensate successive additions of tiny substeps. Snap a boundary
  // within a few rounding units, e.g. 300 ms divided by 100 ms.
  const double increment = partial - correction;
  double sum = fraction + increment;
  correction = (sum - fraction) - increment;
  // Allow for rounding in the supplied durations and their division since
  // the last exact boundary. Limit the tolerance to 1e-8 of a period.
  constexpr auto epsilon = 4 * std::numeric_limits<double>::epsilon();
  rounding = std::min(1e-8, rounding + epsilon * cycles);
  const auto nearest = std::round(sum);
  if ((whole > 0 || nearest > 0) && std::abs(sum - nearest) <= std::max(epsilon, rounding)) {
    return { whole + nearest, 0, 0, 0 };
  }
  if (sum >= 1) {
    ++whole;
    sum -= 1;
  }
  return { whole, sum, correction, rounding };
}
} // namespace

FixedStepAccumulator::FixedStepAccumulator(Seconds step, unsigned maximumSteps, Seconds maximumElapsed)
    : step(step), maximumSteps(maximumSteps), maximumElapsed(maximumElapsed) {
  if (!Positive(step) || !maximumSteps || !Positive(maximumElapsed)) {
    throw std::invalid_argument("Fixed-step durations and step count must be positive and finite");
  }
}

FixedStepResult FixedStepAccumulator::Advance(Seconds elapsed) {
  const auto scaled = Scaled(elapsed, scale, paused);
  const auto accepted = std::min(scaled, maximumElapsed);
  const auto next = SplitPeriods(accepted, step, fraction, correction, rounding);
  const auto steps = static_cast<unsigned>(std::min<double>(next.periods, maximumSteps));
  auto dropped = scaled - accepted;
  if (next.periods > maximumSteps) {
    // Derive dropped time from retained progress. The uncapped period
    // count can overflow even when elapsed itself is finite.
    dropped = scaled - step * (steps + (next.fraction - fraction));
  }
  fraction = next.fraction;
  correction = next.correction;
  rounding = next.rounding;
  return { steps, fraction, dropped };
}

void FixedStepAccumulator::Reset() noexcept {
  fraction = correction = rounding = 0;
}

void FixedStepAccumulator::SetTimeScale(double factor) {
  ValidateInterval(factor);
  scale = factor;
}

Timer::Timer(Seconds duration, TimerMode mode) : duration(duration), mode(mode) {
  if (!Positive(duration) || (mode != TimerMode::Countdown && mode != TimerMode::Repeating)) {
    throw std::invalid_argument("Expected a positive finite duration and a valid timer mode");
  }
}

std::uint64_t Timer::Advance(Seconds elapsed) {
  const auto scaled = Scaled(elapsed, scale, paused || Finished());
  if (scaled == Seconds::zero()) {
    return 0;
  }
  const auto next = SplitPeriods(scaled, duration, fraction, correction, rounding);
  if (mode == TimerMode::Countdown && next.periods > 0) {
    fraction = 1;
    return 1;
  }
  if (next.periods >= 0x1p64) {
    throw std::overflow_error("Timer expiration count overflow");
  }
  fraction = next.fraction;
  correction = next.correction;
  rounding = next.rounding;
  return static_cast<std::uint64_t>(next.periods);
}

void Timer::Reset() noexcept {
  fraction = correction = rounding = 0;
}

void Timer::SetTimeScale(double factor) {
  ValidateInterval(factor);
  scale = factor;
}

FrameStatistics::FrameStatistics(std::size_t capacity) : capacity(capacity) {
  if (!capacity || capacity > 65536) {
    throw std::invalid_argument("Frame statistics capacity must be in [1,65536]");
  }
  samples.reserve(capacity);
}

void FrameStatistics::Add(Seconds elapsed) {
  ValidateInterval(elapsed.count());
  if (samples.size() < capacity) {
    samples.push_back(elapsed);
    next = 0;
  } else {
    samples[next] = elapsed;
    next = (next + 1) % capacity;
  }
}

double FrameStatistics::AverageFramesPerSecond() const noexcept {
  if (samples.empty()) {
    return 0;
  }
  // Normalize before summing so even a window of Seconds::max() stays finite.
  const auto longest = *std::max_element(samples.begin(), samples.end());
  if (longest == Seconds::zero()) {
    return 0;
  }
  double total{};
  for (const auto sample : samples) {
    total += sample / longest;
  }
  return (static_cast<double>(samples.size()) / total) / longest.count();
}

std::optional<Seconds> FrameStatistics::Percentile(double percentile) const {
  if (!(percentile >= 0 && percentile <= 100)) {
    throw std::invalid_argument("Expected a frame-time percentile in [0,100]");
  }
  if (samples.empty()) {
    return {};
  }
  auto ordered = samples;
  const auto rank = std::max(1.0, std::ceil(percentile * static_cast<double>(ordered.size()) / 100));
  const auto position = ordered.begin() + static_cast<std::ptrdiff_t>(rank - 1);
  std::nth_element(ordered.begin(), position, ordered.end());
  return *position;
}

void FrameStatistics::Clear() noexcept {
  samples.clear();
  next = 0;
}
} // namespace dune

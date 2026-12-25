#include "Check.hpp"

#include <cmath>
#include <limits>
#include <stdexcept>

#include <Dune/Core/Time.hpp>

namespace {
using namespace dune;
using namespace std::chrono_literals;

template <class Exception = std::invalid_argument> void Throws(auto operation) {
  try {
    operation();
    CHECK(false);
  } catch (const Exception &) {
  }
}

bool Near(double a, double b) {
  return std::abs(a - b) < 1e-12;
}

void CheckSteps() {
  FixedStepAccumulator clock{ 10ms, 3, 55ms };
  CHECK(clock.Step() == 10ms && !clock.Paused() && clock.TimeScale() == 1);
  const auto empty = clock.Advance(0ms);
  CHECK(!empty.steps && empty.interpolation == 0 && empty.dropped == 0ms);
  const auto half = clock.Advance(5ms);
  CHECK(!half.steps && half.interpolation == 0.5);
  const auto boundary = clock.Advance(25ms);
  CHECK(boundary.steps == 3 && boundary.interpolation == 0 && boundary.dropped == 0ms);
  const auto stall = clock.Advance(1s);
  CHECK(stall.steps == 3 && Near(stall.interpolation, 0.5) && Near(stall.dropped.count(), 0.965));
  CHECK(clock.Advance(0ms).steps == 0);
  clock.SetTimeScale(2);
  clock.SetPaused(true);
  CHECK(clock.Paused() && clock.TimeScale() == 2);
  const auto paused = clock.Advance(5s);
  CHECK(!paused.steps && paused.dropped == 0ms && Near(paused.interpolation, 0.5));
  clock.SetPaused(false);
  CHECK(clock.Advance(2500us).steps == 1);
  clock.SetTimeScale(0);
  CHECK(clock.Advance(1s).steps == 0);
  clock.SetTimeScale(0.5);
  CHECK(clock.Advance(10ms).interpolation == 0.5);
  clock.Reset();
  CHECK(clock.TimeScale() == 0.5 && clock.Advance(10ms).steps == 0);

  // The clamp precedes catch-up. Accumulation works even with a cap below one step.
  FixedStepAccumulator slow{ 1s, 2, 250ms };
  slow.SetTimeScale(3);
  CHECK(slow.Advance(1s).dropped == 2750ms);
  CHECK(!slow.Advance(1s).steps && !slow.Advance(1s).steps && slow.Advance(1s).steps == 1);
  FixedStepAccumulator residual{ 10ms, 1, 200ms };
  CHECK(residual.Advance(6ms).steps == 0);
  const auto combined = residual.Advance(29ms);
  CHECK(combined.steps == 1 && Near(combined.interpolation, 0.5) && Near(combined.dropped.count(), 0.02));
  FixedStepAccumulator exact{ 10ms, 100, 1s };
  for (int i = 1; i <= 100; ++i) {
    exact.Reset();
    CHECK(exact.Advance(i * 10ms).steps == static_cast<unsigned>(i));
  }
  // Rounding in the first division used to postpone the 51st update.
  FixedStepAccumulator irregular{ 1ms, 100 };
  CHECK(irregular.Advance(50001us).steps == 50);
  const auto last = irregular.Advance(999us);
  CHECK(last.steps == 1 && last.interpolation == 0);
  CHECK(irregular.Advance(999999ns).steps == 0);
  CHECK(irregular.Advance(1ns).steps == 1);
  FixedStepAccumulator highRate{ 1s };
  for (int i = 0; i < 10000; ++i) {
    CHECK(highRate.Advance(100us).steps == (i == 9999 ? 1u : 0u));
  }
  FixedStepAccumulator huge{ 1ns, 2, Seconds::max() };
  const auto saturated = huge.Advance(Seconds::max());
  CHECK(saturated.steps == 2 && saturated.dropped == Seconds::max());
  CHECK(saturated.interpolation >= 0 && saturated.interpolation < 1);
}

void CheckTimers() {
  Timer countdown{ 300ms };
  CHECK(!countdown.Finished() && countdown.Remaining() == 300ms);
  CHECK(countdown.Advance(0s) == 0 && countdown.Advance(100ms) == 0);
  CHECK(Near(countdown.Remaining().count(), 0.2));
  countdown.SetTimeScale(0.5);
  countdown.SetPaused(true);
  CHECK(countdown.Advance(10s) == 0 && countdown.Paused());
  countdown.SetPaused(false);
  CHECK(countdown.Advance(400ms) == 1 && countdown.Finished());
  CHECK(countdown.Remaining() == 0ms && countdown.Advance(1h) == 0);
  countdown.Reset();
  CHECK(!countdown.Finished() && countdown.TimeScale() == 0.5 && countdown.Advance(1h) == 1);

  Timer pulse{ 100ms, TimerMode::Repeating };
  CHECK(pulse.Advance(300ms) == 3 && pulse.Remaining() == 100ms);
  CHECK(pulse.Advance(750ms) == 7 && Near(pulse.Remaining().count(), 0.05));
  CHECK(!pulse.Finished() && pulse.Advance(50ms) == 1 && pulse.Remaining() == 100ms);
  pulse.SetPaused(true);
  pulse.Reset();
  CHECK(pulse.Advance(1s) == 0 && pulse.Paused());
  pulse.SetPaused(false);
  pulse.SetTimeScale(2.5);
  CHECK(pulse.Advance(1s) == 25);
  pulse.SetTimeScale(0);
  CHECK(pulse.Advance(2s) == 0);
  pulse.SetTimeScale(1);
  CHECK(pulse.Advance(25ms) == 0);
  Throws<std::overflow_error>([&] { (void)pulse.Advance(Seconds::max()); });
  CHECK(pulse.Advance(75ms) == 1);
  Timer longPeriod{ Seconds::max(), TimerMode::Repeating };
  CHECK(longPeriod.Advance(Seconds::max() / 2) == 0 && longPeriod.Advance(Seconds::max()) == 1);
  CHECK(longPeriod.Remaining() == Seconds::max() / 2);
}

void CheckStatistics() {
  FrameStatistics stats{ 3 };
  CHECK(stats.Count() == 0 && stats.AverageFramesPerSecond() == 0 && !stats.Percentile(50));
  stats.Add(10ms);
  stats.Add(30ms);
  CHECK(Near(stats.AverageFramesPerSecond(), 50));
  CHECK(stats.Percentile(50) == 10ms && stats.Percentile(95) == 30ms);
  stats.Add(20ms);
  CHECK(stats.Percentile(0) == 10ms && stats.Percentile(100) == 30ms);
  CHECK(stats.Percentile(50) == 20ms);
  stats.Add(100ms);
  CHECK(stats.Count() == 3 && stats.Percentile(0) == 20ms && stats.Percentile(95) == 100ms);
  CHECK(Near(stats.AverageFramesPerSecond(), 20));
  stats.Clear();
  stats.Add(0ms);
  CHECK(stats.Count() == 1 && stats.Percentile(95) == 0ms && stats.AverageFramesPerSecond() == 0);
  stats.Add(20ms);
  CHECK(Near(stats.AverageFramesPerSecond(), 100));
  FrameStatistics single{ 1 };
  single.Add(40ms);
  single.Add(20ms);
  CHECK(single.Count() == 1 && single.Percentile(0) == 20ms);
  stats.Clear();
  stats.Add(Seconds::max());
  stats.Add(Seconds::max());
  CHECK(stats.AverageFramesPerSecond() > 0 && stats.Percentile(95) == Seconds::max());
}

void CheckErrors() {
  Throws([] { FixedStepAccumulator clock{ 1s, 0 }; });
  Throws([] { FixedStepAccumulator clock{ 0s }; });
  Throws([] { FixedStepAccumulator clock{ 10ms, 1, 0s }; });
  Throws([] { Timer timer{ 0s }; });
  Throws([] { FrameStatistics stats{ 0 }; });
  Throws([] { FrameStatistics stats{ 65537 }; });
  FrameStatistics stats;
  Timer timer{ 100ms };
  FixedStepAccumulator clock{ 100ms };
  CHECK(timer.Advance(50ms) == 0 && clock.Advance(50ms).interpolation == 0.5);
  for (const double invalid :
       { -1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() }) {
    const Seconds bad{ invalid };
    Throws([&] { Timer invalidTimer{ bad }; });
    Throws([&] { FixedStepAccumulator invalidClock{ bad }; });
    Throws([&] { FixedStepAccumulator invalidClock{ 1s, 2, bad }; });
    Throws([&] { (void)clock.Advance(bad); });
    Throws([&] { (void)timer.Advance(bad); });
    Throws([&] { clock.SetTimeScale(invalid); });
    Throws([&] { timer.SetTimeScale(invalid); });
    Throws([&] { stats.Add(bad); });
    Throws([&] { (void)stats.Percentile(invalid); });
  }
  Throws([&] { (void)stats.Percentile(101); });
  CHECK(!stats.Count() && clock.TimeScale() == 1 && timer.TimeScale() == 1);
  clock.SetTimeScale(2);
  timer.SetTimeScale(2);
  Throws<std::overflow_error>([&] { (void)timer.Advance(Seconds::max()); });
  Throws<std::overflow_error>([&] { (void)clock.Advance(Seconds::max()); });
  CHECK(timer.Advance(25ms) == 1 && clock.Advance(25ms).steps == 1);
}
} // namespace

int main() {
  CheckSteps();
  CheckTimers();
  CheckStatistics();
  CheckErrors();
}

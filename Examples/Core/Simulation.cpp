#include <algorithm>
#include <chrono>
#include <iostream>

#include <Dune/Core/Time.hpp>

namespace {
using namespace std::chrono_literals;

// Replay one second at two display rates. The simulation always runs at 100 Hz.
bool Replay(std::chrono::milliseconds frame) {
  dune::FixedStepAccumulator simulation{ 10ms };
  dune::Timer pulse{ 250ms, dune::TimerMode::Repeating };
  dune::Timer finish{ 1s };
  dune::FrameStatistics frames;
  unsigned position{};
  std::uint64_t pulses{};
  for (auto elapsed = 0ms; elapsed < 1s; elapsed += frame) {
    const auto interval = std::min(frame, 1000ms - elapsed);
    frames.Add(interval);
    const auto update = simulation.Advance(interval);
    for (unsigned i = 0; i < update.steps; ++i) {
      ++position;
      pulses += pulse.Advance(simulation.Step());
      (void)finish.Advance(simulation.Step());
    }
  }
  std::cout << frames.AverageFramesPerSecond() << " fps, p95 " << frames.Percentile(95)->count() * 1000
            << " ms, position " << position << ", pulses " << pulses << '\n';
  return position == 100 && pulses == 4 && finish.Finished();
}
} // namespace

int main() {
  const auto fast = Replay(8ms);
  const auto slow = Replay(20ms);
  return fast && slow ? 0 : 1;
}

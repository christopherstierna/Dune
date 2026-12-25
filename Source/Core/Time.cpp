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
} // namespace dune

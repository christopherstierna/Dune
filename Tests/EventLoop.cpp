#include "Check.hpp"

#include <chrono>
#include <limits>
#include <stdexcept>
#include <thread>

#include <Dune/Window.hpp>

namespace {
using namespace dune;
using namespace std::chrono_literals;

// Live desktops can enqueue focus, pointer and controller events at any time.
WaitStatus WaitReason(Clock::time_point deadline) {
  for (;;) {
    auto [status, event] = WaitEventUntil(deadline);
    if (status != WaitStatus::Event) {
      CHECK(!event);
      return status;
    }
    CHECK(event);
  }
}
} // namespace

int main() {
  CHECK(WaitEventFor(1s).status == WaitStatus::Closed);
  WakeEventLoop();
  WindowConfig config{ .title = "Dune event loop", .size = { 240, 160 } };
#ifndef __linux__
  // Wayland requires initially visible windows.
  config.visible = false;
#endif
  {
    Window first{ config };
    auto [initial, created] = WaitEventUntil(Clock::time_point::min());
    CHECK(initial == WaitStatus::Event && created.IsType<EventWindowCreated>());
    CHECK(created.Window() == first.Id());
    CHECK(WaitReason(Clock::now()) == WaitStatus::Timeout);
    CHECK(WaitEventFor(Seconds{ -1 }).status == WaitStatus::Timeout);
    CHECK(WaitEventFor(Seconds{ std::numeric_limits<double>::quiet_NaN() }).status == WaitStatus::Timeout);

    WakeEventLoop();
    WakeEventLoop();
    first.RequestRedraw();
    first.RequestRedraw();
    const auto [queued, redraw] = WaitEventFor(0s);
    CHECK(queued == WaitStatus::Event && redraw.IsType<EventWindowRedraw>() && redraw.Window() == first.Id());
    CHECK(WaitReason(Clock::now()) == WaitStatus::Wake);
    CHECK(WaitReason(Clock::now()) == WaitStatus::Timeout);

    const auto until = Clock::now() + 10ms;
    CHECK(WaitReason(until) == WaitStatus::Timeout);
    CHECK(Clock::now() >= until);
    {
      Window second{ config };
      first.RequestRedraw();
      second.RequestRedraw();
      first.RequestRedraw();
      unsigned firstCount{}, secondCount{};
      for (;;) {
        const auto [status, event] = WaitEventFor(0s);
        if (status != WaitStatus::Event) {
          CHECK(status == WaitStatus::Timeout);
          break;
        }
        if (event.IsType<EventWindowRedraw>()) {
          CHECK(event.Window() == first.Id() || event.Window() == second.Id());
          ++(event.Window() == first.Id() ? firstCount : secondCount);
        }
      }
      CHECK(firstCount == 1 && secondCount == 1);
      second.RequestRedraw();
    }
    CHECK(WaitEventFor(0s).status == WaitStatus::Timeout);

    std::jthread worker([] {
      try {
        (void)PollEvent();
        CHECK(false);
      } catch (const std::logic_error &) {
      }
      std::this_thread::sleep_for(20ms);
      WakeEventLoop();
    });
    CHECK(WaitReason(Clock::now() + 2s) == WaitStatus::Wake);
    worker.join();
    // Legacy waits continue returning only real events.
    WakeEventLoop();
    first.RequestRedraw();
    CHECK(WaitEvent().IsType<EventWindowRedraw>());
    CHECK(WaitReason(Clock::now()) == WaitStatus::Wake);
    first.RequestRedraw();
    WakeEventLoop();
  }
  CHECK(WaitEventFor(1s).status == WaitStatus::Closed);
  CHECK(!WaitEvent() && !PollEvent());
  Window again{ config };
  CHECK(WaitReason(Clock::now()) == WaitStatus::Timeout);
}

#include <chrono>
#include <exception>
#include <iostream>
#include <string>

#include <Dune/Window.hpp>

int main() try {
  using namespace dune;
  using namespace std::chrono_literals;
  Window window{ "Event-driven animation", 540, 160 };
  unsigned frame = 0;
  bool paused = false;
  bool minimized = false;
  auto deadline = Clock::now();
  for (;;) {
    auto [status, event] = WaitEventUntil(paused || minimized ? Clock::time_point::max() : deadline);
    if (status == WaitStatus::Closed || event.IsType<EventQuit>() ||
        event.IsType<EventWindowCloseRequest>()) {
      break;
    }
    if (const auto *key = event.GetIf<EventKey>(); key && Shortcut{ Key::Space }.Matches(*key)) {
      paused = !paused;
      window.RequestRedraw();
    }
    if (event.IsType<EventWindowMinimized>()) {
      minimized = true;
    }
    if (event.IsType<EventWindowRestored>() || event.IsType<EventWindowExposed>()) {
      minimized = false;
      window.RequestRedraw();
    }
    // Also check the clock on input so sustained input cannot starve the animation.
    const auto now = Clock::now();
    if (!paused && !minimized && now >= deadline) {
      frame = (frame + 1) % 40;
      deadline = now + 75ms;
      window.RequestRedraw();
    }
    if (event.IsType<EventWindowRedraw>()) {
      // Draw in the title bar to keep this example Window-only.
      std::string track(21, '-');
      track[frame <= 20 ? frame : 40 - frame] = 'o';
      if (auto result = window.SetTitle(track + (paused ? "   Space to resume" : "   Space to pause"));
          !result) {
        std::cerr << result.error().Message() << '\n';
        return 1;
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

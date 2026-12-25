#pragma once

#include <array>
#include <cmath>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string_view>

#include <Dune/Window.hpp>

namespace examples {
// Keep all native API calls on the window thread. Each presenter is owned
// by the caller and must be released before its window.
template <class Frame> void Run(dune::Window &window, int argc, char **argv, Frame draw) {
  const bool once = argc == 2 && std::string_view{ argv[1] } == "--once";
  const auto closing = [](const dune::Event &event) {
    return event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>();
  };
  dune::Stopwatch clock;
  for (;;) {
    while (auto event = dune::PollEvent()) {
      if (closing(event)) {
        return;
      }
    }
    const auto size = window.FramebufferSize();
    if (!size.x || !size.y) {
      auto event = dune::WaitEvent();
      if (!event || closing(event)) {
        return;
      }
      continue;
    }
    const auto t = static_cast<float>(clock.Elapsed().count());
    const std::array color{ 0.12f + 0.07f * std::sin(t), 0.28f, 0.46f + 0.25f * std::cos(t), 1.f };
    draw(size, color);
    if (once) {
      return;
    }
  }
}
} // namespace examples

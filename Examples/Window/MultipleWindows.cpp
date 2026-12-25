#include <algorithm>
#include <array>
#include <exception>
#include <iostream>
#include <vector>

#include <Dune/Window.hpp>

namespace {
using dune::TouchPhase;
const char *Phase(dune::TouchPhase phase) {
  switch (phase) {
  case dune::TouchPhase::Began:
    return "began";
  case dune::TouchPhase::Moved:
    return "moved";
  case dune::TouchPhase::Ended:
    return "ended";
  case dune::TouchPhase::Cancelled:
    return "cancelled";
  }
  return "unknown";
}
} // namespace

int main() try {
  std::vector<dune::Window> windows;
  for (auto title : { "First", "Second" }) {
    windows.emplace_back(title, 400, 300);
    auto &window = windows.back();
    const auto capabilities = window.Capabilities();
    std::array<dune::Color, 16 * 16> pixels{};
    pixels.fill(dune::Color::Transparent);
    const auto color = windows.size() == 1 ? dune::Color::Red : dune::Color::Blue;
    for (unsigned y = 0; y < 16; ++y) {
      for (unsigned x = 0; x <= y; ++x) {
        pixels[16 * y + x] = x == y || !x || y == 15 ? dune::Color::White : color;
      }
    }
    if (capabilities.icon) {
      if (auto result = window.SetIcon(pixels, { 16, 16 }); !result) {
        std::cerr << result.error().Message() << '\n';
      }
    }
    if (capabilities.customCursor) {
      if (auto result = window.SetCursor(pixels, { 16, 16 }, { 0, 0 }); !result) {
        std::cerr << result.error().Message() << '\n';
      }
    }
  }
  if (windows.back().Capabilities().position) {
    if (auto result = windows.back().SetPosition({ 100, 100 }); !result) {
      std::cerr << result.error().Message() << '\n';
    }
  }

  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventQuit>()) {
      break;
    }
    if (auto text = event.GetIf<dune::EventText>(); text && text->text == "f") {
      for (auto &window : windows) {
        if (window.Id() != event.Window()) {
          if (auto result = window.Request(dune::WindowAction::Focus); !result) {
            std::cerr << result.error().Message() << '\n';
          }
        }
      }
    }
    if (auto text = event.GetIf<dune::EventText>(); text && text->text == "r") {
      for (auto &window : windows) {
        if (window.Id() == event.Window() && window.Capabilities().icon) {
          if (auto result = window.ResetIcon(); !result) {
            std::cerr << result.error().Message() << '\n';
          }
        }
      }
    }
    if (event.IsType<dune::EventWindowCloseRequest>()) {
      std::erase_if(windows, [&](const auto &window) { return window.Id() == event.Window(); });
    }
    if (const auto *touch = event.GetIf<dune::EventTouch>()) {
      std::cout << "Window " << event.Window() << " contact " << touch->contact << ' ' << Phase(touch->phase)
                << " at " << touch->position.x << ", " << touch->position.y << '\n';
    }
    if (const auto *pen = event.GetIf<dune::EventPen>()) {
      std::cout << "Window " << event.Window() << " pen at " << pen->position.x << ", " << pen->position.y
                << " pressure " << pen->pressure << " tilt " << pen->tilt.x << ", " << pen->tilt.y << '\n';
    }
    if (auto size = event.GetIf<dune::EventWindowResized>()) {
      std::cout << event.Window() << "  " << size->size.x << " logical units, " << size->framebuffer.x
                << " physical pixels wide\n";
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

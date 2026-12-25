#include <charconv>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

#include <Dune/Window.hpp>

namespace {
unsigned Dimension(std::string_view text) {
  unsigned pixels{};
  const auto end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, pixels);
  if (parsed.ec != std::errc{} || parsed.ptr != end || pixels == 0) {
    throw std::invalid_argument("Expected a positive resolution in pixels");
  }
  return pixels;
}

bool PrintDisplays() {
  auto monitors = dune::Monitors();
  if (!monitors) {
    std::cerr << monitors.error().Message() << '\n';
    return false;
  }
  std::cout << monitors->size() << " active displays\n";
  for (const auto &monitor : *monitors) {
    std::cout << monitor.name << (monitor.primary ? " (primary)" : "") << "  " << monitor.bounds.width
              << " x " << monitor.bounds.height << " at (" << monitor.bounds.x << ", " << monitor.bounds.y
              << ")  " << monitor.scale << "x";
    if (monitor.refreshRate > 0) {
      std::cout << "  " << monitor.refreshRate << " Hz";
    }
    std::cout << '\n';
    for (const auto &mode : monitor.modes) {
      std::cout << "  " << mode.pixels.x << " x " << mode.pixels.y;
      if (mode.refreshRate > 0) {
        std::cout << "  " << mode.refreshRate << " Hz";
      }
      std::cout << '\n';
    }
  }
  std::cout.flush();
  return true;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc == 1) {
    return PrintDisplays() ? 0 : 1;
  }
  std::optional<dune::DisplayMode> mode;
  if (argc == 4 && std::string_view{ argv[1] } == "--exclusive") {
    mode = dune::DisplayMode{ { Dimension(argv[2]), Dimension(argv[3]) }, 0 };
  } else if (argc != 2 || std::string_view{ argv[1] } != "--watch") {
    std::cerr << "Usage: DuneWindowDisplays [--watch | --exclusive WIDTH HEIGHT]\n";
    return 2;
  }
  dune::Window window{ "Displays | F toggles fullscreen, Q quits", 600, 360 };
  PrintDisplays();
  bool fullscreen = false;
  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
      break;
    }
    if (event.IsType<dune::EventMonitorsChanged>()) {
      PrintDisplays();
    }
    if (const auto *text = event.GetIf<dune::EventText>()) {
      if (text->text == "q") {
        break;
      }
      if (text->text == "f") {
        auto result =
            mode ? window.SetExclusiveFullscreen(window.IsExclusiveFullscreen() ? std::nullopt : mode)
                 : window.SetFullscreen(!fullscreen);
        if (!result) {
          std::cerr << result.error().Message() << '\n';
        } else {
          fullscreen = !fullscreen;
        }
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

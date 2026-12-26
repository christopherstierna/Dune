#include <array>
#include <exception>
#include <iostream>

#include <Dune/Window.hpp>

int main() try {
  using namespace dune;
  constexpr CommandId Restore = 1;
  constexpr CommandId Quit = 2;
  Window window{ "Press H to hide or Escape to exit", 460, 220 };
  const bool canHide = window.Capabilities().visibility;
  if (!canHide) {
    if (auto title = window.SetTitle("Click the tray icon to request focus or Escape to exit"); !title) {
      std::cerr << title.error().Message() << '\n';
    }
  }
  const std::array commands{ Command{ Restore, canHide ? "Restore window" : "Focus window" },
                             Command{ .id = Quit, .label = "Quit", .role = CommandRole::Quit } };
  if (auto result = SetApplicationCommands(commands); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }

  CommandIcon image{ { 32, 32 }, std::vector<Color>(32 * 32, Color::Transparent) };
  for (int y = 0; y < 32; ++y) {
    for (int x = 0; x < 32; ++x) {
      const auto dx = x - 16;
      const auto dy = y - 16;
      if (dx * dx + dy * dy <= 225) {
        image.pixels[32 * y + x] = y > 16 + dx / 3 ? Color{ 255, 206, 93 } : Color{ 28, 102, 188 };
      }
    }
  }
  auto tray = TrayIcon::Create(image, canHide ? "Dune — click to restore" : "Dune — click to focus",
                               { { Restore }, {}, { Quit } });
  if (!tray) {
    std::cerr << tray.error().Message() << '\n';
    return 1;
  }

  while (auto event = WaitEvent()) {
    if (event.IsType<EventWindowCloseRequest>() || event.IsType<EventQuit>()) {
      break;
    }
    if (auto *key = event.GetIf<EventKey>(); key && key->pressed && !key->repeated) {
      if (key->key == Key::Escape) {
        break;
      }
      if (canHide && key->key == Key::H) {
        if (auto hidden = window.SetVisible(false); !hidden) {
          std::cerr << hidden.error().Message() << '\n';
        }
      }
    }
    const auto *click = event.GetIf<EventTrayClick>();
    const auto *command = event.GetIf<EventCommand>();
    if ((click && click->id == tray->Id() && click->button == MouseButton::Left) ||
        (command && command->id == Restore)) {
      if (canHide) {
        if (auto shown = window.SetVisible(true); !shown) {
          std::cerr << shown.error().Message() << '\n';
          return 1;
        }
      }
      if (auto focused = window.Request(WindowAction::Focus); !focused) {
        std::cerr << focused.error().Message() << '\n';
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

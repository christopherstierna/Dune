#include <exception>
#include <iostream>
#include <string_view>

#include <Dune/Window.hpp>

int main(int argc, char **argv) try {
  const bool vibrate = argc == 2 && std::string_view{ argv[1] } == "--vibrate";
  if (argc > 1 && !vibrate) {
    std::cerr << "Usage: DuneInputGamepad [--vibrate]\n";
    return 2;
  }
  dune::Window window{ "Move a gamepad stick", 440, 220 };
  const auto devices = dune::Gamepads();
  if (!devices) {
    std::cerr << devices.error().Message() << '\n';
    return 1;
  }
  std::cout << "Move the left stick or press the lower face button.\n";
  for (const auto &device : *devices) {
    std::cout << device.id << "  " << device.name << (device.vibration ? " (vibration)" : "") << '\n';
  }

  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
      break;
    }
    if (auto axis = event.GetIf<dune::EventGamepadAxis>(); axis && axis->axis == dune::GamepadAxis::LeftX) {
      std::cout << axis->id << " left stick X  " << dune::NormalizeAxis(axis->value).value_or(0) << '\n';
    }
    if (auto button = event.GetIf<dune::EventGamepadButton>();
        button && button->button == dune::GamepadButton::South) {
      std::cout << button->id << (button->pressed ? " south pressed\n" : " south released\n");
      if (button->pressed && vibrate) {
        if (auto result = dune::Vibrate(button->id, .25f, dune::Seconds{ .15 }); !result) {
          std::cerr << result.error().Message() << '\n';
        }
      }
    }
    if (auto device = event.GetIf<dune::EventGamepadConnection>()) {
      std::cout << device->id << (device->connected ? " connected\n" : " disconnected\n");
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

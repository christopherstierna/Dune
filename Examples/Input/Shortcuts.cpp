#include <exception>
#include <iostream>

#include <Dune/Window.hpp>

int main() try {
  using namespace dune;
  Window window{ "Shortcut inspector • F2 to bind a position • Escape to close", 580, 180 };
  Shortcut movement{ PhysicalKey::W };
  constexpr Shortcut save{ Key::S, Modifier::Primary };
  bool bind = false;
  std::cout << "Try the W position and the primary save shortcut. Change layouts and repeat.\n";
  while (auto event = WaitEvent()) {
    if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
      break;
    }
    const auto *key = event.GetIf<EventKey>();
    if (!key || !key->pressed) {
      continue;
    }
    std::cout << KeyName(key->key) << " at " << KeyName(key->physical) << (key->repeated ? " (repeat)" : "")
              << '\n';
    if (key->key == Key::Escape) {
      break;
    }
    if (Shortcut{ Key::F2 }.Matches(*key)) {
      bind = true;
      std::cout << "Press a key to bind its position.\n";
    } else if (bind && !key->repeated && key->physical != PhysicalKey::Unknown) {
      movement.key = key->physical;
      bind = false;
      std::cout << "Bound " << KeyName(key->physical) << '\n';
    } else if (movement.Matches(*key)) {
      std::cout << "Movement shortcut\n";
    } else if (save.Matches(*key)) {
      std::cout << "Save shortcut\n";
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

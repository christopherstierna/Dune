#include <exception>
#include <iostream>

#include <Dune/Window.hpp>

namespace {
enum class Mode { Free, Relative, Confined };

bool SetMode(dune::Window &window, Mode mode, bool enabled) {
  const auto result =
      mode == Mode::Relative ? window.SetRelativeMouse(enabled) : window.SetCursorConfined(enabled);
  if (!result) {
    // A disconnected Wayland seat can remove both the request and its capability.
    if (!enabled && result.error().Code() == dune::ErrorCode::Unsupported) {
      return true;
    }
    std::cerr << result.error().Message() << '\n';
    return false;
  }
  return true;
}
} // namespace

int main() try {
  dune::WindowConfig config{ .title = "R relative, C confine, D decorations, O opacity, Esc release, Q quit",
                             .size = { 640, 320 } };
#ifdef _WIN32
  // Select a layered HWND instead of reserving a device context for OpenGL.
  config.opacity = 1.f;
#endif
  dune::Window window{ config };
  const auto caps = window.Capabilities();
  std::cout << std::boolalpha << "R relative " << caps.relativeMouse << "   C confinement "
            << caps.cursorConfinement << "   D decorations " << caps.decorations << "   O opacity "
            << caps.opacity << "\nPress Esc to release the pointer or Q to quit.\n";

  constexpr dune::Cursor styles[]{ dune::Cursor::Hand,
                                   dune::Cursor::Move,
                                   dune::Cursor::Grab,
                                   dune::Cursor::Grabbing,
                                   dune::Cursor::ResizeHorizontal,
                                   dune::Cursor::ResizeVertical,
                                   dune::Cursor::ResizeNWSE,
                                   dune::Cursor::ResizeNESW,
                                   dune::Cursor::Help,
                                   dune::Cursor::Wait,
                                   dune::Cursor::NotAllowed,
                                   dune::Cursor::Arrow };
  std::cout << "S cycles cursor styles. Compare the same motion before and after pressing C.\n";
  std::size_t style{};
  bool decorated = true;
  bool opaque = true;
  Mode active = Mode::Free;
  const auto change = [&](Mode requested) {
    // The modes are mutually exclusive. Release the old mode before switching.
    if (active != Mode::Free && !SetMode(window, active, false)) {
      return;
    }
    active = Mode::Free;
    if (requested != Mode::Free && SetMode(window, requested, true)) {
      active = requested;
    }
    std::cout << (active == Mode::Relative   ? "Relative motion requested"
                  : active == Mode::Confined ? "Confinement requested"
                                             : "Free pointer")
              << '\n';
  };

  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
      break;
    }
    if (auto focus = event.GetIf<dune::EventFocus>(); focus && !focus->focused) {
      // Idempotent even if the backend already released the pointer.
      if (active != Mode::Free) {
        change(Mode::Free);
      }
    }
    if (auto motion = event.GetIf<dune::EventMouseMoved>()) {
      std::cout << "Position " << motion->position.x << ", " << motion->position.y << "   Delta "
                << motion->delta.x << ", " << motion->delta.y << '\n';
    }
    const auto *key = event.GetIf<dune::EventKey>();
    if (!key || !key->pressed || key->repeated) {
      continue;
    }
    const auto code = key->key;
    if (code == dune::Key::Escape) {
      change(Mode::Free);
      continue;
    }
    if (key->modifiers.Contains(dune::Modifier::Control) || key->modifiers.Contains(dune::Modifier::Alt) ||
        key->modifiers.Contains(dune::Modifier::Super)) {
      continue;
    }
    if (code == dune::Key::Q) {
      break;
    }
    if (code == dune::Key::S) {
      if (auto result = window.SetCursor(styles[style]); !result) {
        std::cerr << result.error().Message() << '\n';
      }
      style = (style + 1) % std::size(styles);
    } else if (code == dune::Key::R) {
      change(active == Mode::Relative ? Mode::Free : Mode::Relative);
    } else if (code == dune::Key::C) {
      change(active == Mode::Confined ? Mode::Free : Mode::Confined);
    } else if (code == dune::Key::D) {
      if (auto result = window.SetDecorated(!decorated)) {
        decorated = !decorated;
      } else {
        std::cerr << result.error().Message() << '\n';
      }
    } else if (code == dune::Key::O) {
      if (auto result = window.SetOpacity(opaque ? .7f : 1.f)) {
        opaque = !opaque;
      } else {
        std::cerr << result.error().Message() << '\n';
      }
    }
  }
  if (active != Mode::Free) {
    change(Mode::Free);
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

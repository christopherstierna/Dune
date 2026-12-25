#include "Backend.hpp"

#include <exception>
#include <iostream>
#include <string_view>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

// Move the pointer to move the light. Click to toggle edge antialiasing.
// Use --auto to try the platform GPU first or --list-backends to probe offscreen support.
int main(int argc, char **argv) try {
  using namespace dune;
  if (argc == 2 && std::string_view{ argv[1] } == "--list-backends") {
    for (const auto backend : Renderer::AvailableBackends()) {
      std::cout << examples::BackendName(backend) << '\n';
    }
    return 0;
  }
  const auto selected = argc > 1 ? examples::Backend(argv[1]) : std::nullopt;
  if (argc > 2 || (argc == 2 && !selected)) {
    std::cerr << "Usage: DuneRendererWindow [--list-backends | " << examples::backendOptions << "]\n";
    return 2;
  }
  Window window{ "Dune | click to toggle antialiasing", 640, 400 };
  Renderer renderer{ window, selected.value_or(RendererBackend::Software) };
  std::cout << "Using " << examples::BackendName(renderer.GetCapabilities().backend) << '\n';
  Vector2f light{ 320, 200 };
  bool antialias = true;
  for (;;) {
    renderer.BeginFrame();
    renderer.SetAntialiasing(antialias);
    renderer.Clear({ 28, 24, 52 });
    const auto scale = window.ContentScale();
    renderer.PushTransform(Transform2D::Scaling({ scale, scale }));
    renderer.FillCircle(light, 90, RadialGradient{ light, 90, { 255, 239, 173 }, { 239, 115, 74 } });
    renderer.PopTransform();
    if (auto result = renderer.EndFrame(); !result) {
      std::cerr << result.error().Message() << '\n';
      return 1;
    }

    auto event = WaitEvent();
    if (!event || event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
      break;
    }
    if (const auto *move = event.GetIf<EventMouseMoved>()) {
      light = move->position;
    }
    if (const auto *button = event.GetIf<EventMouseButton>(); button && button->pressed) {
      antialias = !antialias;
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

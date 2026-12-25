#include <exception>
#include <iostream>
#include <string_view>

#include <Dune/Core.hpp>
#include <Dune/Window.hpp>

#if defined(DUNE_RENDERER) && DUNE_RENDERER
#include "../Renderer/Backend.hpp"

namespace {
void Print(const dune::RendererDiagnostics &info) {
  std::cout << (info.windowAttached ? "Window" : "Offscreen") << " renderer "
            << examples::BackendName(info.backend) << '\n';
  if (info.fallback) {
    std::cout << examples::BackendName(info.fallback->backend) << " failed, "
              << info.fallback->reason.Message() << '\n';
  }
  std::cout << "Adapter " << info.device.name.value_or("unknown") << ", vendor "
            << info.device.vendor.value_or("unknown") << ", driver "
            << info.device.driverVersion.value_or("unknown") << '\n';
}
} // namespace
#endif

int main(int argc, char **argv) try {
  const auto host = dune::GetSystemInfo();
  std::cout << host.osName << ' ' << host.osVersion << ' ' << host.architecture << " ("
            << host.logicalProcessors << " logical processors)\n"
            << "Window backend " << dune::WindowBackendName() << '\n';
  bool windowed = false;
#if defined(DUNE_RENDERER) && DUNE_RENDERER
  auto backend = dune::RendererBackend::Auto;
#endif
  for (int i = 1; i < argc; ++i) {
    const std::string_view option = argv[i];
    if (option == "--window") {
      windowed = true;
#if defined(DUNE_RENDERER) && DUNE_RENDERER
    } else if (auto requested = examples::Backend(option)) {
      backend = *requested;
#endif
    } else {
      std::cerr << "Unknown option " << option << '\n';
      return 2;
    }
  }
  if (!windowed) {
#if defined(DUNE_RENDERER) && DUNE_RENDERER
    const auto probe = dune::Renderer::ProbeBackend(backend);
    if (!probe) {
      std::cerr << probe.error().Message() << '\n';
      return 1;
    }
    Print(*probe);
#endif
    return 0;
  }
  dune::Window window{ "System information", 480, 200 };
  const auto caps = window.Capabilities();
  std::cout << std::boolalpha << "Window placement " << caps.placement << ", aspect ratio "
            << caps.aspectRatio << ", parent " << caps.parent << '\n';
#if defined(DUNE_RENDERER) && DUNE_RENDERER
  auto renderer = dune::Renderer::TryCreate(window, backend);
  if (!renderer) {
    std::cerr << renderer.error().Message() << '\n';
    return 1;
  }
  Print(renderer->Diagnostics());
  renderer->BeginFrame();
  renderer->Clear(dune::Color::Blue);
  if (auto result = renderer->EndFrame(); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  std::cout << "Presented one frame\n";
#endif
  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
      break;
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

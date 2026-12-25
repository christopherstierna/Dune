#include <chrono>
#include <iostream>
#include <thread>

#include <Dune/Renderer/Devices.hpp>

int main(int argc, char **argv) {
  bool watch{}, modes{};
  for (int i = 1; i < argc; ++i) {
    const std::string_view option = argv[i];
    if (option == "--watch") {
      watch = true;
    } else if (option == "--modes") {
      modes = true;
    } else {
      std::cerr << "Usage: DuneRendererCameraDevices [--watch] [--modes]\n";
      return 1;
    }
  }
  dune::CameraDeviceMonitor monitor{ modes };
  for (;;) {
    auto changes = monitor.Refresh();
    if (!changes) {
      std::cerr << changes.error().Message() << '\n';
      return 1;
    }
    for (const auto &change : *changes) {
      using enum dune::CameraDeviceChangeKind;
      const auto &camera = change.camera;
      std::cout << (change.kind == Connected      ? "Connected "
                    : change.kind == Disconnected ? "Disconnected "
                                                  : "Changed ")
                << camera.device.name << " [" << camera.device.id << "]";
      if (camera.modeError) {
        std::cout << "  " << camera.modeError->Message();
      } else if (modes) {
        std::cout << "  " << camera.modes.size() << " modes";
      }
      std::cout << '\n';
    }
    if (!watch) {
      std::cout << monitor.Devices().size() << " camera(s)\n";
      return 0;
    }
    std::cout.flush();
    std::this_thread::sleep_for(std::chrono::seconds{ 2 });
  }
}

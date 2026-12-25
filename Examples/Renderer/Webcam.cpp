#include "Webcam.hpp"

#include <exception>
#include <iostream>
#include <string_view>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

int main(int argc, char **argv) try {
  if (argc > 2 || (argc == 2 && std::string_view{ argv[1] } != "--once")) {
    std::cerr << "Usage: DuneRendererWebcam [--once]\n";
    return 2;
  }
  auto camera = dune::Camera::Open();
  if (!camera) {
    std::cerr << camera.error().Message() << '\n';
    return 1;
  }

  dune::Window window{ "Dune | Webcam | F to change filter", 800, 450 };
#ifdef __APPLE__
  dune::Renderer renderer{ window, dune::RendererBackend::Metal };
#else
  dune::Renderer renderer{ window };
#endif
  webcam::Preview(*camera, window, renderer, argc == 2);
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

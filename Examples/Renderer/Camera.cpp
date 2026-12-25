#include "Webcam.hpp"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;

void Save(const Image &image, const std::filesystem::path &path) {
  const auto saved = path.extension() == ".qoi"   ? SaveQoi(image, path)
                     : path.extension() == ".png" ? SavePng(image, path)
                                                  : SaveWebP(image, path);
  if (!saved) {
    throw std::runtime_error(saved.error().Message());
  }
  std::cout << "Saved " << image.Size().x << " x " << image.Size().y << " to " << path << '\n';
}
} // namespace

int main(int argc, char **argv) try {
  const std::string_view command = argc > 1 ? argv[1] : "";
  if (command == "--list" && argc == 2) {
    auto devices = dune::CameraDevices();
    if (!devices) {
      throw std::runtime_error(devices.error().Message());
    }
    std::cout << devices->size() << " video inputs\n";
    for (const auto &device : *devices) {
      std::cout << device.name << " [" << device.id << "]\n";
    }
    return 0;
  }
  const bool save = command == "--save";
  const int required = save ? 3 : 2;
  if ((!save && command != "--preview") || argc < required || argc > required + 1) {
    std::cerr << "Usage: DuneRendererCamera --list | --preview [id] | --save frame.qoi [id]\n";
    return 2;
  }
  const std::filesystem::path path = save ? argv[2] : "";
  if (save && path.extension() != ".qoi" && path.extension() != ".png" && path.extension() != ".webp") {
    std::cerr << "Choose .qoi, .png or .webp\n";
    return 2;
  }

  auto camera = dune::Camera::Open(argc > required ? argv[required] : "");
  if (!camera) {
    throw std::runtime_error(camera.error().Message());
  }
  if (save) {
    auto frame = camera->CaptureFrame();
    if (!frame) {
      throw std::runtime_error(frame.error().Message());
    }
    Save(*frame, path);
  } else {
    dune::Window window{ camera->Info().name, 640, 480 };
    dune::Renderer renderer{ window };
    webcam::Preview(*camera, window, renderer);
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

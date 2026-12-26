#include "Webcam.hpp"

#include <charconv>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;

void PrintMode(CameraMode mode) {
  constexpr std::string_view names[]{ "Any", "BGRA", "YUYV", "UYVY", "NV12", "MJPEG", "Other" };
  std::cout << mode.size.x << " x " << mode.size.y << "   " << names[std::to_underlying(mode.format)]
            << "   ";
  if (mode.minimumFrameRate) {
    std::cout << mode.minimumFrameRate << " to ";
  }
  if (mode.frameRate) {
    std::cout << mode.frameRate << " fps\n";
  } else {
    std::cout << "unknown fps\n";
  }
}

unsigned Positive(std::string_view text) {
  unsigned n{};
  auto result = std::from_chars(text.data(), text.data() + text.size(), n);
  if (!n || result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
    throw std::invalid_argument("Expected a positive integer");
  }
  return n;
}

void Controls(Camera &camera) {
  constexpr std::string_view names[]{ "Auto focus",         "Focus",         "Auto exposure", "Exposure",
                                      "Auto white balance", "White balance", "Brightness",    "Contrast",
                                      "Saturation",         "Zoom" };
  for (std::size_t i = 0; i < std::size(names); ++i) {
    auto item = camera.Control(static_cast<CameraControl>(i));
    if (!item) {
      if (item.error().Code() == ErrorCode::Unsupported) {
        continue;
      }
      throw std::runtime_error(item.error().Message());
    }
    std::cout << i << "  " << names[i] << "  " << item->value << ' ' << item->unit << "  [" << item->minimum
              << ", " << item->maximum << "]  step " << item->step
              << (item->automatic  ? "  automatic"
                  : item->writable ? ""
                                   : "  read-only")
              << '\n';
  }
  std::cout << "Enter a control number and a temporary value, or q to exit.\n";
  std::size_t index{};
  double value{};
  if (!(std::cin >> index >> value)) {
    return;
  }
  if (index >= std::size(names)) {
    throw std::invalid_argument("Unknown control number");
  }
  const auto control = static_cast<CameraControl>(index);
  const auto original = camera.Control(control);
  if (!original) {
    throw std::runtime_error(original.error().Message());
  }
  if (auto set = camera.SetControl(control, value); !set) {
    throw std::runtime_error(set.error().Message());
  }
  auto current = camera.Control(control);
  // Try restoration even if readback failed between the two writes.
  if (auto restore = camera.SetControl(control, original->value); !restore) {
    throw std::runtime_error("Could not restore the original value. " + restore.error().Message());
  }
  if (!current) {
    throw std::runtime_error(current.error().Message());
  }
  const auto restored = camera.Control(control);
  if (!restored || restored->value != original->value) {
    throw std::runtime_error("Could not verify restoration of the original value");
  }
  std::cout << names[index] << " read back " << current->value << " and restored " << restored->value << '\n';
}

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
  const std::string_view command = argc > 1 ? argv[1] : "--preview";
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
  if (command == "--modes" && argc <= 3) {
    const auto modes = dune::CameraModes(argc == 3 ? argv[2] : "");
    if (!modes) {
      throw std::runtime_error(modes.error().Message());
    }
    for (auto mode : *modes) {
      PrintMode(mode);
    }
    return 0;
  }
  const bool save = command == "--save";
  const bool configure = command == "--configure" || command == "--exact";
  const bool once = command == "--once";
  const int required = argc == 1 ? 1 : save ? 3 : configure ? 5 : 2;
  if ((!once && !configure && !save && command != "--preview" && command != "--controls") ||
      argc < required || argc > required + 1) {
    std::cerr << "DuneRendererWebcam --once [id] | --list | --modes [id] | --preview [id] | --save frame.qoi "
                 "[id] | "
                 "--configure width height fps [id] | --exact width height fps [id] | --controls [id]\n";
    return 2;
  }
  dune::CameraConfig config;
  if (configure) {
    config.size = { Positive(argv[2]), Positive(argv[3]) };
    config.frameRate = Positive(argv[4]);
    config.exact = command == "--exact";
    config.queueFrames = 2;
    std::cout << "Requested  ";
    PrintMode({ config.size, config.frameRate, config.format });
  }
  const std::filesystem::path path = save ? argv[2] : "";
  if (save && path.extension() != ".qoi" && path.extension() != ".png" && path.extension() != ".webp") {
    std::cerr << "Choose .qoi, .png or .webp\n";
    return 2;
  }

  auto camera = dune::Camera::Open(argc > required ? argv[required] : "", config);
  if (!camera) {
    throw std::runtime_error(camera.error().Message());
  }
  std::cout << "Negotiated  ";
  PrintMode(camera->Mode());
  std::cout << "Queue depth  " << camera->QueueFrames() << '\n';
  if (command == "--controls") {
    Controls(*camera);
  } else if (save) {
    auto frame = camera->CaptureSample();
    if (!frame) {
      throw std::runtime_error(frame.error().Message());
    }
    std::cout << "Frame " << frame->stamp.sequence << "  "
              << (frame->stamp.estimated ? "arrival estimate" : "device time") << '\n';
    Save(frame->image, path);
  } else {
    dune::Window window{ camera->Info().name + " | F to change filter", 800, 450 };
#ifdef __APPLE__
    dune::Renderer renderer{ window, dune::RendererBackend::Metal };
#else
    dune::Renderer renderer{ window };
#endif
    webcam::Preview(*camera, window, renderer, once);
  }
  std::cout << "Known dropped frames  " << camera->DroppedFrames() << '\n';
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

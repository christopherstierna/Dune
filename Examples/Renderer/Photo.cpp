#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <utility>

#include <Dune/Renderer/Image.hpp>

namespace {
using namespace dune;

Image Require(std::expected<Image, Error> result) {
  if (!result) {
    throw std::runtime_error(result.error().Message());
  }
  return std::move(*result);
}

// A small color chart makes the default run independent of files and cameras.
Image Chart() {
  Image image{ { 384, 256 } };
  for (unsigned y = 0; y < image.Size().y; ++y) {
    for (unsigned x = 0; x < image.Size().x; ++x) {
      image.At({ x, y }) = { static_cast<std::uint8_t>(x * 255 / 383), static_cast<std::uint8_t>(y),
                             static_cast<std::uint8_t>(x < y ? 64 : 192) };
    }
  }
  return image;
}

Image Thumbnail(Image image) {
  const auto [width, height] = image.Size();
  const auto side = std::min(width, height);
  image = Require(image.Cropped({ (width - side) / 2, (height - side) / 2, side, side }));
  image = Require(image.Resized({ 160, 160 }));
  image = Require(image.Rotated(std::numbers::pi / 2));
  image = Require(image.Adjusted({ .brightness = .03f, .contrast = 1.15f, .gamma = 1.1f }));
  return Require(image.Sharpened(.3f));
}
} // namespace

int main(int argc, char **argv) try {
  if (argc != 1 && (argc != 3 || std::filesystem::path{ argv[2] }.extension() != ".qoi")) {
    std::cerr << "Usage: DuneRendererPhoto [input-image output.qoi]\n";
    return 2;
  }
  auto photo = Thumbnail(argc == 1 ? Chart() : Require(dune::ImportImage(std::filesystem::path{ argv[1] })));
  const auto histogram = photo.Histogram();
  std::cout << photo.Size().x << " x " << photo.Size().y << ", " << histogram.alpha[255] << " opaque pixels, "
            << histogram.red[255] << " pixels at maximum red\n";
  if (argc == 3) {
    if (auto result = dune::SaveQoi(photo, argv[2]); !result) {
      throw std::runtime_error(result.error().Message());
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

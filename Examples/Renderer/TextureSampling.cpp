#include "Backend.hpp"

#include <array>
#include <cmath>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string_view>

#include <Dune/Renderer.hpp>

namespace {
// An asymmetric tile with fine stripes that alias when minified.
dune::Image Tile() {
  dune::Image image{ { 96, 96 } };
  for (unsigned y = 0; y < 96; ++y) {
    for (unsigned x = 0; x < 96; ++x) {
      const auto radius = std::hypot(x - 25.f, y - 28.f);
      auto &pixel = image.At({ x, y });
      if (radius < 15) {
        pixel = { 255, 213, 118 };
      } else if (y < 50 + 10 * std::sin(x / 17.f)) {
        pixel = { 70, 56, 122 };
      } else {
        pixel = (x + 2 * y) % 4 < 2 ? dune::Color{ 251, 120, 94 } : dune::Color{ 132, 44, 99 };
      }
    }
  }
  return image;
}
} // namespace

// Draw a comparison sheet without opening a window. Supply an optional QOI filename.
int main(int argc, char **argv) try {
  using namespace dune;
  const auto selected = argc > 1 ? examples::Backend(argv[1]) : std::nullopt;
  const int output = selected ? 2 : 1;
  if (argc > output + 1) {
    std::cerr
        << "Usage: DuneRendererTextureSampling [--metal | --vulkan | --direct2d | --software] [sheet.qoi]\n";
    return 2;
  }
  Renderer canvas{ Size2u{ 768, 480 }, selected.value_or(RendererBackend::Software) };
  auto texture = canvas.CreateTexture(Tile());
  if (!texture) {
    std::cerr << texture.error().Message() << '\n';
    return 1;
  }
  if (auto result = canvas.GenerateMipmaps(*texture); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  constexpr std::array filters{ TextureFilter::Nearest, TextureFilter::Linear, TextureFilter::Trilinear };
  constexpr std::array modes{ TextureAddress::Clamp, TextureAddress::MirroredRepeat, TextureAddress::Repeat };
  canvas.BeginFrame();
  canvas.Clear({ 24, 21, 43 });
  for (unsigned row = 0; row < modes.size(); ++row) {
    for (unsigned column = 0; column < filters.size(); ++column) {
      const float step = row == 2 ? 3.75f : .65f;
      canvas.Draw(Sprite{ .texture = *texture,
                          .position = { 8.f + column * 256, 8.f + row * 160 },
                          .scale = { 2.5f, 1.5f },
                          .filter = filters[column],
                          .addressX = modes[row],
                          .addressY = modes[row],
                          .sampleRect = Rectf{ -30, 0, 240 * step, 144 * step } });
    }
  }
  if (auto result = canvas.EndFrame(); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  std::cout << texture->MipLevelCount() << " levels. Columns show nearest, linear and trilinear.\n"
            << "Rows show clamp, mirrored repeat and minified repeat.\n";
  if (argc > output) {
    const auto image = canvas.ReadPixels();
    if (!image) {
      std::cerr << image.error().Message() << '\n';
      return 1;
    }
    if (auto result = SaveQoi(*image, std::filesystem::path{ argv[output] }); !result) {
      std::cerr << result.error().Message() << '\n';
      return 1;
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

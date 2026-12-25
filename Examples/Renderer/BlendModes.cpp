#include "Backend.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;

struct Choice {
  BlendMode mode;
  const char *name;
};

constexpr std::array choices{ Choice{ BlendMode::SourceOver, "Source over" },
                              Choice{ BlendMode::Replace, "Replace" },
                              Choice{ BlendMode::Add, "Add" },
                              Choice{ BlendMode::Multiply, "Multiply" },
                              Choice{ BlendMode::Screen, "Screen" },
                              Choice{ BlendMode::Overlay, "Overlay" },
                              Choice{ BlendMode::Darken, "Darken" },
                              Choice{ BlendMode::Lighten, "Lighten" },
                              Choice{ BlendMode::Difference, "Difference" },
                              Choice{ BlendMode::Exclusion, "Exclusion" },
                              Choice{ BlendMode::DestinationOver, "Destination over" },
                              Choice{ BlendMode::DestinationOut, "Destination out" },
                              Choice{ BlendMode::DestinationIn, "Destination in" } };

Image Checkerboard() {
  Image tile{ { 32, 32 }, Color{ 33, 38, 58 } };
  for (unsigned y = 0; y < 32; ++y) {
    for (unsigned x = 0; x < 32; ++x) {
      if ((x < 16) != (y < 16)) {
        tile.At({ x, y }) = { 42, 48, 70 };
      }
    }
  }
  return tile;
}

// Keep the checkerboard outside the blend target so erased pixels reveal it.
bool DrawComparison(Renderer &canvas, const RenderTexture &layer, const Texture &tile, BlendMode mode) {
  canvas.BeginFrame(layer);
  canvas.Clear(Color::Transparent);
  canvas.SetAntialiasing(true);
  canvas.FillCircle({ 186, 160 }, 120,
                    LinearGradient{ { 186, 40 }, { 186, 280 }, { 56, 233, 202 }, { 97, 61, 242 } });
  canvas.SetBlendMode(mode);
  canvas.FillCircle({ 294, 160 }, 120,
                    LinearGradient{ { 294, 40 }, { 294, 280 }, { 255, 210, 89 }, { 250, 51, 102, 80 } });
  if (auto result = canvas.EndFrame(); !result) {
    std::cerr << result.error().Message() << '\n';
    return false;
  }

  canvas.BeginFrame();
  const auto [width, height] = canvas.Size();
  const auto scale = std::min(width / 480.f, height / 320.f);
  canvas.Draw(Sprite{ .texture = tile,
                      .scale = { width / 32.f, height / 32.f },
                      .addressX = TextureAddress::Repeat,
                      .addressY = TextureAddress::Repeat,
                      .sampleRect = Rectf{ 0, 0, static_cast<float>(width), static_cast<float>(height) } });
  canvas.Draw(Sprite{ .texture = layer.AsTexture(),
                      .position = { width * .5f, height * .5f },
                      .origin = { 240, 160 },
                      .scale = { scale, scale },
                      .filter = TextureFilter::Linear });
  if (auto result = canvas.EndFrame(); !result) {
    std::cerr << result.error().Message() << '\n';
    return false;
  }
  return true;
}
} // namespace

int main(int argc, char **argv) try {
  using namespace dune;
  bool once = false;
  auto backend = RendererBackend::Software;
  for (int i = 1; i < argc; ++i) {
    const std::string_view option{ argv[i] };
    if (auto selected = examples::Backend(option)) {
      backend = *selected;
    } else if (option == "--once") {
      once = true;
    } else {
      std::cerr << "Usage: DuneRendererBlendModes [--metal | --vulkan | --direct2d | --software] [--once]\n";
      return 2;
    }
  }
  Window window{ "Dune", 480, 320 };
  Renderer canvas{ window, backend };
  auto layer = canvas.CreateRenderTexture({ 480, 320 });
  auto tile = canvas.CreateTexture(Checkerboard());
  if (!layer || !tile) {
    std::cerr << (!layer ? layer.error() : tile.error()).Message() << '\n';
    return 1;
  }
  std::size_t index = 0;
  for (;;) {
    const auto choice = choices[index];
    if (auto result = window.SetTitle(std::string{ choice.name } + " | Click to change blend mode");
        !result) {
      std::cerr << result.error().Message() << '\n';
      return 1;
    }
    if (!DrawComparison(canvas, *layer, *tile, choice.mode)) {
      return 1;
    }
    if (once) {
      if (++index == choices.size()) {
        return 0;
      }
      continue;
    }
    for (;;) {
      const auto event = WaitEvent();
      if (!event || event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
        return 0;
      }
      if (const auto *button = event.GetIf<EventMouseButton>(); button && button->pressed) {
        index = (index + 1) % choices.size();
        break;
      }
      if (event.IsType<EventWindowResized>() || event.IsType<EventScaleChanged>()) {
        break;
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

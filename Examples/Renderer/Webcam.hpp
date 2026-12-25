#pragma once

#include <algorithm>
#include <chrono>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace webcam {
inline void DrawFrame(dune::Renderer &renderer, std::optional<dune::Texture> &texture,
                      const dune::Image &frame) {
  using namespace dune;
  // Upload between frames. Reuse the texture until the camera changes resolution.
  if (!texture || texture->Size() != frame.Size()) {
    auto created = renderer.CreateTexture(frame);
    if (!created) {
      throw std::runtime_error(created.error().Message());
    }
    texture = std::move(*created);
  } else if (auto update = renderer.UpdateTexture(*texture, frame); !update) {
    throw std::runtime_error(update.error().Message());
  }

  renderer.BeginFrame();
  const auto [width, height] = renderer.Size();
  const auto [x, y] = frame.Size();
  const float scale = std::min(static_cast<float>(width) / x, static_cast<float>(height) / y);
  renderer.Clear(Color::Black);
  renderer.Draw(Sprite{ .texture = *texture,
                        .position = { width * .5f, height * .5f },
                        .origin = { x * .5f, y * .5f },
                        .scale = { scale, scale },
                        .filter = TextureFilter::Linear });
  if (auto end = renderer.EndFrame(); !end) {
    throw std::runtime_error(end.error().Message());
  }
}

inline void Preview(dune::Camera &camera, dune::Window &window, dune::Renderer &renderer, bool once = false) {
  using namespace dune;
  using namespace std::chrono_literals;
  std::optional<Texture> texture;
  const auto deadline = std::chrono::steady_clock::now() + 10s;
  for (;;) {
    while (auto event = PollEvent()) {
      const auto *key = event.GetIf<EventKey>();
      if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>() ||
          (key && key->pressed && (key->keyCode == 27 || key->keyCode == 0xff1b))) {
        return;
      }
    }

    // Poll without blocking the window's event loop while waiting for the camera.
    if (once && std::chrono::steady_clock::now() >= deadline) {
      throw std::runtime_error("Timed out waiting for a webcam frame");
    }
    auto frame = camera.TryCaptureFrame();
    if (!frame) {
      throw std::runtime_error(frame.error().Message());
    }
    const auto size = window.FramebufferSize();
    if (!*frame || !size.x || !size.y) {
      std::this_thread::sleep_for(5ms);
      continue;
    }
    DrawFrame(renderer, texture, **frame);
    if (once) {
      return;
    }
  }
}
} // namespace webcam

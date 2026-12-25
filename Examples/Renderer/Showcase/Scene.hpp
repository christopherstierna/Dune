#pragma once

#include "Artwork.hpp"

#include <Dune/Window.hpp>

namespace showcase {
struct Scene {
  Texture sky, ship, foreground;

  explicit Scene(Renderer &canvas)
      : sky(Landscape(canvas)), ship(Airship(canvas)), foreground(Layer(canvas, { 1400, 400 }, [&] {
          canvas.PushTransform(Transform2D::Translation({ 60, -375 }));
          Rim(canvas);
          canvas.PopTransform();
        })) {}
};

struct View {
  Vector2f aim{};
  float zoom = 1;
  float time = 0;
  bool paused = false;
  int layers = 3;
};

inline void Reflections(Renderer &canvas, float time) {
  canvas.SetBlendMode(BlendMode::Screen);
  constexpr std::array starts{ Vector2f{ 154, 117 }, Vector2f{ 405, 90 }, Vector2f{ 1088, 226 } };
  for (unsigned i = 0; i < starts.size(); ++i) {
    const float phase = std::fmod(.39f + time * (.21f + .064f * i), 1.f);
    const auto start = starts[i] + Vector2f{ -200, 85 } * (phase - .39f);
    const auto tail = start + Vector2f{ 106, -45 };
    const float fade = std::min({ 1.f, 8 * phase, 8 * (1 - phase) });
    canvas.DrawLine(
        start, tail, 1.4f,
        LinearGradient{ start, tail, Mix(Color::Transparent, Cream, fade), { 255, 166, 157, 0 } });
    if (fade > .05f) {
      Star(canvas, start, 3.5f * fade);
    }
  }
  for (const auto point : { Vector2f{ 525, 539 }, Vector2f{ 619, 608 }, Vector2f{ 755, 679 },
                            Vector2f{ 480, 559 }, Vector2f{ 603, 653 }, Vector2f{ 708, 504 } }) {
    const float shine = .5f + .5f * std::sin(point.y + 2.7f * time);
    if (shine > .1f) {
      Star(canvas, point, 5 * shine);
      canvas.FillEllipse(point, { 17 * shine, .85f }, Cream);
    }
  }
  canvas.SetBlendMode(BlendMode::SourceOver);
}

inline void Flight(Renderer &canvas, const Scene &scene, const View &view) {
  const float t = view.time;
  const Vector2f center{ 374 + 100 * std::sin(.28f * t), 218 + 19 * std::sin(1.13f * t) };
  canvas.PushTransform(Transform2D::Translation(center - view.aim * 12.f) *
                       Transform2D::Rotation(-.077f + .036f * std::sin(t)));
  Path wake{ { -69, 81 } };
  wake.CubicTo({ -155, 74 + 18 * std::sin(2 * t) }, { -236, 129 }, { -408, 99 }, 24);
  constexpr std::array dash{ 18.f, 8.f, 2.f, 9.f };
  canvas.SetBlendMode(BlendMode::Add);
  canvas.Stroke(wake.Points(),
                { .width = 2.4f, .cap = StrokeCap::Round, .dashes = dash, .dashOffset = -40 * t },
                LinearGradient{ { -70, 0 }, { -355, 0 }, { 255, 195, 86 }, { 248, 126, 54, 0 } });
  canvas.SetBlendMode(BlendMode::SourceOver);
  canvas.Draw(Sprite{ .texture = scene.ship,
                      .origin = { 304, 168 },
                      .scale = { .5f, .5f },
                      .filter = TextureFilter::Trilinear });
  const Vector2f engine{ -72, 81 };
  canvas.SetBlendMode(BlendMode::Add);
  const float radius = 16 + 3 * std::sin(12 * t);
  canvas.FillCircle(engine, radius, RadialGradient{ engine, radius, { 255, 156, 58 }, { 255, 77, 21, 0 } });
  canvas.SetBlendMode(BlendMode::SourceOver);
  canvas.PopTransform();
}

inline void Draw(Renderer &canvas, const Scene &scene, const View &view) {
  canvas.BeginFrame();
  canvas.Clear(Ink);
  // Letterbox the world. The physical scissor follows the camera viewport.
  const auto [width, height] = canvas.Size();
  const float scale = std::min(width / 1280.f, height / 720.f);
  const auto w = std::clamp(static_cast<unsigned>(scale * 1280), 1u, width);
  const auto h = std::clamp(static_cast<unsigned>(scale * 720), 1u, height);
  const float travel = 1 - 1 / view.zoom;
  const Vector2f focus{ 640 + 640 * travel * view.aim.x, 360 + 360 * travel * view.aim.y };
  canvas.SetCamera({ .center = focus, .zoom = scale * view.zoom },
                   Rectu{ (width - w) / 2, (height - h) / 2, w, h });
  const auto filter = scale * view.zoom == 1 ? TextureFilter::Nearest : TextureFilter::Linear;
  canvas.SetBlendMode(BlendMode::Replace);
  canvas.Draw(Sprite{ .texture = scene.sky, .filter = filter });
  canvas.SetBlendMode(BlendMode::SourceOver);
  canvas.SetAntialiasing(true);
  if (view.layers >= 2) {
    Reflections(canvas, view.time);
    Flight(canvas, scene, view);
  }
  if (view.layers == 3) {
    const auto offset = Vector2f{ -60, 375 } - view.aim * 29.f;
    canvas.Draw(Sprite{ .texture = scene.foreground, .position = offset, .filter = filter });
    // Nearby sparks drift independently of the backdrop.
    canvas.SetBlendMode(BlendMode::Screen);
    Random random;
    for (int i = 0; i < 53; ++i) {
      const auto x = random.Between(0, 1280);
      const auto phase = random.Between(0, 6.28f);
      const auto a = phase + view.time * .63f;
      const auto y = random.Between(551, 740) + 22 * std::sin(a);
      canvas.FillCircle({ x + 23 * std::cos(a), y }, random.Between(.6f, 2.25f),
                        Mix({ 255, 135, 57, 48 }, Cream, .5f + .5f * std::cos(2 * a)));
    }
  }
  Require(canvas.EndFrame());
}

inline bool Handle(const Event &event, Size2u size, View &view) {
  if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
    return false;
  }
  if (const auto *move = event.GetIf<EventMouseMoved>(); move && size.x && size.y) {
    view.aim = { std::clamp(2 * move->position.x / size.x - 1, -1.f, 1.f),
                 std::clamp(2 * move->position.y / size.y - 1, -1.f, 1.f) };
  }
  if (const auto *wheel = event.GetIf<EventScroll>()) {
    view.zoom = std::clamp(view.zoom + wheel->delta.y * (wheel->precise ? .009f : .12f), 1.f, 2.5f);
  }
  if (const auto *button = event.GetIf<EventMouseButton>(); button && button->pressed) {
    view.paused = !view.paused;
  }
  if (const auto *key = event.GetIf<EventKey>(); key && key->pressed && !key->repeated) {
    const auto code = key->key;
    if (code == Key::Escape) {
      return false;
    }
    if (code == Key::Space) {
      view.paused = !view.paused;
    } else if (code >= Key::Digit1 && code <= Key::Digit3) {
      view.layers = static_cast<int>(code) - static_cast<int>(Key::Digit0);
    } else if (code == Key::R) {
      view = {};
    }
  }
  return true;
}
} // namespace showcase

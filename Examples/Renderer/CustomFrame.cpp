#include <iostream>
#include <stdexcept>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;
constexpr float edge = 9;
constexpr float corner = 16;
constexpr float bar = 48;

Rectf CloseButton(Size2u size) {
  return { static_cast<float>(size.x) - 44, 10, 28, 28 };
}

// Positions and extents here are logical client coordinates, even on a Retina screen.
HitTest Classify(Point2f point, Size2u size) {
  if (CloseButton(size).Contains(point)) {
    return HitTest::Client;
  }
  const bool left = point.x < corner, right = point.x >= size.x - corner;
  if (left || right) {
    if (point.y < corner) {
      return left ? HitTest::ResizeTopLeft : HitTest::ResizeTopRight;
    }
    if (point.y >= size.y - corner) {
      return left ? HitTest::ResizeBottomLeft : HitTest::ResizeBottomRight;
    }
  }
  if (point.y < edge || point.y >= size.y - edge) {
    return point.y < edge ? HitTest::ResizeTop : HitTest::ResizeBottom;
  }
  if (point.x < edge || point.x >= size.x - edge) {
    return point.x < edge ? HitTest::ResizeLeft : HitTest::ResizeRight;
  }
  return point.y < bar ? HitTest::Drag : HitTest::Client;
}

Cursor Shape(HitTest hit, bool close, Cursor preview) {
  switch (hit) {
  case HitTest::ResizeTop:
  case HitTest::ResizeBottom:
    return Cursor::ResizeVertical;
  case HitTest::ResizeLeft:
  case HitTest::ResizeRight:
    return Cursor::ResizeHorizontal;
  case HitTest::ResizeTopLeft:
  case HitTest::ResizeBottomRight:
    return Cursor::ResizeNWSE;
  case HitTest::ResizeTopRight:
  case HitTest::ResizeBottomLeft:
    return Cursor::ResizeNESW;
  case HitTest::Drag:
    return Cursor::Grab;
  default:
    return close ? Cursor::Hand : preview;
  }
}

struct Sample {
  Cursor cursor;
  std::string_view name;
};
constexpr Sample samples[]{ { Cursor::Move, "Move" },
                            { Cursor::Grab, "Grab" },
                            { Cursor::Grabbing, "Grabbing" },
                            { Cursor::Hand, "Hand" },
                            { Cursor::Text, "Text" },
                            { Cursor::Crosshair, "Crosshair" },
                            { Cursor::ResizeHorizontal, "Horizontal resize" },
                            { Cursor::ResizeVertical, "Vertical resize" },
                            { Cursor::ResizeNWSE, "NW / SE resize" },
                            { Cursor::ResizeNESW, "NE / SW resize" },
                            { Cursor::Wait, "Wait" },
                            { Cursor::NotAllowed, "Not allowed" },
                            { Cursor::Help, "Help" },
                            { Cursor::Arrow, "Arrow" } };

Texture Label(Renderer &renderer, std::string_view name, float size) {
  const auto layout = LayoutText(name, { .pixelSize = size });
  if (!layout) {
    throw std::runtime_error(layout.error().Message());
  }
  const auto image = layout->Rasterize();
  if (!image) {
    throw std::runtime_error(image.error().Message());
  }
  return renderer.CreateTexture(*image).value();
}

void Draw(Renderer &canvas, const Window &window, std::size_t sample, bool available) {
  const auto scale = window.ContentScale();
  const auto size = window.FramebufferSize();
  if (!size.x || !size.y) {
    return;
  }
  const auto heading = Label(canvas, "Dune   /   Drag this bar", 15 * scale);
  const auto name = Label(canvas, samples[sample].name, 31 * scale);
  const auto hint = Label(
      canvas, available ? "Click to change the cursor" : "Unavailable   /   Click for next", 15 * scale);
  const auto button = CloseButton(window.Size());
  const Vector2f close{ (button.x + 14) * scale, 24 * scale };
  const auto half = size.y * .5f;
  canvas.BeginFrame();
  canvas.Clear({ 34, 45, 68 });
  canvas.FillRect({ 0, 0, static_cast<float>(size.x), bar * scale }, Color{ 19, 26, 43 });
  canvas.Draw({ heading, {}, { 20 * scale, (bar * scale - heading.Size().y) * .5f } });
  canvas.FillCircle(close, 12 * scale, Color{ 224, 95, 84 });
  canvas.DrawLine(close - Vector2f{ 5, 5 } * scale, close + Vector2f{ 5, 5 } * scale, 2 * scale,
                  Color::White);
  canvas.DrawLine(close - Vector2f{ 5, -5 } * scale, close + Vector2f{ 5, -5 } * scale, 2 * scale,
                  Color::White);
  canvas.Draw({ name, {}, { (size.x - name.Size().x * 1.f) * .5f, half - name.Size().y * .5f } });
  canvas.Draw({ hint,
                {},
                { (size.x - hint.Size().x * 1.f) * .5f, half + 32 * scale },
                {},
                { 1, 1 },
                0,
                { 169, 214, 220 } });
  for (std::size_t i = 0; i < std::size(samples); ++i) {
    canvas.FillCircle({ size.x * .5f + (static_cast<float>(i) - 6.5f) * 13 * scale, size.y - 32 * scale },
                      (i == sample ? 3.5f : 2.f) * scale,
                      i == sample ? Color{ 92, 221, 202 } : Color{ 83, 104, 134 });
  }
  if (auto result = canvas.EndFrame(); !result) {
    throw std::runtime_error(result.error().Message());
  }
}
} // namespace

int main(int argc, char **argv) try {
  using namespace dune;
  Window window{ WindowConfig{ .title = "Cursor styles", .size = { 560, 340 }, .borderless = true } };
  if (auto result = window.SetHitTest([&window](Point2f p) { return Classify(p, window.Size()); }); !result) {
    std::cerr << result.error().Message() << '\n';
    (void)window.SetDecorated(true);
  }
  if (window.Capabilities().sizeLimits) {
    (void)window.SetSizeLimits({ 350, 240 });
  }
  Renderer canvas{ window };
  std::size_t index{};
  bool available = true;
  std::optional<Cursor> current;
  const auto update = [&](Point2f p) {
    auto cursor = Shape(window.HitTestAt(p), CloseButton(window.Size()).Contains(p), samples[index].cursor);
    if (cursor != current) {
      current = cursor;
      auto result = window.SetCursor(cursor);
      if (cursor == samples[index].cursor) {
        available = result.has_value();
      }
      if (!result) {
        std::cerr << result.error().Message() << '\n';
        (void)window.SetCursor(Cursor::Arrow);
      }
    }
  };
  update({ 100, 100 });
  Draw(canvas, window, index, available);
  if (argc == 2 && std::string_view{ argv[1] } == "--once") {
    return 0;
  }
  while (const auto event = WaitEvent()) {
    if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
      break;
    }
    if (auto key = event.GetIf<EventKey>(); key && key->pressed && key->key == Key::Escape) {
      break;
    }
    if (auto move = event.GetIf<EventMouseMoved>()) {
      update(move->position);
      continue;
    }
    if (auto button = event.GetIf<EventMouseButton>();
        button && button->button == MouseButton::Left && button->pressed) {
      if (CloseButton(window.Size()).Contains(button->position)) {
        break;
      }
      index = (index + 1) % std::size(samples);
      update(button->position);
    } else if (!event.IsType<EventWindowResized>() && !event.IsType<EventScaleChanged>() &&
               !event.IsType<EventWindowExposed>() && !event.IsType<EventWindowRestored>()) {
      continue;
    }
    Draw(canvas, window, index, available);
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

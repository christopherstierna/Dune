#include "../Examples/Renderer/Backend.hpp"
#include "../Examples/Renderer/Showcase/Scene.hpp"
#include "Check.hpp"

#include <string_view>

int main(int argc, char **argv) {
  using namespace showcase;
  const auto backend = argc > 1 ? examples::Backend(argv[1]).value() : RendererBackend::Software;
  // A non-widescreen surface exercises the camera scissor and letterboxing.
  constexpr Size2u size{ 640, 400 };
  Renderer canvas{ size, backend };
  const Scene scene{ canvas };
  CHECK(scene.ship.MipLevelCount() > 1);
  View view;
  const auto press = [&](Key code) {
    return Handle(Event{ 1, EventKey{ 0, 0, {}, true, false, code } }, size, view);
  };
  CHECK(press(Key::Digit1) && view.layers == 1);
  Draw(canvas, scene, view);
  const auto base = Require(canvas.ReadPixels());
  CHECK(base.At({ 320, 8 }) == Ink && base.At({ 320, 391 }) == Ink);
  CHECK(base.At({ 316, 215 }).g > 225);
  CHECK(base.At({ 360, 42 }).b > base.At({ 360, 42 }).r);
  CHECK(press(Key::Digit2) && view.layers == 2);
  Draw(canvas, scene, view);
  const auto flying = Require(canvas.ReadPixels());
  CHECK(flying.At({ 181, 129 }) != base.At({ 181, 129 }));
  CHECK(press(Key::Digit3) && view.layers == 3);
  view.time = 3;
  Draw(canvas, scene, view);
  const auto complete = Require(canvas.ReadPixels());
  CHECK(complete.At({ 181, 129 }) != flying.At({ 181, 129 }));
  CHECK(complete.At({ 42, 354 }) != flying.At({ 42, 354 }));
  CHECK(Handle(Event{ 1, EventMouseMoved{ { 640, 400 }, {} } }, size, view));
  CHECK(Handle(Event{ 1, EventScroll{ { 0, 40 }, false } }, size, view));
  CHECK(view.zoom == 2.5f && view.aim == Vector2f{ 1, 1 });
  Draw(canvas, scene, view);
  const auto zoomed = Require(canvas.ReadPixels());
  CHECK(zoomed.At({ 320, 8 }) == Ink && zoomed.At({ 320, 391 }) == Ink);
  CHECK(zoomed.At({ 320, 200 }) != complete.At({ 320, 200 }));
  CHECK(press(Key::Space) && view.paused);
  CHECK(press(Key::R) && !view.paused && view.zoom == 1 && view.time == 0);
  CHECK(!press(Key::Escape));
  CHECK(!PollEvent());
}

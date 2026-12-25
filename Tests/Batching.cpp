#include "../Examples/Renderer/Backend.hpp"
#include "Check.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>

#include <Dune/Renderer.hpp>

namespace {
using namespace dune;

Image Mixed(Renderer &renderer, bool immediate) {
  auto tile = renderer.CreateTexture(Image{ { 8, 8 }, { 200, 80, 10, 180 } });
  CHECK(tile);
  const Sprite prototype{ .texture = *tile };
  const std::array instances{ SpriteInstance{ .position = { 0, 0 } },
                              SpriteInstance{ .position = { 10, 1 }, .scale = { 1.25f, .875f } },
                              SpriteInstance{ .position = { 21, 0 }, .scale = { .875f, 1 } },
                              SpriteInstance{ .position = { 4, 2 }, .tint = Color::Blue } };
  renderer.BeginFrame();
  renderer.Clear(Color::White);
  if (immediate) {
    for (const auto &instance : instances) {
      renderer.DrawInstances(prototype, { &instance, 1 });
      renderer.FlushBatch();
    }
  } else {
    renderer.DrawInstances(prototype, instances);
  }
  const bool grouped = renderer.GetCapabilities().instancing && !immediate;
  CHECK(renderer.Statistics().batches == (grouped ? 3 : 5));

  const std::array points{ Vector2f{ 0, 14 },  Vector2f{ 10, 14 }, Vector2f{ 0, 24 },
                           Vector2f{ 12, 14 }, Vector2f{ 21, 14 }, Vector2f{ 21, 23 } };
  renderer.PushClipPath(
      std::array{ Vector2f{ 0, 12 }, Vector2f{ 30, 12 }, Vector2f{ 30, 21 }, Vector2f{ 0, 21 } });
  if (immediate) {
    renderer.FillTriangles(std::span{ points }.first(3), Color::Blue);
    renderer.FlushBatch();
    renderer.FillTriangles(std::span{ points }.last(3), Color::Blue);
  } else {
    renderer.FillTriangles(points, Color::Blue);
  }
  renderer.PopClip();
  CHECK(renderer.Statistics().batches == (grouped ? 4 : 7));
  CHECK(renderer.EndFrame());
  auto result = renderer.ReadPixels();
  CHECK(result && result->At({ 2, 15 }) == Color::Blue && result->At({ 20, 17 }) == Color::Blue);
  CHECK(result->At({ 20, 15 }) == Color::Blue && result->At({ 0, 21 }) == Color::White);
  CHECK(result->At({ 10, 0 }) == Color::White && result->At({ 10, 1 }) != Color::White);
  return std::move(*result);
}

Image Scene(Renderer &renderer, bool immediate) {
  const auto limit = renderer.GetCapabilities().maxBatchDraws;
  auto target = renderer.CreateRenderTexture({ 240, 32 });
  auto tile = renderer.CreateTexture(Image{ { 8, 8 }, { 224, 120, 32, 113 } });
  CHECK(target && tile && renderer.GenerateMipmaps(*tile));

  renderer.BeginFrame(*target);
  const auto boundary = [&] {
    if (immediate) {
      renderer.FlushBatch();
    }
  };
  renderer.Clear(Color::White);
  boundary();
  Sprite sprite{ .texture = *tile };
  for (unsigned i = 0; i < 30; ++i) {
    sprite.position.x = static_cast<float>(i * 8);
    sprite.tint = i % 2 ? Color::Blue : Color::White;
    sprite.filter = i % 3 ? TextureFilter::Nearest : TextureFilter::Linear;
    renderer.Draw(sprite);
    boundary();
  }
  CHECK(renderer.Statistics().draws == 31);
  CHECK(renderer.Statistics().batches == 1 + (immediate ? 30 : (30 + limit - 1) / limit));

  // Overlaps an earlier member of the last group but misses the most recent draw.
  sprite.position = { 200, 0 };
  sprite.tint = Color::Red;
  renderer.SetBlendMode(BlendMode::Multiply);
  renderer.Draw(sprite);
  boundary();
  CHECK(renderer.Statistics().batches == 2 + (immediate ? 30 : (30 + limit - 1) / limit));
  renderer.SetBlendMode(BlendMode::SourceOver);
  sprite.position = { 15, 8 };
  sprite.scale = { .4f, .4f };
  sprite.filter = TextureFilter::Trilinear;
  renderer.Draw(sprite);
  boundary();
  sprite.position.x += 8;
  renderer.Draw(sprite);
  boundary();

  renderer.PushClip({ 0, 0, 4, 32 });
  renderer.FillRect({ 0, 0, 8, 8 }, Color::Red);
  boundary();
  renderer.PopClip();
  renderer.PushClipPath(std::array{ Vector2f{ 0, 0 }, Vector2f{ 8, 0 }, Vector2f{ 8, 8 } });
  renderer.FillRect({ 0, 0, 8, 8 }, Color::Blue);
  renderer.PopClip();
  renderer.FillTriangle({ 8, 8 }, { 40, 8 }, { 8, 24 }, Color::Red);
  renderer.SetAntialiasing(true);
  for (float x : { 20.f, 28.f, 36.f }) {
    renderer.FillCircle({ x, 20 }, 4, Color::Blue);
    boundary();
  }
  // Release the last application reference before encoding the final batch.
  {
    auto temporary = renderer.CreateTexture(Image{ { 8, 8 }, Color::Red });
    CHECK(temporary);
    for (float x : { 64.f, 72.f }) {
      renderer.Draw(Sprite{ .texture = *temporary, .position = { x, 16 } });
      boundary();
    }
  }
  try {
    renderer.Draw(Sprite{ .texture = target->AsTexture() });
    CHECK(false);
  } catch (const std::invalid_argument &) {
  }
  CHECK(renderer.EndFrame());
  const auto stats = renderer.Statistics();
  CHECK(stats.draws == 42);
  CHECK(stats.batches <= stats.draws);
  CHECK((stats.batches == stats.draws) == (immediate || limit == 1));

  renderer.BeginFrame();
  CHECK(renderer.Statistics().batches == 0);
  renderer.Draw(Sprite{ .texture = target->AsTexture() });
  renderer.FlushBatch();
  renderer.FlushBatch();
  CHECK(renderer.EndFrame());
  CHECK(renderer.Statistics().batches == 1);
  auto image = renderer.ReadPixels();
  CHECK(image && image->At({ 64, 16 }) == Color::Red);
  return std::move(*image);
}
void InFlight(Renderer &renderer) {
  // Cross two Vulkan descriptor pools in one frame, then immediately drop
  // all application references to the input and both offscreen handles.
  // The next submission samples the first target before any host wait.
  auto source = renderer.CreateTexture(Image{ { 1, 1 }, Color::White }).value();
  auto previous = renderer.CreateRenderTexture({ 240, 32 }).value();
  renderer.BeginFrame(previous);
  renderer.Clear(Color::Transparent);
  Sprite point{ source };
  for (unsigned i = 0; i < 1100; ++i) {
    const unsigned row = i / 240;
    point.position = { static_cast<float>(i % 240), static_cast<float>(row) };
    point.tint = i % 2 ? Color::Blue : Color::Green;
    renderer.Draw(point);
    renderer.FlushBatch();
  }
  CHECK(renderer.EndFrame());
  for (unsigned i = 0; i < 4; ++i) {
    auto next = renderer.CreateRenderTexture({ 240, 32 }).value();
    renderer.BeginFrame(next);
    renderer.Draw(Sprite{ previous.AsTexture() });
    CHECK(renderer.EndFrame());
    previous = std::move(next);
  }
  renderer.BeginFrame();
  renderer.Clear(Color::Transparent);
  renderer.Draw(Sprite{ previous.AsTexture() });
  CHECK(renderer.EndFrame());
}
} // namespace

int main(int argc, char **argv) {
  const auto backend = argc > 1 ? examples::Backend(argv[1]).value() : RendererBackend::Software;
  Renderer renderer{ Size2u{ 240, 32 }, backend };
  const auto caps = renderer.GetCapabilities();
  CHECK((caps.maxBatchDraws > 1) == (caps.backend != RendererBackend::Software));
  try {
    renderer.FlushBatch();
    CHECK(false);
  } catch (const std::logic_error &) {
  }
  const auto single = Mixed(renderer, true);
  const auto mixed = Mixed(renderer, false);
  CHECK(std::ranges::equal(single.Pixels(), mixed.Pixels()));
  const auto reference = Scene(renderer, true);
  const auto batched = Scene(renderer, false);
  CHECK(std::ranges::equal(reference.Pixels(), batched.Pixels()));
  InFlight(renderer);
  auto pixels = renderer.ReadPixels();
  CHECK(pixels);
  for (unsigned i = 0; i < 1100; ++i) {
    CHECK(pixels->Pixels()[i] == (i % 2 ? Color::Blue : Color::Green));
  }
  CHECK(pixels->Pixels()[1100] == Color::Transparent);
}

#include "Backend.hpp"

#include <array>
#include <exception>
#include <iostream>
#include <numbers>
#include <string_view>

namespace {
dune::Path Circle(dune::Vector2f center, float radius) {
  dune::Path path{ { center.x + radius, center.y } };
  path.Arc(center, radius, 0, 2 * std::numbers::pi_v<float>, 96);
  return path;
}
} // namespace

// Render a layered eclipse poster without a display. The nearest-neighbor
// stars share one texture. The penumbra is an alpha mask in physical pixels.
int main(int argc, char **argv) try {
  using namespace dune;
  const auto selected = argc > 1 ? examples::Backend(argv[1]) : std::nullopt;
  const auto backend = selected.value_or(RendererBackend::Software);
  const Size2u size{ 768, 512 };
  Renderer canvas{ size, backend, PixelFormat::Rgba8LinearPremultiplied };
  const auto star = canvas.CreateTexture(Image{ { 1, 1 }, Color::White }).value();

  canvas.BeginFrame();
  canvas.Clear(Color::Transparent);
  canvas.FillEllipse({ 384, 256 }, { 174, 174 }, Color::White);
  canvas.EndFrame().value();
  auto mask = canvas.ReadPixels().value().Blurred(24);
  const auto glow = canvas.CreateTexture(mask).value();

  std::optional<Shader> shader;
  if (canvas.GetCapabilities().customShaders) {
    shader = canvas.CreateShader("return float4(color.rgb * uniforms[0].rgb, color.a);").value();
  }
  canvas.BeginFrame();
  canvas.Clear({ 15, 14, 39 });
  canvas.PushAlphaMask(glow);
  canvas.FillRect({ 0, 0, 768, 512 }, RadialGradient{ { 384, 256 }, 240, { 253, 112, 54 }, { 35, 21, 84 } });
  canvas.PopAlphaMask();

  canvas.SetPixelPerfect({ 192, 128 });
  std::array<SpriteInstance, 84> stars{};
  unsigned seed = 207;
  for (auto &point : stars) {
    seed = 1664525u * seed + 1013904223u;
    point.position = { static_cast<float>((seed >> 16) % 192), static_cast<float>((seed >> 8) % 128) };
    point.tint = { 255, 220, 174, static_cast<std::uint8_t>(75 + seed % 170) };
  }
  canvas.DrawInstances(Sprite{ star }, stars);
  canvas.ResetCamera();
  if (canvas.GetCapabilities().multisampling) {
    canvas.SetMultisampling(true).value();
  } else {
    canvas.SetAntialiasing(true);
  }
  canvas.FillEllipse({ 384, 256 }, { 142, 142 }, { Color{ 21, 17, 50 } });
  if (shader) {
    canvas.SetShader(*shader, { Vector4f{ 1, .85f, .7f, 1 } });
  }
  std::array eclipse{ Circle({ 384, 256 }, 144), Circle({ 405, 244 }, 116) };
  canvas.FillPath(eclipse, LinearGradient{ { 300, 138 }, { 445, 389 }, { 255, 245, 198 }, { 235, 78, 78 } });
  canvas.EndFrame().value();
  const auto poster = canvas.ReadPixels().value();
  const int file = selected ? 2 : 1;
  if (argc > file) {
    SaveQoi(poster, argv[file]).value();
  }
  std::cout << canvas.Statistics().draws << " draws in " << canvas.Statistics().batches << " batches\n";
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

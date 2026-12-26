#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <Dune/Core.hpp>
#if DUNE_GUI
#include <Dune/GUI.hpp>
#endif

#if DUNE_RENDERER
#include "../Examples/Renderer/Backend.hpp"
#endif
#if DUNE_AUDIO
#include <Dune/Audio.hpp>
#endif

namespace {
template <class Work> void Measure(std::string_view name, std::size_t workingBytes, Work work) {
  // Warm up outside the timed section and consume every result.
  double checksum = work();
  std::array<double, 21> timings{};
  for (auto &time : timings) {
    dune::Stopwatch stopwatch;
    checksum += work();
    time = stopwatch.Elapsed().count() * 1e6;
  }
  std::sort(timings.begin(), timings.end());
  std::cout << name << "   median " << timings[10] << " us   p95 " << timings[19] << " us   data "
            << workingBytes << " B   checksum " << checksum << '\n';
}
} // namespace

int main(int argc, char **argv) try {
  using namespace dune;
#if DUNE_RENDERER
  if (argc > 1 && examples::Backend(argv[1])) {
    Renderer renderer{ Size2u{ 512, 512 }, *examples::Backend(argv[1]) };
    auto tile = renderer.CreateTexture(Image{ { 8, 8 }, { 100, 30, 50, 180 } });
    if (!tile) {
      throw std::runtime_error(tile.error().Message());
    }
    Sprite sprite{ .texture = *tile };
    for (bool immediate : { true, false }) {
      Measure(immediate ? "Sprites, single" : "Sprites, automatic", (2 * 512 * 512 + 8 * 8) * sizeof(Color),
              [&] {
                renderer.BeginFrame();
                renderer.Clear(Color::White);
                for (unsigned y = 0; y < 512; y += 8) {
                  for (unsigned x = 0; x < 512; x += 8) {
                    sprite.position = { static_cast<float>(x), static_cast<float>(y) };
                    renderer.Draw(sprite);
                    if (immediate) {
                      renderer.FlushBatch();
                    }
                  }
                }
                if (auto result = renderer.EndFrame(); !result) {
                  throw std::runtime_error(result.error().Message());
                }
                const auto image = renderer.ReadPixels();
                if (!image) {
                  throw std::runtime_error(image.error().Message());
                }
                return image->At({ 511, 511 }).ToRGBA();
              });
      std::cout << renderer.Statistics().batches << " dispatches per frame\n";
    }
    for (bool overlapping : { false, true }) {
      std::vector<SpriteInstance> instances;
      for (unsigned y = 0; y < 500; y += 10) {
        for (unsigned x = 0; x < 500; x += 10) {
          const float width = 7.f + ((x + y) / 10) % 4;
          const float offset = overlapping && (x / 10) % 2 ? 3.f : 0.f;
          instances.push_back(
              { .position = { x - offset, static_cast<float>(y) }, .scale = { width / 8, 1 } });
        }
      }
      for (bool single : { true, false }) {
        const auto label = overlapping ? (single ? "Overlapping single" : "Overlapping grouped")
                                       : (single ? "Mixed single" : "Mixed grouped");
        Measure(label, (2 * 512 * 512 + 8 * 8) * sizeof(Color) + instances.size() * sizeof(SpriteInstance),
                [&] {
                  renderer.BeginFrame();
                  renderer.Clear(Color::White);
                  if (single) {
                    for (const auto &instance : instances) {
                      renderer.DrawInstances(sprite, { &instance, 1 });
                      renderer.FlushBatch();
                    }
                  } else {
                    renderer.DrawInstances(sprite, instances);
                  }
                  if (auto result = renderer.EndFrame(); !result) {
                    throw std::runtime_error(result.error().Message());
                  }
                  auto pixels = renderer.ReadPixels();
                  if (!pixels) {
                    throw std::runtime_error(pixels.error().Message());
                  }
                  std::uint64_t total{};
                  for (auto pixel : pixels->Pixels()) {
                    total += pixel.ToRGBA();
                  }
                  return total;
                });
        std::cout << renderer.Statistics().batches << " dispatches per frame\n";
      }
    }
    return 0;
  }
#else
  (void)argc;
  (void)argv;
#endif
#if DUNE_GUI
  GUIContext ui;
  std::vector<std::string_view> rows(100000, "Material");
  std::size_t selected = 123;
  float offset = 3400;
  for (bool visibleOnly : { false, true }) {
    Measure(visibleOnly ? "GUI labels, visible range" : "GUI labels, submit all",
            rows.size() * sizeof(std::string_view), [&] {
              ui.BeginFrame({ .size = { 640, 480 } });
              auto range =
                  visibleOnly ? VisibleGUIRows(rows.size(), 28, offset, 480) : GUIRange{ 0, rows.size() };
              for (auto i = range.first; i < range.end; ++i) {
                ui.Label(rows[i], { .bounds = Rectf{ 0, 28.f * i - offset, 640, 28 } });
              }
              auto frame = ui.EndFrame();
              return frame.draws.size() + frame.elements.size();
            });
  }
  Measure("GUI list, 100,000 rows", rows.size() * sizeof(std::string_view), [&] {
    ui.BeginFrame({ .size = { 640, 480 } });
    ui.ListBox("List", ui.Available(), rows, selected, offset);
    auto frame = ui.EndFrame();
    return frame.draws.size() + frame.elements.size();
  });
#endif
  std::vector<Vector2f> positions(65536, { 1, 2 });
  const auto transform = Transform2D::Rotation(0.01f);
  Measure("65,536 points", positions.size() * sizeof(Vector2f), [&] {
    double sum = 0;
    for (auto &point : positions) {
      point = transform.TransformPoint(point);
      sum += point.x;
    }
    return sum;
  });
#if DUNE_RENDERER
  Renderer canvas{ Size2u{ 640, 480 } };
  Measure("CPU frame, 100 circles", 640 * 480 * sizeof(Color), [&] {
    canvas.BeginFrame();
    canvas.Clear(Color::Black);
    for (unsigned i = 0; i < 100; ++i) {
      const auto row = i / 10;
      canvas.FillCircle({ (i % 10) * 64.f + 32, row * 48.f + 24 }, 20, Color::White);
    }
    if (auto result = canvas.EndFrame(); !result) {
      throw std::runtime_error(result.error().Message());
    }
    return canvas.Statistics().candidatePixels;
  });
  const std::array route{ Vector2f{ 10, 10 }, Vector2f{ 310, 170 }, Vector2f{ 630, 10 } };
  constexpr std::array pattern{ 6.f, 4.f };
  Measure("CPU frame, dashed stroke", 640 * 480 * sizeof(Color), [&] {
    canvas.BeginFrame();
    canvas.Clear(Color::Black);
    canvas.Stroke(route, { .width = 3, .cap = StrokeCap::Round, .dashes = pattern }, Color::White);
    if (auto result = canvas.EndFrame(); !result) {
      throw std::runtime_error(result.error().Message());
    }
    return canvas.Statistics().candidatePixels;
  });
#endif
#if DUNE_AUDIO
  AudioMixer mixer;
  auto &bus = mixer.CreateBus();
  std::array<StereoFrame, 4096> output{};
  AudioBuffer samples{ 48000, std::vector<StereoFrame>(output.size(), { 0.01f, 0.01f }) };
  for (int i = 0; i < 16; ++i) {
    auto &sound = bus.AddSound(samples);
    sound.SetLoop(LoopRegion{ 0, output.size() });
    sound.Play();
  }
  Measure("16 voices, 4096 frames", sizeof(output) * 2, [&] {
    mixer.Render(output);
    return output.back().left;
  });
  for (const auto mode : { ResamplingMode::Linear, ResamplingMode::WindowedSinc }) {
    AudioMixer converted(44100);
    auto &source = converted.CreateBus().AddSound(samples);
    source.SetLoop(LoopRegion{ 0, output.size() });
    source.SetResampling(mode);
    source.Play();
    Measure(mode == ResamplingMode::Linear ? "48 to 44.1 kHz linear" : "48 to 44.1 kHz windowed sinc",
            2 * sizeof(output), [&] {
              converted.Render(output);
              return output.back().right;
            });
  }
#endif
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

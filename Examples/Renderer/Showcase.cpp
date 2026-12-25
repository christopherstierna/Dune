#include "Backend.hpp"
#include "Showcase/Scene.hpp"

#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include <Dune/Core/Time.hpp>
#include <Dune/Window.hpp>

namespace showcase {
void Run(RendererBackend backend, bool once) {
  Window window{ "Dune | The Crossing", 960, 540 };
  Renderer canvas{ window, backend };
  const Scene scene{ canvas };
  std::cout
      << "Mouse to look, wheel to zoom, click or Space to pause, 1-3 for layers, R to reset, Esc to exit.\n";
  View view;
  FrameTimer timer{ 60 };
  Stopwatch report;
  unsigned frames = 0;
  for (;;) {
    const auto pixels = window.FramebufferSize();
    const bool drawable = pixels.x && pixels.y;
    if (drawable) {
      Draw(canvas, scene, view);
      if (once) {
        return;
      }
      ++frames;
      if (report.Elapsed().count() >= 1) {
        const auto fps = static_cast<unsigned>(frames / report.Restart().count() + .5);
        const auto stats = canvas.Statistics();
        const auto name = examples::BackendName(canvas.GetCapabilities().backend);
        Require(window.SetTitle(std::string{ "The Crossing   |   " } + name + "   |   " +
                                std::to_string(fps) + " fps   |   " + std::to_string(stats.draws) +
                                " draws   |   1-3 layers, click to pause"));
        frames = 0;
      }
    }
    const bool idle = !drawable || view.paused || view.layers == 1;
    auto event = idle ? WaitEvent() : PollEvent();
    for (unsigned count = 0; event && count < 64; ++count) {
      if (!Handle(event, window.Size(), view)) {
        return;
      }
      if (count < 63) {
        event = PollEvent();
      }
    }
    const auto dt = timer.Tick();
    if (!idle && !view.paused) {
      view.time += static_cast<float>(std::min(dt.count(), .1));
    }
  }
}
} // namespace showcase

int main(int argc, char **argv) try {
  using namespace showcase;
  std::optional<RendererBackend> requested;
  bool once = false;
  std::filesystem::path output;
  for (int i = 1; i < argc; ++i) {
    const std::string_view flag{ argv[i] };
    if (auto selected = examples::Backend(flag); selected && !requested) {
      requested = selected;
    } else if (flag == "--once") {
      once = true;
    } else if (flag == "--save" && output.empty() && i + 1 < argc) {
      output = argv[++i];
      if (output.extension() != ".qoi" && output.extension() != ".png") {
        std::cerr << "Choose .qoi or .png with an available PNG writer.\n";
        return 2;
      }
    } else {
      std::cerr << "Usage: DuneRendererShowcase [" << examples::backendOptions
                << "] [--once | --save frame.qoi]\n";
      return 2;
    }
  }
  if (once && !output.empty()) {
    std::cerr << "Choose --once or --save.\n";
    return 2;
  }
  if (output.empty()) {
    // Keep interactive debug builds responsive on Apple GPUs. Headless
    // captures always default to the portable software reference.
#ifdef __APPLE__
    constexpr auto interactive = RendererBackend::Metal;
#else
    constexpr auto interactive = RendererBackend::Software;
#endif
    Run(requested.value_or(interactive), once);
  } else {
    Renderer canvas{ Frame, requested.value_or(RendererBackend::Software) };
    const Scene scene{ canvas };
    Draw(canvas, scene, {});
    const auto image = Require(canvas.ReadPixels());
    Require(output.extension() == ".png" ? SavePng(image, output) : SaveQoi(image, output));
    std::cout << "Saved " << output << " (" << canvas.Statistics().draws << " final draws)\n";
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

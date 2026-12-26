#include "../Renderer/Backend.hpp"
#include "Showcase/Studio.hpp"

namespace {
using namespace studio;
struct Options {
  std::filesystem::path image, workspace;
  RendererBackend backend = RendererBackend::Auto;
  bool once{}, gallery{}, buttons{}, reset{}, dark{};
};
Options Parse(int argc, char **argv) {
  Options options;
  for (int i = 1; i < argc; ++i) {
    const std::string_view flag = argv[i];
    if (flag == "--once") {
      options.once = true;
    } else if (flag == "--dark") {
      options.dark = true;
    } else if (flag == "--gallery") {
      options.gallery = true;
    } else if (flag == "--buttons") {
      options.buttons = true;
    } else if (flag == "--reset") {
      options.reset = true;
    } else if (auto backend = examples::Backend(flag)) {
      options.backend = *backend;
    } else if (flag == "--offscreen" && i + 1 < argc) {
      options.image = argv[++i];
    } else if (flag == "--workspace" && i + 1 < argc) {
      options.workspace = argv[++i];
    } else {
      throw std::invalid_argument("Expected --once, --dark, --reset, --gallery, --buttons, --offscreen FILE, "
                                  "--workspace FILE or " +
                                  std::string(examples::backendOptions));
    }
  }
  return options;
}
constexpr Size2u Initial{ 1260, 790 };

int Run(const Options &options) {
  Studio studio;
  GUIContext ui;
  std::optional<Window> window;
  if (options.image.empty()) {
    window.emplace("Dune Studio", Initial.x, Initial.y);
    if (window->Capabilities().sizeLimits) {
      (void)window->SetSizeLimits({ 760, 480 });
    }
  }
  if (!options.workspace.empty()) {
    studio.path = options.workspace;
  } else if (window && !options.once) {
    auto folder = ApplicationDirectory(ApplicationFolder::State, "DuneStudio");
    if (folder) {
      studio.path = *folder / "Workspace.dune";
    } else {
      std::cerr << folder.error().Message() << '\n';
    }
  }
  if (!options.reset) {
    studio.Load({ Initial.x, Initial.y });
  }
  if (options.buttons) {
    studio.ShowButtons();
  } else if (options.gallery) {
    studio.Select(Controls);
  }
  if (options.dark) {
    studio.theme.mode = GUIThemeMode::Dark;
    studio.mode = 2;
  }
  Renderer renderer =
      window ? Renderer{ *window, options.backend }
             : Renderer{ Initial, options.backend == RendererBackend::Auto ? RendererBackend::Software
                                                                           : options.backend };
  std::optional<GUIAccessibility> bridge;
  if (window) {
    auto result = GUIAccessibility::Create(*window);
    if (result) {
      bridge.emplace(std::move(*result));
    } else {
      std::cerr << result.error().Message() << '\n';
    }
  }
  std::vector<Event> events;
  bool running = true;
  unsigned preflight = 0;
  while (running) {
    auto size = window ? window->Size() : Initial;
    auto pixels = window ? window->FramebufferSize() : Initial;
    if (size.x && size.y && pixels.x && pixels.y) {
      studio.Prepare(renderer);
      Size2f logical{ static_cast<float>(size.x), static_cast<float>(size.y) };
      if (window) {
        if (bridge) {
          bridge->Dispatch(ui);
        }
        ui.BeginFrame(*window, events, nullptr, &studio.theme);
      } else {
        auto theme = studio.theme;
        theme.reducedMotion = true;
        ui.BeginFrame({ .size = logical, .text = &renderer.GUIText() }, &theme);
      }
      auto background = ui.Style().background;
      studio.Submit(ui, logical);
      auto frame = ui.EndFrame();
      studio.Complete(frame);
      if (!window && studio.refresh && preflight++ < 3) {
        continue;
      }
      if (bridge) {
        auto status = bridge->Publish(frame);
        if (!status) {
          std::cerr << status.error().Message() << '\n';
          bridge.reset();
        }
      }
      renderer.BeginFrame();
      renderer.Clear(background);
      auto drawn = renderer.DrawGUI(frame);
      auto submitted = renderer.EndFrame();
      if (!drawn) {
        throw std::runtime_error(drawn.error().Message());
      }
      if (!submitted) {
        throw std::runtime_error(submitted.error().Message());
      }
      if (!window) {
        auto image = renderer.ReadPixels().value();
        auto saved = options.image.extension() == ".qoi" ? SaveQoi(image, options.image)
                                                         : SavePng(image, options.image);
        if (!saved) {
          throw std::runtime_error(saved.error().Message());
        }
        std::cout << studio.elements << " accessible elements, " << studio.draws << " drawing commands\n";
        break;
      }
      if (options.once) {
        break;
      }
      if (studio.refresh) {
        window->RequestRedraw();
      }
    }
    events.clear();
    auto waitForInput = [&] {
#if defined(__linux__)
      // Service the private AT-SPI context without redrawing an idle workspace.
      if (bridge) {
        return WaitEventFor(Seconds{ .05 });
      }
#endif
      return WaitEventUntil(Clock::time_point::max());
    };
    auto wait = waitForInput();
    while (wait.status == WaitStatus::Timeout && (!bridge || !bridge->Dispatch(ui))) {
      wait = waitForInput();
    }
    if (wait.status == WaitStatus::Closed) {
      break;
    }
    for (auto event = std::move(wait.event); event; event = PollEvent()) {
      if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
        running = false;
        break;
      }
      events.push_back(std::move(event));
    }
  }
  studio.Save();
  return 0;
}
} // namespace
int main(int argc, char **argv) try { return Run(Parse(argc, argv)); } catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

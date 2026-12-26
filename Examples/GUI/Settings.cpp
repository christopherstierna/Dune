#include <iostream>

#include <Dune/GUI.hpp>
#include <Dune/Renderer.hpp>

int main(int argc, char **argv) try {
  using namespace dune;
  Window window{ "Dune settings", 520, 256 };
  if (window.Capabilities().sizeLimits) {
    (void)window.SetSizeLimits({ 360, 256 });
  }
  Renderer renderer{ window };
  GUIContext ui;
  bool grid = true, shadows = true;
  float zoom = 1;
  std::vector<Event> events;
  do {
    ui.BeginFrame(window, events);
    auto background = ui.Style().background;
    auto panel = AnchorGUI(ui.Available(), {}, GUIAlign::Stretch, GUIAlign::Stretch, { 12, 12 });
    ui.BeginPanel("Settings", panel);
    ui.Label("Canvas settings", { .style = { .fontSize = 18 } });
    ui.BeginGrid("Display", 2, 32, 148);
    ui.Checkbox("Show grid", grid);
    ui.Switch("Show shadows", shadows);
    ui.EndGroup();
    ui.Slider("Zoom", zoom, .25f, 4);
    ui.Progress("Magnification", zoom / 4);
    ui.Separator();
    if (ui.Button("Reset zoom", { .primary = true })) {
      zoom = 1;
      window.RequestRedraw();
    }
    ui.EndGroup();
    auto frame = ui.EndFrame();
    renderer.BeginFrame();
    renderer.Clear(background);
    if (auto drawn = renderer.DrawGUI(ui); !drawn) {
      std::cerr << drawn.error().Message() << '\n';
      return 1;
    }
    if (!renderer.EndFrame() || frame.error) {
      return 1;
    }
    if (argc > 1 && std::string_view(argv[1]) == "--once") {
      break;
    }
    events.clear();
    for (auto event = WaitEvent(); event; event = PollEvent()) {
      if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
        return 0;
      }
      events.push_back(std::move(event));
    }
  } while (!events.empty());
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

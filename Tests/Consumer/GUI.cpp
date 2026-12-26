#include <Dune/Dune.hpp>

#if !defined(DUNE_GUI) || (defined(DUNE_RENDERER) != defined(EXPECT_RENDERER)) ||                            \
    (defined(DUNE_RENDERER_GUI) != defined(EXPECT_RENDERER))
#error Unexpected GUI component dependencies
#endif

int main() {
  using namespace dune;
  GUIContext ui;
  ui.BeginFrame({ .size = { 128, 64 } });
  ui.Separator();
  auto frame = ui.EndFrame();
  constexpr GUIId panels[]{ 1, 2 };
  auto space = ResetGUIWorkspace(panels);
  if (!space || !SaveGUIWorkspace(*space) || frame.draws.empty()) {
    return 1;
  }
#ifdef EXPECT_RENDERER
  Renderer renderer{ Size2u{ 128, 64 } };
  renderer.BeginFrame();
  if (!renderer.DrawGUI(frame) || !renderer.EndFrame()) {
    return 1;
  }
#endif
  // Link every button entry point even on a GUI-only installation with no text renderer.
  constexpr std::string_view labels[]{ "First", "Second" };
  bool enabled = false;
  std::size_t selected = 0;
  ui.BeginFrame({ .size = { 256, 240 } });
  ui.Button("Save", { .variant = GUIButtonStyle::Primary });
  ui.IconButton("Add", 1, { .size = GUIButtonSize::Small });
  ui.ToggleButton("Grid", enabled);
  const auto split = ui.SplitButton("Export", labels);
  ui.SegmentedControl("Mode", labels, selected);
  const auto action = ui.ButtonGroup("Actions", labels);
  if (ui.EndFrame().error || enabled || selected || split.activated || split.choice || action) {
    return 1;
  }
  return 0;
}

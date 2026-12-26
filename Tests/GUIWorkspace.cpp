#include "GUIReplay.hpp"

#include <random>

using namespace replay;
namespace {
void Persistence() {
  constexpr GUIId panels[]{ 10, 20, 30, 40 };
  auto space = ResetGUIWorkspace(panels).value();
  CHECK(DockGUIPanel(space, 30, 10, GUIDockSide::Left));
  CHECK(DockGUIPanel(space, 20, 30, GUIDockSide::Center, 0));
  CHECK(space.nodes.size() == 3 && space.nodes[1].tabs == std::vector<GUIId>{ 20, 30 });
  CHECK(FloatGUIPanel(space, 20, { 600, 220, 350, 150 }));
  CHECK(space.floating.front().panel == 20);
  auto saved = SaveGUIWorkspace(space).value();
  CHECK(!DockGUIPanel(space, 30, 90));
  CHECK(SaveGUIWorkspace(space) == saved);
  constexpr GUIId remaining[]{ 10, 20, 40, 50 };
  auto restored = RestoreGUIWorkspace(saved, remaining, { 260, 140 }).value();
  CHECK(restored.floating.front().bounds == Rectf{ 0, 0, 260, 140 });
  CHECK(restored.nodes.size() == 1 && restored.nodes.front().tabs == std::vector<GUIId>{ 10, 40, 50 });
  CHECK(DockGUIPanel(restored, 20, 40, GUIDockSide::Bottom));
  CHECK(restored.floating.empty() && restored.nodes.size() == 3);
  auto snapshot = SaveGUIWorkspace(restored).value();
  CHECK(SaveGUIWorkspace(RestoreGUIWorkspace(snapshot, remaining, { 260, 140 }).value()) == snapshot);
  for (auto invalid :
       { "", "DUNE-GUI 1 1 0 T 0 0", "DUNE-GUI 1 1 0 T 2 1 1 1", "DUNE-GUI 1 3 0 H .5 0 2 T 1 2 2 T 1 3 3",
         "DUNE-GUI 1 3 0 H .5 1 1 T 1 2 2 T 1 3 3", "DUNE-GUI 1 2 0 T 1 1 1 T 1 2 2",
         "DUNE-GUI 1 1 0 T 1 3 4", "DUNE-GUI 1 1 0 H nan 1 2", "DUNE-GUI 1 65535 0",
         "DUNE-GUI 1 0 1 F 2 0 0 -12 800", "DUNE-GUI 1 0 0 trailing" }) {
    CHECK(!RestoreGUIWorkspace(invalid, remaining, { 180, 160 }));
  }
  CHECK(RestoreGUIWorkspace(std::string(65537, 'x'), panels, { 120, 120 }).error().Code() ==
        ErrorCode::LimitExceeded);
  space.nodes.front().second = 0;
  CHECK(!SaveGUIWorkspace(space));
  std::mt19937 random(16);
  auto sample = ResetGUIWorkspace(panels).value();
  for (unsigned i = 0; i < 1000; ++i) {
    const auto key = panels[random() % 4];
    auto original = SaveGUIWorkspace(sample).value();
    if (random() % 7 == 0) {
      CHECK(FloatGUIPanel(sample, key, { 30, 30, 200, 200 }));
    } else if (!DockGUIPanel(sample, key, panels[random() % 4], static_cast<GUIDockSide>(random() % 5),
                             random() % 4)) {
      CHECK(SaveGUIWorkspace(sample) == original);
    }
    auto encoded = SaveGUIWorkspace(sample).value();
    sample = RestoreGUIWorkspace(encoded, panels, { 600, 402 }).value();
    CHECK(SaveGUIWorkspace(sample));
  }
}
void Docking() {
  GUIContext ui;
  constexpr GUIId keys[]{ 11, 12, 13 };
  const GUIPanel panels[] = { { 11, "Canvas" }, { 12, "Inspector" }, { 13, "Files" } };
  auto space = ResetGUIWorkspace(keys).value();
  auto submit = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    auto placements = ui.DockSpace("Work", { 0, 0, 600, 400 }, space, panels).value();
    for (auto panel : placements) {
      ui.BeginDockPanel(panel);
      ui.Button("Same");
      ui.EndGroup();
    }
    return ui.EndFrame();
  };
  auto tabs = submit({});
  CHECK(ui.Perform(Find(tabs, "Canvas").id, GUIAction::Focus));
  auto files = submit({ Down(Key::Right), Down(Key::Right) });
  CHECK(space.nodes.front().active == 13 && Find(files, "Files").focused);
  CHECK(Find(files, "Files").selected && !Find(files, "Canvas").selected);
  auto canvas = submit({ Down(Key::Right) });
  CHECK(space.nodes.front().active == 11 && Find(canvas, "Canvas").focused);
  CHECK(Find(canvas, "Canvas").selected && !Find(canvas, "Files").selected);
  CHECK(std::ranges::count(canvas.elements, true, &GUIElement::selected) == 1);
  submit({ Press(260, 12) });
  auto preview = submit({ Move(20, 160) });
  CHECK(preview.draws.back().layer > 1000);
  submit({ Release(20, 160) });
  CHECK(space.nodes.size() == 3 && space.nodes[1].active == 12);
  submit({});
  submit({ Press(150, 10) });
  submit({ Release(172, 170) });
  CHECK(space.nodes.size() == 1 && space.floating.size() == 1);
  auto floated = submit({});
  auto inspector = Find(floated, "Inspector").bounds;
  submit({ Press(inspector.x + 8, inspector.y + 4) });
  submit({ Release(480, 13) });
  CHECK(space.floating.empty() && space.nodes.size() == 1 && space.nodes.front().active == 12);
  submit({});
  submit({ Press(500, 12) });
  submit({ Release(5, 12) });
  CHECK(space.nodes.front().tabs.front() == 12);
  submit({});
  submit({ Press(100, 12) });
  submit({ Release(575, 250) });
  CHECK(space.nodes.size() == 3);
  auto divider = Find(submit({}), "Dock divider").bounds;
  submit({ Press(divider.x + 2, 130) });
  submit({ Release(425, 130) });
  CHECK(space.nodes.front().ratio > .68f);

  space = ResetGUIWorkspace({}).value();
  CHECK(FloatGUIPanel(space, 11, { 20, 45, 205, 132 }));
  CHECK(FloatGUIPanel(space, 12, { 130, 50, 180, 130 }));
  submit({});
  submit({ Press(55, 60), Release(55, 60) });
  CHECK(space.floating.back().panel == 11);
  submit({});
  auto resized = submit({ Press(218, 172), Move(258, 182), Release(258, 182) });
  CHECK(space.floating.back().bounds == Rectf{ 20, 45, 245, 142 });
  CHECK(Find(resized, "Canvas").bounds.width == 245);
  const auto grip = std::ranges::find_if(resized.elements, [](const auto &element) {
    return element.name == "Resize" && element.bounds == Rectf{ 250, 172, 15, 15 };
  });
  CHECK(grip != resized.elements.end());
  auto center = submit({ Press(90, 60), Move(300, 204) });
  CHECK(center.draws.back().layer > 1000);
  submit({ Release(300, 204) });
  CHECK(space.nodes.size() == 1 && space.nodes.front().active == 11 && space.floating.size() == 1);
  submit({});
  submit({ Press(150, 61), Release(290, 12) });
  CHECK(space.nodes.front().active == 12 && space.floating.empty());
}
} // namespace
int main() {
  Persistence();
  Docking();
}

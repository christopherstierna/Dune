#include "GUIReplay.hpp"

using namespace replay;
int main() {
  GUIContext ui;
  GUIViewport view;
  constexpr GUIPin outputs[] = { { 10, 5, "Color" } };
  constexpr GUIPin inputs[] = { { 20, 5, "Tint" }, { 21, 7, "Amount" } };
  GUINode nodes[] = { { 1, "Source", { 30, 40 }, 130, {}, outputs },
                      { 2, "Result", { 310, 60 }, 145, inputs } };
  CHECK(nodes[0].Bounds() == Rectf{ 30, 40, 130, 67 });
  CHECK(nodes[1].Bounds().height > nodes[0].Bounds().height);
  std::vector<GUILink> links;
  std::vector<GUIId> selected;
  Rectf canvas{ 35, 42, 570, 390 };
  GUIFrame frame;
  auto run = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    auto edit = ui.NodeEditor("Map", canvas, view, nodes, links, selected);
    frame = ui.EndFrame();
    CHECK(!frame.error);
    return edit;
  };
  auto gesture = [&](Point2f a, Point2f b) {
    run({ Press(a.x, a.y) });
    run({ Move(b.x, b.y) });
    return run({ Release(b.x, b.y) });
  };
  auto pin = [&](int node, bool output, unsigned index = 0) {
    return view.ToClient(canvas, GUIPinPosition(nodes[node], output, index));
  };
  run({});
  auto proposed = gesture(pin(0, true), pin(1, false));
  CHECK(proposed.connect == GUILink{ 10, 20 } && links.empty() && !proposed.rejected);
  CHECK(gesture(pin(0, true), pin(1, false, 1)).rejected);
  links.push_back(*proposed.connect);
  CHECK(gesture(pin(0, true), pin(1, false)).rejected);
  auto midpoint = (pin(0, true) + pin(1, false)) * .5f;
  auto remove = gesture(midpoint, midpoint);
  CHECK(remove.disconnect == links[0] && links.size() == 1);
  auto box = gesture({ 42, 48 }, { 540, 234 });
  CHECK(box.selection == std::vector<GUIId>{ 1, 2 });
  selected = *box.selection;
  run({});
  const auto palette = ResolveGUITheme({});
  for (auto name : { "Source", "Result" }) {
    const auto &node = Find(frame, name);
    CHECK(node.selected);
    CHECK(std::ranges::any_of(frame.draws, [&](const GUIDraw &draw) {
      return draw.bounds == node.bounds && draw.color == palette.focused && draw.radius == palette.radius;
    }));
  }
  auto old = nodes[0].position;
  auto move = gesture({ 85, 93 }, { 105, 113 });
  CHECK(move.moves.size() == 2 && nodes[0].position == old);
  CHECK(move.moves[0].position == old + Vector2f{ 20, 20 });
  for (auto &change : move.moves) {
    nodes[change.id - 1].position = change.position;
  }
  CHECK(run({ Down(Key::Delete) }).remove == selected);
  auto nudge = run({ Down(Key::Right), Down(Key::Up), Down(Key::Right) });
  CHECK(nudge.moves.size() == selected.size());
  for (const auto &change : nudge.moves) {
    CHECK(change.position == nodes[change.id - 1].position + Vector2f{ 2, -1 });
  }
  CHECK(run({ Down(Key::Left), Down(Key::Right) }).moves.empty());
  for (auto &node : nodes) {
    node.position -= Vector2f{ 20, 20 };
  }
  CHECK(nodes[0].position == old);
  Point2f origin{ 235, 142 };
  auto anchor = view.ToGraph(canvas, origin);
  run({ Move(origin.x, origin.y), { WindowKey, EventScroll{ { 0, 1 }, false } } });
  CHECK(view.zoom > 1 && Distance(view.ToClient(canvas, anchor), origin) < .001f);
  auto start = view.pan;
  run({ { WindowKey, EventMouseButton{ MouseButton::Middle, true, { 260, 280 } } } });
  run({ Move(281, 292) });
  run({ { WindowKey, EventMouseButton{ MouseButton::Middle, false, { 281, 292 } } } });
  CHECK(Distance(view.pan, start + Vector2f{ 21, 12 }) < .001f);
  canvas.x += 14;
  canvas.y -= 16;
  run({});
  auto curve = std::ranges::find(frame.draws, GUIDrawKind::Bezier, &GUIDraw::kind);
  CHECK(curve != frame.draws.end() && curve->points[0] == pin(0, true) && curve->points[3] == pin(1, false));
  links.clear();
  CHECK(gesture(pin(1, false), pin(0, true)).connect == GUILink{ 10, 20 });
  CHECK(ui.Perform(Find(frame, "Color").id, GUIAction::Activate));
  run({});
  CHECK(Find(frame, "Color").selected);
  run({ Down(Key::Escape) });
  CHECK(!Find(frame, "Color").selected && frame.consumed[0]);
  CHECK(ui.Perform(Find(frame, "Color").id, GUIAction::Activate));
  run({});
  CHECK(ui.Perform(Find(frame, "Tint").id, GUIAction::Activate));
  CHECK(run({}).connect == GUILink{ 10, 20 });
  Invalid([&] { (void)GUIPinPosition(nodes[0], false, 88); });
  selected = { 1, 1 };
  Invalid([&] { run({}); });
  ui.Cancel();
  selected.clear();
  links = { { 10, 20 }, { 10, 20 } };
  Invalid([&] { run({}); });
  ui.Cancel();
  links.clear();
  links.push_back({ 99, 10 });
  Invalid([&] { run({}); });
  ui.Cancel();
}

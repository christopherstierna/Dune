#include "../Examples/GUI/Showcase/Studio.hpp"
#include "GUIReplay.hpp"

#include <random>
#include <unordered_set>

using namespace studio;
using namespace replay;

namespace {
// Optional longer replay. Keep the system clipboard, desktop and workspace files untouched.
void Stress(unsigned seed, unsigned steps) {
  std::mt19937 random(seed);
  auto choose = [&](unsigned count) { return random() % count; };
  Studio studio;
  GUIContext ui;
  GUIFrame frame;
  std::string clipboard = "Helloこんにちは";
  Size2f size{ 1260, 790 };
  int frames = 0;
  bool leftHeld = false;
  std::cout << "Studio seed " << seed << std::endl;
  auto submit = [&](std::initializer_list<Event> events) {
    for (const auto &event : events) {
      if (auto *button = event.GetIf<EventMouseButton>(); button && button->button == MouseButton::Left) {
        leftHeld = button->pressed;
      } else if (auto *focus = event.GetIf<EventFocus>(); focus && !focus->focused) {
        leftHeld = false;
      }
    }
    auto input = Frame(events, frames * 10, size);
    input.clipboard = &clipboard;
    input.scale = 1 + .25f * choose(5);
    ui.BeginFrame(input, &studio.theme);
    studio.Submit(ui, size);
    frame = ui.EndFrame();
    studio.Complete(frame);
    CHECK(!frame.error && SaveGUIWorkspace(studio.space));
    CHECK(!frame.capture || leftHeld);
    auto inside = [&](Rectf r) {
      return !r.Empty() && r.x >= 0 && r.y >= 0 && r.x + r.width <= size.x + .01f &&
             r.y + r.height <= size.y + .01f;
    };
    std::unordered_set<GUIId> ids;
    for (auto &item : frame.elements) {
      CHECK(inside(item.bounds) && (!item.id || ids.insert(item.id).second));
      CHECK(item.role != GUIRole::Password || item.value.empty());
      CHECK(!item.pressed || leftHeld);
    }
    CHECK(std::ranges::is_sorted(frame.draws, {}, &GUIDraw::layer));
    for (auto &draw : frame.draws) {
      CHECK(inside(draw.clip));
    }
    ++frames;
  };
  submit({});
  for (unsigned i = 0; i < steps; ++i) {
    if (i % 53 == 0) {
      size = { 760.f + choose(780), 480.f + choose(480) };
      studio.Select(std::array{ Canvas, Notes, Controls, Data }[choose(4)]);
      studio.Select(std::array{ Inspector, Theme, Diagnostics }[choose(3)]);
      submit({});
    }
    if (i % 307 == 306) {
      studio.Reset();
      submit({});
    }
    auto x = static_cast<float>(choose(static_cast<unsigned>(size.x)));
    auto y = static_cast<float>(choose(static_cast<unsigned>(size.y)));
    Point2f point{ x, y };
    GUIId target{};
    if (!frame.elements.empty() && choose(5)) {
      auto &item = frame.elements[choose(static_cast<unsigned>(frame.elements.size()))];
      auto r = item.bounds;
      point = { r.x + r.width * .5f, r.y + r.height * .5f };
      target = item.id;
    }
    switch (choose(15)) {
    case 0:
      submit({ Down(Key::Escape) });
      break;
    case 1:
      submit({ Down(Key::Tab), Down(Key::Enter) });
      break;
    case 2:
      submit({ Down(Key::Tab, Modifier::Shift), Down(Key::Space) });
      break;
    case 3:
      submit({ Move(point.x, point.y),
               { WindowKey, EventScroll{ { 0, (static_cast<int>(choose(41)) - 20) * 20.f }, true } } });
      break;
    case 4:
      submit({ { WindowKey, EventMouseButton{ MouseButton::Right, true, point } } });
      break;
    case 5:
      submit(
          { Down(std::array{ Key::Up, Key::Down, Key::Home, Key::End, Key::Left, Key::Right }[choose(6)]) });
      break;
    case 6:
    case 7:
    case 8:
      submit({ Press(point.x, point.y) });
      submit({ Move(x, y) });
      submit({ Release(x, y) });
      break;
    case 9:
      submit({ Text("語") });
      break;
    case 10:
      submit({ Press(point.x, point.y), Move(x, y), Release(x, y) });
      break;
    case 11:
      submit({ { WindowKey, EventFocus{ false } }, { WindowKey, EventFocus{ true } } });
      break;
    case 12:
      for (auto action :
           { GUIAction::Activate, GUIAction::Increment, GUIAction::Dismiss, GUIAction::Focus }) {
        if (ui.Perform(target, action)) {
          break;
        }
      }
      submit({});
      break;
    default:
      submit({ Press(point.x, point.y), Release(point.x, point.y) });
      break;
    }
  }
  std::cout << frames << " frames passed\n";
}

void DrawStudio(Size2f size, float scale, bool contrast, bool buttons = false) {
  Size2u pixels{ static_cast<unsigned>(size.x * scale), static_cast<unsigned>(size.y * scale) };
  Renderer renderer{ pixels };
  auto probe = renderer.GUIText().Layout("Studio", {});
  if (!probe) {
    CHECK(probe.error().Code() == ErrorCode::Unsupported);
    return;
  }
  Studio studio;
  studio.theme.reducedMotion = true;
  if (contrast) {
    studio.Select(Controls);
    studio.Select(Theme);
    studio.theme.highContrast = true;
    studio.theme.style.fontSize = 17;
    studio.theme.style.gap = 10;
    studio.theme.mode = GUIThemeMode::Dark;
    studio.mode = 2;
  }
  if (buttons) {
    studio.ShowButtons();
  }
  GUIContext ui;
  GUIFrame frame;
  Color background;
  for (int pass = 0; pass < 4; ++pass) {
    studio.Prepare(renderer);
    ui.BeginFrame({ .size = size, .scale = scale, .text = &renderer.GUIText() }, &studio.theme);
    background = ui.Style().background;
    studio.Submit(ui, size);
    frame = ui.EndFrame();
    CHECK(!frame.error);
    studio.Complete(frame);
    if (!studio.refresh) {
      break;
    }
  }
  CHECK(!studio.refresh && frame.elements.size() > 20);
  CHECK(Find(frame, "Studio").role == GUIRole::Image);
  if (buttons) {
    CHECK(Find(frame, "Buttons").selected && Find(frame, "Medium").selected);
    CHECK(Find(frame, "Show label").selected && !Find(frame, "Disable preview").selected);
    const auto help = Find(frame, "Studio help").bounds;
    CHECK(help.width > help.height);
    CHECK(std::ranges::any_of(frame.draws, [&](const GUIDraw &draw) {
      return draw.kind == GUIDrawKind::Image && draw.image == Brand &&
             Intersection(draw.bounds, help) == draw.bounds;
    }));
  }
  if (contrast) {
    CHECK(Find(frame, "Text size").value == "17" && Find(frame, "Gap").value == "10");
    CHECK(Find(frame, "Details").role == GUIRole::Tab && Find(frame, "Stats").role == GUIRole::Tab);
    CHECK(Find(frame, "Mode").value == "Dark");
  }
  for (auto &element : frame.elements) {
    CHECK(element.bounds.x >= 0 && element.bounds.y >= 0 && !element.bounds.Empty());
    CHECK(element.bounds.x + element.bounds.width <= size.x + .01f);
    CHECK(element.bounds.y + element.bounds.height <= size.y + .01f);
  }
  renderer.BeginFrame();
  renderer.Clear(background);
  CHECK(renderer.DrawGUI(frame));
  CHECK(renderer.EndFrame());
  auto image = renderer.ReadPixels().value();
  CHECK(image.Size() == pixels);
  CHECK(std::ranges::count(image.Pixels(), background) < pixels.x * pixels.y / 2);
}
} // namespace

int main(int argc, char **argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--stress") {
    for (auto seed : { 20261226u, 16u, 42337u, 918273u }) {
      Stress(seed, 15000);
    }
    return 0;
  }
  CHECK(argc == 1);
  Studio studio;
  GUIContext ui;
  auto render = [&](std::initializer_list<Event> events = {}, Size2f size = { 1260, 790 }) {
    ui.BeginFrame(Frame(events, 0, size), &studio.theme);
    studio.Submit(ui, size);
    auto frame = ui.EndFrame();
    studio.Complete(frame);
    CHECK(!frame.error);
    return frame;
  };
  auto click = [&](std::string_view name) {
    auto r = Find(render(), name).bounds;
    auto x = r.x + r.width * .5f, y = r.y + r.height * .5f;
    render({ Press(x, y) });
    return render({ Release(x, y) });
  };
  auto first = render();
  auto source = Find(first, "Jade").bounds;
  auto canvas = studio.canvas;
  const auto originalNodes = studio.graph.data.materials;
  render({ Press(canvas.x + 4, canvas.y + 4) });
  render({ Release(canvas.x + canvas.width - 4, canvas.y + canvas.height - 4) });
  CHECK(studio.graph.data.selected.size() == originalNodes.size());
  auto from = studio.graph.view.ToClient(canvas, originalNodes[0].position + Vector2f{ 20, 13 });
  auto to = from + Vector2f{ 18, 14 };
  render({ Press(from.x, from.y), Move(to.x, to.y), Release(to.x, to.y) });
  for (unsigned i = 0; i < originalNodes.size(); ++i) {
    auto shift = studio.graph.data.materials[i].position - originalNodes[i].position;
    CHECK(Distance(shift, (to - from) / studio.graph.view.zoom) < .001f);
  }
  click("Undo");
  for (unsigned i = 0; i < originalNodes.size(); ++i) {
    CHECK(studio.graph.data.materials[i].position == originalNodes[i].position);
  }
  Point2f target{ canvas.x + 310, canvas.y + 325 };
  // The finger rests near the middle of the pad while the cursor is over the library.
  // Only the mouse stream should drive the drag, even if the finger lifts much later.
  auto trackpad = [](TouchPhase phase, Point2f point) {
    return Event{ WindowKey, EventTouch{ 7, phase, point, true } };
  };
  auto resting = render({ trackpad(TouchPhase::Began, { .5f, .5f }), Move(source.x + 44, source.y + 8) });
  const auto jade = Find(resting, "Jade");
  CHECK(jade.hovered && !jade.pressed && !resting.capture && !resting.consumed[0]);
  CHECK(render({ Press(source.x + 44, source.y + 8) }).capture == jade.id);
  auto dragging = render({ Move(target.x, target.y), trackpad(TouchPhase::Moved, { .9f, .1f }) });
  CHECK(dragging.capture == jade.id && !dragging.consumed[1]);
  auto dropped = render({ Release(target.x, target.y) });
  CHECK(dropped.drop && studio.graph.data.materials.size() == 5 && studio.graph.Selected()->name == "Jade");
  CHECK(!dropped.capture && dropped.drop->position == target);
  auto lifted = render({ trackpad(TouchPhase::Ended, { .9f, .1f }) });
  CHECK(!lifted.drop && !lifted.capture && !lifted.consumed[0]);
  auto name = Find(render(), "Material name");
  CHECK(ui.Perform(name.id, GUIAction::Focus));
  render({ Down(Key::A, Modifier::Primary), Text("Bronze") });
  CHECK(studio.graph.Selected()->name == "Bronze");
  click("Undo");
  CHECK(studio.graph.Selected()->name == "Jade");
  click("Undo");
  CHECK(studio.graph.data.materials.size() == 4);
  click("Redo");
  CHECK(studio.graph.data.materials.size() == 5);
  click("Theme");
  auto theme = render();
  CHECK(Find(theme, "Reduce motion").role == GUIRole::Switch);
  click("Reduce motion");
  CHECK(studio.theme.reducedMotion);
  click("Appearance");
  click("Dark");
  CHECK(studio.mode == 2 && studio.theme.mode == GUIThemeMode::Dark);
  click("Inspector");
  click("Controls");
  CHECK(Find(render(), "Settings").role == GUIRole::Label);
  click("Apply");
  auto popup = render();
  CHECK(Find(popup, "Apply changes").role == GUIRole::Button);
  render({ Down(Key::Escape) });
  auto controls = render();
  CHECK(Find(controls, "Apply").focused);
  click("Buttons");
  CHECK(Find(render(), "Studio help").role == GUIRole::Button);
  click("Outline");
  click("Small");
  CHECK(Find(render(), "Studio help").bounds.height == 28);
  render({ Down(Key::Right), Down(Key::Right) });
  click("Show label");
  auto icon = Find(render(), "Studio help");
  CHECK(icon.bounds.width == 40 && icon.bounds.height == 40);
  click("Disable preview");
  CHECK(Find(render(), "Studio help").disabled && !ui.Perform(icon.id, GUIAction::Activate));
  click("Disable preview");
  click("Studio help");
  CHECK(Find(render(), "Working in Studio").role == GUIRole::Label);
  render({ Down(Key::Escape) });
  click("Next");
  click("More options for Add Ochre");
  CHECK(Find(render(), "More options for Add Ochre").expanded);
  render({ Down(Key::Escape) });
  const auto count = studio.graph.data.materials.size();
  click("Add Ochre");
  CHECK(studio.graph.data.materials.size() == count + 1 && studio.graph.Selected()->name == "Ochre");
  click("Undo");
  click("Controls");
  click("Widgets");
  CHECK(Find(render(), "Settings").role == GUIRole::Label);
  studio.Select(Notes);
  CHECK(Find(render(), "Notes").role == GUIRole::Tab);
  studio.Select(Data);
  CHECK(Find(render(), "History").role == GUIRole::Table);
  auto previous = SaveGUIWorkspace(studio.space).value();
  studio.Reset();
  studio.space = RestoreGUIWorkspace(previous, Keys, { 860, 550 }).value();
  CHECK(Find(render({}, { 880, 649 }), "History").role == GUIRole::Table);
  for (auto page : { Canvas, Controls, Notes, Data }) {
    studio.Select(page);
    for (auto sidebar : { Theme, Inspector, Diagnostics }) {
      studio.Select(sidebar);
      for (auto size : { Size2f{ 760, 480 }, Size2f{ 1260, 790 }, Size2f{ 1440, 900 } }) {
        auto frame = render({}, size);
        CHECK(frame.elements.size() > 20 && frame.draws.size() > 40);
        for (auto &draw : frame.draws) {
          CHECK(!draw.clip.Empty() && draw.clip.x >= 0 && draw.clip.y >= 0 &&
                draw.clip.x + draw.clip.width <= size.x + .01f &&
                draw.clip.y + draw.clip.height <= size.y + .01f);
        }
      }
    }
  }
  DrawStudio({ 1260, 790 }, 1, false);
  DrawStudio({ 760, 480 }, 1.25f, true);
  DrawStudio({ 1260, 790 }, 1.25f, false, true);
}

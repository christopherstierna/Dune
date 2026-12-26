#include "GUIReplay.hpp"

#include <limits>

using namespace replay;
namespace {
void Events() {
  GUIContext ui, other;
  bool clicked = false;
  auto submit = [&](std::initializer_list<Event> events, bool show = true, bool disabled = false) {
    ui.BeginFrame(Frame(events));
    clicked =
        show && ui.Button("Save", { .key = "save", .bounds = Rectf{ 10, 10, 90, 30 }, .disabled = disabled });
    CHECK(!ui.Button("Other", { .bounds = Rectf{ 100, 10, 90, 30 }, .disabled = true }));
    return ui.EndFrame();
  };
  auto first = submit({});
  CHECK(first.elements.size() == 2 && !first.focus && !first.capture && !first.error);
  const auto id = first.elements.front().id;
  const auto lateFocus = submit({ Down(Key::Enter), Down(Key::Tab) });
  CHECK(!clicked && !lateFocus.consumed[0] && lateFocus.consumed[1] && lateFocus.focus == id);
  CHECK(!ui.Perform(first.elements.back().id, GUIAction::Activate));
  CHECK(!ui.Perform(id, GUIAction::Increment));
  auto down = submit({ Press(20, 25) });
  CHECK(!clicked && down.consumed[0] && down.capture == id && down.focus == id && down.elements[0].pressed);
  auto move = submit({ Move(120, 12) });
  CHECK(!clicked && move.capture == id && move.consumed[0]);
  auto up = submit({ Release(101, 12) });
  CHECK(!clicked && !up.capture && up.consumed[0]);
  submit({ Press(12, 21) });
  submit({ Release(99.9f, 10) });
  CHECK(clicked);
  submit({ Release(14, 18) });
  CHECK(!clicked);
  submit({ Press(21, 26), Release(21, 26) });
  CHECK(clicked);
  CHECK(!submit({ Press(100, 10), Release(100, 10) }).capture && !clicked);
  submit({ Press(17, 19) });
  auto omitted = submit({}, false);
  CHECK(!omitted.capture && !omitted.focus && !ui.Perform(id, GUIAction::Activate));
  submit({ Release(17, 19) });
  CHECK(!clicked);
  submit({ Press(17, 19) });
  auto loss = submit({ { WindowKey, EventFocus{ false } }, Release(17, 19) });
  CHECK(!loss.capture && !clicked);
  submit({ { WindowKey, EventFocus{ true } }, Press(17, 19) });
  CHECK(!submit({ { WindowKey, EventWindowCloseRequest{} } }).capture);
  submit({ Release(17, 19) });
  CHECK(!clicked);
  const std::array events{ Press(20, 20), Release(20, 20) };
  auto input = Frame(events);
  input.window = 19;
  other.BeginFrame(input);
  CHECK(!other.Button("Save"));
  auto unrelated = other.EndFrame();
  CHECK(!unrelated.consumed[0] && !unrelated.consumed[1]);
  CHECK(ui.Perform(id, GUIAction::Activate));
  submit({});
  CHECK(clicked);
  submit({});
  CHECK(!clicked);
  CHECK(submit({ { WindowKey, EventTouch{ 1, TouchPhase::Began, { .04f, .04f } } } }).capture == id);
  auto indirect = submit({ { WindowKey, EventTouch{ 1, TouchPhase::Cancelled, { .9f, .1f }, true } } });
  CHECK(indirect.capture == id && !indirect.consumed[0] && !clicked);
  CHECK(!submit({ { WindowKey, EventTouch{ 1, TouchPhase::Cancelled, { 0, 0 } } } }).capture);
  submit({ { WindowKey, EventTouch{ 2, TouchPhase::Began, { .04f, .04f } } },
           { WindowKey, EventTouch{ 2, TouchPhase::Ended, { .04f, .04f } } } });
  CHECK(clicked);
  const auto invalid = std::numeric_limits<float>::quiet_NaN();
  submit(
      { { WindowKey, EventTouch{ 3, TouchPhase::Began, { invalid, 0 } } }, Press(18, 19), Release(18, 19) });
  CHECK(clicked);
  CHECK(submit({ { WindowKey, EventTouch{ 4, TouchPhase::Began, { .04f, .04f } } } }).capture == id);
  CHECK(!submit({ { WindowKey, EventTouch{ 4, TouchPhase::Ended, { 0, invalid } } } }).capture && !clicked);
  submit({ Press(18, 19), Release(18, 19) });
  CHECK(clicked);
  CHECK(!submit({ Press(20, 20), Release(20, 20) }, true, true).capture && !clicked);
  CHECK(!submit({ Move(280, 70) }).consumed[0]);
  ui.BeginFrame(Frame());
  ui.Button("Previous", { .bounds = Rectf{ 105, 10, 78, 30 } });
  (void)ui.EndFrame();
  auto added = submit({ Press(18, 19), Release(115, 18) });
  CHECK(!added.capture && !clicked);

  ui.BeginFrame(Frame());
  ui.PushId(18);
  auto scoped = ui.Id("go");
  ui.Button("Save", { .key = "go" });
  ui.PopId();
  ui.PushId(19);
  CHECK(scoped != ui.Id("go"));
  ui.Button("Save", { .key = "go" });
  ui.PopId();
  (void)ui.EndFrame();
  CHECK(ui.Perform(scoped, GUIAction::Activate));
  ui.BeginFrame(Frame());
  ui.PushId(18);
  CHECK(ui.Button("Sichern", { .key = "go" }));
  ui.PopId();
  (void)ui.EndFrame();
  ui.BeginFrame(Frame());
  ui.Button("a");
  Invalid([&] { ui.Button("a"); });
  ui.Cancel();
  Invalid([&] { ui.BeginFrame(GUIInput{}); });
  try {
    ui.Button("outside");
    CHECK(false);
  } catch (const std::logic_error &) {
  }
  ui.BeginFrame(Frame());
  ui.PushId("open");
  try {
    (void)ui.EndFrame();
    CHECK(false);
  } catch (const std::logic_error &) {
  }
  ui.Cancel();
}
void Controls() {
  GUIContext ui;
  bool grid = false, enabled = false;
  float zoom = 1, speed = 10;
  int color = 2;
  bool reset = false;
  auto form = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    ui.Checkbox("Grid", grid);
    ui.Switch("Enabled", enabled);
    ui.Slider("Zoom", zoom, 0, 100);
    ui.DragNumber("Speed", speed, 0, 100, 2);
    ui.Radio("Blue", color, 1);
    ui.Radio("Red", color, 2);
    ui.Progress("Completion", .4f);
    ui.Separator();
    ui.Image(2, "Preview");
    ui.ImageButton("Image", 2, { .disabled = true });
    reset = ui.Button("Reset", { .shortcut = Shortcut{ Key::R, Modifier::Primary } });
    ui.Tooltip("Start over");
    return ui.EndFrame();
  };
  auto initial = form({});
  const auto gridId = Find(initial, "Grid").id;
  const auto imageId = Find(initial, "Image").id;
  const auto speedId = Find(initial, "Speed").id;
  CHECK(!ui.Perform(imageId, GUIAction::Activate));
  auto next = form({ Down(Key::Tab), Down(Key::Space) });
  CHECK(grid && next.focus == gridId && Find(next, "Grid").selected && next.consumed[1]);
  form({ Down(Key::Tab), Down(Key::Enter) });
  CHECK(enabled);
  form({ Down(Key::Tab), Down(Key::Right) });
  CHECK(zoom == 2);
  form({ { 0, EventGamepadButton{ 2, GamepadButton::Right, true } } });
  CHECK(zoom == 3);
  auto gamepad = form({ { 0, EventGamepadButton{ 2, GamepadButton::RightShoulder, true } } });
  CHECK(gamepad.focus == speedId);
  CHECK(ui.Perform(speedId, GUIAction::Decrement));
  form({});
  CHECK(speed == 8);
  const auto drag = Find(form({}), "Speed").bounds;
  form({ Move(35, drag.y + 3), Press(51, drag.y + 3), Release(54, drag.y + 3) });
  CHECK(speed == 14);
  form({ Down(Key::Tab), Down(Key::Enter) });
  CHECK(color == 1);
  form({ Down(Key::R, Modifier::Primary) });
  CHECK(reset);
  form({});
  CHECK(!reset);
  auto slider = Find(form({}), "Zoom");
  form({ Press(300, slider.bounds.y + 4) });
  CHECK(zoom > 40 && zoom < 50);
  form({ Move(700, slider.bounds.y + 4) });
  CHECK(zoom == 100);
  form({ Release(-1, slider.bounds.y + 4) });
  CHECK(zoom == 0);
  CHECK(!form({ Down(Key::F6) }).consumed[0]);
  ui.BeginFrame(Frame());
  Invalid([&] { ui.Slider("invalid", zoom, 0, 0); });
  ui.Cancel();
}

void Buttons() {
  GUIContext ui{ { .reducedMotion = true } };
  const auto colors = ResolveGUITheme({});
  auto draw = [&](GUIOptions options) {
    ui.BeginFrame(Frame());
    CHECK(!ui.Button("Action", options));
    auto frame = ui.EndFrame();
    CHECK(!frame.error && Find(frame, "Action").role == GUIRole::Button);
    return frame;
  };
  CHECK(Find(draw({ .size = GUIButtonSize::Small }), "Action").bounds.height == 28);
  CHECK(Find(draw({ .size = GUIButtonSize::Medium }), "Action").bounds.height == 32);
  CHECK(Find(draw({ .size = GUIButtonSize::Large }), "Action").bounds.height == 40);
  CHECK(Find(draw({ .height = 36, .size = GUIButtonSize::Large }), "Action").bounds.height == 36);
  CHECK(Find(draw({ .style = { .padding = Size2f{ 8, 5 } }, .size = GUIButtonSize::Small }), "Action")
            .bounds.height == 30);
  auto uses = [&](GUIOptions options, Color color) {
    return std::ranges::count(draw(options).draws, color, &GUIDraw::color) > 0;
  };
  CHECK(uses({ .variant = GUIButtonStyle::Default }, colors.normal));
  CHECK(uses({ .primary = true }, colors.accent));
  CHECK(uses({ .variant = GUIButtonStyle::Primary }, colors.accent));
  CHECK(uses({ .primary = true, .variant = GUIButtonStyle::Danger }, colors.danger));
  CHECK(uses({ .variant = GUIButtonStyle::Outline }, colors.surface));
  CHECK(draw({ .variant = GUIButtonStyle::Ghost }).draws.size() == 1);
  auto link = draw({ .variant = GUIButtonStyle::Link });
  CHECK(std::ranges::any_of(link.draws, [&](const GUIDraw &d) {
    return d.kind == GUIDrawKind::Rectangle && d.bounds.height == 1 && d.color == colors.focused;
  }));
  CHECK(uses({ .disabled = true, .variant = GUIButtonStyle::Danger }, colors.disabledText));

  for (auto size : { GUIButtonSize::Small, GUIButtonSize::Medium, GUIButtonSize::Large }) {
    ui.BeginFrame(Frame());
    ui.IconButton("Tool", 17, { .size = size });
    const auto frame = ui.EndFrame();
    const auto cell = Find(frame, "Tool").bounds;
    const auto side = size == GUIButtonSize::Small ? 16 : size == GUIButtonSize::Medium ? 20 : 24;
    const auto glyph = frame.draws.back();
    CHECK(cell.width == cell.height && glyph.image == 17);
    CHECK(glyph.bounds.width == side && glyph.bounds.height == side);
  }

  bool grid = false, activated = false, changed = false;
  auto tools = [&](std::initializer_list<Event> events, bool disabled = false) {
    ui.BeginFrame(Frame(events));
    activated = ui.IconButton("Add", 17);
    ui.IconButton("Open", 18, { .showLabel = true });
    changed = ui.ToggleButton("Grid", grid, { .disabled = disabled });
    return ui.EndFrame();
  };
  auto first = tools({});
  const auto add = Find(first, "Add"), toggle = Find(first, "Grid");
  CHECK(add.role == GUIRole::Button && add.bounds.width == add.bounds.height);
  CHECK(!toggle.selected && toggle.value == "Off" && !activated && !changed);
  CHECK(std::ranges::count(first.draws, "Add", &GUIDraw::text) == 0);
  const auto caption = std::ranges::find(first.draws, "Open", &GUIDraw::text);
  const auto labeled = std::ranges::find(first.draws, 18, &GUIDraw::image);
  CHECK(caption != first.draws.end() && labeled != first.draws.end());
  CHECK(labeled->bounds.x + labeled->bounds.width < caption->bounds.x);
  const auto icon = std::ranges::find(first.draws, 17, &GUIDraw::image);
  CHECK(icon != first.draws.end() && icon->kind == GUIDrawKind::Image);
  CHECK(Near(icon->bounds.width, icon->bounds.height));
  CHECK(Near(icon->bounds.x + icon->bounds.width * .5f, add.bounds.x + add.bounds.width * .5f));
  CHECK(ui.Perform(add.id, GUIAction::Activate));
  tools({});
  CHECK(activated);
  CHECK(ui.Perform(toggle.id, GUIAction::Activate));
  const auto enabled = Find(tools({}), "Grid");
  CHECK(enabled.selected && enabled.value == "On" && changed && grid && !activated);
  CHECK(!Find(tools({ Down(Key::Space) }), "Grid").selected && changed && !grid);
  CHECK(Find(tools({}, true), "Grid").disabled && !ui.Perform(toggle.id, GUIAction::Activate));

  ui.BeginFrame(Frame());
  Invalid([&] { ui.IconButton("No image", 0); });
  Invalid([&] { ui.IconButton("", 1); });
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  Invalid([&] { ui.Button("Invalid style", { .variant = static_cast<GUIButtonStyle>(99) }); });
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  Invalid([&] { ui.Button("Invalid size", { .size = static_cast<GUIButtonSize>(99) }); });
  ui.Cancel();
}

void ButtonGroups() {
  GUIContext ui;
  constexpr std::string_view modes[]{ "Light", "Dark", "System" };
  constexpr std::string_view commands[]{ "Cut", "Copy", "Paste" };
  std::size_t selected = 0;
  bool changed = false;
  std::optional<std::size_t> action;
  auto submit = [&](std::initializer_list<Event> events, bool disabled = false) {
    auto input = Frame(events, 0, { 311, 100 });
    input.scale = 1.25f;
    ui.BeginFrame(input);
    changed = ui.SegmentedControl("Modes", modes, selected, { .disabled = disabled });
    action = ui.ButtonGroup("Edit", commands, { .disabled = disabled });
    auto frame = ui.EndFrame();
    CHECK(!frame.error && Find(frame, modes[selected]).selected);
    CHECK(std::ranges::count(frame.elements, true, &GUIElement::selected) == 1);
    return frame;
  };
  auto first = submit({});
  const auto light = Find(first, "Light"), copy = Find(first, "Copy");
  CHECK(light.role == GUIRole::Radio && copy.role == GUIRole::Button && !changed && !action);
  CHECK(copy.bounds.y == 40 && Near(copy.bounds.width, 311.f / 3));
  CHECK(ui.Perform(light.id, GUIAction::Focus));
  auto last = submit({ Down(Key::Right), Down(Key::Right) });
  CHECK(changed && selected == 2 && Find(last, "System").focused);
  CHECK(Find(submit({ Down(Key::Right) }), "Light").focused && changed && selected == 0);
  CHECK(Find(submit({ Down(Key::Left) }), "System").focused && changed && selected == 2);
  auto prior = submit({ Down(Key::Left) });
  CHECK(changed && selected == 1 && Find(prior, "Dark").focused);
  CHECK(Find(submit({ Down(Key::Tab) }), "Cut").focused && !changed);
  CHECK(Find(submit({ Down(Key::Tab, Modifier::Shift) }), "Dark").focused && !changed);
  auto confirmed = submit({ Down(Key::Left), Down(Key::Enter) });
  CHECK(Find(confirmed, "Light").focused && changed && selected == 0);
  submit({ Press(300, 15), Release(300, 15) });
  CHECK(changed && selected == 2);
  submit({ Press(5, 15), Release(5, 15) });
  CHECK(changed && selected == 0);
  submit({ Press(copy.bounds.x, 55), Release(copy.bounds.x, 55) });
  CHECK(action == 1 && !changed);
  submit({});
  CHECK(!action);
  submit({ Press(10, 55), Release(155, 55) });
  CHECK(!action);
  CHECK(ui.Perform(copy.id, GUIAction::Activate));
  submit({});
  CHECK(action == 1);
  // Confirmation applies to the cell focused at that point in the event batch.
  auto cut = submit({ Down(Key::Left), Down(Key::Enter) });
  CHECK(action == 0 && Find(cut, "Cut").focused && cut.consumed[0] && cut.consumed[1]);
  auto edit = submit({ Down(Key::Left), Down(Key::Space), Down(Key::Left) });
  CHECK(action == 2 && Find(edit, "Copy").focused);
  submit({ Press(300, 15), Release(300, 15) }, true);
  CHECK(!action && !changed && selected == 0 && !ui.Perform(copy.id, GUIAction::Activate));

  ui.BeginFrame(Frame());
  selected = std::size(modes);
  Invalid([&] { ui.SegmentedControl("Invalid", modes, selected); });
  Invalid([&] { ui.ButtonGroup("Empty", {}); });
  const std::vector<std::string_view> excess(4097, "Extra");
  Invalid([&] { ui.ButtonGroup("Too many", excess); });
  const std::string longName(1025, 'x');
  const std::vector<std::string_view> verbose(1024, longName);
  Invalid([&] { ui.ButtonGroup("Too long", verbose); });
  ui.Cancel();
}

void Layout() {
  GUITrack tracks[] = { { GUISizing::Fixed, 40 },
                        { GUISizing::Intrinsic, 1, { 30, 14 }, 0, 50, GUIAlign::Center },
                        { GUISizing::Flexible, 1, {}, 10, 15 },
                        { GUISizing::Flexible, 2, {}, 10, 200 } };
  auto row = ArrangeGUI({ 10, 10, 220, 40 }, GUIAxis::Horizontal, tracks, 4, { 2, 2 });
  CHECK(row.size() == 4 && row[0] == Rectf{ 12, 12, 40, 36 } && row[1] == Rectf{ 56, 23, 30, 14 });
  CHECK(row[2].width == 15 && row[3].width == 119);
  auto column = ArrangeGUI({ 0, 0, 10, 10 }, GUIAxis::Vertical, tracks);
  CHECK(column[0].height == 40 && column[3].height == 10);
  CHECK(AnchorGUI({ 0, 0, 100, 60 }, { 20, 10 }, GUIAlign::End, GUIAlign::Center, { 4, 2 }) ==
        Rectf{ 76, 25, 20, 10 });
  tracks[1].minimum = 51;
  Invalid([&] { (void)ArrangeGUI({ 0, 0, 50, 50 }, GUIAxis::Vertical, tracks); });
  auto rows = VisibleGUIRows(100000000, 20, 3999.5f, 42);
  CHECK(rows.first == 199 && rows.end == 203);
  CHECK(VisibleGUIRows(1, 0, 0, 50).end == 0);
  CHECK(VisibleGUIRows(100, 1, std::numeric_limits<float>::max(), 20).first == 100);

  GUIContext ui;
  auto grid = [&](std::initializer_list<Event> events, float width) {
    auto input = Frame(events, 0, { width, 180 });
    input.scale = 1.25f;
    ui.BeginFrame(input);
    ui.BeginGrid("Form", 2, 30, 150);
    ui.Button("First");
    ui.Button("Second");
    ui.EndGroup();
    ui.Label("Long unbroken label in a narrow pane that needs several lines");
    return ui.EndFrame();
  };
  auto wide = grid({}, 400);
  const auto id = Find(wide, "Second").id;
  CHECK(Find(wide, "Second").bounds.y == 0);
  auto focus = grid({ Press(300, 14), Release(300, 14) }, 400);
  CHECK(focus.focus == id);
  auto narrow = grid({}, 190);
  CHECK(narrow.focus == id && narrow.scale == 1.25f && Find(narrow, "Second").bounds.y > 30);
  CHECK(narrow.elements.back().bounds.height > 36);
  auto clipped = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    ui.BeginGroup("outer", { 10, 10, 50, 50 });
    ui.BeginGroup("inner", { 30, 30, 50, 50 });
    CHECK(!ui.Button("Hit", { .bounds = Rectf{ 0, 0, 90, 90 } }));
    ui.EndGroup();
    ui.EndGroup();
    return ui.EndFrame();
  };
  auto clip = clipped({});
  CHECK(clip.elements[0].bounds == Rectf{ 30, 30, 30, 30 });
  for (auto &draw : clip.draws) {
    CHECK(Intersection(draw.clip, clip.elements[0].bounds) == draw.clip);
  }
  CHECK(!clipped({ Press(60, 40), Release(60, 40) }).capture);
  ui.BeginFrame(Frame());
  ui.Button("👩🏽‍💻 and a long name", { .bounds = Rectf{ 10, 10, 40, 32 } });
  auto shortLabel = ui.EndFrame();
  CHECK(shortLabel.elements.front().name == "👩🏽‍💻 and a long name");
  CHECK(shortLabel.draws.back().text == "👩🏽‍💻…");
}

void ThemeGeometry() {
  GUIContext ui;
  ui.BeginFrame(Frame());
  ui.BeginPanel("Form", { 0, 0, 300, 160 });
  CHECK(ui.Available() == Rectf{ 12, 12, 276, 136 });
  ui.Button("First");
  CHECK(ui.LastBounds() == Rectf{ 12, 12, 276, 32 });
  ui.Button("Next", { .style = { .margin = Size2f{ 4, 2 } } });
  CHECK(ui.LastBounds() == Rectf{ 16, 54, 268, 32 });
  ui.Button("Large", { .style = { .fontSize = 20 } });
  CHECK(ui.LastBounds() == Rectf{ 12, 96, 276, 40 });
  ui.EndGroup();
  (void)ui.EndFrame();

  constexpr std::string_view names[]{ "One", "Two", "Three" };
  constexpr Rectf strip{ 10.5f, 20.25f, 311, 32 };
  std::size_t page = 1;
  ui.BeginFrame(Frame());
  ui.OpenPopup("Menu");
  ui.Tabs("Background", names, page, { .bounds = strip });
  CHECK(ui.BeginPopup("Menu", { 10, 60, 120, 60 }));
  ui.EndPopup();
  const auto blocked = ui.EndFrame();
  CHECK(Find(blocked, "Two").disabled && Find(blocked, "Two").selected);
  CHECK(std::ranges::count(blocked.draws, ResolveGUITheme({}).selected, &GUIDraw::color) == 1);

  for (const float scale : { 1.f, 1.25f, 1.5f, 2.f }) {
    for (const bool contrast : { false, true }) {
      GUITheme theme{ .mode = contrast ? GUIThemeMode::Dark : GUIThemeMode::Light,
                      .highContrast = contrast,
                      .reducedMotion = true };
      const auto colors = ResolveGUITheme(theme);
      GUIContext tabs{ theme };
      std::size_t selected = 0;
      auto show = [&](std::initializer_list<Event> events) {
        auto input = Frame(events);
        input.scale = scale;
        tabs.BeginFrame(input);
        tabs.Tabs("Pages", names, selected, { .bounds = strip });
        auto frame = tabs.EndFrame();
        CHECK(std::ranges::count(frame.elements, true, &GUIElement::selected) == 1);
        CHECK(std::ranges::count(frame.draws, colors.selected, &GUIDraw::color) == 1);
        const auto &active = Find(frame, names[selected]);
        CHECK(active.selected);
        const auto bounds = active.bounds;
        const auto fill = std::ranges::find(frame.draws, colors.selected, &GUIDraw::color)->bounds;
        CHECK(fill.x > bounds.x && fill.x + fill.width < bounds.x + bounds.width);
        CHECK(fill.y > bounds.y && fill.y + fill.height < bounds.y + bounds.height);
        CHECK(std::abs((fill.x + fill.width * .5f) - (bounds.x + bounds.width * .5f)) * scale <= .51f);
        CHECK(std::abs((fill.y + fill.height * .5f) - (bounds.y + bounds.height * .5f)) * scale <= .51f);
        for (auto v : { fill.x, fill.y, fill.width, fill.height }) {
          CHECK(Near(v * scale, std::round(v * scale)));
        }
        return frame.focus == active.id;
      };
      CHECK(!show({}));
      // The unpainted gutter at the right edge still belongs to the last tab.
      CHECK(show({ Press(321, 26), Release(321, 26) }) && selected == 2);
      CHECK(show({ Down(Key::Left) }) && selected == 1);
    }
  }
}

void Styles() {
  SystemAppearance system{ .mode = AppearanceMode::Dark, .accent = Color::Red };
  GUITheme theme{ .style = { .normal = Color::Green } };
  auto p = ResolveGUITheme(theme, system);
  CHECK(p.accent == Color::Red && p.normal == Color::Green && p.background.r < 100);
  CHECK(ResolveGUITheme({ .mode = GUIThemeMode::Light }, system).background.r > 200);
  Invalid([&] { (void)ResolveGUITheme({ .style = { .fontSize = -1 } }); });
  GUIContext ui{ theme, system };
  auto animate = [&](std::initializer_list<Event> events, int time) {
    ui.BeginFrame(Frame(events, time));
    ui.PushStyle({ .radius = 19, .normal = Color::Blue });
    ui.PushStyle({ .fontSize = 22 });
    CHECK(ui.Style().radius == 19 && ui.Style().fontSize == 22);
    ui.PopStyle();
    CHECK(ui.Style().fontSize == 14 && ui.Style().normal == Color::Blue);
    ui.PopStyle();
    CHECK(ui.Style().normal == Color::Green);
    ui.Button("Button");
    return ui.EndFrame();
  };
  CHECK(!animate({}, 0).redraw);
  CHECK(animate({ Move(20, 14) }, 1).redraw);
  auto half = animate({}, 61);
  CHECK(half.redraw);
  auto midway = half.draws[1].color;
  CHECK(midway != Color::Green && midway != p.hovered);
  CHECK(animate({ Move(0, 40) }, 61).draws[1].color == midway);
  CHECK(!animate({}, 125).redraw);
  system.accent = Color::Blue;
  CHECK(animate({ { 0, EventAppearanceChanged{ system, AppearanceField::Accent } } }, 160).redraw);
  ui.BeginFrame(Frame({}, 170));
  CHECK(ui.Style().accent == Color::Blue && ui.Style().normal == Color::Green);
  (void)ui.EndFrame();
  system.mode = AppearanceMode::Light;
  system.reducedMotion = true;
  system.highContrast = true;
  system.selection = Color::White;
  system.selectedText = Color::White;
  animate({ { 0, EventAppearanceChanged{ system, AppearanceField::Mode } } }, 171);
  CHECK(!animate({ Move(20, 10) }, 173).redraw);
  ui.BeginFrame(Frame({}, 174));
  CHECK(ui.Style().highContrast && ui.Style().reducedMotion && ui.Style().background.r > 200);
  CHECK(ui.Style().selectedText == Color::Black && ui.Style().normal == Color::Green);
  (void)ui.EndFrame();
  GUITheme locked{ .mode = GUIThemeMode::Dark };
  system.accent = Color::Red;
  Event changed{ 0, EventAppearanceChanged{ system, AppearanceField::Accent } };
  ui.BeginFrame(Frame({ &changed, 1 }), &locked);
  CHECK(ui.Style() == ResolveGUITheme(locked, system));
  CHECK(!ui.EndFrame().redraw);
  ui.BeginFrame(Frame());
  CHECK(ui.Style().accent == Color::Red);
  (void)ui.EndFrame();
  GUIContext transition;
  auto enter = Move(10, 10);
  auto start = Frame({ &enter, 1 });
  start.time = Clock::time_point::min();
  transition.BeginFrame(start);
  transition.Button("Motion");
  CHECK(transition.EndFrame().redraw);
  auto end = Frame();
  end.time = Clock::time_point::max();
  transition.BeginFrame(end);
  transition.Button("Motion");
  CHECK(!transition.EndFrame().redraw);
  auto exit = Move(630, 400);
  locked.hover.duration = Seconds{ 0 };
  transition.BeginFrame(Frame({ &exit, 1 }), &locked);
  transition.Button("Motion");
  CHECK(!transition.EndFrame().redraw);
}
void Motion() {
  GUITheme theme{ .hover = { Seconds{ 0 } },
                  .focus = { Seconds{ 0 } },
                  .disclosure = { Seconds{ .2 }, Easing::Linear },
                  .popup = { Seconds{ .1 }, Easing::Linear } };
  GUIContext ui;
  bool expanded = false;
  auto row = [&](int time) {
    ui.BeginFrame(Frame({}, time), &theme);
    ui.Disclosure("Details", expanded);
    auto frame = ui.EndFrame();
    const auto line = std::ranges::find(frame.draws, GUIDrawKind::Line, &GUIDraw::kind);
    CHECK(line != frame.draws.end() && frame.elements.front().expanded == expanded);
    return std::pair{ line->points[1], frame };
  };
  auto [closed, first] = row(0);
  auto id = Find(first, "Details").id;
  CHECK(ui.Perform(id, GUIAction::Activate));
  auto [start, opening] = row(10);
  CHECK(expanded && start == closed && opening.redraw);
  auto [half, midway] = row(110);
  auto [end, open] = row(210);
  CHECK(midway.redraw && !open.redraw);
  CHECK(end.x < half.x && half.x < start.x && end.y > half.y && half.y > start.y);
  theme.reducedMotion = true;
  CHECK(ui.Perform(id, GUIAction::Activate));
  CHECK(row(211).first == closed && !expanded);
  CHECK(!row(212).second.redraw);

  theme.reducedMotion = false;
  auto popup = [&](int time) {
    ui.BeginFrame(Frame({}, time), &theme);
    if (time == 0) {
      ui.OpenPopup("Menu");
    }
    CHECK(ui.BeginPopup("Menu", { 25, 50, 180, 90 }));
    ui.Button("OK");
    ui.EndPopup();
    auto frame = ui.EndFrame();
    return std::pair{ frame.draws.back().color.a, frame.redraw };
  };
  auto a = popup(0), b = popup(50), c = popup(100);
  CHECK(a.second && b.second && !c.second && a.first < b.first && b.first < c.first && c.first == 255);
}
} // namespace

int main() {
  Events();
  Controls();
  Buttons();
  ButtonGroups();
  Layout();
  ThemeGeometry();
  Styles();
  Motion();
}

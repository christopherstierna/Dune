#include "GUIReplay.hpp"

using namespace replay;
namespace {
void Modal() {
  GUIContext ui;
  bool covered = false, confirmed = false;
  float offset = 20, ratio = .4f;
  auto frame = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    auto split = ui.Split("Split", { 0, 0, 600, 300 }, GUIAxis::Horizontal, ratio);
    ui.BeginScroll("Inspector", split.first, 1200, offset);
    if (ui.Button("Open", { .bounds = Rectf{ 12, 12, 100, 30 } })) {
      ui.OpenPopup("Modal", true);
    }
    if (ui.BeginPopup("Modal", { 270, 150, 270, 100 })) {
      confirmed = ui.Button("Confirm");
      if (confirmed) {
        ui.ClosePopup();
      }
      ui.EndPopup();
    }
    ui.EndGroup();
    covered = ui.Button("Covered", { .bounds = Rectf{ 380, 48, 100, 38 } });
    return ui.EndFrame();
  };
  auto first = frame({});
  const auto opener = Find(first, "Open").id;
  auto popup = frame({ Press(20, 25), Release(20, 25) });
  CHECK(Find(popup, "Confirm").focused && Find(popup, "Covered").disabled);
  CHECK(Find(popup, "Open").disabled && !Find(popup, "Open").actions);
  auto outside = frame({ Press(410, 55), Release(410, 55) });
  CHECK(outside.consumed[0] && outside.consumed[1] && !covered && !confirmed);
  CHECK(!ui.Perform(Find(outside, "Covered").id, GUIAction::Activate));
  auto closed = frame({ Down(Key::Escape) });
  CHECK(closed.focus == opener && closed.consumed[0] && !covered);
  auto dialog = frame({ Down(Key::Enter) });
  CHECK(ui.Perform(Find(dialog, "Modal").id, GUIAction::Dismiss));
  CHECK(frame({}).focus == opener);
  frame({ Down(Key::Enter) });
  frame({ Down(Key::Enter) });
  CHECK(confirmed && !covered);
  frame({ Move(50, 60), { WindowKey, EventScroll{ { 0, -1 }, false } } });
  CHECK(offset == 48);
  auto handle = Find(frame({}), "Split").bounds;
  frame({ Press(handle.x + 4, 50) });
  frame({ Move(360, 50) });
  frame({ Release(360, 50) });
  CHECK(ratio > .59 && ratio < .61);
}
void OverlappingPanels() {
  GUIContext ui;
  Rectf panel{ 90, 50, 180, 130 };
  float offset = 0;
  bool activated = false;
  const Command menu[]{ { .id = 4, .label = "Behind" } };
  auto frame = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    ui.BeginScroll("Background", { 0, 0, 600, 440 }, 900, offset);
    activated = ui.Button("Behind panel", { .bounds = Rectf{ 100, 100, 150, 40 } });
    ui.ContextMenu("Background menu", { 0, 0, 600, 440 }, menu);
    ui.EndGroup();
    ui.BeginFloating("Tools", panel);
    ui.EndGroup();
    return ui.EndFrame();
  };
  frame({});
  auto covered = frame({ Move(120, 110), Press(120, 110), Release(120, 110) });
  CHECK(!activated && !covered.capture && !Find(covered, "Behind panel").hovered);
  CHECK(covered.consumed[1] && covered.consumed[2]);
  frame({ { WindowKey, EventScroll{ { 0, -38 }, true } } });
  CHECK(offset == 0);
  auto right = frame({ { WindowKey, EventMouseButton{ MouseButton::Right, true, { 120, 110 } } } });
  CHECK(std::ranges::find(right.elements, "Behind", &GUIElement::name) == right.elements.end());
  auto dragged = frame({ Press(100, 64), Move(330, 64), Release(330, 64) });
  CHECK(panel.x == 320 && Find(dragged, "Tools").bounds.x == panel.x);
  frame({ Press(120, 110), Release(120, 110) });
  CHECK(activated);
}
void Navigation() {
  GUIContext ui;
  std::size_t selected = 0, tab = 0;
  bool expanded = false, section = false;
  GUIId selection = 0;
  std::array<std::string_view, 3> labels{ "Apple", "Pear", "Orange" };
  std::optional<CommandId> invoked;
  const std::array commands{ Command{ .id = 300, .label = "Hidden", .enabled = false },
                             Command{ .id = 400, .label = "Export", .checked = true } };
  auto render = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    ui.BeginMenuBar("Bar", 2);
    invoked = ui.Menu("File", commands);
    ui.Menu("Edit", commands);
    ui.EndGroup();
    ui.BeginToolbar("Tools", 2);
    ui.Button("Document");
    ui.Button("Folder");
    ui.EndGroup();
    ui.Tabs("Pages", labels, tab);
    ui.Combo("Fruit", labels, selected);
    ui.Disclosure("Details", section);
    ui.TreeItem("Root", 0, &expanded, selection);
    if (expanded) {
      ui.TreeItem("Child", 1, nullptr, selection, { .key = "child-id" });
    }
    if (auto command = ui.ContextMenu("More", { 350, 350, 250, 100 }, commands)) {
      invoked = command;
    }
    return ui.EndFrame();
  };
  render({});
  auto file = render({ Press(20, 12), Release(20, 12) });
  CHECK(Find(file, "Export").focused);
  render({ Down(Key::Enter) });
  CHECK(invoked == 400);
  render({});
  CHECK(!invoked);
  auto context = render({ { WindowKey, EventMouseButton{ MouseButton::Right, true, { 400, 360 } } } });
  CHECK(Find(context, "Hidden").disabled && context.consumed[0]);
  render({ Down(Key::Enter) });
  CHECK(invoked == 400);
  auto controls = render({});
  const auto root = Find(controls, "Root").id;
  const auto fruit = Find(controls, "Fruit").id;
  const auto firstTab = Find(controls, "Apple").id;
  CHECK(ui.Perform(root, GUIAction::Focus));
  auto open = render({ Down(Key::Right) });
  CHECK(expanded);
  auto child = Find(open, "Child").id;
  render({ Down(Key::Down) });
  CHECK(selection == child);
  CHECK(ui.Perform(fruit, GUIAction::Activate));
  render({});
  render({ Down(Key::Down), Down(Key::Enter) });
  CHECK(selected == 1);
  render({});
  CHECK(ui.Perform(firstTab, GUIAction::Focus));
  render({ Down(Key::Right) });
  CHECK(tab == 1);
  render({ Down(Key::Right), Down(Key::Right) });
  CHECK(tab == 0);
  render({ Down(Key::Left), Down(Key::Right) });
  CHECK(tab == 0);

  float inner = 0, outer = 0;
  auto scroll = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    ui.BeginScroll("outer", { 0, 0, 200, 200 }, 300, outer);
    ui.BeginScroll("inner", { 10, 10, 140, 132 }, 720, inner);
    ui.EndGroup();
    ui.EndGroup();
    return ui.EndFrame();
  };
  scroll({});
  auto wheel = scroll({ Move(40, 40), { WindowKey, EventScroll{ { 0, -12 }, true } } });
  CHECK(wheel.consumed[1] && inner == 12 && outer == 0);
}
void MenuAlignment() {
  GUIContext ui{ { .reducedMotion = true } };
  constexpr std::string_view names[]{ "Workspace", "Edit" };
  const Command commands[]{ { .id = 1, .label = "Open" }, { .id = 2, .label = "Reset panels" } };
  auto draw = [&](std::initializer_list<Event> events) {
    auto input = Frame(events);
    input.scale = 1.25f;
    ui.BeginFrame(input);
    ui.BeginMenuBar("Bar", 2);
    const Size2f sizes[]{ ui.Measure(names[0]), ui.Measure(names[1]) };
    for (auto name : names) {
      ui.Menu(name, commands);
    }
    ui.EndGroup();
    auto frame = ui.EndFrame();
    for (std::size_t i = 0; i < std::size(names); ++i) {
      const auto cell = Find(frame, names[i]).bounds;
      const auto text = std::ranges::find(frame.draws, names[i], &GUIDraw::text);
      CHECK(text != frame.draws.end());
      CHECK(Near(text->bounds.x + sizes[i].x * .5f, cell.x + cell.width * .5f));
      CHECK(Near(text->bounds.y + sizes[i].y * .5f, cell.y + cell.height * .5f));
    }
    return frame;
  };
  draw({});
  const auto popup = draw({ Press(25, 16), Release(25, 16) });
  const auto open = std::ranges::find(popup.draws, "Open", &GUIDraw::text);
  const auto reset = std::ranges::find(popup.draws, "Reset panels", &GUIDraw::text);
  CHECK(open != popup.draws.end() && reset != popup.draws.end());
  CHECK(open->bounds.x == reset->bounds.x && open->bounds.x == open->clip.x);
}

void SplitButton() {
  GUIContext ui{ { .reducedMotion = true } };
  std::array<std::string_view, 20> choices;
  choices.fill("Format");
  choices.front() = "PNG";
  choices.back() = "QOI";
  GUISplitButtonResult result;
  auto draw = [&](std::initializer_list<Event> events, bool disabled = false) {
    ui.BeginFrame(Frame(events));
    ui.BeginRow("Actions", 2, 36);
    result = ui.SplitButton("Export", choices,
                            { .key = "export",
                              .disabled = disabled,
                              .shortcut = Shortcut{ Key::E, Modifier::Primary },
                              .variant = GUIButtonStyle::Primary });
    CHECK(ui.LastId() == ui.Id("export"));
    CHECK(ui.LastBounds() == Rectf{ 0, 0, 316, 36 });
    ui.DragSource({ 3, 55, "Export" });
    ui.Button("Next");
    CHECK(ui.LastBounds() == Rectf{ 324, 0, 316, 36 });
    ui.EndGroup();
    ui.DropTarget("Files", { 350, 50, 180, 120 }, 3);
    return ui.EndFrame();
  };
  constexpr auto more = "More options for Export";
  auto first = draw({});
  const auto main = Find(first, "Export"), arrow = Find(first, more);
  CHECK(main.id != arrow.id && main.role == GUIRole::Button && arrow.role == GUIRole::Combo);
  CHECK(main.bounds.x + main.bounds.width == arrow.bounds.x && arrow.bounds.x + arrow.bounds.width == 316);
  CHECK(!result.activated && !result.choice);
  draw({ Press(20, 12), Release(20, 12) });
  CHECK(result.activated && !result.choice);
  draw({ Press(20, 12), Release(arrow.bounds.x, 12) });
  CHECK(!result.activated && !result.choice);
  const auto transfer = draw({ Press(20, 12), Move(390, 95), Release(390, 95) });
  CHECK(transfer.drop && transfer.drop->source == main.id && !result.activated && !result.choice);
  const auto popup = draw({ Press(arrow.bounds.x, 12), Release(arrow.bounds.x, 12) });
  CHECK(!result.activated && !result.choice && Find(popup, more).expanded && Find(popup, "PNG").focused);
  CHECK(Find(popup, "choices").bounds.width == 316);
  CHECK(Find(draw({ Down(Key::End) }), "QOI").focused);
  CHECK(draw({ Down(Key::Enter) }).focus == arrow.id);
  CHECK(!result.activated && result.choice == choices.size() - 1);
  draw({});
  CHECK(!result.activated && !result.choice);
  CHECK(Find(draw({ Down(Key::Space) }), more).expanded);
  CHECK(draw({ Down(Key::Escape) }).focus == arrow.id);
  CHECK(!result.activated && !result.choice);
  draw({ Down(Key::E, Modifier::Primary) });
  CHECK(result.activated && !result.choice);
  CHECK(ui.Perform(arrow.id, GUIAction::Activate));
  const auto row = Find(draw({}), "PNG").bounds;
  draw({ Press(row.x + 2, row.y + 2), Release(row.x + 2, row.y + 2) });
  CHECK(!result.activated && result.choice == 0);
  auto off = draw({ Down(Key::E, Modifier::Primary) }, true);
  CHECK(!result.activated && !result.choice && Find(off, more).disabled && Find(off, "Export").disabled);
  CHECK(!ui.Perform(arrow.id, GUIAction::Activate) && !ui.Perform(main.id, GUIAction::Activate));

  ui.BeginFrame(Frame());
  ui.SplitButton("Save", {}, { .size = GUIButtonSize::Small });
  CHECK(ui.LastBounds().height == 28 && ui.EndFrame().elements.size() == 1);
  std::vector<std::string_view> excess(100001, "Option");
  ui.BeginFrame(Frame());
  Invalid([&] { ui.SplitButton("Invalid", excess); });
  ui.Cancel();
}

void IndependentTrees() {
  GUIContext ui;
  GUIId library = 0, project = 0;
  auto draw = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    const Rectf left{ 0, 0, 200, 200 }, right{ 260, 0, 200, 200 };
    ui.BeginGroup("Library", left);
    for (auto label : { "Birch", "Maple", "Oak" }) {
      ui.PushId(label);
      ui.TreeItem(label, 0, nullptr, library, { .key = "leaf" });
      ui.PopId();
    }
    ui.EndGroup();
    ui.BeginGroup("Project", right);
    ui.TreeItem("Forest", 0, nullptr, project);
    ui.EndGroup();
    const Command files[]{ { .id = 1, .label = "Add file" } };
    const Command folders[]{ { .id = 2, .label = "Add folder" } };
    ui.ContextMenu("Files", left, files);
    ui.ContextMenu("Folders", right, folders);
    return ui.EndFrame();
  };
  auto first = draw({});
  const auto oak = Find(first, "Oak").id;
  const auto forest = Find(first, "Forest").id;
  CHECK(ui.Perform(Find(first, "Birch").id, GUIAction::Focus));
  CHECK(draw({ Down(Key::Down), Down(Key::Down) }).focus == oak && library == oak);
  CHECK(draw({ Down(Key::Down) }).focus == oak && library == oak && !project);
  CHECK(draw({ { 0, EventGamepadButton{ 1, GamepadButton::Down, true } } }).focus == oak);
  CHECK(ui.Perform(forest, GUIAction::Focus));
  CHECK(draw({ Down(Key::Up) }).focus == forest && !project);
  auto menu = draw({ Down(Key::Menu) });
  CHECK(menu.consumed[0] && Find(menu, "Add folder").focused);
  CHECK(std::ranges::find(menu.elements, "Add file", &GUIElement::name) == menu.elements.end());
  CHECK(draw({ Down(Key::Escape) }).focus == forest);
}
void Table() {
  GUIContext ui;
  GUIColumn columns[] = { { 1, "File", 100 }, { 2, "Size", 60 } };
  GUISort sort{};
  float offset = 0;
  GUITable table;
  auto draw = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    table = ui.Table("Table", { 0, 0, 200, 120 }, columns, sort, 1000000, 20, offset);
    ui.BeginGroup("body", table.body);
    for (auto i = table.rows.first; i < table.rows.end; ++i) {
      ui.Label(std::to_string(i), { .bounds = table.Cell(columns, i, 0) });
    }
    ui.EndGroup();
    return ui.EndFrame();
  };
  draw({});
  CHECK(table.rows.first == 0 && table.rows.end == 5);
  draw({ Press(30, 14), Release(30, 14) });
  CHECK(table.changed && sort.column == 1 && !sort.descending);
  draw({ Down(Key::Enter) });
  CHECK(table.changed && sort.descending);
  draw({ Press(96, 10) });
  auto resize = draw({ Release(126, 10) });
  CHECK(columns[0].width == 130);
  CHECK(Find(resize, "File").bounds.width == 124);
  CHECK(Find(resize, "Resize column").bounds == Rectf{ 124, 0, 6, 28 });
  CHECK(Find(resize, "Resize column").value == "130");
  CHECK(Find(resize, "Size").bounds.x == table.Cell(columns, 0, 1).x);
  auto adjacent = draw({ Press(116, 10), Release(116, 10) });
  CHECK(table.changed && !sort.descending && Find(adjacent, "File").focused);
  auto sorted = draw({ Press(148, 10), Release(148, 10) });
  CHECK(table.changed && sort.column == 2 && Find(sorted, "Size").selected);
  CHECK(!Find(sorted, "File").selected && Find(sorted, "File").value.empty());
  draw({ Move(88, 68), { WindowKey, EventScroll{ { 0, -320 }, true } } });
  CHECK(table.rows.first == 16 && table.rows.end == 21 && table.Cell(columns, 16, 1).x == 130);
  Invalid([&] { (void)table.Cell(columns, 1, 1); });
  std::size_t selected = 0;
  std::array<std::string_view, 5> labels{ "A", "B", "C", "D", "E" };
  float scroll = 0;
  auto list = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    ui.ListBox("List", { 0, 0, 120, 56 }, labels, selected, scroll);
    return ui.EndFrame();
  };
  list({});
  list({ Press(18, 12), Release(18, 12) });
  list({ Down(Key::Down) });
  CHECK(selected == 1);
  auto end = list({ Down(Key::End) });
  CHECK(selected == 4 && scroll == 84 && Find(end, "E").focused);
  auto up = list({ Down(Key::Up), Down(Key::Up) });
  CHECK(selected == 2 && scroll == 56 && Find(up, "C").focused);
  std::array<std::string_view, 20> choices{};
  choices.fill("Item");
  choices.back() = "Last";
  auto combo = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    ui.Combo("Index", choices, selected);
    return ui.EndFrame();
  };
  combo({});
  combo({ Press(12, 12), Release(12, 12) });
  CHECK(Find(combo({ Down(Key::End) }), "Last").focused);
  combo({ Down(Key::Up), Down(Key::Enter) });
  CHECK(selected == 18);
  combo({ Down(Key::Enter) });
  CHECK(combo({ Press(500, 400) }).consumed[0]);
  CHECK(combo({ Release(500, 400) }).consumed[0]);
  std::string tooLong(1 << 20, 'a');
  std::string_view excess[] = { tooLong };
  selected = 0;
  ui.BeginFrame(Frame());
  Invalid([&] { ui.Combo("Too long", excess, selected); });
  ui.Cancel();
}
void RowHighlights() {
  const std::string_view names[]{ "First", "Second", "Third" };
  const Rectf list{ 14.25f, 10.5f, 140, 56 };
  for (const float scale : { 1.f, 1.25f, 1.5f, 2.f }) {
    const GUITheme theme{ .mode = GUIThemeMode::Dark, .reducedMotion = true };
    const auto palette = ResolveGUITheme(theme);
    GUIContext ui{ theme };
    std::size_t selection{};
    float offset{};
    auto draw = [&](std::initializer_list<Event> events) {
      auto input = Frame(events);
      input.scale = scale;
      ui.BeginFrame(input);
      ui.ListBox("List", list, names, selection, offset);
      return ui.EndFrame();
    };
    auto highlight = [&](const GUIFrame &frame, float center) {
      CHECK(std::ranges::count(frame.draws, palette.selected, &GUIDraw::color) == 1);
      const auto &paint = *std::ranges::find(frame.draws, palette.selected, &GUIDraw::color);
      CHECK(paint.kind == GUIDrawKind::Rectangle && paint.radius > 0);
      const auto r = paint.bounds;
      CHECK(std::abs(r.y + r.height / 2 - center) * scale <= .501f);
      CHECK(r.x > paint.clip.x && r.x + r.width < paint.clip.x + paint.clip.width);
      CHECK(r.y >= paint.clip.y && r.y + r.height <= paint.clip.y + paint.clip.height);
      CHECK(
          std::ranges::none_of(frame.draws, [&](const GUIDraw &d) { return d.color == palette.selection; }));
      const auto text = std::ranges::find(frame.draws, names[selection], &GUIDraw::text);
      CHECK(text != frame.draws.end() && text->color == palette.text);
    };
    highlight(draw({}), list.y + 14);
    auto second = draw({ Press(40, 50), Release(40, 50) });
    CHECK(selection == 1 && Find(second, "Second").selected && !Find(second, "First").selected);
    CHECK(std::ranges::find(second.draws, palette.focused, &GUIDraw::color) != second.draws.end());
    highlight(second, list.y + 42);
    auto end = draw({ Down(Key::End) });
    CHECK(selection == 2 && offset == 28);
    highlight(end, list.y + 42);
  }
}
void PopupSpacing() {
  GUITheme theme{ .reducedMotion = true };
  theme.style.fontSize = 18;
  theme.style.padding = Size2f{ 12, 8 };
  theme.style.margin = Size2f{ 1, 2 };
  const auto p = ResolveGUITheme(theme);
  GUIContext ui{ theme };
  const std::string_view choices[]{ "Teal", "Ochre" };
  std::size_t selected{};
  Color color{ 32, 129, 155, 255 };
  auto draw = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    ui.Combo("Ink", choices, selected, { .bounds = Rectf{ 12, 420, 230, 44 } });
    ui.ColorPicker("Pigment", color, { .bounds = Rectf{ 300, 420, 228, 44 } });
    return ui.EndFrame();
  };
  auto initial = draw({});
  auto swatch = std::ranges::find(initial.draws, color, &GUIDraw::color);
  auto caption = std::ranges::find(initial.draws, "Pigment", &GUIDraw::text);
  CHECK(swatch != initial.draws.end() && caption != initial.draws.end());
  CHECK(caption->clip.x >= swatch->bounds.x + swatch->bounds.width + p.gap);
  auto menu = draw({ Press(60, 440), Release(60, 440) });
  const auto popup = Find(menu, "choices").bounds;
  const auto top = Find(menu, "Teal").bounds, bottom = Find(menu, "Ochre").bounds;
  CHECK(popup.y + popup.height < Find(menu, "Ink").bounds.y);
  CHECK(top.x > popup.x && top.y > popup.y && top.height == bottom.height);
  CHECK(top.y - popup.y == popup.y + popup.height - bottom.y - bottom.height);
  auto changed = draw({ Down(Key::Down), Down(Key::Enter) });
  CHECK(selected == 1 && Find(changed, "Ink").value == "Ochre");
  CHECK(!Find(changed, "Teal").selected && Find(changed, "Ochre").selected);
  auto picker = draw({ Press(330, 440), Release(330, 440) });
  const auto panel = Find(picker, "picker").bounds;
  const auto red = Find(picker, "Red").bounds, alpha = Find(picker, "Alpha").bounds;
  CHECK(panel.y + panel.height < Find(picker, "Pigment").bounds.y);
  CHECK(red.y - panel.y == p.padding.y + p.margin.y);
  CHECK(alpha.height == red.height && alpha.y == red.y + 3 * (red.height + 2 * p.margin.y + p.gap));
  CHECK(panel.y + panel.height - alpha.y - alpha.height == p.padding.y + p.margin.y);
  auto updated = draw({ Down(Key::Right) });
  CHECK(color.r > 32 && std::ranges::find(updated.draws, color, &GUIDraw::color) != updated.draws.end());
}
void FilteredTree() {
  GUIContext ui;
  std::vector<GUIId> records;
  for (GUIId id = 1; id <= 10000; ++id) {
    records.push_back(id);
  }
  GUIId selection{};
  std::size_t first = 4998;
  auto tree = [&](std::initializer_list<Event> events = {}) {
    ui.BeginFrame(Frame(events));
    const Rectf bounds{ 0, 0, 200, 107 };
    ui.BeginGroup("Files", bounds);
    auto visible = VisibleGUIRows(records.size(), 24, 24.f * first, bounds.height);
    for (auto i = visible.first; i < visible.end; ++i) {
      ui.PushId(records[i]);
      const Rectf row{ 0, (i - first) * 24.f, 200, 24 };
      auto name = std::to_string(records[i]);
      ui.TreeItem(name, 1, nullptr, selection, { .key = "row", .bounds = row });
      ui.DragSource({ 1, records[i], name });
      ui.DropTarget("row", row, 1);
      ui.PopId();
    }
    ui.EndGroup();
    return ui.EndFrame();
  };
  auto initial = tree();
  CHECK(initial.elements.size() == 5 && initial.elements.back().bounds.height == 11);
  const auto key = Find(initial, "5000").id;
  tree({ Press(50, 36), Release(50, 36) });
  CHECK(selection == key);
  std::erase_if(records, [](auto id) { return id % 2; });
  std::ranges::reverse(records);
  first = 2498;
  auto filtered = tree();
  CHECK(Find(filtered, "5000").selected && filtered.focus == key);
  auto moved = tree({ Down(Key::Down) });
  CHECK(Find(moved, "4998").focused && selection == Find(moved, "4998").id);
  auto drop = tree({ Press(50, 60), Move(50, 93), Release(50, 93), Move(50, 12) }).drop;
  CHECK(drop && drop->target == selection && drop->payload.item == 5000 && drop->after);
  CHECK(drop->position == Point2f{ 50, 93 });
  std::erase(records, drop->payload.item);
  records.insert(std::ranges::find(records, 4998) + (drop->after ? 1 : 0), drop->payload.item);
  auto reordered = tree();
  CHECK(Find(reordered, "5000").bounds.y == 72 && Find(reordered, "5000").id == key);
  CHECK(!reordered.drop);
}
void Transfers() {
  GUIContext ui;
  bool incompatible = false, show = true, clipped = false, accept = true, sourceActivated = false;
  GUIId outer = 0, inner = 0;
  float offset = 0;
  auto draw = [&](std::initializer_list<Event> events) {
    ui.BeginFrame(Frame(events));
    if (show) {
      sourceActivated = ui.Button("Tree", { .bounds = Rectf{ 5, clipped ? -50.f : 5.f, 85, 40 } });
      ui.DragSource({ 3, 55, "Leaf" });
    }
    outer = ui.Id("outer");
    ui.DropTarget("outer", { 150, 10, 180, 180 }, 3);
    ui.BeginGroup("inner-scope", { 200, 30, 110, 110 });
    inner = ui.Id("inner");
    ui.DropTarget("inner", { 220, 40, 70, 80 }, incompatible ? 4 : 3, accept);
    ui.EndGroup();
    ui.BeginScroll("Scroll", { 340, 100, 160, 120 }, 1000, offset);
    ui.EndGroup();
    return ui.EndFrame();
  };
  draw({});
  auto drag = [&] {
    draw({ Press(40, 20) });
    auto preview = draw({ Move(240, 110) });
    CHECK(!preview.drop && preview.draws.back().text == "Leaf");
  };
  drag();
  auto drop = draw({ Release(240, 110) });
  CHECK(drop.drop && drop.drop->target == inner && drop.drop->after && drop.drop->payload.item == 55 &&
        !sourceActivated);
  CHECK(!draw({}).drop);
  incompatible = true;
  drag();
  CHECK(!draw({ Release(240, 110) }).drop);
  incompatible = false;
  accept = false;
  drag();
  CHECK(!draw({ Release(240, 110) }).drop);
  accept = true;
  drag();
  CHECK(draw({ Release(180, 110) }).drop->target == outer);
  drag();
  draw({ Down(Key::Escape) });
  CHECK(!draw({ Release(240, 110) }).drop);
  drag();
  show = false;
  CHECK(!draw({ Release(240, 110) }).drop);
  show = true;
  draw({});
  drag();
  clipped = true;
  CHECK(!draw({ Release(240, 110) }).drop);
  clipped = false;
  draw({});
  drag();
  auto edge = draw({ Move(375, 216) });
  CHECK(offset > 0 && edge.redraw);
  CHECK(!draw({ { WindowKey, EventFocus{ false } }, Release(240, 110) }).drop);
  draw({ { WindowKey, EventFocus{ true } } });
  CHECK(draw({ Press(40, 20), Move(240, 110), Release(240, 110) }).drop);
}
} // namespace
int main() {
  Modal();
  OverlappingPanels();
  Navigation();
  MenuAlignment();
  SplitButton();
  IndependentTrees();
  Table();
  RowHighlights();
  PopupSpacing();
  FilteredTree();
  Transfers();
}

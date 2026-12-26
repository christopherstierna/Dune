#pragma once

#include "Graph.hpp"

#include <filesystem>
#include <iostream>

#include <Dune/Core/File.hpp>
#include <Dune/Core/System.hpp>

namespace studio {
enum Panel : GUIId { Library = 1, Canvas, Notes, Controls, Data, Inspector, Theme, Diagnostics };
constexpr GUIId Keys[]{ Library, Canvas, Notes, Controls, Data, Inspector, Theme, Diagnostics };
constexpr GUIPanel Panels[] = { { Library, "Library" }, { Canvas, "Canvas" },
                                { Notes, "Notes" },     { Controls, "Controls" },
                                { Data, "Table" },      { Inspector, "Inspector" },
                                { Theme, "Theme" },     { Diagnostics, "Metrics" } };
constexpr Rectf WorkArea(Size2f size) {
  return { 12, 60, std::max(1.f, size.x - 24), std::max(1.f, size.y - 96) };
}
constexpr std::array<std::string_view, 3> Modes{ "System", "Light", "Dark" };

class Studio {
public:
  GUITheme theme;
  GUIWorkspace space;
  Graph graph;
  Rectf canvas{};
  std::size_t mode{};
  std::size_t draws{}, elements{};
  GUIId lastFocus{};
  bool refresh{};
  std::optional<std::filesystem::path> path;

  Studio() {
    Reset();
  }
  void Reset() {
    space = ResetGUIWorkspace(Keys).value();
    DockGUIPanel(space, Library, Canvas, GUIDockSide::Left).value();
    DockGUIPanel(space, Inspector, Canvas, GUIDockSide::Right).value();
    DockGUIPanel(space, Theme, Inspector).value();
    DockGUIPanel(space, Diagnostics, Inspector).value();
    for (auto &node : space.nodes) {
      if (node.tabs.empty()) {
        node.ratio = node.axis == GUIAxis::Vertical ? .5f : .69f;
      }
      if (std::ranges::find(node.tabs, Canvas) != node.tabs.end()) {
        node.active = Canvas;
      }
      if (std::ranges::find(node.tabs, Inspector) != node.tabs.end()) {
        node.active = Inspector;
      }
    }
    space.nodes.front().ratio = .2f;
    graph.fit = true;
    refresh = true;
  }

  void Load(Size2f size) {
    if (!path || !std::filesystem::exists(*path)) {
      return;
    }
    auto text = ReadText(*path, 65536);
    if (!text) {
      throw std::runtime_error(text.error().Message());
    }
    auto area = WorkArea(size);
    auto layout = RestoreGUIWorkspace(*text, Keys, { area.width, area.height });
    if (!layout) {
      throw std::runtime_error(layout.error().Message());
    }
    space = std::move(*layout);
  }
  void Save() {
    if (!path) {
      return;
    }
    auto text = SaveGUIWorkspace(space);
    if (!text) {
      throw std::runtime_error(text.error().Message());
    }
    if (!path->parent_path().empty()) {
      std::filesystem::create_directories(path->parent_path());
    }
    auto result = WriteText(*path, *text, WriteMode::Atomic);
    if (!result) {
      throw std::runtime_error(result.error().Message());
    }
    graph.message = "Saved panel layout.";
  }
  void Select(Panel key) {
    for (auto &node : space.nodes) {
      if (std::ranges::find(node.tabs, key) != node.tabs.end()) {
        node.active = key;
      }
    }
    refresh = true;
  }
  void ShowButtons() {
    Select(Controls);
    galleryPage = 1;
  }
  void Prepare(Renderer &renderer) {
    if (!logo) {
      logo = renderer.CreateTexture(Logo()).value();
      renderer.BindGUIImage(Brand, *logo);
    }
    auto *node = graph.Selected();
    auto pigment = node ? node->color : Colors[0];
    const auto intensity = node ? node->intensity : 70;
    if (!preview || pigment != lastColor || intensity != lastIntensity) {
      auto image = Swatch(pigment, intensity);
      if (!preview) {
        preview = renderer.CreateTexture(image).value();
        renderer.BindGUIImage(Preview, *preview);
      } else {
        renderer.UpdateTexture(*preview, image).value();
      }
      lastColor = pigment;
      lastIntensity = intensity;
    }
  }
  void Submit(GUIContext &ui, Size2f size) {
    refresh = false;
    const auto area = WorkArea(size);
    const bool compact = size.x < 926;
    const auto chrome = std::min(ui.Style().fontSize, 14.f);
    ui.PushStyle({ .fontSize = chrome, .gap = 8 });
    ui.PushStyle({ .padding = Size2f{ compact ? 6.f : 10.f, 6 } });
    const float modeWidth = compact ? 160.f : 224.f;
    const float modeX = size.x - 16 - modeWidth;
    ui.BeginGroup("Top", { 16, 14, std::max(size.x - 32, 1.f), 32 });
    ui.Image(Brand, "Studio", { .bounds = Rectf{ 16, 14, 32, 32 } });
    ui.Label("Dune Studio", { .bounds = Rectf{ 60, 14, 132, 32 }, .style = { .fontSize = 20 } });
    ui.BeginGroup("Actions", { 196, 14, std::clamp(modeX - 212, 1.f, 416.f), 32 });
    ui.BeginMenuBar("Commands", 4);
    const Command workspace[] = { { .id = 1, .label = "Reset panels" },
                                  { .id = 2, .label = "Save layout", .enabled = path.has_value() },
                                  { .id = 3, .label = "Workspace help" } };
    const Command edit[] = { { .id = 4, .label = "Undo graph", .enabled = !graph.undo.empty() },
                             { .id = 5, .label = "Redo graph", .enabled = !graph.redo.empty() } };
    if (auto command = ui.Menu("Workspace", workspace)) {
      Execute(ui, *command);
    }
    if (auto command = ui.Menu("Edit", edit)) {
      Execute(ui, *command);
    }
    if (ui.Button("Controls")) {
      Select(Controls);
    }
    if (ui.Button("Reset view")) {
      graph.fit = true;
    }
    ui.EndGroup();
    ui.EndGroup();
    if (ui.Combo(compact ? "Mode" : "Appearance", Modes, mode,
                 { .key = "Appearance", .bounds = Rectf{ modeX, 14, modeWidth, 32 } })) {
      theme.mode = static_cast<GUIThemeMode>(mode);
      refresh = true;
    }
    ui.EndGroup();
    ui.PopStyle();

    canvas = {};
    auto panels = std::to_array(Panels);
    if (compact) {
      panels[Inspector - 1].title = "Details";
      panels[Diagnostics - 1].title = "Stats";
    }
    auto placement = ui.DockSpace("Workspace", area, space, panels);
    ui.PopStyle();
    if (!placement) {
      throw std::runtime_error(placement.error().Message());
    }
    for (const auto &panel : *placement) {
      ui.BeginDockPanel(panel);
      auto available = ui.Available();
      if (available.width > 20 && available.height > 20) {
        switch (panel.panel) {
        case Library:
          Files(ui);
          break;
        case Canvas:
          CanvasPanel(ui);
          break;
        case Inspector:
          Properties(ui);
          break;
        case Theme:
          Themes(ui);
          break;
        case Notes:
          Editor(ui);
          break;
        case Controls:
          Gallery(ui, size);
          break;
        case Data:
          Rows(ui);
          break;
        case Diagnostics:
          Metrics(ui);
          break;
        }
      }
      ui.EndGroup();
    }
    auto p = ui.Style();
    ui.PushStyle({ .fontSize = 13, .text = p.secondary });
    const auto summary = std::to_string(graph.data.materials.size()) + " nodes    ·    " +
                         std::to_string(graph.data.links.size()) + " links    ·    " +
                         std::to_string(static_cast<unsigned>(graph.view.zoom * 100)) + "%";
    const auto summaryWidth = ui.Measure(summary).x;
    ui.Label(graph.message,
             { .bounds = Rectf{ 24, size.y - 36, std::max(1.f, size.x - 64 - summaryWidth), 36 } });
    ui.Label(summary, { .bounds = Rectf{ size.x - 24 - summaryWidth, size.y - 36, summaryWidth, 36 } });
    ui.PopStyle();
    if (floatTools) {
      ui.BeginFloating("Quick tools", floating);
      if (ui.Button("Reset zoom")) {
        graph.fit = true;
      }
      if (ui.Button("Close tools")) {
        floatTools = false;
        refresh = true;
      }
      ui.EndGroup();
    }
    constexpr auto instructions =
        "Drag tabs onto a panel edge to split, onto a title to group, or onto their own page to "
        "float. Drag from Library to add a material. Use the wheel to zoom, Space and drag to pan, "
        "and drag empty space to select. Click a link to remove it.";
    if (help) {
      ui.OpenPopup("Help", true);
      // Measure the wrapping instructions only when opening the dialog.
      helpSize = { 448, 24 + 28 + ui.Measure(instructions, 448 - 24).y + 2 * p.gap + FieldHeight(p) };
      help = false;
    }
    if (ui.BeginPopup("Help",
                      AnchorGUI({ 0, 0, size.x, size.y }, helpSize, GUIAlign::Center, GUIAlign::Center))) {
      Heading(ui, "Working in Studio");
      ui.Label(instructions);
      if (ui.Button("Done", { .variant = GUIButtonStyle::Primary })) {
        ui.ClosePopup();
      }
      ui.EndPopup();
    }
  }
  void Complete(const GUIFrame &frame) {
    if (frame.drop && frame.drop->payload.type == Materials && !canvas.Empty()) {
      graph.Insert(frame.drop->payload.item,
                   graph.view.ToGraph(canvas, frame.drop->position) - Point2f{ 75, 30 });
      Select(Inspector);
    }
    draws = frame.draws.size();
    elements = frame.elements.size();
    lastFocus = frame.focus;
    if (frame.error) {
      std::cerr << frame.error->Message() << '\n';
    }
  }

private:
  std::optional<Texture> preview, logo;
  Color lastColor{};
  float lastIntensity{};
  TextBuffer search, rename{ "", { .bytes = 1024 } },
      notes{ "# Material study\n\nSelect a material on the canvas and change its color in "
             "Inspector.\n\n日本語   العربية   👩🏽‍💻" };
  TextBuffer quantity{ "24" }, password, plain;
  GUIId editing{}, asset{};
  bool branch = true, more = true, help = false, autoSave = true, snap = false, section = true,
       advanced = false;
  float tableScroll{}, listScroll{}, split = .55f;
  // Measure the submitted column. Reflow once when content, type size or panel width changes.
  struct Column {
    float height{}, offset{}, start{};
    void Begin(GUIContext &ui, std::string_view key) {
      ui.BeginScroll(key, ui.Available(), height, offset);
      start = ui.Available().y;
    }
    void End(GUIContext &ui, bool &refresh) {
      // The final control already has the panel's bottom padding below it.
      const auto measured = std::max(0.f, ui.Available().y - start - ui.Style().gap);
      if (std::abs(height - measured) > .25f) {
        height = measured;
        refresh = true;
      }
      ui.EndGroup();
    }
  };
  Column library{ 560 }, properties{ 518 }, themes{ 565 }, gallery{ 775 }, samples{ 515 }, metrics{ 390 };
  std::size_t galleryPage{}, buttonStyle = 1, buttonSize = 1, material{};
  bool showLabel = true, disablePreview{};
  float gain = 72, speed = 1;
  int quality = 2;
  std::size_t item{}, tab{}, choice{};
  Color color = Colors[0];
  GUIColumn columns[3]{ { 1, "Name", 212 }, { 2, "Size", 146 }, { 3, "Version", 130 } };
  float tableWidth{};
  Size2f helpSize{};
  GUISort sort{ 1, false };
  std::vector<unsigned> order;
  Rectf floating{ 310, 230, 285, 175 };
  bool floatTools = false;

  static void Heading(GUIContext &ui, std::string_view text) {
    ui.Label(text, { .style = { .fontSize = 18 } });
  }
  static void Hint(GUIContext &ui, std::string_view text) {
    ui.Label(text, { .style = { .fontSize = 13, .text = ui.Style().secondary } });
  }
  static float LineHeight(const GUIPalette &style) {
    return std::ceil(style.fontSize * 1.4f);
  }
  static float FieldHeight(const GUIPalette &style) {
    return std::max(32.f, LineHeight(style) + 2 * style.padding.y);
  }
  void Execute(GUIContext &, CommandId command) {
    if (command == 1) {
      Reset();
    }
    if (command == 2) {
      Save();
    }
    if (command == 3) {
      help = true;
    }
    if (command == 4) {
      graph.Undo();
    }
    if (command == 5) {
      graph.Redo();
    }
    refresh = true;
  }
  void Files(GUIContext &ui) {
    library.Begin(ui, "Files");
    const auto width = ui.Available().width;
    ui.TextField("Filter materials", search, GUIField::Search,
                 width < ui.Measure("Find a material").x + 48 ? "Search" : "Find a material");
    const unsigned depth = width < 140 ? 0 : 1;
    ui.Separator();
    ui.PushStyle({ .padding = Size2f{ 4, ui.Style().padding.y }, .gap = ui.Style().gap * .5f });
    ui.TreeItem("Materials", 0, &branch, asset);
    if (branch) {
      ui.PushStyle({ .fontSize = 18 });
      const auto dot = ui.Measure("●");
      ui.PopStyle();
      for (std::size_t i = 0; i < Names.size(); ++i) {
        if (!Names[i].contains(search.Text())) {
          continue;
        }
        ui.PushId(i + 1);
        ui.TreeItem(Names[i], depth, nullptr, asset, { .key = "material" });
        auto row = ui.LastBounds();
        ui.DragSource({ Materials, i + 1, std::string(Names[i]) });
        Rectf mark{ row.x + 16 * depth, row.y, 24, row.height };
        ui.Label("●", { .bounds = AnchorGUI(mark, dot, GUIAlign::Center, GUIAlign::Center),
                        .style = { .fontSize = 18, .text = Colors[i] } });
        ui.PopId();
      }
    }
    ui.TreeItem("Documents", 0, &more, asset);
    if (more && ui.TreeItem("Study notes", depth, nullptr, asset)) {
      Select(Notes);
    }
    ui.PopStyle();
    ui.Separator();
    Hint(ui, "Drag a material onto the canvas or select one and add a node.");
    if (ui.Button("Add material", { .variant = GUIButtonStyle::Primary })) {
      GUIId selected = 1;
      for (std::size_t i = 0; i < Names.size(); ++i) {
        ui.PushId(i + 1);
        if (ui.Id("material") == asset) {
          selected = i + 1;
        }
        ui.PopId();
      }
      graph.Insert(selected, { 120, 180 });
      Select(Canvas);
    }
    library.End(ui, refresh);
  }
  void CanvasPanel(GUIContext &ui) {
    ui.BeginToolbar("Graph tools", 4);
    if (ui.Button("Undo", { .disabled = graph.undo.empty() })) {
      graph.Undo();
    }
    if (ui.Button("Redo", { .disabled = graph.redo.empty() })) {
      graph.Redo();
    }
    if (ui.Button("Fit graph")) {
      graph.fit = true;
    }
    if (ui.Button("Add node")) {
      graph.Insert(3, { 120, 180 });
    }
    ui.EndGroup();
    canvas = ui.Available();
    auto area = canvas;
    area.height = std::max(1.f, area.height - 36);
    canvas = area;
    if (canvas.width > 1 && canvas.height > 1) {
      graph.Draw(ui, canvas);
      ui.DropTarget("Add material", canvas, Materials);
      const Command menu[] = { { .id = 4, .label = "Undo graph", .enabled = !graph.undo.empty() },
                               { .id = 5, .label = "Redo graph", .enabled = !graph.redo.empty() },
                               { .id = 3, .label = "Canvas help" } };
      if (auto id = ui.ContextMenu("Canvas menu", canvas, menu)) {
        Execute(ui, *id);
      }
    }
    ui.Label(area.width < 460
                 ? "Scroll to zoom  ·  Space + drag to pan  ·  Drag pins to link"
                 : "Scroll to zoom    ·    Space + drag to pan    ·    Drag between pins to link",
             { .bounds = Rectf{ area.x + 4, area.y + area.height + 4, std::max(1.f, area.width - 8), 32 },
               .style = { .fontSize = 13, .text = ui.Style().secondary } });
  }
  void Properties(GUIContext &ui) {
    properties.Begin(ui, "Properties");
    auto *node = graph.Selected();
    if (!node) {
      Hint(ui, "Select a node to edit its properties.");
      properties.End(ui, refresh);
      editing = 0;
      return;
    }
    if (editing != node->id || rename.Text() != node->name) {
      editing = node->id;
      rename.SetText(node->name).value();
    }
    ui.PushId(node->id);
    Heading(ui, node->name.empty() ? "Untitled" : node->name);
    const auto width = std::min(288.f, ui.Available().width);
    auto slot = ui.Space(width * .5f);
    ui.Image(Preview, "Material preview",
             { .bounds = AnchorGUI(slot, { width, width * .5f }, GUIAlign::Center, GUIAlign::Center) });
    ui.Separator();
    ui.Label("Name",
             { .style = { .fontSize = 13, .gap = ui.Style().gap * .5f, .text = ui.Style().secondary } });
    if (ui.TextField("Material name", rename, GUIField::SingleLine, "Material name").changed) {
      graph.Save();
      node->name = rename.Text();
      refresh = true;
    }
    bool enabled = node->active;
    if (ui.Switch("Enabled", enabled)) {
      graph.Save();
      node->active = enabled;
    }
    auto intensity = node->intensity;
    if (ui.Slider("Sheen", intensity, 0, 100, { .disabled = !enabled })) {
      graph.Save();
      node->intensity = intensity;
      refresh = true;
    }
    auto pigment = node->color;
    if (ui.ColorPicker("Pigment", pigment, { .disabled = !enabled })) {
      graph.Save();
      node->color = pigment;
      refresh = true;
    }
    ui.Separator();
    if (ui.Disclosure("Transform", advanced)) {
      auto position = node->position;
      ui.BeginGrid("Position", 2, FieldHeight(ui.Style()), 96);
      ui.DragNumber("X", position.x, -10000, 10000, 1);
      ui.DragNumber("Y", position.y, -10000, 10000, 1);
      ui.EndGroup();
      if (position != node->position) {
        graph.Save();
        node->position = position;
        refresh = true;
      }
    }
    if (ui.Button("Remove node", { .variant = GUIButtonStyle::Danger })) {
      graph.Apply({ .remove = { node->id } });
      refresh = true;
    }
    ui.PopId();
    properties.End(ui, refresh);
  }
  void Themes(GUIContext &ui) {
    themes.Begin(ui, "Theme editor");
    Heading(ui, "Live theme");
    Hint(ui, "The system supplies any colors you leave unchanged.");
    if (ui.Combo("Mode", Modes, mode)) {
      theme.mode = static_cast<GUIThemeMode>(mode);
      refresh = true;
    }
    auto palette = ui.Style();
    auto accent = palette.accent;
    if (ui.ColorPicker("Accent", accent)) {
      theme.style.accent = accent;
      refresh = true;
    }
    if (ui.Slider("Corner radius", palette.radius, 0, 16)) {
      theme.style.radius = palette.radius;
      refresh = true;
    }
    if (ui.Slider("Text size", palette.fontSize, 11, 18)) {
      theme.style.fontSize = palette.fontSize;
      refresh = true;
    }
    if (ui.Slider("Gap", palette.gap, 3, 14)) {
      theme.style.gap = palette.gap;
      refresh = true;
    }
    if (ui.Switch("Reduce motion", theme.reducedMotion)) {
      refresh = true;
    }
    if (ui.Switch("Increase contrast", theme.highContrast)) {
      refresh = true;
    }
    ui.Separator();
    ui.PushStyle({ .radius = 12, .accent = Color{ 105, 70, 201 } });
    if (ui.Button("Open notes", { .variant = GUIButtonStyle::Primary })) {
      Select(Notes);
    }
    ui.PopStyle();
    if (ui.Button("Restore system defaults")) {
      theme = {};
      mode = 0;
      refresh = true;
    }
    themes.End(ui, refresh);
  }
  void Editor(GUIContext &ui) {
    Heading(ui, "Study notes");
    Hint(ui, "Select, type, paste or undo. Composition stays separate until committed.");
    ui.TextField("Notes", notes, GUIField::Multiline, "Write a note", { .bounds = ui.Available() });
  }
  void Metrics(GUIContext &ui) {
    metrics.Begin(ui, "Frame metrics");
    Heading(ui, "Frame diagnostics");
    ui.Label(std::to_string(elements) + " visible elements");
    ui.Label(std::to_string(draws) + " drawing commands");
    ui.Label(std::to_string(space.nodes.size()) + " layout nodes");
    ui.Label(std::to_string(space.floating.size()) + " floating panels");
    ui.Separator();
    Hint(ui, "Focused ID");
    ui.Label(lastFocus ? std::to_string(lastFocus) : "None");
    ui.Separator();
    if (ui.Button("Reset panels")) {
      Reset();
    }
    if (ui.Button("Show tools")) {
      floatTools = !floatTools;
    }
    metrics.End(ui, refresh);
  }
  void Buttons(GUIContext &ui) {
    samples.Begin(ui, "Button examples");
    const auto style = ui.Style();
    const auto row = FieldHeight(style);
    struct Variant {
      std::string_view name;
      GUIButtonStyle style;
    };
    constexpr Variant variants[]{
      { "Default", GUIButtonStyle::Default }, { "Primary", GUIButtonStyle::Primary },
      { "Outline", GUIButtonStyle::Outline }, { "Ghost", GUIButtonStyle::Ghost },
      { "Danger", GUIButtonStyle::Danger },   { "Link", GUIButtonStyle::Link }
    };
    constexpr std::string_view sizes[]{ "Small", "Medium", "Large" };
    Hint(ui, "Choose a style and size to try the help button below.");
    ui.BeginGrid("Styles", 3, row, ui.Measure("Primary").x + 2 * style.padding.x);
    for (std::size_t i = 0; i < std::size(variants); ++i) {
      if (ui.Button(variants[i].name, { .variant = variants[i].style })) {
        buttonStyle = i;
        refresh = true;
      }
    }
    ui.EndGroup();
    ui.Separator();
    ui.Label("Size");
    ui.SegmentedControl("Button size", sizes, buttonSize);
    ui.BeginGrid("Options", 2, row, ui.Measure("Disable preview").x + 2 * style.padding.x);
    ui.ToggleButton("Show label", showLabel);
    ui.ToggleButton("Disable preview", disablePreview);
    ui.EndGroup();

    ui.BeginPanel("Button preview", ui.Space(24 + LineHeight(style) + style.gap + row + 8));
    Hint(ui, std::string(variants[buttonStyle].name) + "  ·  " + std::string(sizes[buttonSize]));
    const auto height = LineHeight(style) + 2 * std::array{ 4.f, style.padding.y, 10.f }[buttonSize];
    const auto width = showLabel ? ui.Measure("Studio help").x + 2 * height : height;
    const auto previewBounds =
        AnchorGUI(ui.Available(), { width, height }, GUIAlign::Center, GUIAlign::Center);
    if (ui.IconButton("Studio help", Brand,
                      { .bounds = previewBounds,
                        .disabled = disablePreview,
                        .variant = variants[buttonStyle].style,
                        .size = static_cast<GUIButtonSize>(buttonSize),
                        .showLabel = showLabel })) {
      help = true;
    }
    ui.Tooltip("Open workspace help");
    ui.EndGroup();
    ui.Separator();
    Heading(ui, "Material actions");
    Hint(ui, "Use Previous and Next to browse, or open the arrow menu to add a material directly.");
    constexpr std::string_view actions[]{ "Previous", "Reset", "Next" };
    if (auto action = ui.ButtonGroup("Browse", actions)) {
      const auto step = *action == 0 ? Names.size() - 1 : 1;
      material = *action == 1 ? 0 : (material + step) % Names.size();
      refresh = true;
    }
    const auto add = ui.SplitButton("Add " + std::string(Names[material]), Names,
                                    { .key = "insert", .variant = GUIButtonStyle::Primary });
    if (add.activated || add.choice) {
      material = add.choice.value_or(material);
      graph.Insert(material + 1, { 120, 180 });
      Select(Canvas);
    }
    samples.End(ui, refresh);
  }
  void Gallery(GUIContext &ui, Size2f size) {
    const auto style = ui.Style();
    const auto row = FieldHeight(style);
    const auto header = ui.Space(row);
    constexpr std::string_view pages[]{ "Widgets", "Buttons" };
    const float width = std::max(192.f, 2 * (ui.Measure("Widgets").x + 32));
    const bool title = header.width >= width + 132 + style.gap;
    const auto picker = title ? AnchorGUI(header, { width, row }, GUIAlign::End, GUIAlign::Center) : header;
    ui.SegmentedControl("Gallery page", pages, galleryPage, { .bounds = picker });
    if (title) {
      ui.Label(galleryPage ? "Button styles" : "Settings",
               { .bounds = Rectf{ header.x, header.y, header.width - width - style.gap, row },
                 .style = { .fontSize = 18 } });
    }
    if (galleryPage) {
      Buttons(ui);
      return;
    }
    const auto viewport = ui.Available();
    gallery.Begin(ui, "Gallery");
    ui.BeginGrid("Settings form", 2, row,
                 std::max(144.f, ui.Measure("Document title").x + 2 * style.padding.x));
    ui.Switch("Autosave", autoSave);
    ui.Checkbox("Snap to grid", snap);
    ui.TextField("Title", plain, GUIField::SingleLine, "Document title");
    ui.TextField("Password", password, GUIField::Password, "Password");
    ui.TextField("Count", quantity, GUIField::Numeric, "Count");
    ui.DragNumber("Speed", speed, .1f, 4, .1f);
    ui.EndGroup();
    ui.BeginGrid("Quality", 3, row, ui.Measure("Balanced").x + style.gap + 24);
    ui.Radio("Draft", quality, 0);
    ui.Radio("Balanced", quality, 1);
    ui.Radio("Fine", quality, 2);
    ui.EndGroup();
    ui.Slider("Strength", gain, 0, 100);
    ui.Progress("Preview", gain / 100);
    const GUITrack buttons[]{ {}, { .sizing = GUISizing::Fixed, .value = row }, {} };
    const auto actions = ArrangeGUI(ui.Space(row), GUIAxis::Horizontal, buttons, style.gap);
    if (ui.Button("Apply", { .bounds = actions[0], .variant = GUIButtonStyle::Primary })) {
      ui.OpenPopup("Confirmation", true);
    }
    ui.Tooltip("Apply the current settings");
    const Size2f dialog{ 352, row + LineHeight(style) + style.gap + 24 };
    if (ui.BeginPopup("Confirmation",
                      AnchorGUI({ 0, 0, size.x, size.y }, dialog, GUIAlign::Center, GUIAlign::Center))) {
      ui.Label("Apply these settings?");
      ui.BeginRow("Choices", 2, row);
      // A popup can be closed from any of its descendants.
      if (ui.Button("Cancel")) {
        ui.ClosePopup();
      }
      if (ui.Button("Apply changes", { .variant = GUIButtonStyle::Primary })) {
        graph.message = "Settings applied.";
        ui.ClosePopup();
      }
      ui.EndGroup();
      ui.EndPopup();
    }
    if (ui.ImageButton("Show floating tools", Brand,
                       { .bounds = actions[1], .style = { .padding = Size2f{ 5, 5 } } })) {
      floatTools = !floatTools;
    }
    ui.Tooltip("Show floating tools");
    ui.Button("Unavailable", { .bounds = actions[2], .disabled = true });
    ui.Separator();
    if (ui.Disclosure("Tools and preferences", section)) {
      ui.Tabs("Options", std::span{ Names }.first(3), tab);
      ui.BeginGrid("Select", 2, row, 176);
      if (auto chosen = ui.Dropdown("Presets", Names)) {
        choice = *chosen;
        color = Colors[choice];
      }
      if (ui.Combo("Material", Names, choice)) {
        color = Colors[choice];
      }
      ui.EndGroup();
      ui.ColorPicker("Custom color", color);
      const auto remaining = viewport.height - (ui.Available().y - gallery.start);
      // The preview has a label, a progress bar and a button inside a padded panel.
      const auto minimum = row * 2 + LineHeight(style) + 2 * style.gap + 24;
      auto panes = ui.Split("Resize preview", ui.Space(std::max(minimum, std::min(remaining, 208.f))),
                            GUIAxis::Horizontal, split);
      ui.ListBox("Swatches", panes.first, Names, item, listScroll);
      ui.BeginPanel("Preview", panes.second);
      ui.Label(Names[tab]);
      ui.Progress("Strength", gain / 100);
      if (ui.Button("Use " + std::string(Names[item]),
                    { .style = { .accent = Colors[item] }, .variant = GUIButtonStyle::Primary })) {
        color = Colors[item];
        choice = item;
      }
      ui.EndGroup();
    }
    gallery.End(ui, refresh);
  }
  void Rows(GUIContext &ui) {
    Heading(ui, "Material versions");
    Hint(ui, "100,000 rows. Select a header to sort or drag its right edge to resize.");
    // Fit the initial columns and preserve their relative widths when the dock changes size.
    const auto width = ui.Available().width;
    if (width != tableWidth) {
      tableWidth = width;
      const float total = columns[0].width + columns[1].width + columns[2].width;
      for (auto &column : columns) {
        column.width = std::clamp(column.width / total * (width - 12), 32.f, 8192.f);
      }
    }
    auto table = ui.Table("History", ui.Available(), columns, sort, 100000, 28, tableScroll);
    if (order.empty() || table.changed) {
      if (order.empty()) {
        order.resize(100000);
        for (unsigned i = 0; i < order.size(); ++i) {
          order[i] = i;
        }
      }
      auto less = [&](unsigned a, unsigned b) {
        if (sort.descending) {
          std::swap(a, b);
        }
        if (sort.column == 1 && Names[a % Names.size()] != Names[b % Names.size()]) {
          return Names[a % Names.size()] < Names[b % Names.size()];
        }
        if (sort.column == 2 && a % 1024 != b % 1024) {
          return a % 1024 < b % 1024;
        }
        return a < b;
      };
      std::ranges::sort(order, less);
    }
    ui.BeginGroup("Rows", table.body);
    for (auto i = table.rows.first; i < table.rows.end; ++i) {
      auto row = order[i];
      ui.PushId(row);
      auto cell = [&](unsigned column) {
        return AnchorGUI(table.Cell(columns, i, column), {}, GUIAlign::Stretch, GUIAlign::Stretch, { 6, 0 });
      };
      ui.Label(Names[row % Names.size()], { .bounds = cell(0) });
      ui.Label(std::to_string(1 + row % 1024) + " KiB", { .bounds = cell(1) });
      ui.Label(std::to_string(row + 1), { .bounds = cell(2) });
      ui.PopId();
    }
    ui.EndGroup();
  }
};
} // namespace studio

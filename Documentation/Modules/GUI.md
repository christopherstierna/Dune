# Immediate-mode GUI

Use [GUI](../Reference/GUI/GUI.md) to submit the part of your interface that is visible now. A button returns its activation immediately. Editors change your document. Removing the call removes the control. Your application owns the model, including selection, scroll positions, open sections, panel layout and undo history.

Enable `DUNE_GUI` and link `Dune::GUI` for layout, input and drawing commands. To [draw the controls](#drawing-an-overlay), also enable `DUNE_RENDERER` and link `Dune::Renderer`. Both switches default to off. See [build combinations](../Guides/Build.md#standard-build), the [settings loop](../../Examples/GUI/Settings.cpp) and the [interactive showcase](../../Examples/README.md#immediate-mode-gui).

## Frame loop

Start with one `GUIContext` per window. Keep it on the main thread. A frame consumes a chronological batch of [Window events](Window.md#running-the-event-loop). A control that gains focus partway through the batch receives subsequent text and confirmation keys. If layout moves a field away from a press, the press cannot focus it or direct text into it. The following complete program replays a click without opening a display.

```cpp
#include <array>
#include <Dune/GUI.hpp>

int main() {
  using namespace dune;
  GUIContext ui;
  bool grid = false;
  std::array input{
    Event{ 3, EventMouseButton{ MouseButton::Left, true, { 18, 12 } } },
    Event{ 3, EventMouseButton{ MouseButton::Left, false, { 18, 12 } } }
  };
  ui.BeginFrame({ .size = { 360, 140 }, .window = 3, .events = input });
  ui.Checkbox("Show grid", grid, { .key = "grid" });
  auto frame = ui.EndFrame();
  return grid && frame.consumed[0] && frame.consumed[1] ? 0 : 1;
}
```

For a live window call `ui.BeginFrame(window, events)`. This overload reads the window's stable ID, logical size, content scale, initial [appearance](Services.md) and gamepad routing. It uses the window's attached renderer for text layout automatically. Pass a [text engine](../Reference/GUI/Frame.md#guitextengine) as the third argument to override it. Use a drawable, nonzero viewport. Keep the window, events and any explicit text engine alive through `EndFrame`. Handle close requests in the application and cancel the context before discarding a window mid-gesture.

* Submit each visible control once. Check its return value before proceeding. Omitted controls lose focus and capture. Changing the context's window ID cancels interaction state.
* Use a nonempty `GUIOptions::key` for translated or changing labels. Otherwise the label is the key. Surround each repeated row with `PushId(record.id)` and `PopId()`. Use immutable record keys across sorting and filtering. Groups and panels supply their own scopes. `Id(key)` computes the scoped ID, and `LastId()` retrieves the last interactive ID.
* Read [GUIFrame](../Reference/GUI/Frame.md) before the next submission. Its drawing, element and consumption spans borrow context storage. Draw text shares a frame-owned copy, including when a selection spans many lines. Copy any text you need after the next `BeginFrame`, `Cancel` or context destruction. Check `error` for the first recoverable failure. Forward only events with a zero consumption byte to scene input. Continue processing application lifecycle events and broadcast appearance changes to every context.
* Request a new submission when application state changes. The live overload schedules frames for active transitions and layout updates. Replay loops can advance `GUIInput::time` while `frame.redraw` is set. An idle context needs no periodic drawing.
* Invalid arguments, including duplicate interactive IDs, throw `std::invalid_argument`. Unbalanced calls throw `std::logic_error`. Call `Cancel()` to abandon a partial frame. Your earlier edits remain applied. Replay accepts up to 65,536 events, positive extents up to ten million logical units and a scale in (0, 16].

## Controls and layout

All bounds use logical client coordinates with the origin at top left. The right and bottom edges are exclusive. Nested groups intersect their clips. The resulting rectangle limits both drawing and interaction. `GUIOptions::bounds` places an item explicitly without advancing the flow. Reserve its slot with `Space` when mixing explicit and flowing controls. A narrow single-line control shortens the visible caption at a grapheme boundary and adds an ellipsis when it fits. The accessible name and stable ID still use the full input. Flow labels wrap.

A standard button or single-line field is 32 logical units tall with the default 14-unit font. A panel leaves 12 units on every side and consecutive controls have an 8-unit gap. Reserve extra space with `margin` only where needed. A flow item adds its vertical margins to the requested height. A grid takes both margins out of the assigned cell. Use `Available()` inside the panel to size a scroll area or grid, as in [Settings](../../Examples/GUI/Settings.cpp).

Tab backgrounds sit inside their cells. The whole cell responds to a click, including the space around the highlight. Arrow keys update the selected page, accessible selection and highlight together. A dock with just one tab shows its title at the leading edge. You can still drag the title to move the panel.

| Task | Submission |
| --- | --- |
| Measure and arrange | Use `Measure` for intrinsic text, [ArrangeGUI](../Reference/GUI/Layout.md) for a row or column of fixed, intrinsic and weighted flexible tracks, and `AnchorGUI` for alignment within a rectangle. Minimum sizes survive overflow. Clip the result in a group. |
| Build a form | `BeginGroup` starts a clipped column. `BeginPanel` adds a surface and padding. Use `BeginRow` for equal widths, or `BeginGrid` with a minimum cell width to reduce the column count as a pane narrows. End each with `EndGroup`. |
| Present values | Use `Label`, `Image`, `Progress` and `Separator`. Supply a description for images. Call `Tooltip` immediately after the control it describes. |
| Change values | `Button` and `ImageButton` report activation. `Checkbox`, `Switch`, `Radio`, `Slider`, `DragNumber` and `ColorPicker` modify caller-owned values and report changes. Radios in one group share an integer. A drag step is per logical unit. |
| Navigate panels | `Disclosure` returns the new open state. `Tabs` changes the selected index. `Split` returns both panes and adjusts your ratio. `BeginFloating` moves and resizes your rectangle inside the window. |
| Scroll and choose | Give `BeginScroll` a content height and an offset. `Combo` and `ListBox` update an index. `Dropdown` returns a choice on activation. `TreeItem` takes an optional branch flag and a shared selection ID. Submit expanded children with greater depth. Put each tree in its own group to keep arrow-key navigation within that tree. |
| Display many rows | `VisibleGUIRows` returns a half-open range including partial rows. `Table` draws sortable headers, updates column widths and returns the visible body. Sort the application model when `changed` is true. |
| Present actions | `BeginToolbar` and `BeginMenuBar` are rows. `Menu` and `ContextMenu` return an optional [CommandId](Commands.md). Use one dispatch path per action. |

This table submits only the rows that intersect its body. The column, sort state and scroll offset persist outside the frame. The first header activation selects ascending order.

```cpp
#include <Dune/GUI.hpp>

int main() {
  using namespace dune;
  GUIContext ui;
  GUIColumn columns[]{ { 1, "Version", 220 } };
  GUISort sort{};
  float offset = 0;
  constexpr std::size_t count = 100000;
  ui.BeginFrame({ .size = { 260, 360 } });
  auto table = ui.Table("History", ui.Available(), columns, sort, count, 26, offset);
  ui.BeginGroup("Rows", table.body);
  for (auto i = table.rows.first; i < table.rows.end; ++i) {
    auto version = sort.descending ? count - i : i + 1;
    ui.Label(std::to_string(version), { .bounds = table.Cell(columns, i, 0) });
  }
  ui.EndGroup();
  return ui.EndFrame().error ? 1 : 0;
}
```

Tables accept up to 100 million rows and 1,024 columns of width 32 through 8,192. Use a positive row height of at least one unit. List boxes support ten million entries. For very long ranges, floating-point scroll coordinates have limited precision. Page the model into smaller ranges if individual increments must stay exact.

### Buttons

Choose a [button style](../Reference/GUI/GUI.md#guibuttonstyle) with `GUIOptions::variant`. Use `Default` for ordinary actions, `Primary` for the main action and `Outline` for a secondary action with an accent border. `Ghost` leaves the background clear at rest. `Danger` uses the theme’s destructive color. `Link` underlines its caption and returns an activation for the application to handle. It never opens a URL on its own.

| Control | Use it for | Result |
| --- | --- | --- |
| `Button` | One action with a caption | True on activation |
| `IconButton` | A square icon with an accessible label. Set `showLabel` to draw the label beside the icon. | True on activation |
| `ImageButton` | A texture stretched into the padded content area | True on activation |
| `ToggleButton` | An on/off setting displayed as a selected button | Updates your boolean and reports a change |
| `SplitButton` | A main action with a separate arrow for alternatives | `activated` for the main action or a zero-based `choice` for a menu item |
| `SegmentedControl` | A single choice among related options | Updates your selected index and reports a change |
| `ButtonGroup` | A row of independent actions with shared borders | An optional zero-based action index |

The following form keeps its settings in the application. Bind a nonzero image key with [Renderer::BindGUIImage](#drawing-an-overlay) before drawing the icon. A headless replay can submit it without a renderer.

```cpp
#include <Dune/GUI.hpp>

int main() {
  using namespace dune;
  GUIContext ui;
  bool grid = false;
  std::size_t mode = 0;
  constexpr std::string_view modes[]{ "Light", "Dark", "System" };
  constexpr std::string_view actions[]{ "Previous", "Next" };
  constexpr std::string_view presets[]{ "Dark with grid", "System without grid" };

  ui.BeginFrame({ .size = { 360, 260 } });
  ui.SegmentedControl("Appearance", modes, mode);
  ui.ToggleButton("Grid", grid);
  if (auto step = ui.ButtonGroup("Cycle", actions)) {
    mode = (mode + (*step == 0 ? 2 : 1)) % 3;
  }
  if (ui.IconButton("Show grid", 1, { .variant = GUIButtonStyle::Ghost, .showLabel = true })) {
    grid = true;
  }
  auto reset = ui.SplitButton("Reset", presets, { .variant = GUIButtonStyle::Primary });
  if (reset.activated) {
    mode = 0;
    grid = false;
  } else if (reset.choice) {
    mode = *reset.choice + 1;
    grid = *reset.choice == 0;
  }
  return ui.EndFrame().error ? 1 : 0;
}
```

* `GUIButtonSize::Small`, `Medium` and `Large` use heights of 28, 32 and 40 at the default font size. Medium inherits the current padding. Small uses 8 × 4 and Large uses 16 × 10. Explicit local padding, flow height, grid cells and absolute bounds take precedence. An icon-only button takes a square at the leading edge of a flow row when space permits.
* A split button occupies one layout slot. Its main button gets the shortcut and drag source. The arrow has separate focus and opens a scrollable menu. Escape dismisses the menu and restores focus. An empty span leaves only the main button. The menu accepts up to 100,000 alternatives.
* Use a stable group key and keep labels in consistent order. Each position has its own ID. Both connected controls accept 1 to 4,096 labels totaling at most 1 MiB. Tab enters a segmented control at the selected option. Left and Right wrap and change the selection. In a button group the arrows move focus and Space or Enter invokes the focused action. Each action can also receive Tab focus.

Try the [interactive button gallery](../../Examples/README.md#immediate-mode-gui) in Studio.

### Popups and menus

Call `OpenPopup("Confirm", true)` once for a modal. Call `BeginPopup("Confirm", bounds)` in the same scope on every frame. Submit children and pair a successful begin with `EndPopup()`, even when a child calls `ClosePopup()`. Popups escape their enclosing scroll clip. The top popup owns input and restores previous focus on dismissal. Escape cancels a drag first. Outside presses dismiss a nonmodal popup. Up to 32 popups may be nested.

Top-level menu labels are centered in their cells. Popup commands align to the left with space for check marks. Dune-drawn menus accept a span of [commands](Commands.md). Pass the returned ID once to `window.InvokeCommand(id)` for a registered action and check its result. Handle the resulting `EventCommand` in the application. Alternatively, handle the returned ID directly as [Studio](../../Examples/GUI/Showcase/Studio.hpp) does. Register each shortcut in one place. Window can consume native command presses before the GUI sees them. A context menu opens on a secondary press inside the supplied region. The Menu key uses the center of the focused control to choose a region, falling back to the first submitted region when nothing has focus.

## Editing text

Use the same [TextBuffer](TextBuffer.md) each frame. `TextField` returns `GUIEdit::changed` for a committed change and `submitted` for Enter in a one-line field. An empty field can show a placeholder. Search adds a search affordance and leaves filtering to the application. Numeric accepts incomplete decimal prefixes such as a leading sign or exponent. Parse and range-check the final value before applying it.

* Single-line fields center the text, caret and selection together. A compact multiline field reduces vertical padding if that keeps the whole block visible. Content taller than the viewport still scrolls. Pass the actual display scale in `GUIInput::scale` for offscreen drawing so highlights and clipping agree at fractional scales.
* Use `GUIField::Multiline` for wrapped text, Enter and wheel scrolling. Ordinary one-line fields reject multiline commits and pastes. Documents are limited to 1 MiB of valid UTF-8. Window pre-edit is limited to 65,535 bytes. The preview replaces the selection and must fit the same 1 MiB field limit.
* [Window composition](Window.md#editing-text) remains outside the document until commitment. The window's renderer supplies [shaped caret positions and visual selection fragments](Renderer.md#editing-geometry). The live context sets the native candidate rectangle when supported. Replay exposes the clipped logical caret in `frame.candidate`. Set `GUIInput::text` to `&renderer.GUIText()` for shaped geometry during replay. Without a provider, geometry uses a simple cell per grapheme for deterministic tests.
* Primary+A, C, X, V, Z and Y provide selection, clipboard and history shortcuts. Primary+Shift+Z also redoes an edit. Shift extends a selection. Use `GUIInput::clipboard` with a caller-owned string for isolated replay. Its default uses Window's clipboard operations.
* Password fields mask committed and pre-edit graphemes before measurement and drawing. They block copy and cut and expose no value in accessibility snapshots. The application still owns the original document, history and incoming events. Keep them out of logs and persistent workspace snapshots.

## Themes and motion

[GUITheme](../Reference/GUI/Style.md) defaults to System. The live context reads the Window snapshot on first use and applies subsequent `EventAppearanceChanged` events. An appearance change requests redraw when the resolved palette changes. Missing colors use Dune defaults. Explicit Light and Dark fix the base palette. Custom starts with light defaults. System high contrast and reduced motion continue to apply. Use `ResolveGUITheme` to inspect a theme independently.

Set a default theme at construction or supply a replacement for a single frame. Style resolution applies Dune defaults, applicable system colors, the application style, nested `PushStyle` overrides and finally per-control options. Pop each scope with `PopStyle`. Change individual font, spacing, padding, margin, radius, shadow, border or interaction colors. Check custom text and selection pairs for contrast. Use `selected` for row, button and tab backgrounds. Set `selection` and `selectedText` together for highlighted text. The focus indicator fits inside the control. High contrast gives selected tabs and list items a stronger outline. The [live theme editor](../../Examples/GUI/Showcase/Studio.hpp) exercises local and global overrides.

Hover, focus, disclosure and popup transitions each accept a duration in seconds and a Core easing curve. Set duration to zero to snap that transition, or enable reduced motion to snap all transitions. Reversal begins at the current interpolated value. Timings use elapsed monotonic time.

## Input and accessibility

A primary press captures one control. Releasing inside activates an enabled button. Releasing elsewhere cancels its click. The first direct touch uses normalized [Window coordinates](Window.md#mapping-inputs). GUI ignores `EventTouch::indirect` samples and leaves their consumption bytes clear for application gestures. On a Mac trackpad, mouse events control hover, clicks and drags. Resting or lifting a finger alone never presses or releases a widget. Focus loss, touch cancellation, omission and close requests cancel interaction. `GUIFrame::capture` describes GUI routing within a window. Applications retain ownership of [native pointer modes](Window.md#pointer-modes).

Tab and Shift+Tab traverse enabled visible controls. Enter and Space confirm. Arrow keys move through choices or adjust values. Trees, tabs and docked tabs process repeated arrows in order. Home and End reach the ends of lists and menus. Gamepad shoulders traverse focus, the directional pad navigates, South confirms and East cancels. Route global gamepad events to one focused window. A focused editor takes precedence for editing keys.

Each frame exposes visible [GUIElement](../Reference/GUI/Frame.md) records with name, role, value, bounds, state and available actions. Between frames, `ui.Perform(id, action)` accepts a supported action on a current enabled target. Submission rechecks the ID before applying it.

For native assistive access, create one [GUIAccessibility](../Reference/GUI/Accessibility.md) bridge per live window. Keep the bridge on the window thread and destroy it before the window. Check creation and `Publish(frame)` after each completed submission. Call `Dispatch(ui)` before beginning the next frame. It queues actions through `Perform`. Use a wake-aware timed wait. On Linux, periodically service `Dispatch` during idle waits for the private AT-SPI context. The [showcase loop](../../Examples/GUI/Showcase.cpp) handles unavailable services and continues drawing. See [platform coverage](../Backends/Window.md#gui-accessibility).

## Drawing an overlay

Call `renderer.DrawGUI(ui)` after `ui.EndFrame()` and before `renderer.EndFrame()`. Draw your scene first. The [renderer](../Reference/Renderer/Renderer.md#renderer) applies the GUI scale and clipping, then restores the previous [drawing state](Renderer.md#drawing-an-overlay) even on failure. You can also pass the returned frame directly with `renderer.DrawGUI(frame)`. In either case, draw before the next `ui.BeginFrame()`, `ui.Cancel()` or context destruction.

This program draws to an offscreen Software target. It supplies the renderer's text engine explicitly because there is no window.

```cpp
#include <Dune/GUI.hpp>
#include <Dune/Renderer.hpp>

int main() {
  using namespace dune;
  Renderer renderer{ Size2u{ 720, 300 } };
  GUIContext ui;
  bool grid = true;
  float zoom = 1;
  ui.BeginFrame({ .size = { 360, 150 }, .scale = 2, .text = &renderer.GUIText() });
  ui.Checkbox("Show grid", grid);
  ui.Slider("Zoom", zoom, .25f, 4.f);
  if (ui.Button("Reset zoom", { .primary = true })) {
    zoom = 1;
  }
  auto frame = ui.EndFrame();
  renderer.BeginFrame();
  renderer.Clear(Color::White);
  auto drawn = renderer.DrawGUI(ui);
  auto finished = renderer.EndFrame();
  return drawn && finished && !frame.error ? 0 : 1;
}
```

Check `frame.error` for submission errors and both `DrawGUI` and `EndFrame` for rendering errors. `DrawGUI` returns `std::expected<void, Error>`. Drawing outside an active renderer frame, passing a context without a completed frame, missing image keys and unavailable text services can all cause drawing to fail.

For `ui.Image(key, ...)`, call `renderer.BindGUIImage(key, texture)` before drawing. A zero key, an empty texture or a texture from another renderer throws `std::invalid_argument`. The renderer retains the shared texture until you replace the binding, call `renderer.UnbindGUIImage(key)` or destroy the renderer. Moving the renderer preserves bindings and its text cache. The cache keeps up to 512 layouts within a combined pixel and text budget. Larger runs are temporary and can still be drawn within Renderer limits.

## Docking and persistence

A [GUIWorkspace](../Reference/GUI/Workspace.md) is application data. Assign nonzero stable panel IDs across launches. A leaf holds ordered tabs and one active ID. A split divides two children. Floating panels use coordinates relative to the dock space. The following program creates a split, saves it, then restores it at a smaller size with a panel removed.

```cpp
#include <Dune/GUI.hpp>

int main() {
  using namespace dune;
  constexpr GUIId ids[]{ 11, 12, 13 };
  auto layout = ResetGUIWorkspace(ids);
  if (!layout || !DockGUIPanel(*layout, 12, 11, GUIDockSide::Right)) {
    return 1;
  }
  auto saved = SaveGUIWorkspace(*layout);
  if (!saved) {
    return 1;
  }
  constexpr GUIId available[]{ 11, 12 };
  auto restored = RestoreGUIWorkspace(*saved, available, { 720, 500 });
  return restored ? 0 : 1;
}
```

Pass the layout and matching panel descriptors to `DockSpace`. Check the result, call `BeginDockPanel` for each returned placement, submit content by its panel ID, then call `EndGroup`. Drag tabs across a group to reorder, onto an edge to split, or away from a docking target to float. The preview indicates the destination. Click a floating title to bring it forward. If all panels float, drag a title to the center or top edge to rebuild the first dock group. Drag a divider or floating resize handle to resize. Use `FloatGUIPanel` and `DockGUIPanel` for programmatic changes.

Use [bounded file I/O](Core.md) to read at most 65,536 bytes and atomically replace a saved snapshot. The versioned text format needs no DataFormats dependency. Restore checks counts, finite geometry, IDs, nesting, indices, cycles and reachability before building the layout. Limits are 256 panels, 511 tree nodes and 32 levels. Missing panels are pruned, new ones added and floating rectangles fitted to the available size. On a failed restore keep the current layout or reset explicitly. The snapshot contains panel layout only.

### Internal drag and drop

Call `DragSource({type, item, preview})` directly after an interactive source, keeping it present throughout the drag. The type and item are nonzero application keys. Preview labels are limited to 1,024 UTF-8 bytes. Register `DropTarget(key, bounds, type, accept)` inside the desired clip. The highest layer, then deepest group, then last target wins. A rejecting child prevents its parent from receiving that drop. Scroll regions advance near an edge during a drag.

Apply the optional `frame.drop` exactly once after `EndFrame`. It includes the source and target IDs, payload, logical release point and a lower-half flag for reordering. Escape, lost focus, removal of the source and incompatible targets produce no transfer. [Desktop file drops](Window.md#clipboard-and-file-drops) continue to arrive as separate Window events.

## Node editor

Keep nodes, links, selected IDs, an undo stack and [GUIViewport](../Reference/GUI/Nodes.md) in the application. Submit these to `NodeEditor` in one rectangle. The view converts between graph and client coordinates with `ToGraph` and `ToClient`. Use `GUINode::Bounds` to fit the view and `GUIPinPosition` to locate endpoints. [Studio's graph](../../Examples/GUI/Showcase/Graph.hpp) shows the complete interaction and undo path.

* Give nodes and pins stable IDs. Pin IDs must be unique across the graph. Use a nonzero type key per compatible family. Submit each selected ID and each link once. Connect outputs to inputs of the same type on different nodes.
* Scroll to zoom around the pointer. Pan with the middle button or Space and drag. Drag empty space to select a rectangle, drag a selected node to move the group and drag across pins to preview a link. Select two pins in succession with keyboard focus and confirmation. Click a link to propose disconnection. Arrow keys nudge selected nodes with canvas focus. Repeated keys accumulate into a single position per moved node. Delete or Backspace proposes removal.
* Apply the returned `GUIGraphEdit` after validating application rules such as one source per input or acyclicity. A selection replaces the current selection when engaged. Save the previous graph before accepting moves, removals or connections. Zoom and pan update the supplied viewport directly.
* Limits are 4,096 nodes, 16,384 pins, 16,384 links, labels up to 1,024 bytes and zoom from 0.25 to 4. Invalid input graphs throw. Incompatible, same-node or duplicate link attempts report `rejected` without changing the model.

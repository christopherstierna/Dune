# GUI · Dune GUI

[API index](../README.md) · [GUI guide](../../Modules/GUI.md) · [GUI/Settings example](../../../Examples/GUI/Settings.cpp)

Link `Dune::GUI` and include [`<Dune/GUI.hpp>`](../../../Include/Dune/GUI.hpp). Use one context per window. Submit each visible control once per frame on the main thread. Bounds use logical client units. Layout and event replay work without Renderer or a display.

## GUIButtonStyle

```cpp
enum class GUIButtonStyle
```

Button treatment. Link emits a normal activation so the application controls navigation.

| Enumerator | Contract |
| --- | --- |
| `Default` | Neutral fill and border. |
| `Primary` | Solid accent for a prominent action. |
| `Outline` | Accent outline on the panel surface. |
| `Ghost` | Clear background until hovered, pressed or focused. |
| `Danger` | Destructive action using the theme's danger color. |
| `Link` | Underlined action text. |

## GUIButtonSize

```cpp
enum class GUIButtonSize
```

Intrinsic button sizes. With default metrics these are 28, 32 and 40 logical units tall.

`Small` · `Medium` · `Large`

## GUIOptions

```cpp
struct GUIOptions
```

Per-item overrides. Supplied bounds bypass flow layout and still intersect the current clip. A narrow one-line control can shorten its displayed label at a grapheme boundary. Its ID and accessible name use the original input.

| Member | Contract |
| --- | --- |
| `std::string_view key{}` | Stable local identity instead of the visible label. |
| `std::optional<Rectf> bounds{}` | Absolute logical client rectangle. |
| `float height{}` | Flow height excluding margins. Zero uses the control's intrinsic height. |
| `bool disabled{}` | Suppress actions and capture. |
| `bool primary{}` | Accent treatment for a primary action. |
| `bool selected{}` | Paint a selected button. |
| `std::optional<Shortcut> shortcut{}` | First enabled match in submission order activates once. |
| `GUIStyle style{}` | Local overrides. |
| `GUIButtonStyle variant = GUIButtonStyle::Default` | Non-default treatments take precedence over primary. |
| `GUIButtonSize size = GUIButtonSize::Medium` | Button preset. Explicit local padding and height win. |
| `bool showLabel{}` | Draw the IconButton label alongside its icon. |

## GUISplitButtonResult

```cpp
struct GUISplitButtonResult
```

A split button reports either its main action or a zero-based alternative. Both are empty when idle.

| Member | Contract |
| --- | --- |
| `bool activated{}` | The main button was activated. |
| `std::optional<std::size_t> choice{}` | Alternative selected in the popup. |

## GUIField

```cpp
enum class GUIField
```

Numeric accepts a decimal prefix with optional sign, fraction and exponent.

`SingleLine` · `Multiline` · `Numeric` · `Search` · `Password`

## GUIEdit

```cpp
struct GUIEdit
```

Result for a caller-owned document. Selection or pre-edit changes alone are not edits.

| Member | Contract |
| --- | --- |
| `bool changed{}` | Committed content changed. |
| `bool submitted{}` | Enter in a single-line field. |

## GUISplit

```cpp
struct GUISplit
```

Two client areas separated by an interactive divider.

| Member | Contract |
| --- | --- |
| `Rectf first{}, second{}` | Regions on opposite sides of the divider. |

## GUIColumn

```cpp
struct GUIColumn
```

A resizable table column with a stable key independent of display order.

| Member | Contract |
| --- | --- |
| `GUIId id{}` | Nonzero column key. |
| `std::string_view title` | Header text. |
| `float width = 128` | Logical width, at least 32. |
| `bool sortable = true` | Allow header activation. |

## GUISort

```cpp
struct GUISort
```

Application sort request. Reorder the underlying model by stable key.

| Member | Contract |
| --- | --- |
| `GUIId column{}` | Zero for unsorted. |
| `bool descending{}` | Reverse the comparison. |

## GUITable

```cpp
struct GUITable
```

Returned by Table. Submit cells only for the visible rows.

| Member | Contract |
| --- | --- |
| `GUIRange rows{}` | Visible range. |
| `Rectf body{}` | Clip to this rectangle before submitting cells. |
| `float offset{}, rowHeight{}` | Current scroll and stride. |
| `bool changed{}` | Sort order changed. |
| `Rectf Cell(std::span<const GUIColumn> columns, std::size_t row, std::size_t column) const` | Logical rectangle of a cell given the current column widths. |

## GUIContext

See the [frame loop](../../Modules/GUI.md#frame-loop), [controls](../../Modules/GUI.md#controls-and-layout), [buttons](../../Modules/GUI.md#buttons) and [input routing](../../Modules/GUI.md#input-and-accessibility).

```cpp
class GUIContext
```

One immediate-mode context per window. Use on the main thread. No window is needed for replay. Submit visible controls once per frame with unique scoped IDs. Unbalanced calls throw std::logic_error. Invalid geometry or duplicate interactive IDs throw std::invalid_argument. Application data stays external.

| Member | Contract |
| --- | --- |
| `explicit GUIContext(GUITheme theme = {}, SystemAppearance system = {})` | Default to System. An optional initial snapshot enables deterministic replay. |
| `~GUIContext()` | Release owned resources. |
| `GUIContext(const GUIContext &) = delete` | Deleted overload. |
| `GUIContext &operator=(const GUIContext &) = delete` | Deleted overload. |
| `void BeginFrame(GUIInput input, const GUITheme *theme = nullptr)` | Start replay. Pass an optional theme for this frame only. Switching window IDs cancels interactions. |
| `void BeginFrame(Window &window, std::span<const Event> events = {}, GUITextEngine *text = nullptr, const GUITheme *theme = nullptr)` | Read appearance on first use and then follow events. The live window is borrowed through EndFrame. An explicit text engine overrides the window renderer's automatic layout. With neither, use cells. |
| `GUIFrame EndFrame()` | Finish submission. Updates the live IME hint and schedules redraws if needed. Renderer::DrawGUI can draw this context or the returned view until BeginFrame or Cancel. |
| `void Cancel() noexcept` | Abandon a partial frame and cancel interactions. Already returned application edits remain applied. |
| `bool Perform(GUIId id, GUIAction action)` | Queue an advertised action on a visible element of the last completed frame. |
| `void Focus(GUIId id)` | Request keyboard focus on an enabled ID during submission. |
| `GUIId Id(std::string_view key) const` | Hash a key in the current scope. |
| `void PushId(std::string_view key)` | Enter a named or numbered identity scope. Labels in different scopes are independent. |
| `void PushId(GUIId key)` | Enter a stable row or object scope. |
| `void PopId()` | Leave the innermost explicit identity scope. |
| `void PushStyle(const GUIStyle &style)` | Enter an inherited group style. |
| `void PopStyle()` | Restore the previous style. |
| `GUIPalette Style() const` | Current effective values, copied for use by custom content. |
| `Rectf LastBounds() const` | Bounds of the most recently submitted item before clipping. |
| `GUIId LastId() const` | Most recent interactive ID or zero for decoration. |
| `Rectf Available() const` | Remaining client area of this group. |
| `Rectf Space(float height)` | Reserve vertical space or a grid cell, using group margins and spacing. |
| `Size2f Measure(std::string_view text, float width = 0)` | Measure using the current text engine. A positive width enables wrapping. |
| `void BeginGroup(std::string_view key, Rectf bounds, Size2f padding = {})` | Start a clipped column with its own ID scope and optional padding. |
| `void BeginPanel(std::string_view key, Rectf bounds)` | Start a surface with panel insets, by default 12 logical units on each side. |
| `void BeginRow(std::string_view key, unsigned columns, float height)` | Start a fixed-height row of equally sized cells. |
| `void BeginGrid(std::string_view key, unsigned columns, float rowHeight, float minimumWidth = 0)` | Start a grid. Reduce columns to fit minimumWidth. The parent advances by the submitted rows. |
| `void EndGroup()` | End a group, panel, row, grid, scroll region, bar, floating or docked panel. |
| `void BeginScroll(std::string_view key, Rectf bounds, float contentHeight, float &offset)` | Start a scrollable clipped column. Offset is clamped and updated in place. |
| `void BeginFloating(std::string_view title, Rectf &bounds, GUIOptions options = {})` | Move and resize a floating panel by its title and lower right corner. |
| `GUISplit Split(std::string_view key, Rectf bounds, GUIAxis axis, float &ratio)` | Return adjacent regions and update the caller's ratio in [0.05, 0.95]. |
| `bool Disclosure(std::string_view label, bool &expanded, GUIOptions options = {})` | Toggle expanded and return the new open state for conditional submission. |
| `bool Tabs(std::string_view key, std::span<const std::string_view> labels, std::size_t &selected, GUIOptions options = {})` | Select a tab and return true when changed. The full tab cell accepts input, including its unpainted edges. Submit the selected page separately. |
| `void OpenPopup(std::string_view key, bool modal = false)` | Open above existing layers and save focus. A modal requires explicit dismissal or Escape. |
| `bool BeginPopup(std::string_view key, Rectf bounds)` | Start a popup if open. Submit each open popup every frame and pair success with EndPopup. |
| `void ClosePopup()` | Dismiss the innermost open popup and restore focus. |
| `void EndPopup()` | Finish the popup scope, including after ClosePopup. |
| `void Label(std::string_view text, GUIOptions options = {})` | Draw wrapped UTF-8. Flow height follows measured content unless overridden. |
| `void Image(GUIId texture, std::string_view description, GUIOptions options = {})` | Draw a registered texture in the destination rectangle. |
| `bool Button(std::string_view label, GUIOptions options = {})` | Activate once on release inside, shortcut, assistive action or focused confirmation. |
| `bool ImageButton(std::string_view label, GUIId texture, GUIOptions options = {})` | Activate a texture-backed button. The label is its accessible name. |
| `bool IconButton(std::string_view label, GUIId texture, GUIOptions options = {})` | Draw a centered square icon from a nonzero image key. A nonempty label supplies its accessible name. Set showLabel to display the label beside the icon. Returns true on activation. |
| `bool ToggleButton(std::string_view label, bool &value, GUIOptions options = {})` | Toggle a caller-owned value on activation and report a change. The value controls selection. |
| `GUISplitButtonResult SplitButton(std::string_view label, std::span<const std::string_view> items, GUIOptions options = {})` | Run the main action or choose one of up to 100,000 alternatives from a separate arrow button. An empty list leaves just the main action. A shortcut applies to the main action. |
| `bool SegmentedControl(std::string_view key, std::span<const std::string_view> labels, std::size_t &selected, GUIOptions options = {})` | Choose exactly one of 1 to 4,096 connected radio buttons. The initial index must be valid. Returns true on change. Left and Right move the selection and wrap at the ends. Labels total at most 1 MiB. |
| `std::optional<std::size_t> ButtonGroup(std::string_view key, std::span<const std::string_view> labels, GUIOptions options = {})` | Submit 1 to 4,096 connected actions in one layout slot. Return the activated zero-based index. Each action has its own identity within key, scoped by position. Labels total at most 1 MiB. |
| `bool Checkbox(std::string_view label, bool &value, GUIOptions options = {})` | Toggle a check mark and report a change. |
| `bool Radio(std::string_view label, int &value, int choice, GUIOptions options = {})` | Select a value in a shared radio group. Report a change. |
| `bool Switch(std::string_view label, bool &value, GUIOptions options = {})` | Toggle a switch and report a change. |
| `bool Slider(std::string_view label, float &value, float minimum, float maximum, GUIOptions options = {})` | Adjust a finite value within inclusive limits by pointer or directional keys. |
| `bool DragNumber(std::string_view label, float &value, float minimum, float maximum, float step, GUIOptions options = {})` | Drag horizontally by a positive step per logical unit. Directional keys step once. |
| `void Progress(std::string_view label, float fraction, GUIOptions options = {})` | Display a clamped [0,1] fraction. |
| `void Separator(GUIOptions options = {})` | Draw a horizontal divider. |
| `void Tooltip(std::string_view text)` | Describe the last hovered or focused control above other layers. |
| `GUIEdit TextField(std::string_view label, TextBuffer &buffer, GUIField field = GUIField::SingleLine, std::string_view placeholder = {}, GUIOptions options = {})` | Edit a UTF-8 document up to 1 MiB. Password mode masks every grapheme and blocks copy and cut. Single-line fields center the line. Selection and caret edges align to the frame's pixel grid. Inspect GUIFrame::error for rejected input, geometry or clipboard failures. |
| `bool Combo(std::string_view label, std::span<const std::string_view> items, std::size_t &selected, GUIOptions options = {})` | Popup selection. Returns true on a selection change. |
| `std::optional<std::size_t> Dropdown(std::string_view label, std::span<const std::string_view> items, GUIOptions options = {})` | Choose an action from a Dune-drawn dropdown. Empty when dismissed or inactive. |
| `bool ListBox(std::string_view key, Rectf bounds, std::span<const std::string_view> items, std::size_t &selected, float &offset)` | Select from a virtualized, scrollable list. Application owns selection and offset. |
| `bool TreeItem(std::string_view label, unsigned depth, bool *expanded, GUIId &selected, GUIOptions options = {})` | Draw one tree row. Use a stable key. The arrow toggles an optional branch, the label selects. |
| `GUITable Table(std::string_view key, Rectf bounds, std::span<GUIColumn> columns, GUISort &sort, std::size_t count, float rowHeight, float &offset)` | Submit sortable and resizable headers and compute the visible body. Clip cells with BeginGroup. |
| `bool ColorPicker(std::string_view label, Color &value, GUIOptions options = {})` | Edit all four sRGB byte components using a swatch and channel sliders. |
| `void BeginToolbar(std::string_view key, unsigned count)` | Begin a horizontal tool strip. EndGroup completes the scope. |
| `void BeginMenuBar(std::string_view key, unsigned count)` | Begin a horizontal Dune menu strip. EndGroup completes the scope. |
| `std::optional<CommandId> Menu(std::string_view label, std::span<const Command> commands, GUIOptions options = {})` | Open a command list under a button. Pass the returned ID once to Window::InvokeCommand if desired. |
| `std::optional<CommandId> ContextMenu(std::string_view key, Rectf bounds, std::span<const Command> commands)` | Show a command list on secondary click in the given area or the context key. |
| `void DragSource(const GUIDrag &payload)` | Make the last interactive item a drag source. Resubmit while dragging. Payload label limit is 1 KiB. |
| `void DropTarget(std::string_view key, Rectf bounds, GUIId type, bool accept = true)` | Register an accepting or rejecting region. Deepest then last target in the top layer wins. A mismatched type or false acceptance rejects the transfer. Read GUIFrame::drop on release. |
| `std::expected<std::vector<GUIPanelPlacement>, Error> DockSpace(std::string_view key, Rectf bounds, GUIWorkspace &space, std::span<const GUIPanel> panels)` | Submit an application's validated layout. Draw the returned panels with BeginDockPanel and EndGroup. |
| `void BeginDockPanel(const GUIPanelPlacement &placement)` | Start an independent ID scope tied to the panel, including after docking changes. |
| `GUIGraphEdit NodeEditor(std::string_view key, Rectf bounds, GUIViewport &view, std::span<const GUINode> nodes, std::span<const GUILink> links, std::span<const GUIId> selected)` | Submit an entire graph. View changes are immediate. Application validates and applies returned edits. Node IDs, selected IDs, pin IDs and link pairs must each be unique. Links must join compatible pins on different nodes. Missing references and invalid geometry throw std::invalid_argument. |

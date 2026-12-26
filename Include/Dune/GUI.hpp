#pragma once

#include <Dune/GUI/Accessibility.hpp>
#include <Dune/GUI/Nodes.hpp>
#include <Dune/GUI/Workspace.hpp>
#include <Dune/Window.hpp>

namespace dune {
namespace detail {
struct GUIState;
}
/// @addtogroup GUI
/// @{

/// Button treatment. Link emits a normal activation so the application controls navigation.
enum class GUIButtonStyle {
  Default, ///< Neutral fill and border.
  Primary, ///< Solid accent for a prominent action.
  Outline, ///< Accent outline on the panel surface.
  Ghost,   ///< Clear background until hovered, pressed or focused.
  Danger,  ///< Destructive action using the theme's danger color.
  Link     ///< Underlined action text.
};

/// Intrinsic button sizes. With default metrics these are 28, 32 and 40 logical units tall.
enum class GUIButtonSize { Small, Medium, Large };

/// Per-item overrides. Supplied bounds bypass flow layout and still intersect the current clip.
/// A narrow one-line control can shorten its displayed label at a grapheme boundary. Its ID and
/// accessible name use the original input.
struct GUIOptions {
  std::string_view key{};        ///< Stable local identity instead of the visible label.
  std::optional<Rectf> bounds{}; ///< Absolute logical client rectangle.
  float height{};                ///< Flow height excluding margins. Zero uses the control's intrinsic height.
  bool disabled{};               ///< Suppress actions and capture.
  bool primary{};                ///< Accent treatment for a primary action.
  bool selected{};               ///< Paint a selected button.
  std::optional<Shortcut> shortcut{}; ///< First enabled match in submission order activates once.
  GUIStyle style{};                   ///< Local overrides.
  GUIButtonStyle variant = GUIButtonStyle::Default; ///< Non-default treatments take precedence over primary.
  GUIButtonSize size = GUIButtonSize::Medium;       ///< Button preset. Explicit local padding and height win.
  bool showLabel{};                                 ///< Draw the IconButton label alongside its icon.
};

/// A split button reports either its main action or a zero-based alternative. Both are empty when idle.
struct GUISplitButtonResult {
  bool activated{};                    ///< The main button was activated.
  std::optional<std::size_t> choice{}; ///< Alternative selected in the popup.
};

/// Numeric accepts a decimal prefix with optional sign, fraction and exponent.
enum class GUIField { SingleLine, Multiline, Numeric, Search, Password };
/// Result for a caller-owned document. Selection or pre-edit changes alone are not edits.
struct GUIEdit {
  bool changed{};   ///< Committed content changed.
  bool submitted{}; ///< Enter in a single-line field.
};
/// Two client areas separated by an interactive divider.
struct GUISplit {
  Rectf first{}, second{}; ///< Regions on opposite sides of the divider.
};

/// A resizable table column with a stable key independent of display order.
struct GUIColumn {
  GUIId id{};             ///< Nonzero column key.
  std::string_view title; ///< Header text.
  float width = 128;      ///< Logical width, at least 32.
  bool sortable = true;   ///< Allow header activation.
};
/// Application sort request. Reorder the underlying model by stable key.
struct GUISort {
  GUIId column{};    ///< Zero for unsorted.
  bool descending{}; ///< Reverse the comparison.
};
/// Returned by Table. Submit cells only for the visible rows.
struct GUITable {
  GUIRange rows{};             ///< Visible range.
  Rectf body{};                ///< Clip to this rectangle before submitting cells.
  float offset{}, rowHeight{}; ///< Current scroll and stride.
  bool changed{};              ///< Sort order changed.
  /// Logical rectangle of a cell given the current column widths.
  [[nodiscard]] DUNE_GUI_API Rectf Cell(std::span<const GUIColumn> columns, std::size_t row,
                                        std::size_t column) const;
};

/// One immediate-mode context per window. Use on the main thread. No window is needed for replay.
/// Submit visible controls once per frame with unique scoped IDs. Unbalanced calls throw std::logic_error.
/// Invalid geometry or duplicate interactive IDs throw std::invalid_argument. Application data stays
/// external.
class DUNE_GUI_API GUIContext {
public:
  /// Default to System. An optional initial snapshot enables deterministic replay.
  explicit GUIContext(GUITheme theme = {}, SystemAppearance system = {});
  ~GUIContext();
  GUIContext(const GUIContext &) = delete;
  GUIContext &operator=(const GUIContext &) = delete;

  /// Start replay. Pass an optional theme for this frame only. Switching window IDs cancels interactions.
  void BeginFrame(GUIInput input, const GUITheme *theme = nullptr);
  /// Read appearance on first use and then follow events. The live window is borrowed through EndFrame.
  /// An explicit text engine overrides the window renderer's automatic layout. With neither, use cells.
  void BeginFrame(Window &window, std::span<const Event> events = {}, GUITextEngine *text = nullptr,
                  const GUITheme *theme = nullptr);
  /// Finish submission. Updates the live IME hint and schedules redraws if needed.
  /// Renderer::DrawGUI can draw this context or the returned view until BeginFrame or Cancel.
  [[nodiscard]] GUIFrame EndFrame();
  /// Abandon a partial frame and cancel interactions. Already returned application edits remain applied.
  void Cancel() noexcept;
  /// Queue an advertised action on a visible element of the last completed frame.
  [[nodiscard]] bool Perform(GUIId id, GUIAction action);
  /// Request keyboard focus on an enabled ID during submission.
  void Focus(GUIId id);
  /// Hash a key in the current scope.
  [[nodiscard]] GUIId Id(std::string_view key) const;
  /// Enter a named or numbered identity scope. Labels in different scopes are independent.
  void PushId(std::string_view key);
  /// Enter a stable row or object scope.
  void PushId(GUIId key);
  /// Leave the innermost explicit identity scope.
  void PopId();
  /// Enter an inherited group style.
  void PushStyle(const GUIStyle &style);
  /// Restore the previous style.
  void PopStyle();
  /// Current effective values, copied for use by custom content.
  [[nodiscard]] GUIPalette Style() const;
  /// Bounds of the most recently submitted item before clipping.
  [[nodiscard]] Rectf LastBounds() const;
  /// Most recent interactive ID or zero for decoration.
  [[nodiscard]] GUIId LastId() const;
  /// Remaining client area of this group.
  [[nodiscard]] Rectf Available() const;
  /// Reserve vertical space or a grid cell, using group margins and spacing.
  [[nodiscard]] Rectf Space(float height);
  /// Measure using the current text engine. A positive width enables wrapping.
  [[nodiscard]] Size2f Measure(std::string_view text, float width = 0);
  /// Start a clipped column with its own ID scope and optional padding.
  void BeginGroup(std::string_view key, Rectf bounds, Size2f padding = {});
  /// Start a surface with panel insets, by default 12 logical units on each side.
  void BeginPanel(std::string_view key, Rectf bounds);
  /// Start a fixed-height row of equally sized cells.
  void BeginRow(std::string_view key, unsigned columns, float height);
  /// Start a grid. Reduce columns to fit minimumWidth. The parent advances by the submitted rows.
  void BeginGrid(std::string_view key, unsigned columns, float rowHeight, float minimumWidth = 0);
  /// End a group, panel, row, grid, scroll region, bar, floating or docked panel.
  void EndGroup();
  /// Start a scrollable clipped column. Offset is clamped and updated in place.
  void BeginScroll(std::string_view key, Rectf bounds, float contentHeight, float &offset);
  /// Move and resize a floating panel by its title and lower right corner.
  void BeginFloating(std::string_view title, Rectf &bounds, GUIOptions options = {});
  /// Return adjacent regions and update the caller's ratio in [0.05, 0.95].
  [[nodiscard]] GUISplit Split(std::string_view key, Rectf bounds, GUIAxis axis, float &ratio);
  /// Toggle expanded and return the new open state for conditional submission.
  bool Disclosure(std::string_view label, bool &expanded, GUIOptions options = {});
  /// Select a tab and return true when changed. The full tab cell accepts input, including its
  /// unpainted edges. Submit the selected page separately.
  bool Tabs(std::string_view key, std::span<const std::string_view> labels, std::size_t &selected,
            GUIOptions options = {});
  /// Open above existing layers and save focus. A modal requires explicit dismissal or Escape.
  void OpenPopup(std::string_view key, bool modal = false);
  /// Start a popup if open. Submit each open popup every frame and pair success with EndPopup.
  bool BeginPopup(std::string_view key, Rectf bounds);
  /// Dismiss the innermost open popup and restore focus.
  void ClosePopup();
  /// Finish the popup scope, including after ClosePopup.
  void EndPopup();

  /// Draw wrapped UTF-8. Flow height follows measured content unless overridden.
  void Label(std::string_view text, GUIOptions options = {});
  /// Draw a registered texture in the destination rectangle.
  void Image(GUIId texture, std::string_view description, GUIOptions options = {});
  /// Activate once on release inside, shortcut, assistive action or focused confirmation.
  bool Button(std::string_view label, GUIOptions options = {});
  /// Activate a texture-backed button. The label is its accessible name.
  bool ImageButton(std::string_view label, GUIId texture, GUIOptions options = {});
  /// Draw a centered square icon from a nonzero image key. A nonempty label supplies its accessible name.
  /// Set showLabel to display the label beside the icon. Returns true on activation.
  bool IconButton(std::string_view label, GUIId texture, GUIOptions options = {});
  /// Toggle a caller-owned value on activation and report a change. The value controls selection.
  bool ToggleButton(std::string_view label, bool &value, GUIOptions options = {});
  /// Run the main action or choose one of up to 100,000 alternatives from a separate arrow button.
  /// An empty list leaves just the main action. A shortcut applies to the main action.
  GUISplitButtonResult SplitButton(std::string_view label, std::span<const std::string_view> items,
                                   GUIOptions options = {});
  /// Choose exactly one of 1 to 4,096 connected radio buttons. The initial index must be valid.
  /// Returns true on change. Left and Right move the selection and wrap at the ends. Labels total at most 1
  /// MiB.
  bool SegmentedControl(std::string_view key, std::span<const std::string_view> labels, std::size_t &selected,
                        GUIOptions options = {});
  /// Submit 1 to 4,096 connected actions in one layout slot. Return the activated zero-based index.
  /// Each action has its own identity within key, scoped by position. Labels total at most 1 MiB.
  std::optional<std::size_t> ButtonGroup(std::string_view key, std::span<const std::string_view> labels,
                                         GUIOptions options = {});
  /// Toggle a check mark and report a change.
  bool Checkbox(std::string_view label, bool &value, GUIOptions options = {});
  /// Select a value in a shared radio group. Report a change.
  bool Radio(std::string_view label, int &value, int choice, GUIOptions options = {});
  /// Toggle a switch and report a change.
  bool Switch(std::string_view label, bool &value, GUIOptions options = {});
  /// Adjust a finite value within inclusive limits by pointer or directional keys.
  bool Slider(std::string_view label, float &value, float minimum, float maximum, GUIOptions options = {});
  /// Drag horizontally by a positive step per logical unit. Directional keys step once.
  bool DragNumber(std::string_view label, float &value, float minimum, float maximum, float step,
                  GUIOptions options = {});
  /// Display a clamped [0,1] fraction.
  void Progress(std::string_view label, float fraction, GUIOptions options = {});
  /// Draw a horizontal divider.
  void Separator(GUIOptions options = {});
  /// Describe the last hovered or focused control above other layers.
  void Tooltip(std::string_view text);
  /// Edit a UTF-8 document up to 1 MiB. Password mode masks every grapheme and blocks copy and cut.
  /// Single-line fields center the line. Selection and caret edges align to the frame's pixel grid.
  /// Inspect GUIFrame::error for rejected input, geometry or clipboard failures.
  GUIEdit TextField(std::string_view label, TextBuffer &buffer, GUIField field = GUIField::SingleLine,
                    std::string_view placeholder = {}, GUIOptions options = {});

  /// Popup selection. Returns true on a selection change.
  bool Combo(std::string_view label, std::span<const std::string_view> items, std::size_t &selected,
             GUIOptions options = {});
  /// Choose an action from a Dune-drawn dropdown. Empty when dismissed or inactive.
  std::optional<std::size_t> Dropdown(std::string_view label, std::span<const std::string_view> items,
                                      GUIOptions options = {});
  /// Select from a virtualized, scrollable list. Application owns selection and offset.
  bool ListBox(std::string_view key, Rectf bounds, std::span<const std::string_view> items,
               std::size_t &selected, float &offset);
  /// Draw one tree row. Use a stable key. The arrow toggles an optional branch, the label selects.
  bool TreeItem(std::string_view label, unsigned depth, bool *expanded, GUIId &selected,
                GUIOptions options = {});
  /// Submit sortable and resizable headers and compute the visible body. Clip cells with BeginGroup.
  [[nodiscard]] GUITable Table(std::string_view key, Rectf bounds, std::span<GUIColumn> columns,
                               GUISort &sort, std::size_t count, float rowHeight, float &offset);
  /// Edit all four sRGB byte components using a swatch and channel sliders.
  bool ColorPicker(std::string_view label, Color &value, GUIOptions options = {});
  /// Begin a horizontal tool strip. EndGroup completes the scope.
  void BeginToolbar(std::string_view key, unsigned count);
  /// Begin a horizontal Dune menu strip. EndGroup completes the scope.
  void BeginMenuBar(std::string_view key, unsigned count);
  /// Open a command list under a button. Pass the returned ID once to Window::InvokeCommand if desired.
  std::optional<CommandId> Menu(std::string_view label, std::span<const Command> commands,
                                GUIOptions options = {});
  /// Show a command list on secondary click in the given area or the context key.
  std::optional<CommandId> ContextMenu(std::string_view key, Rectf bounds, std::span<const Command> commands);

  /// Make the last interactive item a drag source. Resubmit while dragging. Payload label limit is 1 KiB.
  void DragSource(const GUIDrag &payload);
  /// Register an accepting or rejecting region. Deepest then last target in the top layer wins.
  /// A mismatched type or false acceptance rejects the transfer. Read GUIFrame::drop on release.
  void DropTarget(std::string_view key, Rectf bounds, GUIId type, bool accept = true);
  /// Submit an application's validated layout. Draw the returned panels with BeginDockPanel and EndGroup.
  [[nodiscard]] std::expected<std::vector<GUIPanelPlacement>, Error>
  DockSpace(std::string_view key, Rectf bounds, GUIWorkspace &space, std::span<const GUIPanel> panels);
  /// Start an independent ID scope tied to the panel, including after docking changes.
  void BeginDockPanel(const GUIPanelPlacement &placement);
  /// Submit an entire graph. View changes are immediate. Application validates and applies returned edits.
  /// Node IDs, selected IDs, pin IDs and link pairs must each be unique. Links must join compatible
  /// pins on different nodes. Missing references and invalid geometry throw std::invalid_argument.
  [[nodiscard]] GUIGraphEdit NodeEditor(std::string_view key, Rectf bounds, GUIViewport &view,
                                        std::span<const GUINode> nodes, std::span<const GUILink> links,
                                        std::span<const GUIId> selected);

private:
  friend class GUIAccessibility;
  friend class Renderer;
  // Only the completed drawing view crosses into Renderer. Zero scale marks an invalid view.
  std::span<const GUIDraw> completedDraws;
  float completedScale{};
  std::unique_ptr<detail::GUIState> state;
};
/// @}
} // namespace dune

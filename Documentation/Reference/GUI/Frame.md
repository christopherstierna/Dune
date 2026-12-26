# Frame · Dune GUI

[API index](../README.md) · [GUI guide](../../Modules/GUI.md) · [GUI/Replay example](../../../Examples/GUI/Replay.cpp)

Link `Dune::GUI` and include [`<Dune/GUI/Frame.hpp>`](../../../Include/Dune/GUI/Frame.hpp). Use one context per window. Submit each visible control once per frame on the main thread. Bounds use logical client units. Layout and event replay work without Renderer or a display.

## GUIId

```cpp
using GUIId = std::uint64_t
```

Stable, nonzero application or scoped control identifier. Zero means no target.

## GUICaret

```cpp
struct GUICaret
```

Logical caret with affinity at a wrap or change of writing direction.

| Member | Contract |
| --- | --- |
| `std::size_t offset{}` | UTF-8 byte offset on a grapheme boundary. |
| `bool upstream{}` | Prefer the preceding logical run. |

## GUITextLayout

```cpp
class GUITextLayout
```

Optional logical text geometry for intrinsic layout, selection, editing and IME positioning.

| Member | Contract |
| --- | --- |
| `virtual ~GUITextLayout() = default` | Release owned resources. |
| `virtual Size2f Size() const = 0` | Measured logical dimensions. |
| `virtual GUICaret Hit(Point2f point) const = 0` | Nearest valid caret, clamping points outside the text. |
| `virtual Rectf Caret(GUICaret position) const = 0` | Insertion bar in logical layout coordinates. |
| `virtual GUICaret Move(GUICaret position, bool right) const = 0` | One visual stop in the indicated direction. |
| `virtual std::vector<Rectf> Selection(std::size_t anchor, std::size_t caret) const = 0` | Visual selection fragments for a logical byte range in either order. |

## GUIFont

```cpp
struct GUIFont
```

Shaping inputs. A zero width disables wrapping.

| Member | Contract |
| --- | --- |
| `std::string family` | Installed family or empty for the platform default. |
| `float size = 14` | Logical em height. |
| `float width{}` | Logical wrap width. |
| `float scale = 1` | Physical pixels per unit. |
| `bool operator==(const GUIFont &) const = default` | Compare all fields for equality. |

## GUITextEngine

```cpp
class GUITextEngine
```

Optional text provider. Renderer::GUIText supplies native layout when both modules are enabled.

| Member | Contract |
| --- | --- |
| `virtual ~GUITextEngine() = default` | Release owned resources. |
| `virtual std::expected<std::shared_ptr<const GUITextLayout>, Error> Layout(std::string_view text, const GUIFont &font) = 0` | Shape valid UTF-8. Input is borrowed for this call only. |

## GUIRole

```cpp
enum class GUIRole
```

Frame-local semantic roles, independent of the platform widget toolkit.

`Label` · `Image` · `Button` · `Checkbox` · `Radio` · `Switch` · `Slider` · `SpinButton` · `Progress` · `Separator` · `TextField` · `Password` · `Search` · `Group` · `Scroll` · `Tab` · `Splitter` · `Dialog` · `Combo` · `List` · `ListItem` · `TreeItem` · `Table` · `Column` · `MenuBar` · `MenuItem` · `ToolBar` · `Canvas` · `Node` · `Pin`

## GUIAction

```cpp
enum class GUIAction : unsigned
```

Action bits advertised by an enabled element.

`Focus = 1` · `Activate = 2` · `Increment = 4` · `Decrement = 8` · `Dismiss = 16`

## GUIElement

```cpp
struct GUIElement
```

An owned snapshot for accessibility tools. Bounds are clipped to visible logical client space.

| Member | Contract |
| --- | --- |
| `GUIId id{}` | Scoped control ID. |
| `GUIRole role{}` | Semantic role. |
| `std::string name, value` | UTF-8 label and exposed value. Password values stay empty. |
| `Rectf bounds{}` | Visible client region. |
| `Flags<GUIAction> actions{}` | Actions accepted by GUIContext::Perform. |
| `bool disabled{}, focused{}, selected{}, expanded{}, hovered{}, pressed{}` | Current interaction state. |

## GUIDrawKind

```cpp
enum class GUIDrawKind
```

Ordered primitives in client units. Every command carries its final scissor.

`Rectangle` · `Ellipse` · `Line` · `Bezier` · `Text` · `Image`

## GUIDraw

```cpp
struct GUIDraw
```

A drawing operation. Text is masked for password controls and borrowed from the completed frame.

| Member | Contract |
| --- | --- |
| `GUIDrawKind kind{}` | Primitive. |
| `Rectf bounds{}, clip{}` | Destination or text origin and effective rectangular clip. |
| `Color color{}` | Straight-alpha fill, stroke or image tint. |
| `float radius{}` | Rounded corner radius or stroke thickness. |
| `std::array<Point2f, 4> points{}` | Line endpoints or cubic control points. |
| `std::string_view text{}` | UTF-8 for text commands. Copy before retaining beyond the frame. |
| `GUIFont font{}` | Text geometry including scale. |
| `GUIId image{}` | Application texture key. |
| `unsigned layer{}` | Stable paint order within each layer. |

## GUIDrag

```cpp
struct GUIDrag
```

An internal drag, separate from EventFilesDropped. Application objects remain with the caller.

| Member | Contract |
| --- | --- |
| `GUIId type{}, item{}` | Nonzero type tag and application item key. |
| `std::string preview{}` | Short label displayed while dragging. |

## GUIDrop

```cpp
struct GUIDrop
```

A single accepted transfer, delivered only on release with a live source and matching target.

| Member | Contract |
| --- | --- |
| `GUIId source{}, target{}` | Scoped control IDs. |
| `GUIDrag payload{}` | Copied source description. |
| `Point2f position{}` | Logical release location. |
| `bool after{}` | Lower half of the target, for vertical reordering. |

## GUIInput

```cpp
struct GUIInput
```

Input for replay or offscreen submission. Events are borrowed through EndFrame.

| Member | Contract |
| --- | --- |
| `Size2f size{}` | Positive logical root extent. |
| `WindowId window{}` | Route events from this window, zero for synthetic input. |
| `std::span<const Event> events{}` | Chronological events. Appearance changes are broadcast. Indirect touches stay unconsumed. |
| `float scale = 1` | Physical pixels per logical unit, in (0, 16]. |
| `Clock::time_point time = Clock::now()` | Monotonic time for deterministic transitions. |
| `bool gamepad = true` | Route application gamepad buttons here only for the active context. |
| `GUITextEngine *text{}` | Optional provider borrowed through EndFrame. |
| `std::string *clipboard{}` | Optional replay clipboard borrowed through EndFrame. Null uses Window. |

## GUIFrame

```cpp
struct GUIFrame
```

Completed frame. Spans and draw text expire at the next BeginFrame, Cancel or context destruction.

| Member | Contract |
| --- | --- |
| `WindowId window{}` | Owner. |
| `float scale{}` | Physical pixels per logical unit. |
| `std::span<const GUIDraw> draws{}` | Ordered commands. |
| `std::span<const GUIElement> elements{}` | Visible accessibility snapshot. |
| `std::span<const std::uint8_t> consumed{}` | Nonzero for each input event handled by GUI. |
| `GUIId focus{}, capture{}` | Keyboard focus and pointer capture after omission checks. |
| `bool redraw{}` | Schedule another submission for an animation or layout change. |
| `std::optional<Rectf> candidate{}` | Logical caret for Window::SetTextInputRect. |
| `std::optional<GUIDrop> drop{}` | At most one accepted transfer. |
| `std::optional<Error> error{}` | First recoverable failure, including text or clipboard errors. |

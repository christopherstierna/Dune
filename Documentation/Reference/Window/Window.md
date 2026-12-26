# Window · Dune Window

[API index](../README.md) · [Window guide](../../Modules/Window.md) · [Window/MultipleWindows example](../../../Examples/Window/MultipleWindows.cpp)

Link `Dune::Window` and include [`<Dune/Window.hpp>`](../../../Include/Dune/Window.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## WindowConfig

```cpp
struct WindowConfig
```

Window creation parameters. Dimensions use logical client units.

| Member | Contract |
| --- | --- |
| `std::string title = "Dune"` | Valid UTF-8 without embedded NUL. |
| `Size2u size{ 800, 600 }` | Each dimension must be in [1,32767]. |
| `bool resizable = true` | Allow interactive resize. |
| `bool borderless = false` | Request undecorated content. |
| `bool visible = true` | Show after creation. |
| `std::optional<float> opacity{}` | Optional whole-window alpha in [0,1], applied before showing. Unsupported requests fail construction. On Win32 any explicit value selects a layered window without a private OpenGL device context. |

## WindowCapabilities

```cpp
struct WindowCapabilities
```

Optional controls supported by a backend. The window manager may reject a request.

| Member | Contract |
| --- | --- |
| `bool position = false` | Absolute desktop coordinates. |
| `bool visibility = false` | Hide and show. |
| `bool sizeLimits = false` | Minimum and maximum dimensions. |
| `bool opacity = false` | Whole-window alpha. |
| `bool alwaysOnTop = false` | Floating z-order. |
| `bool fullscreen = false` | Window manager fullscreen. |
| `bool cursor = false` | Standard cursor selection. |
| `bool attention = false` | Notify without forcing activation. |
| `bool clipboard = false` | Text clipboard. |
| `bool monitors = false` | Enumerate attached displays. |
| `bool fileDrop = false` | File URL drops. |
| `bool customCursor = false` | User-supplied RGBA cursor. |
| `bool relativeMouse = false` | Locked pointer motion while focused. |
| `bool touch = false` | Touch contacts. |
| `bool pen = false` | Tablet samples. |
| `bool composition = false` | Pre-edit events. |
| `bool icon = false` | Per-window icon requests and resets. |
| `bool cursorConfinement = false` | Restrict the pointer to the visible client area. |
| `bool decorations = false` | Request runtime changes to the window frame. |
| `bool exclusiveFullscreen = false` | Can request temporary display mode changes. |
| `bool placement = false` | Can snapshot and restore desktop placement. |
| `bool aspectRatio = false` | Can constrain interactive client resizing. |
| `bool parent = false` | Can attach a transient top-level window to another. |
| `bool minimizedState = false` | Can observe minimization. |
| `bool hitTest = false` | Custom client regions can initiate interactive moves and resizes. |
| `bool textInputRect = false` | Can supply a caret rectangle to the native input method. |
| `bool menuBar = false` | Native window or application menu bars. |
| `bool contextMenu = false` | Native popups at a client point. |

## WindowState

```cpp
struct WindowState
```

Observed state, independent of outstanding requests. Unobservable fields are empty.

| Member | Contract |
| --- | --- |
| `bool focused{}` | Has keyboard focus. |
| `std::optional<bool> visible` | Shown or mapped, irrespective of occlusion. |
| `std::optional<bool> minimized` | Iconified or miniaturized. |
| `std::optional<bool> maximized` | Maximized on both axes, or zoomed on AppKit. |

## WindowPlacement

```cpp
struct WindowPlacement
```

Owned desktop snapshot. Save it before minimizing or entering fullscreen.

| Member | Contract |
| --- | --- |
| `Point2i position` | Desktop origin of the window, including decorations where available. |
| `Size2u size` | Logical client dimensions, independent of the backing scale. |
| `std::string monitor` | Display label used to find the output again. |
| `Recti bounds` | Desktop bounds of that output when captured. |
| `float scale = 1` | Backing scale at capture, for comparing snapshots. |
| `bool maximized = false` | Request maximization after restoring geometry. |

## WindowBackendName

```cpp
std::string_view WindowBackendName() noexcept
```

Configured native event backend. Static storage, safe before opening a display.

## DisplayMode

```cpp
struct DisplayMode
```

Physical resolution and refresh rate reported for a display mode.

| Member | Contract |
| --- | --- |
| `Size2u pixels` | Backing pixels, which can differ from the logical desktop extent. |
| `double refreshRate` | Nominal Hz, or zero when unspecified or variable. |
| `bool operator==(const DisplayMode &) const = default` | Compare exactly as reported by the host. |

## Monitor

```cpp
struct Monitor
```

Snapshot of an active display. Multiple mirrored outputs may share bounds.

| Member | Contract |
| --- | --- |
| `std::string name` | Display name, connector or fallback label. |
| `Recti bounds` | Logical desktop frame. Approximate on Wayland. |
| `float scale` | Backing pixels per logical unit. |
| `double refreshRate` | Current Hz, or zero when unknown or variable. |
| `bool primary` | True for the primary display if the platform identifies one. |
| `std::vector<DisplayMode> modes` | Unique advertised resolution/rate pairs. Empty if unavailable. |

## WindowAction

```cpp
enum class WindowAction
```

Window manager actions. Requests may be asynchronous.

| Enumerator | Contract |
| --- | --- |
| `Focus` | Request keyboard focus. |
| `Minimize` | Minimize to the task switcher. |
| `Maximize` | Use the available work area. |
| `Restore` | Return to normal size. |
| `Attention` | Signal the user without taking focus. |

## Cursor

Cycle the styles in [PointerModes](../../../Examples/Input/PointerModes.cpp) or map [hit regions](../../Modules/Window.md#custom-window-hit-testing) to shapes.

```cpp
enum class Cursor
```

Cursor shapes over the content area. Theme availability varies by desktop.

| Enumerator | Contract |
| --- | --- |
| `Arrow` | Default pointer. |
| `Text` | I-beam for text selection. |
| `Hand` | Pointing hand for links and buttons. |
| `Crosshair` | Precise selection. |
| `Hidden` | Invisible pointer. |
| `Move` | Four-way movement. |
| `Grab` | Open hand over a draggable item. |
| `Grabbing` | Closed hand while dragging. |
| `ResizeHorizontal` | Left and right edges. |
| `ResizeVertical` | Top and bottom edges. |
| `ResizeNWSE` | Top-left and bottom-right corners. |
| `ResizeNESW` | Top-right and bottom-left corners. |
| `Wait` | Busy. |
| `NotAllowed` | Operation unavailable. |
| `Help` | Contextual help. |

## HitTest

The [custom frame](../../../Examples/Renderer/CustomFrame.cpp) keeps the close button in the client area and handles all eight resize zones.

```cpp
enum class HitTest
```

Result of classifying a client point for the window manager.

| Enumerator | Contract |
| --- | --- |
| `Client` | Deliver normal mouse input, including custom buttons. |
| `ResizeTopLeft` |  |
| `ResizeTop` |  |
| `ResizeTopRight` |  |
| `ResizeRight` |  |
| `ResizeBottomRight` |  |
| `ResizeBottom` |  |
| `ResizeBottomLeft` |  |
| `ResizeLeft` |  |
| `Drag` | Treat this region as a draggable title bar. |

## Window

Create a single owner on the main thread. A move keeps the ID and native peer stable. Release any attached renderer before moving or destroying its window. See [the two-window example](../../../Examples/Window/MultipleWindows.cpp) and [platform capabilities](../../Backends/Window.md).

```cpp
class Window
```

Unique native window owner. Construct, access, move and destroy on the application main thread. After a move only destruction, assignment and IsOpen() are valid.

| Member | Contract |
| --- | --- |
| `explicit Window(const WindowConfig &config)` | Throws invalid_argument for invalid dimensions, title or opacity and runtime_error on backend failure. |
| `Window(std::string_view title, unsigned width, unsigned height)` | Create a visible, decorated, resizable window. |
| `~Window()` | Release the window and discard pending events for its ID. |
| `Window(Window &&) noexcept` | Transfer ownership, preserving the ID and native handles. |
| `Window &operator=(Window &&) noexcept` | Destroy any previously owned window before taking ownership. |
| `Window(const Window &) = delete` | Deleted overload. |
| `Window &operator=(const Window &) = delete` | Deleted overload. |
| `bool IsOpen() const noexcept` | Whether the instance owns a native resource. A close request leaves this true. |
| `WindowId Id() const` | Stable routing ID for Event::Window(). |
| `NativeHandle Handle() const` | Borrowed native objects, see NativeHandle. |
| `WindowCapabilities Capabilities() const` | Backend support for optional operations. |
| `WindowState State() const` | Query current native observations on the main thread. Pump to receive asynchronous changes. |
| `std::expected<WindowPlacement, Error> Placement() const` | Capture current geometry and monitor. Unsupported without absolute positioning and display discovery. |
| `std::expected<void, Error> RestorePlacement(const WindowPlacement &placement)` | Restore logical size and on-screen origin. Center on the primary or first output if the old one is gone. Requests are asynchronous and can partially succeed. Leave exclusive fullscreen first. |
| `std::expected<void, Error> Center(const Monitor &monitor)` | Center the frame in a selected monitor snapshot. The manager may adjust the request. |
| `std::expected<void, Error> SetAspectRatio(std::optional<Size2u> ratio)` | Constrain interactive resize to width:height (each in 1–32767). Pass nullopt to release. |
| `std::expected<void, Error> SetParent(const Window *parent)` | Set or clear a transient parent. Cycles are invalid. Ownership and IDs remain independent. |
| `std::optional<WindowId> Parent() const` | Current Dune parent ID, empty after detaching or parent teardown. |
| `Size2u Size() const` | Current client area in logical units. |
| `Size2u FramebufferSize() const` | Current drawable area in physical pixels. |
| `float ContentScale() const` | Backing scale factor. |
| `const InputState &Input() const` | Last dispatched input snapshot, borrowed until destruction. |
| `std::expected<void, Error> SetCommands(std::span<const Command> commands)` | Replace up to 512 local actions. Local IDs shadow application IDs, even when disabled. Installed bar items must still resolve. Use an empty list to clear bindings. |
| `std::expected<void, Error> InvokeCommand(CommandId command)` | Enqueue an enabled local or application action. Unknown IDs return InvalidArgument, disabled commands return InvalidState. No application callback runs inline. |
| `std::expected<void, Error> SetMenuBar(const Menu &menu)` | Copy a native bar with only submenus at the top level. An empty menu detaches it. |
| `std::expected<void, Error> ShowContextMenu(const Menu &menu, Point2f position)` | Track a nonempty native popup at a logical client point. Dismissal succeeds without a command. Native events can run while tracking. Keep the owner alive until return. |
| `void RequestRedraw()` | Schedule an EventWindowRedraw on the main thread. Repeated requests for this ID coalesce until the event is delivered or the window closes. |
| `std::expected<void, Error> SetTitle(std::string_view title)` | Update the title using UTF-8 without embedded NUL. |
| `std::expected<void, Error> SetIcon(std::span<const Color> pixels, Size2u size)` | Copy a top-down, tightly packed straight RGBA icon. Each axis is 1–256 pixels. The desktop decides where to display it. Returns ErrorCode::Unsupported when per-window icons are unavailable. Does not change the application icon. |
| `std::expected<void, Error> ResetIcon()` | Remove the custom icon and restore the desktop's default behavior. |
| `std::expected<void, Error> SetSize(Size2u size)` | Request a new client size. See WindowConfig for limits. |
| `std::expected<void, Error> SetPosition(Point2i position)` | Move the top-left corner in desktop coordinates where supported. |
| `std::expected<void, Error> SetVisible(bool visible)` | Show or hide the window. |
| `std::expected<void, Error> SetSizeLimits(Size2u minimum, std::optional<Size2u> maximum = {})` | Restrict logical size. Pass nullopt for no maximum. |
| `std::expected<void, Error> SetOpacity(float opacity)` | Set whole-window opacity in [0,1]. Win32 requires WindowConfig::opacity at creation. |
| `std::expected<void, Error> SetAlwaysOnTop(bool enabled)` | Request floating z-order. |
| `std::expected<void, Error> SetFullscreen(bool enabled)` | Request desktop fullscreen without changing the display mode. |
| `std::expected<void, Error> SetExclusiveFullscreen(std::optional<DisplayMode> mode)` | Temporarily change the focused window's display to an advertised physical mode and request fullscreen. A zero rate chooses a matching resolution. Only one Dune window may own a mode at a time. Leave desktop fullscreen before entering. Pass nullopt to restore the previous mode. Focus loss and destruction also attempt restoration. Window managers can refuse. |
| `bool IsExclusiveFullscreen() const` | Whether this window still owns a temporary display mode, including pending restoration. |
| `std::expected<void, Error> SetDecorated(bool enabled)` | Request a title bar and borders, or a borderless window. Window managers may ignore the request. |
| `std::expected<void, Error> SetHitTest(std::function<HitTest(Point2f)> callback)` | Install a main-thread callback for native dragging and resizing. Pass {} to remove it. The peer owns the callback across moves. Use logical content coordinates and keep captures alive. Do not mutate or destroy the window, dispatch events or throw from the callback. Exceptions and recursive queries fall back to Client. Fixed-size windows ignore resize results. Returns Unsupported if unavailable and InvalidState if replaced inside the callback. |
| `HitTest HitTestAt(Point2f point) const` | Classify a logical point using the current callback. Outside the client or without a callback returns Client. The desktop can override this result, for example in fullscreen. |
| `std::expected<void, Error> SetTextInputRect(Rectf caret)` | Hint the active IME where to show candidates. Use a finite, nonempty logical client rectangle with edges in [-32767,32767]. Returns Unsupported if the backend cannot position candidates. |
| `std::expected<void, Error> SetCursor(Cursor cursor)` | Change the cursor over this window's content. Unavailable theme shapes return Unsupported. |
| `std::expected<void, Error> SetCursor(std::span<const Color> pixels, Size2u size, Point2u hotspot)` | Copy a row-major straight RGBA cursor, at most 256 by 256 pixels. Hotspot is top-left relative. |
| `std::expected<void, Error> SetRelativeMouse(bool enabled)` | Lock pointer movement while focused. Use EventMouseMoved::delta for motion. Requires focus and no competing mode. Focus loss releases it. Cursor visibility is independent. Win32 and X11 recenter OS-scaled motion. Wayland activation is asynchronous. |
| `std::expected<void, Error> SetCursorConfined(bool enabled)` | Request confinement to the focused window without changing absolute input or visibility. Mutually exclusive with relative mode. Focus loss releases confinement. |
| `std::expected<void, Error> Request(WindowAction action)` | Ask the window manager to change state. |

## Monitors

```cpp
std::expected<std::vector<Monitor>, Error> Monitors()
```

List active displays on the main thread, with or without a live window. An empty list means no active output was reported. A live Wayland connection returns the last completed output updates received by the event pump.

## ClipboardText

```cpp
std::expected<std::string, Error> ClipboardText()
```

Read UTF-8 clipboard text on the main thread. Linux requires a live window, at most 4 MiB and, on Wayland, keyboard focus. A foreign owner can delay the read. Wayland may enqueue additional events while receiving the text.

## SetClipboardText

```cpp
std::expected<void, Error> SetClipboardText(std::string_view text)
```

Request clipboard ownership with UTF-8 text (no embedded NUL) on the main thread. On Linux keep a window open and pump events to serve requests. Limit 4 MiB. On Wayland call from a focused key or button interaction. Acceptance is asynchronous.

# Windows, events and input

Link `Dune::Window`. Include [Window.hpp](../../Include/Dune/Window.hpp). This brings in [Event.hpp](../../Include/Dune/Window/Event.hpp), [Gamepad.hpp](../../Include/Dune/Window/Gamepad.hpp) and [borrowed handles](../../Include/Dune/Window/Native.hpp). It does not initialize a display on inclusion, linking or an empty poll.

## Owning a window

Use the application's main thread for window lifetime, input, displays, clipboard, cursors and event processing. Construct windows in the application scope after entering main. Core audiovisual values and offline work have independent lifetimes. No separate initialization function is needed.

```cpp
dune::Window window{ dune::WindowConfig{
    .title = "Viewer", .size = { 960, 540 }, .resizable = true } };

if (window.Capabilities().sizeLimits) {
  if (auto result = window.SetSizeLimits({ 320, 180 }); !result) {
    std::cerr << result.error().Message() << '\n';
  }
}
```

Titles are UTF-8 without embedded NUL. Client dimensions range from 1 to 32767 per axis. The OS may constrain the final size. A window is a unique owner. Moving preserves its ID, input state and native objects. Move assignment destroys the old destination, invalidating the old destination's handles. Never move a window while a window-bound renderer holds its address. Destroy the renderer and any host graphics surface first. The only valid operations on a moved-from owner are assignment, destruction and `IsOpen()`.

Use `Size()` for client coordinates and `FramebufferSize()` for drawable pixels. The origin is at the top left. Positive x is right and positive y is down. Desktop coordinates can be negative. The window manager may include decorations in position measurements. Always requery pixel size when scaling changes. A minimized drawable can have zero area.

Call `Monitors()` for an owned snapshot, even before creating a window. With live windows, keep pumping events and requery after `EventMonitorsChanged`. One physical change may cause multiple notifications. Each active output reports unique physical resolution and refresh pairs where advertised. A zero rate means unknown or variable. Mirrored outputs may share bounds. A primary display may be unspecified. Wayland desktop bounds are approximate. See [platform differences](../Backends/Window.md#display-discovery) and run [Displays](../../Examples/Window/Displays.cpp) with `--watch` for live updates.

## Observe and restore windows

`WindowBackendName()` returns AppKit, Win32, X11 or Wayland without connecting to a display. An instance's `Capabilities()` reflects the available native controls. Inspect `window.State()` after pumping events to observe focus, visibility, minimization and maximization. Each optional observation can be empty, for example visibility and minimization on Wayland. A mapped window may be occluded. Check `state.visible.value_or(false)` when the distinction matters. `Request(WindowAction::Maximize)` asks the manager to change state. Observe the result on a later iteration.

Use `Center(monitor)` with a current entry from `Monitors()` on a desktop that supports positioning. `Placement()` captures an owned display name, bounds, scale, desktop position, logical client size and observed maximization. For a useful normal frame, capture it **before** maximizing, minimizing or entering fullscreen. Capture fails while minimized or in exclusive mode. To remember maximization separately, set the saved snapshot's `maximized` flag.

```cpp
// Include <Dune/Window.hpp> and <iostream>. Run on the window thread.
void Restore(dune::Window &window, const dune::WindowPlacement &saved) {
  if (!window.Capabilities().placement) {
    return;
  }
  if (auto result = window.RestorePlacement(saved); !result) {
    std::cerr << result.error().Message() << '\n';
  }
}
```

[RestorePlacement](../Reference/Window/Window.md#window) keeps logical dimensions and maps the old relative origin to the new desktop bounds. It favors the saved output label and exact bounds, then centers on the primary or first usable output if that display disappeared. A frame larger than an output keeps its top-left reachable. Duplicate labels can be ambiguous. A WM can adjust or ignore the requests. A late failure can leave earlier changes in place. Recheck size, scale and position after dispatch.

* `SetAspectRatio(dune::Size2u{ 16, 9 })` constrains interactive resize. Each component must be in [1,32767]. Clear the constraint with `std::nullopt`. Choose compatible min/max dimensions. Size limits and compositor-managed states can take precedence. Programmatic `SetSize` remains a separate request.
* `child.SetParent(&owner)` requests a transient relationship between two independently owned top-level windows. Check both the capability and result. A cycle is invalid. The parent ID follows moves. `SetParent(nullptr)` and parent destruction detach the child without destroying it. Keep pumping for the remaining windows.

Run [MultipleWindows](../../Examples/Window/MultipleWindows.cpp). Use C to center, A and U to constrain or release resizing, P to restore the initial snapshot and T to toggle parenting. Close the parent first to check the second window remains usable.

## Desktop integration

Link only `Dune::Window` and keep a live window on the main thread. Try the [desktop examples](../../Examples/README.md#desktop-integration). Check each [desktop capability](../Backends/Window.md#desktop-integration) independently.

* [Share actions](Commands.md) between menu bars, context menus and shortcuts. Route `EventCommand` by document ID and open [browser help](Commands.md#open-documentation) with an application action.
* [Follow the system theme](Services.md) using optional colors, contrast and motion preferences. Check authorization before sending [desktop notifications](Services.md#send-an-export-notification).
* [Keep a tray icon](Tray.md) while a window is hidden. Receive `EventTrayClick` and application commands through the shared queue.
* [Inspect clipboard formats](Clipboard.md) before reading pixels, paths, HTML, rich text or custom bytes. The existing UTF-8 text calls stay available.

## Native dialogs

Link `Dune::Window` and include `<Dune/Window.hpp>`. All [12 prompts](../Reference/Window/Dialog.md#dialogselection) work independently of Math, Renderer, Audio and DataFormats. See [desktop support](../Backends/Window.md#native-dialogs) for required services, including GTK on Linux. For paths use the [file picker](#choose-files-and-directories). Font selection stays in [Renderer](Renderer.md#system-fonts-and-font-picking).

Call from the main thread with a live window. Each call blocks until the prompt ends. Keep the owner, options and callbacks alive and unchanged. Native dispatch may continue during the call. Resume the normal event loop after it returns. A wrong thread, moved-from owner or nested Window dialog returns `InvalidState`. Handle `Unsupported` when the service is unavailable. Errors are separate from user decisions.

A [DialogSelection](../Reference/Window/Dialog.md#dialogselection) contains an error, a successful empty optional for dismissal, or an owned value. Check the outer result, then the optional, then the value. In particular, **No is a value** and an accepted empty string is a value. Progress uses a separate completion flag. A custom cancel action can return an ID.

### Closing an edited document

A window close request leaves your window open. Route it and the application's quit request through the same decision. Only an explicit Discard or a successful write permits closing. In this example a successful `false` means keep editing. On failure keep editing and report the error.

```cpp
#include <Dune/Core/File.hpp>
#include <Dune/Window.hpp>

std::expected<bool, dune::Error> CanClose(const dune::Window &owner, std::string_view text) {
  const auto decision = dune::SaveDiscardCancelDialog(owner, { "Note", "Save changes?" });
  if (!decision) {
    return std::unexpected(decision.error());
  }
  if (!*decision) {
    return false;
  }
  if (**decision == dune::SaveDecision::Discard) {
    return true;
  }
  const auto path = dune::SaveFileDialog(owner);
  if (!path) {
    return std::unexpected(path.error());
  }
  if (!*path) {
    return false;
  }
  if (auto saved = dune::WriteText(**path, text, dune::WriteMode::Atomic); !saved) {
    return std::unexpected(saved.error());
  }
  return true;
}
```

Try the [unsaved note example](../../Examples/README.md#native-dialogs) with `cmake --build --preset core --target DuneWindowDialogs` after configuring `core`. Press Escape, choose Save, cancel Save As and press T to check that the note is still editable. See [atomic replacement](Core.md#read-and-replace-files) for write guarantees.

### Messages, decisions and input

Supply plain UTF-8 strings without embedded NUL. [MessageOptions](../Reference/Window/Dialog.md#messageoptions) accepts an optional title up to 1024 bytes and a message of 1–8192 bytes. Invalid options return `InvalidArgument` before UI opens.

| Call after passing the owner | How to handle the result |
| --- | --- |
| `InformationDialog`, `WarningDialog`, `ErrorDialog` with a message | Acknowledgment returns true. For a failure, tell the user what failed and how to continue. |
| `YesNoDialog` with a message | Yes returns true, No returns false and dismissal returns an empty optional. No is the default. |
| `SaveDiscardCancelDialog` with a message | Save is the default. Only clicking or activating Discard returns `SaveDecision::Discard`. Cancel and dismissal return an empty optional. |
| `CustomButtonDialog` with [ButtonDialogOptions](../Reference/Window/Dialog.md#buttondialogoptions) | Supply 1–8 buttons with unique 32-bit unsigned IDs and single-line labels of 1–64 bytes. Return selects the default. Escape and dismissal select the optional cancel ID or return no value. Both IDs must name buttons when supplied. |
| `ColorDialog` with a [Color](../Reference/Core/Color.md#color) | Start at the supplied sRGB color, replace it only on acceptance and keep its alpha. |
| `TextInputDialog` with a message and optional initial text | An accepted line has 0–4096 UTF-8 bytes. Exclude CR, LF and NUL, including from the initial text. An oversized result returns `LimitExceeded`. |
| `PasswordInputDialog` with a message | Same limits, initially empty, with masked entry. Only acceptance returns a string. Avoid logging, copying or retaining it. Masking provides no memory erasure guarantee. |
| `AboutDialog` with [AboutOptions](../Reference/Window/Dialog.md#aboutoptions) | Supply name (1–256 bytes), version (1–128) and optional credits (up to 8000). Acknowledgment returns true. |
| `PrintDialog` with just the owner | Inspect [PrintSettings](../Reference/Window/Dialog.md#printsettings) for the printer name, copies and orientation. Only those settings are portable. Selection never starts a job. |

### Progress and cancellation

Run expensive work on a worker. [ProgressDialog](../Reference/Window/Dialog.md#progressdialog) periodically asks your callback for a snapshot on the main thread. Keep it fast and synchronize access to shared state. Leave `fraction` empty while the total is unknown. A finite fraction from 0 to 1 sets the bar. Set `finished` explicitly when the operation ends.

```cpp
#include <atomic>
#include <Dune/Window.hpp>

// The worker publishes -1 while preparing, then 0 through 100. At 100 its work is complete.
std::expected<bool, dune::Error> Watch(const dune::Window &owner, const std::atomic<int> &percent,
                                      std::atomic<bool> &stop) {
  auto result = dune::ProgressDialog(owner, { "Export", "Preparing the document…" }, [&] {
    const int value = percent.load();
    if (value < 0) {
      return dune::ProgressState{};
    }
    return dune::ProgressState{ value / 100.0, value == 100 };
  });
  if (!result || !*result) {
    stop.store(true);
  }
  return result;
}
```

A successful `false` reports a cancellation request. The application decides how to stop, join and clean up its worker. Read the worker's own result for success or failure. Never wait for the worker, pump events, open dialogs or change the owner in the callback. An empty callback or invalid fraction returns `InvalidArgument`. A callback exception ends polling with `InvalidState`.

## Choose files and directories

Include `<Dune/Window.hpp>` and link `Dune::Window`. From the main thread, pass a live window to [OpenFileDialog, OpenFilesDialog, SaveFileDialog or SelectDirectoryDialog](../Reference/Window/Dialog.md). A dialog blocks its caller. Keep the owner alive until dismissal. Inspect all three outcomes before starting file I/O.

```cpp
#include <iostream>
#include <Dune/Core/File.hpp>
#include <Dune/Window.hpp>

void OpenNote(const dune::Window &owner) {
  dune::FileDialogOptions options;
  options.title = "Open a note";
  options.filters = { { "Text", { "txt", "md" } } };
  const auto file = dune::OpenFileDialog(owner, options);
  if (!file) {
    std::cerr << file.error().Message() << '\n';
  } else if (*file) {
    const auto text = dune::ReadText(**file, 1024 * 1024);
    if (text) {
      std::cout << text->size() << " bytes\n";
    } else {
      std::cerr << text.error().Message() << '\n';
    }
  } else {
    std::cout << "Cancelled\n";
  }
}
```

Use a UTF-8 title (1024 bytes maximum), an optional absolute `initialDirectory` and, for saves, a single UTF-8 `suggestedName` up to 255 bytes. Avoid controls, colons, path components and embedded NUL. Each of up to 16 filters has a UTF-8 name (1–256 bytes) and 1–16 extensions (1–32 ASCII letters or digits without dots). Directory selection takes no filters. Invalid options return `InvalidArgument` before UI opens. A bad owner or caller thread returns `InvalidState`.

The returned paths are owned. Each is limited to 32,767 native units, the selection to 1,024 paths and 4 MiB of native path storage. Linux also limits the encoded URI list to 4 MiB and each decoded path to 4,096 bytes. Unsupported services return `Unsupported`. The [platform notes](../Backends/Window.md#native-dialogs) explain filter and parenting differences. Native save panels handle overwrite prompts. Acceptance only selects a name. Handle [writing or replacing it](Core.md#read-and-replace-files) separately, as permissions or content may change after selection.

Run [FileBrowser](../../Examples/Window/FileBrowser.cpp) for all four operations without opening or writing the selected files.

## Temporary display modes

`SetFullscreen(true)` uses desktop fullscreen. For a deliberate resolution change, check `Capabilities().exclusiveFullscreen`, focus a visible window, then pass an advertised `DisplayMode` for its display to `SetExclusiveFullscreen`. Use a zero refresh rate to leave the choice to the backend. Only one Dune window can own a mode at once. Leave it explicitly with `SetExclusiveFullscreen(std::nullopt)` and check for restoration errors. Focus loss or teardown also attempts release. Win32 restores the saved placement when leaving the mode, including on hide or minimize. Check `IsExclusiveFullscreen()` before drawing again. Recreate dependent resources after size changes.

Core Graphics captures the window's display and uses a borderless window above the shielding level. Win32 tests a same-color-depth mode, then applies temporary display settings. X11 selects the unmirrored output at the window center and requests EWMH fullscreen within the existing root geometry. The window manager retains placement authority. Wayland does not grant clients control over physical display modes. Avoid mode changes during hotplug, while another application controls the output, or during desktop fullscreen transitions. See [Displays](../../Examples/Window/Displays.cpp) with `--exclusive WIDTH HEIGHT`.

## Changing the frame

`WindowConfig::borderless` controls the initial frame. When `Capabilities().decorations` is true, `SetDecorated(false)` requests a window without the title bar and `SetDecorated(true)` requests the usual frame again. Use a restored window outside fullscreen transitions and live resize. This preserves the window ID and native content surface. The manager decides the final geometry and may retain resize borders or ignore the hint. Continue handling resize and scale events.

Set `WindowConfig::opacity` to request whole-window alpha before the window appears. Omit it for normal window creation. An explicit value outside [0,1] throws `std::invalid_argument`. Construction fails with `std::runtime_error` if the request is unsupported, including on Wayland or X11 without the window manager property. On Windows specify even an initial value of `1.f` to enable later changes. This selects a [different native window class](../Guides/Interop.md).

`SetOpacity` applies a factor from 0 through 1 to the whole window when `Capabilities().opacity` is true. Set 1 to restore normal opacity. The [PointerModes example](../../Examples/Input/PointerModes.cpp) toggles opacity with O and decorations with D.

## Custom window hit testing

For a custom title bar, create a window with `dune::WindowConfig{ .borderless = true }`. Check `window.Capabilities().hitTest` before relying on [SetHitTest](../Reference/Window/Window.md#window). A nonempty callback on an unsupported desktop returns `Unsupported`. Keep a usable decorated frame or another way to close the window when the request fails.

The callback receives a logical client point with the origin at top left. This example reserves a clickable area on the left of the title bar and a six-unit resize strip above it.

```cpp
#include <Dune/Window.hpp>

std::expected<void, dune::Error> InstallFrame(dune::Window &window) {
  return window.SetHitTest([](dune::Point2f p) {
    using dune::HitTest;
    if (p.y < 6) {
      return HitTest::ResizeTop;
    }
    if (p.y < 40 && p.x >= 48) {
      return HitTest::Drag;
    }
    return HitTest::Client;
  });
}
```

* `HitTest::Client` delivers normal input. Use it for buttons and editable fields. `Drag` lets the user move the window. A frame operation can consume a mouse press before it reaches your event loop.
* Use `ResizeTop`, `ResizeRight`, `ResizeBottom` and `ResizeLeft` for sides. Test corners first when they overlap a side. Return `ResizeTopLeft`, `ResizeTopRight`, `ResizeBottomLeft` or `ResizeBottomRight`. With `.resizable = false` at creation, resize results become `Client` and dragging remains available.
* `window.HitTestAt(point)` classifies a point without starting an operation. It returns `Client` outside the client area, without a callback or on a callback error. Use this same classification to [choose hover cursors](#icons-and-cursors). The desktop may override or ignore a request, especially in fullscreen or during pointer confinement.
* The peer owns the callback until replacement, removal with `window.SetHitTest({})` or teardown. Moving the window transfers the callback. Keep captures alive and avoid references to a window owner that may move. The callback runs synchronously on the main thread, including during native dispatch. Keep it short. Never mutate or destroy the window, pump events, replace the callback or throw from it.

On X11 the manager must support `_NET_WM_MOVERESIZE`. On Wayland a seat and the optional xdg-shell bindings allow a compositor-driven move or resize even though absolute positioning is unavailable. See the [backend matrix](../Backends/Window.md) for platform differences.

Run [CustomFrame](../../Examples/Renderer/CustomFrame.cpp) on a desktop with text layout support. Drag the dark bar, resize from the sides and corners, click the center to cycle cursors and use the red close button or Escape to exit. The example uses Renderer to draw the controls. Hit testing itself needs only Window.

```sh
cmake --preset renderer
cmake --build --preset renderer --target DuneRendererCustomFrame
Build/Presets/renderer/Examples/DuneRendererCustomFrame
```

## Icons and cursors

Use `window.SetCursor(dune::Cursor::Hand)` for a clickable link and restore `Cursor::Arrow` when leaving it. A cursor describes the action. To make the title bar draggable, install a [hit test](#custom-window-hit-testing) separately. Update the cursor when the target or drag state changes and check the returned result.

| Interaction | [Cursor](../Reference/Window/Window.md#cursor) |
| --- | --- |
| Standard pointer, text, link, precision selection, invisible | `Arrow`, `Text`, `Hand`, `Crosshair`, `Hidden` |
| Four-way move, ready to drag, dragging | `Move`, `Grab`, `Grabbing` |
| Left/right or top/bottom edges | `ResizeHorizontal`, `ResizeVertical` |
| Top-left or bottom-right corner | `ResizeNWSE` |
| Top-right or bottom-left corner | `ResizeNESW` |
| Busy, forbidden, context help | `Wait`, `NotAllowed`, `Help` |

`Capabilities().cursor` reports general support. An individual shape may still return `Unsupported`. Wayland looks up names in the active theme. Win32 and X11 use Dune images for `Grab` and `Grabbing`, requiring XRender on X11. AppKit uses Dune images for `Move`, `Wait` and `Help`. It also uses images for diagonal resizing when the macOS 15 native shapes are unavailable. These images are static. Choose an available alternative such as `Hand` or `Arrow` on failure.

Check `Capabilities().icon` and `Capabilities().customCursor` independently. Both `SetIcon(pixels, size)` and `SetCursor(pixels, size, hotspot)` copy a top-down row-major array of straight RGBA `Color` values. Each dimension must be 1–256 pixels. The cursor hotspot is relative to the upper left and must be inside the image. No Renderer dependency is needed. A server may impose smaller limits.

Use `ResetIcon()` to remove the per-window icon and `SetCursor(dune::Cursor::Arrow)` to restore the normal pointer where available. Invalid dimensions return `InvalidArgument` before native calls. Valid requests on an unavailable backend return `Unsupported`. The desktop decides which icon to display. On Wayland, an optional toplevel icon protocol accepts square images. Dune centers other sizes with transparent padding. Press `f` in the example to request keyboard focus on the other window. On Wayland this needs xdg-activation-v1 and a recent focused key or button interaction. Check `EventFocus` for the compositor’s decision. See [MultipleWindows](../../Examples/Window/MultipleWindows.cpp) for two independent windows and [native behavior](../Backends/Window.md#window-images) for ownership.

## Pointer modes

Check `Capabilities().relativeMouse` and `Capabilities().cursorConfinement` separately. `SetRelativeMouse(true)` requests locked motion. Use `EventMouseMoved::delta` for movement. `SetCursorConfined(true)` restricts the pointer to the client while keeping absolute coordinates. Both leave cursor visibility independent. Select `Cursor::Hidden` explicitly if needed.

Enable one mode at a time on the focused window. Disable that mode before switching. Repeated release is safe on supporting backends. Competing modes or insufficient focus return `InvalidState` and absent capabilities return `Unsupported`. Check each result. A successful request can still await compositor approval. Focus loss and destruction release the mode. Regaining focus never automatically reacquires it. A native menu, changed capture or lost input device can also end a request.

While confined, read `EventMouseMoved::position` in logical client units. AppKit keeps the system pointer associated and uses its normal absolute motion and acceleration in the interior. It corrects positions beyond the client boundary and derives confined deltas from bounded positions. Keep pumping events so the window can enforce the boundary. AppKit relative mode still uses device deltas.

Run [PointerModes](../../Examples/Input/PointerModes.cpp) from the `core` preset as `DuneInputPointerModes`. Press S to cycle cursor styles, C to compare confined motion with free motion, R to try relative movement, Escape to release and Q to exit. See [native behavior](../Backends/Window.md#pointer-control-and-decorations) before integrating with a host that manages grabs or pointer constraints.

## Running the event loop

An optional [immediate-mode GUI](GUI.md#frame-loop) consumes the same chronological batch. Pass application appearance events to every context and scope gamepad input to the active one. After submission, use `GUIFrame::consumed` to route remaining input to your scene. Application close and quit handling stays in the event loop. Use a wake-aware wait when serving [native assistive actions](GUI.md#input-and-accessibility).

See the [event API](../Reference/Window/Event.md#waitevent) and [timed event loop guide](EventLoop.md) for scheduling a repaint, handling exposure and waking the main thread from a worker. `RequestRedraw()` coalesces pending requests per window. `WaitEventFor` and `WaitEventUntil` distinguish an event, timeout, wake and final teardown.

[BasicWindow](../../Examples/Window/BasicWindow.cpp) uses blocking waits for an idle app. An animation or renderer usually drains the queue once per frame.

```cpp
while (auto event = dune::PollEvent()) {
  if (event.IsType<dune::EventQuit>()) {
    running = false;
  }
  if (event.Window() != window.Id()) {
    continue;
  }
  if (event.IsType<dune::EventWindowCloseRequest>()) {
    running = false;
  }
  if (auto resize = event.GetIf<dune::EventWindowResized>()) {
    updateViewport(resize->framebuffer);
  }
}
```

The queue is shared by all windows. A multi-window app should route each event by ID instead of filtering away other windows' events. ID zero belongs to the application, including gamepads and display changes. Both pumps return an empty `Event` when no window remains. `WaitEvent` may block while all live windows are hidden. The pump may dispatch non-Dune messages on the same thread. Avoid simultaneously running a separate native event consumer.

Creation, focus, movement, resize, input and close requests carry the originating ID. Destruction removes queued events referencing that ID. A request to close does not release the resource. Accept it by destroying the owner or ignore it. `Timestamp()` records entry into Dune using the steady clock. Events own their text and file lists. A pointer from `GetIf<T>()` borrows from its event. A visitor passed to `Visit` must also handle `std::monostate`.

## Mapping inputs

* `Input()` is the latest state of events already dispatched by the native pump. A single native message can generate several Dune events. Process events in order for exact transitions. Focus loss clears pressed keys, buttons and modifiers to avoid stuck inputs. A standalone `InputState` can replay events for one ID.
* Use [portable keys and shortcuts](EventLoop.md#bind-an-action) for bindings. The original `scanCode` and `keyCode` fields remain backend-specific. AppKit uses hardware key codes and the first scalar ignoring modifiers. Win32 uses extended scan codes and virtual keys. X11 uses X keycodes and KeySyms. Wayland uses evdev codes and xkbcommon. Save the backend with native bindings. Use committed UTF-8 `EventText` for text. When `Capabilities().composition` is true, replace the transient pre-edit string with each `EventComposition` and clear it on an empty update. Apply each commit once. See [editing text](#editing-text) for automatic command handling and IME candidate positioning or [TextInput](../../Examples/Input/TextInput.cpp) for raw events.
* Mouse positions use logical content coordinates. Scroll deltas can have fractions. A precise scroll is measured in finer device units. Use [pointer modes](#pointer-modes) for locked or confined input. A custom cursor takes a copy of straight RGBA pixels.
* `EventTouch` positions use [0,1] with the top-left at zero. AppKit sets `EventTouch::indirect` on trackpad contacts. These positions describe the finger on the pad and can differ from the cursor. Use `EventMouseMoved` and `EventMouseButton` for cursor interaction. A finger can stay on the pad through an entire click and release. Windows uses the digitizer's mapped display. [Linux](../Backends/Window.md#touch-on-linux) uses the logical client area at contact begin, clamping movement outside that area. Track each contact by window and contact ID from `Began` until `Ended` or `Cancelled`. Discard state for destroyed windows.
* `EventPen` positions use logical client units. Pressure ranges from zero to one. Physical devices and OS gesture policy affect delivery. See [MultipleWindows](../../Examples/Window/MultipleWindows.cpp) and [Win32 details](../Backends/Window.md#touch-and-pen-on-windows).

## Editing text

Use one [TextInput](../../Include/Dune/Window/TextInput.hpp) per editable field and keep its [TextBuffer](TextBuffer.md) independently. Include `<Dune/Window.hpp>` and link `Dune::Window`. Route the focused field’s events once, in order, on the main thread. The handler returns `true` for a consumed event, `false` for unrelated input or an error from validation, the clipboard or the buffer.

```cpp
#include <iostream>
#include <Dune/Window.hpp>

void Edit(dune::Window &window, dune::TextBuffer &buffer, dune::TextInput &input,
          const dune::Event &event) {
  if (event.Window() != window.Id()) {
    return;
  }
  auto handled = input.Handle(buffer, event);
  if (!handled) {
    std::cerr << handled.error().Message() << '\n';
  } else if (*handled || event.IsType<dune::EventFocus>()) {
    window.RequestRedraw();
  }
}
```

`Handle` inserts committed `EventText` into the buffer. Leave insertion to this handler when using it. Enter inserts a line feed and Tab inserts a tab. Single control codes emitted by native key translation are ignored to avoid duplicate edits.

| Input | Effect |
| --- | --- |
| Left / Right, optionally Shift | Move by a grapheme in logical order or extend the selection. |
| Backspace / Delete | Erase the selection or one adjacent grapheme. |
| Option on macOS, Control elsewhere | With an arrow or deletion above, move or delete by word. |
| Primary+A, C, X or V | Select all, copy, cut or paste. Primary means Command on macOS and Control elsewhere. |
| Primary+Z, Primary+Shift+Z or Primary+Y | Undo with Z. Either of the other combinations redoes the edit. |

Copy and cut require a selection to write to the [clipboard](#clipboard-and-file-drops). Cut removes the selection only after a successful clipboard write. An empty paste leaves the selection unchanged. A successful paste is one edit under the buffer’s [history limits](TextBuffer.md#bound-the-document-and-its-history). The [command tests](../../Tests/TextCommands.cpp) use a simulated clipboard.

Draw `input.Preedit()` as a separate preview. The view borrows up to 65,535 UTF-8 bytes until the next event or cancellation. During a nonempty preview, the handler leaves key commands to the input method. Empty composition updates and focus loss clear the preview. Forward focus changes even if the field is losing focus. Call `input.Cancel()` when switching fields in the same window. It clears the local preview without committing or resetting the system IME.

### Position the IME candidate window

When `window.Capabilities().textInputRect` is true, call `window.SetTextInputRect(caret)` with a finite, nonempty `dune::Rectf` in logical client coordinates. All four edges must lie within [-32767, 32767]. Invalid rectangles return `InvalidArgument`. Refresh the hint as the caret, scrolling, layout or display scale changes. For a renderer caret measured in pixels, add the text drawing origin and scroll offset, then divide by `window.ContentScale()`.

The input method controls final placement. AppKit converts the rectangle to screen coordinates, Win32 supplies a candidate exclusion area, X11 requests an XIM spot location and Wayland submits the rectangle through text-input-v3 on text focus. An unavailable context or unsupported XIM hint may return `Unsupported` even after a capability check. Text entry can continue without positioning.

Run the [multiline editor](../../Examples/Renderer/Editor.cpp) to select across lines, paste, undo and try a composition. It uses [text layout](Renderer.md#text-layout) for mouse hit tests, selection rectangles and visual caret motion before passing remaining events to `TextInput`. This example needs a text backend.

```sh
cmake --preset renderer
cmake --build --preset renderer --target DuneRendererEditor
Build/Presets/renderer/Examples/DuneRendererEditor
```

## Clipboard and file drops

Check `window.Capabilities().clipboard` and `.fileDrop` at the time of use. Call `SetClipboardText` with UTF-8 and no embedded NUL. `ClipboardText()` returns an owned UTF-8 string or an error. Empty text is valid. In [TextInput](../../Examples/Input/TextInput.cpp), press Ctrl+C or Command+C to replace the clipboard with a sample, then use Ctrl+V or Command+V to check it. The example reports the byte count without printing pasted data.

On Linux, keep a window open and pump events to serve other clients. A clipboard request can wait up to one second for a peer while the display server is responsive. Read in response to a user action, outside a frame's drawing loop. Wayland also requires keyboard focus for reads and a focused key or button interaction for writes. Publishing a selection does not guarantee persistence after the final window closes.

`EventFilesDropped` owns the paths and carries the target window ID. Inspect the paths before opening anything. A drop provides no guarantee of existence, access, content or continued identity. On Linux the library accepts copy operations for local file URIs only. See [transfer limits and protocol details](../Backends/Window.md#linux-clipboard-and-drops).

## Gamepads

Call `Gamepads()` on the main thread with at least one live window. A successful empty snapshot means no supported pad was found. Discovery and the event pump both queue changes. The [native sources](../Backends/Window.md#controller-input) map face buttons by position. Positive stick axes point right and down. Apply `NormalizeAxis(raw, calibration)` to a stick or use triggers directly in [0,1].

Route `EventGamepadConnection`, `EventGamepadButton` and `EventGamepadAxis` by controller ID. Their window ID is zero. Keep a controller ID only until observed disconnection or final window teardown. A reconnect receives a new ID. Polling can miss a very short press or a disconnect and reconnect between readings. Initial discovery can take a polling interval.

Check `GamepadState::vibration` before requesting a pulse with `Vibrate(id, intensity, duration)`. Use intensity in [0,1] and a duration greater than zero and at most five seconds. Check the result because availability can change between discovery and the request. The [Gamepad example](../../Examples/Input/Gamepad.cpp) enables pulses only with `--vibrate`.

See [platform coverage](../Backends/Window.md), [native graphics interop](../Guides/Interop.md) and [examples](../../Examples/README.md).

## Implementation invariants

[Window.cpp](../../Source/Window/Window.cpp) validates shared inputs and owns the main-thread FIFO, IDs and snapshots. Each owned [WindowPeer](../../Source/Window/Peer.hpp) stays at a stable address so moving the public owner cannot invalidate callback targets. Register a native callback only when its required state exists. Detach it before native teardown. If initialization fails, base destruction drops queued events for that ID. Closing the final peer releases pending application notifications. No background thread may call Emit.

When adding an event, document its units, ownership and routing, add the payload to `Event::Payload`, implement dispatch in supported peers, and extend `InputState::Apply` if it is stateful. Test replay and focus loss in [Events.cpp](../../Tests/Events.cpp). Add a native integration case in [Windows.cpp](../../Tests/Windows.cpp) or the relevant platform test and update the support table.

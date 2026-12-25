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

## Temporary display modes

`SetFullscreen(true)` uses desktop fullscreen. For a deliberate resolution change, check `Capabilities().exclusiveFullscreen`, focus a visible window, then pass an advertised `DisplayMode` for its display to `SetExclusiveFullscreen`. Use a zero refresh rate to leave the choice to the backend. Only one Dune window can own a mode at once. Leave it explicitly with `SetExclusiveFullscreen(std::nullopt)` and check for restoration errors. Focus loss or teardown also attempts release. Win32 restores the saved placement when leaving the mode, including on hide or minimize. Check `IsExclusiveFullscreen()` before drawing again. Recreate dependent resources after size changes.

Core Graphics captures the window's display and uses a borderless window above the shielding level. Win32 tests a same-color-depth mode, then applies temporary display settings. X11 selects the unmirrored output at the window center and requests EWMH fullscreen within the existing root geometry. The window manager retains placement authority. Wayland does not grant clients control over physical display modes. Avoid mode changes during hotplug, while another application controls the output, or during desktop fullscreen transitions. See [Displays](../../Examples/Window/Displays.cpp) with `--exclusive WIDTH HEIGHT`.

## Changing the frame

`WindowConfig::borderless` controls the initial frame. When `Capabilities().decorations` is true, `SetDecorated(false)` requests a window without the title bar and `SetDecorated(true)` requests the usual frame again. Use a restored window outside fullscreen transitions and live resize. This preserves the window ID and native content surface. The manager decides the final geometry and may retain resize borders or ignore the hint. Continue handling resize and scale events.

Set `WindowConfig::opacity` to request whole-window alpha before the window appears. Omit it for normal window creation. An explicit value outside [0,1] throws `std::invalid_argument`. Construction fails with `std::runtime_error` if the request is unsupported, including on Wayland or X11 without the window manager property. On Windows specify even an initial value of `1.f` to enable later changes. This selects a [different native window class](../Guides/Interop.md).

`SetOpacity` applies a factor from 0 through 1 to the whole window when `Capabilities().opacity` is true. Set 1 to restore normal opacity. The [PointerModes example](../../Examples/Input/PointerModes.cpp) toggles opacity with O and decorations with D.

## Icons and cursors

Check `Capabilities().icon` and `Capabilities().customCursor` independently. Both `SetIcon(pixels, size)` and `SetCursor(pixels, size, hotspot)` copy a top-down row-major array of straight RGBA `Color` values. Each dimension must be 1–256 pixels. The cursor hotspot is relative to the upper left and must be inside the image. No Renderer dependency is needed. A server may impose smaller limits.

Use `ResetIcon()` to remove the per-window icon and `SetCursor(dune::Cursor::Arrow)` to restore the normal pointer where available. Invalid dimensions return `InvalidArgument` before native calls. Valid requests on an unavailable backend return `Unsupported`. The desktop decides which icon to display. On Wayland, an optional toplevel icon protocol accepts square images. Dune centers other sizes with transparent padding. Press `f` in the example to request keyboard focus on the other window. On Wayland this needs xdg-activation-v1 and a recent focused key or button interaction. Check `EventFocus` for the compositor’s decision. See [MultipleWindows](../../Examples/Window/MultipleWindows.cpp) for two independent windows and [native behavior](../Backends/Window.md#window-images) for ownership.

## Pointer modes

Check `Capabilities().relativeMouse` and `Capabilities().cursorConfinement` separately. `SetRelativeMouse(true)` requests locked motion. Use `EventMouseMoved::delta` for movement. `SetCursorConfined(true)` restricts the pointer to the client while keeping absolute coordinates. Both leave cursor visibility independent. Select `Cursor::Hidden` explicitly if needed.

Enable one mode at a time on the focused window. Disable that mode before switching. Repeated release is safe on supporting backends. Competing modes or insufficient focus return `InvalidState` and absent capabilities return `Unsupported`. Check each result. A successful request can still await compositor approval. Focus loss and destruction release the mode. Regaining focus never automatically reacquires it. A native menu, changed capture or lost input device can also end a request.

[PointerModes](../../Examples/Input/PointerModes.cpp) demonstrates switching modes and an Escape shortcut to release. See [native behavior](../Backends/Window.md#pointer-control-and-decorations) before integrating with a host that manages grabs or pointer constraints.

## Running the event loop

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
* Physical scancodes and logical keycodes are backend-specific. AppKit uses hardware key codes and the first scalar ignoring modifiers. Win32 uses extended scan codes and virtual keys. X11 uses X keycodes and KeySyms. Wayland uses evdev codes and xkbcommon. Save the backend with native bindings. Use committed UTF-8 `EventText` for text. When `Capabilities().composition` is true, replace the transient pre-edit string with each `EventComposition` and clear it on an empty update. Append only `EventText` to the document. AppKit anchors candidates at the upper-left of the client. Win32 keeps native candidate UI. See [TextInput](../../Examples/Input/TextInput.cpp).
* Mouse positions use logical content coordinates. Scroll deltas can have fractions. A precise scroll is measured in finer device units. Use [pointer modes](#pointer-modes) for locked or confined input. A custom cursor takes a copy of straight RGBA pixels.
* `EventTouch` positions use [0,1] with the top-left at zero. AppKit can supply indirect trackpad contacts. Windows uses the digitizer's mapped display. [Linux](../Backends/Window.md#touch-on-linux) uses the logical client area at contact begin, clamping movement outside that area. Track each contact by window and contact ID from `Began` until `Ended` or `Cancelled`. Discard state for destroyed windows.
* `EventPen` positions use logical client units. Pressure ranges from zero to one. Physical devices and OS gesture policy affect delivery. See [MultipleWindows](../../Examples/Window/MultipleWindows.cpp) and [Win32 details](../Backends/Window.md#touch-and-pen-on-windows).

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

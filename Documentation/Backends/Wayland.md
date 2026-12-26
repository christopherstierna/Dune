# Linux Wayland backend

**Verification status.** Source implemented, native compilation and runtime validation pending. The development machine has no Wayland development headers or compositor. Use the checks below on a Linux host before relying on this backend.

[Window state](../Modules/Window.md#observe-and-restore-windows) exposes keyboard focus and the configured maximize bit. The compositor retains placement, visibility and minimization policy. Floating resize suggestions can be constrained by aspect ratio. With generated stable xdg-shell bindings, `SetParent` and [custom hit testing](Window.md#custom-window-hit-testing) use the existing libdecor toplevel. [Portal dialogs](Window.md#native-dialogs) work independently of the generated protocol bindings.

## Build and first run

Supply development packages exposing `wayland-client`, `wayland-cursor`, `libdecor-0` and `xkbcommon` through pkg-config, Linux input event codes, and a working libdecor plugin. The compositor must provide `wl_compositor`, `wl_shm` and an xdg-shell implementation usable by libdecor. The example below enables Renderer, so also [supply stb](../Guides/Build.md#automatic-backend-selection) before configuring.

```sh
pkg-config --modversion wayland-client wayland-cursor libdecor-0 xkbcommon
cmake -S . -B Build/Wayland -G Ninja -DDUNE_WINDOW_BACKEND=Wayland \
  -DDUNE_BUILD_TESTS=ON -DDUNE_BUILD_EXAMPLES=ON -DDUNE_RENDERER=ON \
  -DDUNE_TEST_LIVE=ON
cmake --build Build/Wayland
ctest --test-dir Build/Wayland --output-on-failure -R '^(Events|Desktop|Windows|TextInput|Renderer|TextEditing|Presentation)$'
Build/Wayland/Examples/DuneWindowBasicWindow
```

[Protocol discovery](../../CMake/WaylandProtocols.cmake) looks for the host `wayland-scanner`, the `wayland-protocols` pkg-config data directory, per-extension XML files and a C compiler. When supplied, it generates private C bindings in the build tree. No scanner or protocol data is needed by installed consumers. Without these tools the backend retains ordinary pointer input. Inspect the configure message and the live capability flags.

Run live tests from a logged-in Wayland session. Check `XDG_RUNTIME_DIR`, `WAYLAND_DISPLAY`, the libdecor plugin and the session's cursor theme if initialization fails. Use a floating window manager for tests that assert specific initial and requested sizes. The compositor can choose dimensions when tiling. Headless unit tests do not need an open display.

## Lifetime and dispatch

[Wayland.cpp](../../Source/Window/Wayland.cpp) supplies the [WindowPeer](../../Source/Window/Peer.hpp) implementation, seat listeners, connection management and event pump. Keep window construction, dispatch, presentation and destruction on the application main thread. The first window opens a connection. Other windows share it. Each peer has a stable address, owns one content surface and one libdecor frame, and unregisters its focus and event routes before destruction. Closing the final window releases the connection.

The backend asks [libdecor](https://sources.debian.org/src/libdecor-0/0.1.1-2/src/libdecor.h) to create and map the toplevel. On a configure callback, it acknowledges the chosen logical content size before attaching pixels. The initial configure has a ten-second timeout. A fresh opaque black buffer maps a new or resized window, including windows used without a renderer. Redraw after a size or scale change. The optional [software renderer](Renderer.md) and native applications should treat such an event as invalidating previous contents.

`PollEvent` and `WaitEvent` service the display and libdecor queues. The pump pairs a successful read preparation with a read or cancellation, following the [Wayland client API](https://wayland.freedesktop.org/docs/html/apb.html). C callbacks catch failures for the enclosing C++ call to report. After a fatal connection or dispatch failure, release presentation resources and all windows before attempting a new connection.

The `WaylandHandle` alternative borrows the display and surface. For Vulkan these are the two native objects needed by `VkWaylandSurfaceCreateInfoKHR`. For EGL an application can wrap the surface in its own Wayland EGL window. Destroy dependent graphics resources first. Leave the toplevel role, scale, surface listeners and display queue with Dune. Do not mix independent presenters on one surface. These interop paths still need native integration checks.

## Input and controls

| Area | Behavior |
| --- | --- |
| Window | UTF-8 titles up to 4,000 bytes, runtime decoration visibility through libdecor, borderless and resizable hints, client size limits, floating-window resizing and close requests |
| Custom hit testing | `Capabilities().hitTest` requires generated xdg-shell bindings and a libdecor toplevel. Moves and resizes use the seat and left-button press serial. |
| Compositor actions | Request minimize, maximize, unmaximize or fullscreen on the compositor-selected display. Restore can leave maximized or fullscreen state. Unminimizing is unavailable. Focus requests require compositor approval. |
| Focus | [xdg-activation-v1](https://wayland.app/protocols/xdg-activation-v1) uses a single-use key or button serial from the currently focused Dune window to request focus on another. An accepted request is asynchronous. Dispatch events to receive the token and observe the actual focus change. A newer request, focus loss or destruction of either peer cancels a pending token. |
| Icons | [xdg-toplevel-icon-v1](https://wayland.app/protocols/xdg-toplevel-icon-v1) and the xdg-shell declarations enable `SetIcon` and `ResetIcon`. Dune centers rectangular images in a transparent square. Compositors can prefer the desktop file’s icon. |
| Displays | [Output snapshots](#output-snapshots) and change events. When fractional scaling is absent, integer buffer scale uses the greatest scale among entered outputs, or 1 on older compositor protocols. Scale changes also emit a framebuffer resize. |
| Keyboard | First advertised seat, evdev physical scan codes and active XKB keysyms. Layout and modifiers come from compositor state. Printable UTF-8 and client key repeat use xkbcommon. Held keys update the input snapshot on focus entry. Without a keymap only physical key events remain. |
| IME candidate positioning | `Capabilities().textInputRect` requires an active text-input-v3 object. The compositor receives the logical caret rectangle for the focused surface. |
| Pointer | Logical positions and deltas, buttons and continuous scroll with positive y upward. Hidden and user-supplied RGBA cursors are supported. Each custom cursor copies its pixels. |
| Extended cursor styles | Theme lookup uses the first image of a matching name. Dune tries alternative names such as `openhand` for `grab` and `fleur` for `move`. Missing visible shapes return `Unsupported`. |
| Touch | [Normalized contacts](Window.md#touch-on-linux) on the first seat when it advertises touch. Routing follows the surface at touch down. |
| Gamepads | [Linux joystick input](Window.md#controller-input) when built with kernel joystick headers. |
| [Document commands](Window.md#desktop-integration) | Shortcuts use the focused seat. Document bars and popups are unavailable. Tray menus require an independent StatusNotifier host. |
| Clipboard and drops | [Seat data device](#clipboard-and-drops) when available. |
| Unavailable | Initially hidden windows, visibility changes, global positioning, whole-window opacity, always-on-top, attention and exclusive mode switching. Inspect `Window::Capabilities()` and check request results. |

A left press on a custom drag region sends [`xdg_toplevel.move`](https://wayland.app/protocols/xdg-shell) during the native button callback. Edges and corners request `xdg_toplevel.resize` with the corresponding direction. These requests use the original input serial, so keep ordinary controls in `HitTest::Client` regions. Dune skips frame interactions in fullscreen and while a pointer lock or confinement is pending or active. The compositor can ignore a request or take pointer focus during the interaction. Observe configure and resize events for the actual result.

[Text input v3](https://wayland.app/protocols/text-input-unstable-v3) enables on entering a Dune surface. Pre-edit and commit updates are applied together at `done`, with the previous preview cleared before a commit. Forwarded ordinary keys use XKB outside composition. `Window::SetTextInputRect` stores the caret rounded outward to whole logical surface coordinates. It submits the rectangle immediately when the surface has text focus and again on text-input entry. The default is a 1 × 1 rectangle at the top left. Dune supplies no surrounding document. [Tablet v2](https://wayland.app/protocols/tablet-v2) tracks logical position, normalized pressure and tilt per tool at frame boundaries. Pad buttons and tool-specific controls are outside the pen event.

With the optional bindings, confinement requires [pointer constraints](https://wayland.app/protocols/pointer-constraints-unstable-v1). The compositor confines the pointer and Dune continues reporting absolute positions with deltas between successive logical positions. Relative mode also requires [relative pointer](https://wayland.app/protocols/relative-pointer-unstable-v1). Dune requires pointer and keyboard focus on the same content surface. One request may be pending or active on the seat. The compositor can delay or decline activation. Absolute motion continues until a lock is active, then events carry accelerated relative deltas at a fixed logical position. A compositor release, loss of either focus, device removal, minimize request or destruction cancels the constraint. Do not create another constraint on the same surface and seat through the native handle. The protocol treats conflicting requests as a fatal error.

The seat listener binds at most version 4. Input routing uses the surface in the most recent keyboard or pointer enter callback. The evdev-to-XKB offset is applied only to the XKB lookup. See the [Wayland keyboard protocol](https://wayland.freedesktop.org/docs/html/apa.html) and [xkbcommon state API](https://xkbcommon.org/doc/current/group__state.html). A compositor-delivered keymap is limited to 16 MiB. The code copies the complete file into owned memory before parsing.

The [touch listener](https://wayland.freedesktop.org/docs/html/apa.html#protocol-spec-wl_touch) queues at most 4,096 samples until the frame boundary. Exceeding that limit raises a dispatch error. Up uses the last known position. A compositor cancellation or loss of the touch capability or seat flushes pending samples and cancels all remaining contacts, even without a frame. Destroying one window discards only its contacts and pending samples.

Compositor modifier updates refresh the focused window's `Input().Modifiers()` even when no key follows. An `EventKey` preserves the modifier mask known when the key arrived.

## Clipboard and drops

The [transfer handler](../../Source/Window/WaylandTransfer.hpp) binds a [data device](https://wayland.freedesktop.org/docs/html/apa.html#protocol-spec-wl_data_device) on the first seat when the manager is available. The manager binds up to version 3. Seat or manager removal cancels transfers. This uses core Wayland without additional generated protocols.

Clipboard reads require keyboard focus and synchronize with the compositor before choosing a matching [clipboard representation](../Modules/Clipboard.md#backend-details). The one-second read deadline includes synchronization. A changed offer or focus loss can interrupt a read. Dispatch may queue unrelated window events during the request. Writes need a serial from a key or button event while focused. Focus changes invalidate that serial. A successful request means the selection was submitted. Compositor policy can still reject it.

The event loop polls nonblocking descriptors with the display and libdecor queues. Up to four outgoing pipe or socket writers keep their own immutable byte snapshots. One incoming `text/uri-list` drop can be active. Version 3 requests copy explicitly and finishes only after an accepted transfer. Writers and incoming drops have five-second deadlines. Destroying a target cancels its pending drop. See [shared limits](Window.md#linux-clipboard-and-drops).

## Output snapshots

Before opening a window, `Monitors()` uses a temporary connection, binds only [wl_output](https://wayland.freedesktop.org/docs/html/apa.html#protocol-spec-wl_output) globals and makes two round trips. With a live connection it copies the last completed batches. Continue pumping events. Version 1 publishes individual updates as soon as a current mode is known. Later versions publish at `done`. Addition, removal or a changed snapshot emits `EventMonitorsChanged` while windows exist.

The [snapshot](../../Source/Window/WaylandOutput.hpp) lists the current physical mode first, followed by distinct advertised alternatives. Some compositors expose only the current mode. Names use version 4 connector names when available or older make and model data, with a fallback label. Dune bounds discovery at 256 outputs, 4,096 alternatives per output and 4,096 bytes per label.

Core output geometry supplies a position hint. The logical extent is estimated from rotated physical dimensions divided by the integer scale and rounded up. The per-surface [fractional-scale-v1](https://wayland.app/protocols/fractional-scale-v1) extension needs viewporter. Dune rounds each physical dimension to the nearest pixel, ties up, and sets the viewport destination to the logical size. This does not change the estimates in monitor snapshots. No primary flag is set. Use the actual window size and framebuffer for drawing. Absolute placement remains unavailable.

## Shared-memory invariants

[WaylandBuffer.hpp](../../Source/Window/WaylandBuffer.hpp) checks the byte count against the signed 32-bit shared-memory pool limit before creating a temporary file. The file must support growth and mapped access. Writable mappings preallocate storage. The blank mapping uses XRGB8888. Custom cursors and rendered images convert Dune's straight-alpha RGBA to premultiplied ARGB8888.

[WaylandSurface.hpp](../../Source/Window/WaylandSurface.hpp) is a private presentation entry point enabled for renderer builds. Each window allocates up to three writable buffers as needed. Only a compositor release permits another write to that slot. If none are available, presentation services pending events for roughly 100 ms before reporting `InvalidState`. A changed framebuffer size invalidates the slots and a stale image returns `InvalidArgument`. Discarded buffers have independent backing files that are never reused, so the compositor may finish reading them after the local proxy is destroyed. Preserve this guarantee when changing pooling or resize logic. See [wl_buffer and wl_surface lifetime rules](https://wayland.freedesktop.org/docs/html/apa.html).

## Native validation still needed

1. Run the tests above, then repeat with `DUNE_RENDERER=OFF` and a shared library build.
2. Open two windows, move keyboard and pointer focus between them, hold a repeating key, change layout and close each window independently. Verify focus loss clears pressed input.
3. Run [PointerModes](../../Examples/Input/PointerModes.cpp) with and without the optional bindings. Check refused activation, release before activation, Escape, compositor unlock, seat removal and switching windows. Verify that a single movement produces one motion stream. Try a compositor without the globals.
4. Exercise runtime decoration changes, size constraints, fullscreen and restore in floating and tiled configurations. Move between outputs of different integer scales and inspect both logical and framebuffer dimensions. Compare `DuneWindowDisplays` before window creation with `DuneWindowDisplays --watch` during rotation, hotplug and scale changes.
5. Present repeatedly while resizing. Check release callbacks, premultiplication, custom cursor hotspots and recovery after stale images. Use a sanitizer build to inspect destruction with buffers still in flight.
6. Run [clipboard and drop checks](../Development/Verification.md#clipboard-file-drops-and-contacts) with two windows, selection replacement, focus loss and a receiver that closes its pipe. Verify that no event targets a destroyed window.
7. With Renderer and text support available, run [CustomFrame](../../Examples/Renderer/CustomFrame.cpp). Try each cursor shape, the title strip, all eight resize zones and the close button. Check a theme with missing shapes and a build without generated xdg-shell bindings. In [Editor](../../Examples/Renderer/Editor.cpp), check the candidate anchor after wrapping, scrolling and scale changes. Repeat with text-input-v3 unavailable.

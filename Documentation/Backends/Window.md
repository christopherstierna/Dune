# Native window coverage

The table describes source implementations. It does not certify target runtime behavior. See the [roadmap](../Development/Roadmap.md) for what has run. The backend is chosen at configure time. `Window::Capabilities()` reflects instance support. An accepted setter means the request was submitted. Compositors and window managers can override placement, focus, sizes and decorations. Errors for unsupported operations use `ErrorCode::Unsupported`.

| Facility | AppKit | Win32 | X11 | Wayland |
| --- | --- | --- | --- | --- |
| Native owner, multiple IDs and close requests | Yes | Yes | Yes | Yes |
| Size requests and constraints | Yes | Yes | WM hints | Compositor negotiation |
| Absolute position and hide/show | Yes | Yes | WM requests | Unavailable |
| Desktop fullscreen | Native Space | Borderless monitor | EWMH when advertised | libdecor |
| Keyboard focus request | Yes | Yes | WM request | Optional xdg-activation-v1 |
| Floating level and attention | Yes | Yes | EWMH when advertised | Unavailable |
| Whole-window opacity | Yes | Opt in at creation | When advertised by the WM | Unavailable |
| Monitor list and advertised modes | Yes | Yes | Optional RandR 1.3+ | wl_output, approximate bounds |
| Exclusive mode | Core Graphics capture | CDS_FULLSCREEN | Single-output RandR + EWMH | Unavailable |
| High DPI | Backing scale | Requires application DPI policy | Pixel coordinates | Fractional surface or integer output scale |
| Clipboard text | Yes | Yes | CLIPBOARD selection | Data device, focus required |
| Incoming file drops | Yes | Yes | Xdnd 3–5, local URIs | Data device, local URIs |
| Text input | UTF-8 and basic pre-edit | UTF-8 and IMM32 pre-edit | XIM callbacks or basic fallback | xkbcommon and optional text-input-v3 |
| Standard and hidden cursors | Yes | Yes | Yes | Depends on cursor theme |
| Custom cursor | Yes | Owned Win32 cursor | Optional XRender ARGB32 | Shared memory |
| Per-window icon | Unavailable | Small and large icon slots | EWMH when advertised | Optional xdg-toplevel-icon-v1 |
| Runtime decorations | NSWindow style | Windowed style | Motif hint | libdecor visibility |
| Relative motion mode | Core Graphics | Recenter with ClipCursor | Recenter with XGrabPointer | Optional lock and relative pointer protocols |
| Cursor confinement | Core Graphics warps | ClipCursor | XGrabPointer | Optional pointer constraints protocol |
| Gamepads | GameController | XInput | Optional Linux joystick | Optional Linux joystick |
| Vibration | Core Haptics | XInput motors | Optional evdev | Optional evdev |
| Touch | Native APIs | WM_POINTER | Optional XInput 2.2+ | Seat touch capability |
| Pen | Native APIs | WM_POINTER | XI2 pressure devices | Optional tablet-v2 |

* [AppKit.mm](../../Source/Window/AppKit.mm) installs an application delegate only when Dune creates the shared application. An existing host keeps its own delegate. The application remains process-wide after the last window. The view and delegate translate AppKit input and own cursor state. Screen changes invalidate the display list. Shared observers are released after the last peer.
* [Win32.cpp](../../Source/Window/Win32.cpp) routes through the native window's user data. The application controls DPI awareness. Use a per-monitor-aware manifest. Without it, Windows can virtualize coordinates and the framebuffer size. An explicit `WindowConfig::opacity` selects a layered HWND and maps [0,1] to byte alpha by nearest rounding. This window class lacks the private device context used for OpenGL. The default class keeps CS_OWNDC and rejects opacity changes. Clipboard writes need an active owner. Multiple windows may each receive the same broadcast notification.
* [X11.cpp](../../Source/Window/X11.cpp) shares an Xlib display across live windows. Configure a UTF-8 locale and input method in the host for full text input. X11 errors can be asynchronous. The current implementation does not replace the host's Xlib I/O error policy. EWMH behavior depends on the active window manager. [Window opacity](https://specifications.freedesktop.org/wm/latest/ar01s05.html) checks `_NET_SUPPORTED` for `_NET_WM_WINDOW_OPACITY`. The setter writes a 32-bit value and removes the property at full opacity. Blending depends on the compositor.
* [Wayland.cpp](../../Source/Window/Wayland.cpp) associates a native surface with a libdecor frame. Consult [Wayland notes](Wayland.md) for protocol and compositing constraints. Do not assign a second surface role.

## Display discovery

[RandR](https://www.x.org/releases/current/doc/randrproto/randrproto.txt) support requires the [X11 build dependencies](../Guides/Build.md#automatic-backend-selection) and a server providing version 1.3 or later. `Monitors()` reports active outputs on the default X screen, including clones. Bounds use the rotated CRTC frame at scale 1. Advertised modes retain physical dimensions. Rates use pixel clock and scan totals with interlace and double-scan adjustments. The primary flag follows the server. Screen, controller, output and supported resource change notifications invalidate the snapshot. Multiple events may describe the same change.

X11 limits a query to 1,024 outputs, 65,535 screen modes, 262,144 mode references in total and 4,096 bytes per name. Unavailable RandR returns `Unsupported`. A topology change during collection can cause a platform error. Retry after the next change. [Wayland output discovery](Wayland.md#output-snapshots) has different bounds and naming rules.

## Text composition on Windows

[Win32](../../Source/Window/Win32.cpp) reads the focused peer's pre-edit string during [WM_IME_COMPOSITION](https://learn.microsoft.com/en-us/windows/win32/intl/wm-ime-composition) using [ImmGetCompositionStringW](https://learn.microsoft.com/en-us/windows/win32/api/imm/nf-imm-immgetcompositionstringw). It limits each UTF-16 read to 64 KiB. Cancellation, composition end, input context deactivation, language change, focus loss and invalid reads clear an active preview. A result can clear the previous preview and start a new one in the same update. Default processing owns candidate UI and forwards commits to `WM_CHAR`. Only that last path emits `EventText`. There is no selection range, candidate list or document editing API.

## Touch and pen on Windows

[Win32](../../Source/Window/Win32.cpp) observes [pointer messages](https://learn.microsoft.com/en-us/windows/win32/inputmsg/wm-pointerdown) per HWND. Capability flags report backend support even when hardware is absent. Each message supplies its latest sample. There is no history replay. Default processing still runs, so a gesture can also generate a compatibility mouse event.

* Use the [digitizer's mapped display](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getpointerdevicerects) for normalized touch coordinates. If unavailable, the peer uses the monitor under the initial contact. The origin is at the top left. The mapping stays fixed for that sequence.
* [Pen samples](https://learn.microsoft.com/en-us/windows/win32/api/winuser/ns-winuser-pointer_pen_info) use logical client positions. Pressure is divided by 1,024 and tilt axes by 90 degrees. Missing channels report zero. Hover, release and cancellation have zero pressure.
* [Contact tracking](../../Source/Window/Win32Contacts.hpp) holds up to 256 active contacts per window. Loss of capture, pointer cancellation or leave, missing pointer data and interrupted interactions end affected sequences. Focus loss, hiding, minimizing and display changes also cancel active contacts. Check [the native procedure](../Development/Verification.md#clipboard-file-drops-and-contacts) on a pen and multi-touch display.

## Linux text and tablet input

[X11 input](../../Source/Window/X11Input.hpp) negotiates [XIM callback styles](https://www.x.org/releases/current/doc/libX11/libX11/libX11.html). Configure the locale before the first window. XIM supplies character indices for incremental replacements. Dune validates and replaces entire UTF-8 characters, limits previews to 65,535 bytes and ignores feedback-only edits. Without a supported style, clients still receive committed text through XIM or the Latin-1 fallback. X11 computes application activation from the connection’s currently focused window. Wayland uses keyboard focus after draining each event batch.

[XInput 2.2](../../Source/Window/X11Pen.hpp) handling selects individual non-touch slave devices with an absolute pressure axis and tracks sparse pressure and tilt updates. Button 1 represents contact. Devices without a labelled pressure axis cannot be identified as pens. Refresh capabilities after a device change. See [Wayland seat support](Wayland.md#input-and-controls).

## Touch on Linux

[Both Linux peers](../../Source/Window/LinuxContacts.hpp) normalize logical coordinates against the client size at the start of each contact. A resize leaves that denominator unchanged. Movement outside the client area clamps to [0,1]. A reused active ID cancels the previous sequence before starting another. Closing a window drops its pending samples. Keyboard focus can move independently of touch.

* [Wayland](Wayland.md#input-and-controls) tracks up to 256 simultaneous contacts across the first seat. Check `Capabilities().touch` again after a device change.
* [X11](../../Source/Window/X11.cpp) tracks up to 256 simultaneous contacts per window. It needs the [optional Xi library](../Guides/Build.md#automatic-backend-selection), headers with touch declarations and a server supporting [XInput 2.2](https://www.x.org/releases/current/doc/inputproto/XI2proto.txt). The capability indicates successful event selection, independent of hardware. Dune selects touch begin, update and end on master devices and makes no grabs for touch. Unmapping cancels active contacts. Drivers may also emulate pointer input.

[Portable tests](../../Tests/Contacts.hpp) cover routing, teardown, limits and cancellation. [Native validation](../Development/Verification.md#clipboard-file-drops-and-contacts) of both event sources remains pending.

## Linux clipboard and drops

Both peers cap incoming and outgoing text and incoming URI lists at 4 MiB. The [URI parser](../../Source/Window/Transfer.hpp) accepts absolute `file:` paths with no authority, an empty authority or `localhost`. It handles CRLF and LF, decodes percent escapes once and preserves literal plus signs. It skips comments, remote locations, malformed escapes, raw spaces, query strings, fragments, encoded separators, controls, invalid UTF-8 and paths over 4,096 decoded bytes. More than 1,024 valid paths rejects the batch. No valid paths means no event. A successful drop requests copy only. No file is opened, moved or deleted.

The [X11 selection handler](../../Source/Window/X11Transfer.hpp) uses a private window on the shared display. It owns `CLIPBOARD` until replaced or the final window closes. [ICCCM](https://www.x.org/releases/current/doc/xorg-docs/icccm/icccm.html) conversions support UTF-8, Latin-1 where representable, `TARGETS`, `TIMESTAMP`, bounded `MULTIPLE` and incremental sends and receives. Up to eight outgoing streams can be active, with a five-second inactivity timeout. Each `MULTIPLE` request accepts up to 32 pairs. Clipboard reads leave unrelated UI events queued. The one-second conversion deadline assumes a responsive X server. Synchronous Xlib calls can block on the server itself.

[Xdnd](https://www.freedesktop.org/wiki/Specifications/XDND/) versions 3 through 5 negotiate `text/uri-list`. External type lists accept up to 256 entries. One incoming drop per display has five seconds to complete. Closing the destination cancels delivery. Dune temporarily installs an X error handler around requests targeting foreign windows and forwards unrelated errors. Keep the borrowed display on the UI thread and avoid concurrent replacement of the process-wide X error handler. Dune leaves the host I/O error policy in place.

See [Wayland data transfers](Wayland.md#clipboard-and-drops) for seat, focus and serial requirements.

## Controller input

* [GameController](../../Source/Window/GameController.mm) polls Apple extended profiles and uses Core Haptics for pulses.
* [XInput](../../Source/Window/XInput.cpp) polls four slots. It checks missing slots at most once every 250 ms. Advertised motor support enables equal-strength pulses on both motors. A one-shot timer stops the motors even if event processing pauses. Replacement and teardown drain outstanding callbacks. A rapid replacement in the same slot can go undetected between samples.
* [Linux](../../Source/Window/LinuxGamepad.cpp) uses read-only nonblocking joystick devices on both window backends when `linux/joystick.h` was found. It probes `/dev/input/js0` through `js31` at most once every 500 ms and reads a bounded batch from each active pad per pass. The kernel button map must include `BTN_GAMEPAD`. Sticks, trigger axes or buttons, shoulders, directional buttons and hats use the kernel mappings. Driver calibration and nonstandard layouts can affect readings. [Rumble](../../Source/Window/LinuxRumble.hpp) requires Linux input and sysmacros headers, accessible sysfs and write access to an evdev sibling offering FF_RUMBLE. The adapter compares both devices’ sysfs parents, uploads a kernel-timed pulse and removes the previous effect before replacement. Read-only controllers continue to work without vibration. If no usable pad is available, a permission or driver failure produces a platform error from `Gamepads()`. Window event dispatch continues.
* With active controllers, Win32 and Linux bound an idle native wait to 8 ms. A gamepad sample can enqueue several events. [Controller state and event delivery](../Decisions/Index.md#009--controller-state-and-event-delivery) describes the lifetime rules.

## Window images

[Win32](../../Source/Window/Win32.cpp) copies bitmap data with `CreateIconIndirect`. The peer owns the custom cursor and releases it after deselection. Standard system cursors remain borrowed. Both icon slots borrow one handle until replacement, reset or window destruction.

[X11](../../Source/Window/X11.cpp) checks for `_NET_WM_ICON` before submitting straight ARGB values as a single property. A large icon can exceed the server request limit. Custom cursors require [XRender at build time](../Guides/Build.md#automatic-backend-selection) and a server with Render 0.5 or later and standard ARGB32. The server may limit the cursor size. The window retains the selected cursor after temporary upload resources are released. X11 protocol errors can arrive asynchronously.

[Pixel conversion](../../Source/Window/Pixels.hpp) premultiplies the cursor channels for Win32, XRender and Wayland. A window icon is independent of the application identity. Dune leaves the macOS application icon alone. On [Wayland](Wayland.md#input-and-controls) the optional toplevel icon binding pads rectangular images with transparent pixels.

## Pointer control and decorations

* AppKit changes session-wide cursor association for the focused owner. Confinement accumulates logical deltas and warps the pointer inside the view while physical motion is dissociated. Pump events continuously. Focus loss and teardown re-associate the cursor. Frame changes preserve the client rectangle, responder, title and size limits. Fullscreen, its transitions and live resize reject decoration changes.
* Win32 clips to the visible client bounds. It requires a visible, focused foreground window and checks for competing desktop clips. There is no native ownership token to distinguish another identical clip. Menus, interactive moves, sizing and capture transfers can release a clip. Resizable undecorated windows keep a resize border. Restore minimized, maximized or fullscreen windows before changing the frame.
* X11 requires a viewable window with explicit keyboard focus. Dune owns the pointer grab on its Xlib connection. Avoid competing grabs on the borrowed display. `_MOTIF_WM_HINTS` requests decoration changes and may be ignored.
* Win32 and X11 recenter the OS pointer inside the visible client area in relative mode. Both need at least 3 × 3 visible pixels for this mode. Deltas are accelerated logical motion. Events can coalesce and fast motion can stop at an edge between pumps. No raw device registration is changed.
* [Wayland](Wayland.md#input-and-controls) requires both keyboard and pointer focus and compositor support. When available, requests remain exclusive while activation is pending. Decoration visibility is negotiated through libdecor.

## Other limitations

Unsupported features without a public entry point are tracked in the roadmap. Dune does not automatically transfer a window to another backend after a display failure. On a recoverable failure stop dispatch, release presentation resources and windows, then recreate the session if the platform permits it.

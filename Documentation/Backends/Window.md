# Native window coverage

The table describes source implementations. It does not certify target runtime behavior. See the [roadmap](../Development/Roadmap.md) for what has run. The backend is chosen at configure time. `Window::Capabilities()` reflects instance support. An accepted setter means the request was submitted. Compositors and window managers can override placement, focus, sizes and decorations. Errors for unsupported operations use `ErrorCode::Unsupported`.

| Facility | AppKit | Win32 | X11 | Wayland |
| --- | --- | --- | --- | --- |
| Native owner, multiple IDs and close requests | Yes | Yes | Yes | Yes |
| Logical and physical keys | Layout characters and virtual keys | Virtual keys and extended scans | XKB symbols and names | xkbcommon symbols and names |
| [Timed wait and wake](../Modules/EventLoop.md) | Posted event | Message wait and event handle | Poll and wake pipe | Poll and wake pipe |
| Exposure · minimize/restore | View exposure and miniaturization | Paint and size notifications | Expose and WM_STATE | New surface buffer · no minimize observation |
| [GUI accessibility](#gui-accessibility) | NSAccessibility | MSAA | AT-SPI with GIO | AT-SPI with GIO |
| [File dialogs](#native-dialogs) | AppKit panels | Common Item Dialog | Optional portal | Optional portal |
| [Other dialogs](#messages-decisions-input-and-application-dialogs) | NSAlert and panels | Dialog manager and common dialogs | Optional GTK 3 | Optional GTK 3, unparented |
| State observations | Key, shown, miniaturized, zoomed | Focus, visible, iconic, zoomed | Focus, map state, WM_STATE, EWMH maximize | Keyboard focus and configured maximize |
| [Placement](../Modules/Window.md#observe-and-restore-windows) | Desktop points | DPI-aware client size | Requires RandR, manager controls frame | Unavailable |
| Interactive aspect ratio | Content ratio | WM_SIZING | WM normal hints | Floating configurations |
| Transient parent | Child window | Owned top-level HWND | WM_TRANSIENT_FOR | Generated xdg-shell bindings |
| Size requests and constraints | Yes | Yes | WM hints | Compositor negotiation |
| Absolute position and hide/show | Yes | Yes | WM requests | Unavailable |
| Desktop fullscreen | Native Space | Borderless monitor | EWMH when advertised | libdecor |
| Keyboard focus request | Yes | Yes | WM request | Optional xdg-activation-v1 |
| Floating level and attention | Yes | Yes | EWMH when advertised | Unavailable |
| Whole-window opacity | Yes | Opt in at creation | When advertised by the WM | Unavailable |
| Monitor list and advertised modes | Yes | Yes | Optional RandR 1.3+ | wl_output, approximate bounds |
| Exclusive mode | Core Graphics capture | CDS_FULLSCREEN | Single-output RandR + EWMH | Unavailable |
| High DPI | Backing scale | Requires application DPI policy | Pixel coordinates | Fractional surface or integer output scale |
| [Commands and shortcuts](#desktop-integration) | AppKit events | Win32 accelerators | XKB | xkbcommon |
| [Menu bar](#desktop-integration) | Key window's NSMenu | Per-window HMENU | Unavailable | Unavailable |
| [Context menu](#desktop-integration) | NSMenu popup | TrackPopupMenuEx | Optional GTK 3 with matching X11 display | Unavailable |
| [System appearance](../Modules/Services.md#follow-system-appearance) | AppKit | DWM and system settings | Optional Settings portal, limited roles | Same as X11 |
| [Notifications](../Modules/Services.md#send-an-export-notification) | UserNotifications, bundled app | Shell balloons | Optional freedesktop service | Same as X11 |
| [Tray icons](../Modules/Tray.md#desktop-support) | NSStatusItem | Notification area | Optional StatusNotifier host | Same as X11 |
| [Browser](../Modules/Commands.md#open-documentation) | NSWorkspace | ShellExecuteW | Optional GIO | Optional GIO |
| [Clipboard data and changes](../Modules/Clipboard.md#backend-details) | Pasteboard, revision | System formats, listener | Selection targets, local changes and loss | Data offers, selection changes |
| Clipboard text | Yes | Yes | CLIPBOARD selection | Data device, focus required |
| Incoming file drops | Yes | Yes | Xdnd 3–5, local URIs | Data device, local URIs |
| Text input | UTF-8 and basic pre-edit | UTF-8 and IMM32 pre-edit | XIM callbacks or basic fallback | xkbcommon and optional text-input-v3 |
| [IME candidate positioning](#ime-candidate-positioning) | NSTextInputClient screen rectangle | IMM32 exclusion rectangle | XIM spot if accepted | Optional text-input-v3 |
| Standard and hidden cursors | Yes | Yes | Yes | Depends on cursor theme |
| [Extended cursor styles](#extended-cursor-styles) | NSCursor and built-in images | System cursors and built-in hands | Cursor font, hands require XRender | Available theme names |
| Custom cursor | Yes | Owned Win32 cursor | Optional XRender ARGB32 | Shared memory |
| Per-window icon | Unavailable | Small and large icon slots | EWMH when advertised | Optional xdg-toplevel-icon-v1 |
| Runtime decorations | NSWindow style | Windowed style | Motif hint | libdecor visibility |
| [Custom window hit testing](#custom-window-hit-testing) | Native title drag, Dune edge tracking | WM_NCHITTEST | EWMH moveresize when advertised | Generated xdg-shell bindings |
| Relative motion mode | Core Graphics | Recenter with ClipCursor | Recenter with XGrabPointer | Optional lock and relative pointer protocols |
| [Cursor confinement](#pointer-control-and-decorations) | System motion with boundary correction | ClipCursor | XGrabPointer | Optional pointer constraints protocol |
| Gamepads | GameController | XInput | Optional Linux joystick | Optional Linux joystick |
| Vibration | Core Haptics | XInput motors | Optional evdev | Optional evdev |
| Touch | NSTouch, marks indirect contacts | WM_POINTER | Optional XInput 2.2+ | Seat touch capability |
| Pen | Native APIs | WM_POINTER | XI2 pressure devices | Optional tablet-v2 |

* [AppKit.mm](../../Source/Window/AppKit.mm) installs an application delegate only when Dune creates the shared application. An existing host keeps its own delegate. The application remains process-wide after the last window. The view and delegate translate AppKit input and own cursor state. The [touch payload](../Reference/Window/Event.md#eventtouch) preserves normalized device positions. AppKit marks indirect contacts so [GUI](../Modules/GUI.md#input-and-accessibility) can use the separate mouse stream for trackpad input. Screen changes invalidate the display list. Shared observers are released after the last peer.
* [Win32.cpp](../../Source/Window/Win32.cpp) routes through the native window's user data. The application controls DPI awareness. Use a per-monitor-aware manifest. Without it, Windows can virtualize coordinates and the framebuffer size. An explicit `WindowConfig::opacity` selects a layered HWND and maps [0,1] to byte alpha by nearest rounding. This window class lacks the private device context used for OpenGL. The default class keeps CS_OWNDC and rejects opacity changes. Clipboard writes need an active owner. Multiple windows may each receive the same broadcast notification.
* [X11.cpp](../../Source/Window/X11.cpp) shares an Xlib display across live windows. Configure a UTF-8 locale and input method in the host for full text input. X11 errors can be asynchronous. The current implementation does not replace the host's Xlib I/O error policy. EWMH behavior depends on the active window manager. [Window opacity](https://specifications.freedesktop.org/wm/latest/ar01s05.html) checks `_NET_SUPPORTED` for `_NET_WM_WINDOW_OPACITY`. The setter writes a 32-bit value and removes the property at full opacity. Blending depends on the compositor.
* [Wayland.cpp](../../Source/Window/Wayland.cpp) associates a native surface with a libdecor frame. Consult [Wayland notes](Wayland.md) for protocol and compositing constraints. Do not assign a second surface role.

## Desktop integration

[Commands](../Modules/Commands.md) share one lookup order across native menus and keyboard shortcuts. The pump resolves matching keys before text conversion. The [example](../../Examples/Window/Commands.cpp) also works without menus. Report support for menu bars and popups separately in `WindowCapabilities`.

* [AppKit](../../Source/Window/MacMenus.mm) swaps the application menu on key-window changes and restores the host menu when a Dune bar detaches. The application submenu receives About, Settings and Quit roles. Physical bindings can still work without a displayed key equivalent. Popups use the flipped client view in points.
* [Win32](../../Source/Window/WindowsMenus.cpp) maps short native IDs to 64-bit actions. Measure the client rectangle in pixels around a bar change, including wrapped menu rows. The [message pump](../../Source/Window/Win32.cpp) calls `TranslateAcceleratorW` for the winning shortcut before normal translation. Menu selections use `WM_COMMAND`. Popups convert scaled client positions to screen pixels.
* Dune owns Xlib and Wayland peers without a GTK widget hierarchy. Neither has a compatible embedded menu bar. An optional [GTK 3 popup](../../Source/Window/GtkMenus.cpp) borrows the XID on a matching X11 display. A build with GTK can report popup support before GTK starts. The call returns `Unsupported` if GTK cannot connect to that X server. Invoke it on button release to avoid a competing grab. Wayland has no foreign popup parent on the GTK connection. Tray menus are independent, rendered by compatible StatusNotifier hosts.
* [Service discovery](../Modules/Services.md) is independent of menu support. Linux uses the existing optional GIO dependency for the Settings portal, freedesktop notifications, tray registration and browser launch. Each service can be missing at runtime. See [verification](../Development/Verification.md#desktop-integration) and the [1.5 evidence](../Development/Roadmap.md#15-desktop-application-integration).

## GUI accessibility

The optional [GUI module](../Modules/GUI.md#input-and-accessibility) exposes a flat visible-element snapshot on every host. It includes clipped logical bounds and available actions. Assistive actions return through the main-thread queue and are checked against the current window and popup. A password value is never published. Create and release the bridge on the window thread while its owner is alive.

| Desktop | Implementation | Evidence and limitations |
| --- | --- | --- |
| AppKit | [NSAccessibility elements](../../Source/GUI/MacAccessibility.mm) amend the content view and translate its flipped client bounds to screen coordinates. Stable IDs reuse elements. | The [in-process Mac test](../../Tests/MacGUI.mm) exercised role, label, focus, selection, secure field, increment, activation, modal cancellation and stale-element rejection. It also checked the native candidate rectangle for Japanese composition and applied an app-local appearance change. Manual VoiceOver navigation and physical display changes remain open. |
| Win32 | [MSAA provider](../../Source/GUI/WindowsAccessibility.cpp) handles `WM_GETOBJECT` on the client and exposes [simple child IDs](https://learn.microsoft.com/en-us/windows/win32/winauto/accessible-objects-and-child-ids). | The provider passed a local probe with Win32 and COM stand-ins on macOS. Run [WinGUI](../../Tests/WinGUI.cpp) with the Windows SDK to verify scaled bounds, focus and default actions. Check teardown and Narrator on the native desktop. MSAA exposes a single default action per child. |
| X11 and Wayland | [AT-SPI connection](../../Source/GUI/LinuxAccessibility.cpp) and [GDBus protocol](../../Source/GUI/AccessibilityProtocol.hpp) implement [Accessible](https://gnome.pages.gitlab.gnome.org/at-spi2-core/devel-docs/doc-org.a11y.atspi.Accessible.html), component geometry and [actions](https://gnome.pages.gitlab.gnome.org/at-spi2-core/devel-docs/doc-org.a11y.atspi.Action.html). | The [private peer test](../../Tests/GUIProtocol.cpp) passed with GIO on macOS. A separate local probe exercised `GetAddress` and `Embed` against a simulated service. The Linux desktop registry and Orca still need native checks. Coordinates are window-relative. Global coordinates are unavailable. Without GIO or a reachable accessibility bus, bridge creation reports `Unsupported`. |

Publish after submission and call `Dispatch` before starting another frame. Linux runs a private GLib context. Service it during timed waits as in [Studio](../../Examples/GUI/Showcase.cpp). No native bridge owns the application document or implements a desktop-specific rich-text editing API. [Manual checks](../Development/Verification.md#immediate-mode-gui) supplement the programmatic probes.

## Native dialogs

[Shared validation](../../Source/Window/Dialog.cpp) runs before constructing native UI. The [AppKit adapter](../../Source/Window/MacDialog.mm) runs an application-modal NSOpenPanel or NSSavePanel and combines extension groups into a single list of allowed content types. The [Windows adapter](../../Source/Window/WindowsDialog.cpp) uses IFileOpenDialog and IFileSaveDialog with the owner's HWND, filesystem-only results and overwrite confirmation for saves. The UI thread must support a single-threaded COM apartment.

The [Linux adapter](../../Source/Window/Portal.cpp) uses a private GIO session bus connection and [XDG Desktop Portal FileChooser](https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.FileChooser.html). It subscribes before the request and filters the response by service owner and request path. While the modal request is outstanding, the main thread services native display traffic and leaves Dune events queued for the caller. Directory selection requires interface version 3 or later. An absent service, session bus or GIO build returns `Unsupported`. X11 passes the native XID. Wayland opens an unparented portal dialog because Dune does not export a foreign surface token. The live owner and main-thread rules still apply. The portal may ignore the initial folder and allow other extensions. Treat the results as local paths, check the operation itself and let the desktop handle overwrite interaction.

### Messages, decisions, input and application dialogs

[Window prompts](../Modules/Window.md#native-dialogs) share [validation and action mapping](../../Source/Window/Prompts.cpp). Native button positions map back to caller IDs. Dismissal never selects Yes or Discard. About uses an information dialog with the caller's name, version and credits. The progress control runs a native timer on the UI thread. Print returns the selected printer, copy count and orientation without submitting a job.

| Dialog | [AppKit](../../Source/Window/MacPrompts.mm) | [Win32](../../Source/Window/WindowsPrompts.cpp) | [X11](../../Source/Window/LinuxPrompts.cpp) | [Wayland](../../Source/Window/LinuxPrompts.cpp) |
| --- | --- | --- | --- | --- |
| Information | Informational NSAlert | Information icon | GTK information | GTK information |
| Warning | Warning NSAlert | Warning icon | GTK warning | GTK warning |
| Error | Critical NSAlert | Error icon | GTK error | GTK error |
| Yes/No | NSAlert, No default | Dialog manager, No default | GTK question | GTK question |
| Save/Discard/Cancel | Three NSAlert actions | Three push buttons | GTK actions | GTK actions |
| Custom buttons | NSAlert return codes | Private control IDs | GTK response IDs | GTK response IDs |
| Color | Shared NSColorPanel | ChooseColorW | GTK color chooser | GTK color chooser |
| Text | NSTextField | Single-line EDIT | GtkEntry | GtkEntry |
| Password | NSSecureTextField | ES_PASSWORD | Hidden GtkEntry | Hidden GtkEntry |
| Progress | NSProgressIndicator | Common controls or animated busy text | GtkProgressBar | GtkProgressBar |
| About | NSAlert | Information dialog | GTK information | GTK information |
| Print | NSPrintPanel | PrintDlgW | GTK Unix print | GTK Unix print |

* **macOS** uses application-modal panels. The [presentation guard](../../Source/Window/MacSelection.hpp) restores a visible, non-minimized owner as key window while the app is active, including after Save As. A visible shared color panel or another AppKit modal session returns `InvalidState`. The picker restores the shared panel's previous accessory, alpha visibility and color. The print panel edits a private NSPrintInfo. A non-printer destination such as PDF returns `Unsupported`.
* **Windows** uses an owned modal dialog template and standard controls, including masked single-line entry. Indeterminate progress uses animated text when marquee common controls are unavailable. Printer orientation uses driver settings where available. PrintDlgW can label its action Print even though Dune requests no print DC and starts no document.
* **X11** uses the [optional GTK 3 desktop SDK](../Guides/Build.md#automatic-backend-selection). When GDK uses X11 on the same display and exposes its X11 bindings, Dune makes the dialog transient for the owner's XID. A different display or backend leaves it unparented.
* **Wayland** uses the same optional GTK controls. There is no exported foreign surface token for parenting. The compositor controls placement and keyboard focus.
* **Both Linux protocols** initialize GTK lazily on the window thread and use its default display. A missing GTK build or unavailable GTK display returns `Unsupported`. Printer selection also needs GTK Unix print support. The GTK modal loop dispatches the default GLib context, including host callbacks. A timer services Dune's separate display connection. Events can remain queued for the application. Keep the owner alive until the call returns. GTK and the GIO file portal are discovered independently.

See [1.4 verification](../Development/Roadmap.md#14-native-dialogs) for native evidence and [desktop checks](../Development/Verification.md#native-dialogs) for test steps.

## Display discovery

[RandR](https://www.x.org/releases/current/doc/randrproto/randrproto.txt) support requires the [X11 build dependencies](../Guides/Build.md#automatic-backend-selection) and a server providing version 1.3 or later. `Monitors()` reports active outputs on the default X screen, including clones. Bounds use the rotated CRTC frame at scale 1. Window placement includes the manager’s `_NET_FRAME_EXTENTS` when available. With missing or invalid extents, placement falls back to the client rectangle. During asynchronous resize, restoration uses the requested client dimensions until a configure arrives. Advertised modes retain physical dimensions. Rates use pixel clock and scan totals with interlace and double-scan adjustments. The primary flag follows the server. Screen, controller, output and supported resource change notifications invalidate the snapshot. Multiple events may describe the same change.

X11 limits a query to 1,024 outputs, 65,535 screen modes, 262,144 mode references in total and 4,096 bytes per name. Unavailable RandR returns `Unsupported`. A topology change during collection can cause a platform error. Retry after the next change. [Wayland output discovery](Wayland.md#output-snapshots) has different bounds and naming rules.

## IME candidate positioning

Give `Window::SetTextInputRect` the caret in logical client coordinates, including the text origin and any scrolling. Update it when the caret, layout or display scale changes. See the [editor example](../../Examples/Renderer/Editor.cpp). Check `Capabilities().textInputRect` and the result of the setter. The input method controls final placement.

* AppKit stores the rectangle in the flipped content view, invalidates the input context's cached coordinates and answers `firstRectForCharacterRange:` in screen space.
* Win32 scales the rectangle to client pixels and calls `ImmSetCandidateWindow` with `CFS_EXCLUDE`. It reuses the last successful hint at composition start. A missing input context returns `Unsupported`.
* X11 tries callback pre-edit first, then a positioned XIM style, then basic XIM handling. A live input context permits a positioning request. Dune submits the lower-left point as `XNSpotLocation`. A style that rejects this attribute returns `Unsupported`.
* [Wayland](Wayland.md#input-and-controls) stores the hint per surface and submits it to the active text-input-v3 object.

## Text composition on Windows

[Win32](../../Source/Window/Win32.cpp) reads the focused peer's pre-edit string during [WM_IME_COMPOSITION](https://learn.microsoft.com/en-us/windows/win32/intl/wm-ime-composition) using [ImmGetCompositionStringW](https://learn.microsoft.com/en-us/windows/win32/api/imm/nf-imm-immgetcompositionstringw). It limits each UTF-16 read to 64 KiB. Cancellation, composition end, input context deactivation, language change, focus loss and invalid reads clear an active preview. A result can clear the previous preview and start a new one in the same update. Default processing owns candidate UI and forwards commits to `WM_CHAR`. Only that last path emits `EventText`. [TextInput](../../Include/Dune/Window/TextInput.hpp) keeps this preview separate from the [document](../../Include/Dune/Core/TextBuffer.hpp). The system candidate list and pre-edit selection remain private to the input method.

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

Both peers cap clipboard transfers and incoming URI lists at 4 MiB. [Additional MIME types](../Modules/Clipboard.md#backend-details) use the same delayed transfers and timeouts as text. The [URI parser](../../Source/Window/Transfer.hpp) accepts absolute `file:` paths with no authority, an empty authority or `localhost`. It handles CRLF and LF, decodes percent escapes once and preserves literal plus signs. It skips comments, remote locations, malformed escapes, raw spaces, query strings, fragments, encoded separators, controls, invalid UTF-8 and paths over 4,096 decoded bytes. More than 1,024 valid paths rejects the batch. No valid paths means no event. A successful drop requests copy only. No file is opened, moved or deleted.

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

## Extended cursor styles

Use [`Window::SetCursor`](../../Include/Dune/Window.hpp) for the appearance over the content area. `Cursor::Hand` is a pointing finger. Choose `Grab` for a movable item at rest, `Grabbing` while dragging, or `Move` for a four-way indicator. The two diagonal resize shapes pair opposite corners. Switching shapes leaves drag behavior and pointer constraints unchanged. Check each result since `Capabilities().cursor` alone cannot guarantee a particular shape.

AppKit uses native hands, axis resize and forbidden cursors. It uses [built-in images](../../Source/Window/CursorImage.hpp) for Move, Wait and Help, and for diagonal resizing when the macOS 15 frame resize API is unavailable. Win32 uses built-in images for Grab and Grabbing. X11 needs a working XRender custom cursor path for these two hands. Other visible X11 shapes use the cursor font, including corner glyphs for diagonal resize. [Wayland](Wayland.md#input-and-controls) looks up theme names and returns `Unsupported` for missing shapes.

## Custom window hit testing

Check `Capabilities().hitTest` before installing a main-thread `Window::SetHitTest` callback. Use logical content coordinates and return `HitTest::Client` for controls, `Drag` for a title strip, or a resize edge or corner. Fixed-size windows treat resize results as ordinary content. `HitTestAt` lets the application use the same classification for cursor feedback, as in [CustomFrame](../../Examples/Renderer/CustomFrame.cpp). The peer owns the callback across window moves. Keep captures valid and avoid mutating the window or dispatching events from inside it. Pass an empty callback to remove it.

* AppKit starts a native window drag on a left press. For custom resize areas Dune [tracks the initial frame and screen displacement](../../Source/Window/Pointer.hpp), applying client size limits and a compatible aspect ratio while anchoring the opposite edge.
* Win32 keeps native nonclient results from `DefWindowProcW`. For client points it maps `WM_NCHITTEST` to caption, edge or corner codes. A maximized window ignores custom resize results.
* X11 requires the window manager to advertise [`_NET_WM_MOVERESIZE`](https://specifications.freedesktop.org/wm-spec/latest/ar01s04.html). Dune releases the pointer grab and sends the press position, direction and button. If the release reaches Dune before the manager takes over, Dune sends a cancellation.
* [Wayland](Wayland.md#input-and-controls) passes the original button serial to the compositor. The compositor can decline the operation.

Keep interactive frame controls in ordinary windowed mode with pointer confinement and relative mode off. Native drag and resize handling can consume a button sequence. Use client regions for gestures that require ordinary press and release events.

## Pointer control and decorations

* AppKit keeps normal system acceleration during confinement. It clamps absolute client positions and derives deltas from consecutive bounded positions. Backing scale sets the last reachable point at the right and bottom edges. Dune warps the system cursor only when it leaves the client, then resets the delta origin. Moving or resizing the window also resets the origin. Keep dispatching events because the correction runs on the main thread. Fast movement may briefly cross an edge between checks. Only relative mode dissociates the system cursor. Focus loss and teardown release either mode.
* AppKit frame changes preserve the client rectangle, responder, title and size limits. Fullscreen, its transitions and live resize reject decoration changes.
* Win32 clips to the visible client bounds. It requires a visible, focused foreground window and checks for competing desktop clips. There is no native ownership token to distinguish another identical clip. Menus, interactive moves, sizing and capture transfers can release a clip. Resizable undecorated windows keep a resize border. Restore minimized, maximized or fullscreen windows before changing the frame.
* X11 requires a viewable window with explicit keyboard focus. Dune owns the pointer grab on its Xlib connection. Avoid competing grabs on the borrowed display. `_MOTIF_WM_HINTS` requests decoration changes and may be ignored.
* Win32 and X11 recenter the OS pointer inside the visible client area in relative mode. Both need at least 3 × 3 visible pixels for this mode. Deltas are accelerated logical motion. Events can coalesce and fast motion can stop at an edge between pumps. No raw device registration is changed.
* [Wayland](Wayland.md#input-and-controls) requires both keyboard and pointer focus and compositor support. When available, requests remain exclusive while activation is pending. Decoration visibility is negotiated through libdecor.

## Other limitations

Unsupported features without a public entry point are tracked in the roadmap. Dune does not automatically transfer a window to another backend after a display failure. On a recoverable failure stop dispatch, release presentation resources and windows, then recreate the session if the platform permits it.

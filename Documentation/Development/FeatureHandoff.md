# Dune 1.1–1.6 implementation handoff

The [roadmap](Roadmap.md#planned-releases) tracks each item. [1.1](Roadmap.md#11-verification), [1.2](Roadmap.md#12-verification), [1.3](Roadmap.md#13-verification), [1.4](Roadmap.md#14-native-dialogs), [1.5](Roadmap.md#15-desktop-application-integration) and [1.6](Roadmap.md#16-immediate-mode-gui) are implemented with native checks still outstanding. Their original scope and acceptance cases are retained here. The [current headers](../../Include/Dune) and [Markdown reference](../Reference/README.md) define the Dune 1.6.0 API. See the [1.x compatibility policy](CHANGELOG.md#compatibility).

For a first example of [1.1.1](#111-portable-keyboard-input), follow Escape from native translation through [event replay](../../Tests/Events.cpp) to [PointerModes](../../Examples/Input/PointerModes.cpp), [The Crossing](../../Examples/Renderer/Showcase/Scene.hpp) and [Webcam](../../Examples/Renderer/Webcam.hpp). Try [Shortcuts](../../Examples/Input/Shortcuts.cpp) to rebind a physical key.

Follow the [module boundaries](../Architecture/Overview.md). Core stays independent of Window. Audio links Core, Renderer links Window and Math stays header-only. GUI links Window. Build `Renderer::DrawGUI` and the combined examples only when both GUI and Renderer are enabled. Keep native types private and use the [existing packages and native SDKs](../Guides/Build.md#automatic-backend-selection).

## 1.1 Desktop application foundations

### 1.1.1 Portable keyboard input

Extend [Window events](../../Include/Dune/Window/Event.hpp) with logical keys that follow the layout, physical key positions, readable names and an unknown value. Preserve native `scanCode` and `keyCode`, existing event construction and [committed text](../Modules/Window.md#mapping-inputs). Support configurable bindings, modifier combinations and repeat filtering. A primary shortcut uses Command on macOS and Control on Windows and Linux.

**Check** — Extend [Events](../../Tests/Events.cpp) with unknown keys, press/repeat/release, focus loss and replay. Use a shortcut inspector and [TextInput](../../Examples/Input/TextInput.cpp) to verify copy/paste and a layout change. A physical binding should stay on the same key.

### 1.1.2 Native file and directory dialogs

Add [Window](../../Include/Dune/Window.hpp) dialogs to open one or more files, save a file and select a directory. Support titles, extension filters, an initial directory, suggested filenames and overwrite confirmation. Follow the [font picker's](../Modules/Renderer.md#system-fonts-and-font-picking) live owner and main-thread rules without linking Renderer. Return owned paths on selection, an empty optional on cancellation and an error on failure.

Use `NSOpenPanel` and `NSSavePanel` on macOS, `IFileOpenDialog` and `IFileSaveDialog` on Windows and the XDG Desktop Portal where available on Linux. Return `Unsupported` when the service is absent. Bound filter data and path lists before allocation.

**Check** — Build a Window-only file browser. Exercise Unicode paths, multiple selections, cancellation, declining overwrite and unavailable services. Verify invalid options fail before opening a dialog and the owner remains usable after dismissal.

### 1.1.3 Event loop control

Extend [the shared pump](../../Source/Window/Window.cpp) with `WaitEventFor`, `WaitEventUntil` and a thread-safe `WakeEventLoop`. Distinguish timeout, wake, event delivery and final window teardown. Preserve `PollEvent` and `WaitEvent`. Workers may signal the main thread. Only the main thread dispatches events.

Support scheduled redraws, exposure, minimize and restore notifications. Allow redundant redraw requests for the same window to coalesce. Respect earlier controller, key repeat and clipboard transfer deadlines in each native pump.

**Check** — Test expired deadlines, queued events, wake before and during a wait, two windows and closing the last window. Demonstrate event-driven animation. Replace the idle sleep in [Webcam](../../Examples/Renderer/Webcam.hpp) and verify that input interrupts the wait.

### 1.1.4 Application directories

Add [Core](../Modules/Core.md) path queries for per-application configuration, data, cache and state. Also expose temporary, home, documents, downloads, executable and resource locations. Keep lookup free of directory creation. Report invalid application identifiers and inaccessible locations through `std::expected`.

| Platform | Locations to resolve |
| --- | --- |
| macOS | Application Support, Caches, standard user folders and bundle resources |
| Windows | Roaming AppData for configuration, Local AppData for local data, cache and state, plus known folders |
| Linux | XDG configuration, data, cache, state and user directories with documented defaults |

**Check** — Show a settings directory example. Test Unicode, empty names, traversal, missing overrides and unavailable locations. Verify lookup leaves a temporary test tree untouched.

### 1.1.5 Window management

Extend [Window](../../Include/Dune/Window.hpp) with observed focus, visibility, minimized and maximized state alongside existing action requests. Add centering on a selected monitor, aspect ratio constraints, parent relationships, placement snapshots and restoration. Connect `RequestRedraw` to [1.1.3](#113-event-loop-control).

**Check** — Use [MultipleWindows](../../Examples/Window/MultipleWindows.cpp) and [Windows](../../Tests/Windows.cpp) to exercise placement restoration after a scale change or monitor removal, parent teardown and repeated resize. Preserve peer addresses and IDs. Check [capabilities](../Backends/Window.md) before requesting placement, especially on Wayland.

### 1.1.6 Diagnostics and system information

Expose OS name and version, architecture and logical processor count from Core. Report the active Window backend and capabilities separately. Where available, expose Renderer device name, vendor and driver version. Extend [renderer discovery](../Modules/Renderer.md#choosing-a-backend) with structured reasons for explicit initialization failure or automatic fallback.

**Check** — Build a system information viewer that works with Renderer disabled. Extend [BackendSelection](../../Tests/BackendSelection.cpp) for unavailable devices and missing metadata. Keep explicit backend requests strict and preserve the selected renderer for its lifetime. Distinguish an offscreen probe from successful presentation.

### 1.1.7 Text and binary file I/O

Add synchronous `ReadText`, `WriteText`, `ReadBytes` and `WriteBytes` to [Core](../Modules/Core.md). Accept `std::filesystem::path` from callers, including [file dialogs](#112-native-file-and-directory-dialogs) and [application directories](#114-application-directories). Return owned UTF-8 strings or byte buffers, enforce caller-configurable read limits before allocation and during reads, and report failures through [`std::expected<T, Error>`](../../Include/Dune/Core/Error.hpp). Offer atomic replacement for settings saves where supported. Report failure if the platform cannot honor that request.

**Check** — Use a temporary directory without opening a window. Round-trip empty files, Unicode paths and binary data containing zero bytes. Check missing files, embedded NULs in paths, invalid UTF-8, exact and exceeded limits, and a failed replacement that leaves the previous file intact.

### DataFormats module

Group items 1.1.8–1.1.11 under one CMake option, `DUNE_DATA_FORMATS`, off by default. Expose `Dune::DataFormats` and `<Dune/DataFormats.hpp>`. Link only Core within Dune. Use [1.1.7](#117-text-and-binary-file-io) for file access and support in-memory input and output without a window. Keep document values and table rows separate so a CSV field such as `00123` stays text.

The [built-in codecs](../../CMake/DataFormats.cmake) have independent switches and need no external parser packages. Discover any future format dependencies independently when enabled. Keep third-party types private and report unavailable formats through `ErrorCode::Unsupported`. Adapt the [CMake library helper](../../CMakeLists.txt) to generate `DUNE_DATA_FORMATS_API` for the two-word module name.

**Check** — Verify that disabling the module skips all parser dependency searches. Test each format in isolation, check static and shared consumers, and fuzz each reader with malformed and oversized inputs.

### 1.1.8 JSON parsing and writing

Support editing owned values and writing compact or indented JSON. Bound document size, nesting and value counts. Define duplicate key and numeric range handling and include line and column in syntax errors. Consider JSON Lines later for logs and event recordings using the same parser and writer one record at a time.

**Check** — Load settings, edit a nested value, save and reload it. Test arrays, nulls, Unicode escapes, numeric boundaries, duplicate keys, truncated input and excessive nesting. Run with YAML disabled.

### 1.1.9 YAML parsing and writing

Start with a documented YAML configuration subset covering string keys, mappings, sequences and scalar values. Support memory and file input and output with the same limits and diagnostics as JSON. Preserve scalar types when writing, including strings such as `"true"`. Reject unsupported tags, anchors and aliases explicitly. Document whether comments and formatting survive a rewrite.

**Check** — Round-trip a configuration with nested lists, quoted strings and multiline text. Test indentation errors, unsupported features and input limits. Run with JSON disabled.

### 1.1.10 TOML parsing and writing

Read and write user-editable settings with nested tables, dotted keys and arrays of tables. Preserve integer, floating-point, date and time types. Document how edits affect comments and formatting. Bound nesting and value counts and identify the source location of invalid or duplicate keys.

**Check** — Change a keyboard shortcut, save and reload the settings, then compare the remaining values and types. Test quoted keys, multiline strings, conflicting table definitions and input limits.

### 1.1.11 CSV and TSV parsing and writing

Share one row reader and writer with comma and tab delimiters. Support optional headers, empty fields and incremental processing of large tables. Document quoting, escaping, line endings and how to handle rows of different widths. Bound field length, record size and column count. Report the record and field on failure.

**Check** — Convert a CSV contact list to TSV and read it back. Verify leading zeroes, Unicode, commas, tabs, escaped quotes, quoted newlines and trailing empty fields. Test malformed quoting and limits across input buffer boundaries.

### 1.1.12 Markdown user guide and API reference

Give application developers a starting point at `Documentation/README.md`, linked from the [project README](../../README.md). Make it readable in a checkout or repository browser without a documentation build. Offer two ways to find an answer.

* **Learn by task.** Connect the [build guide](../Guides/Build.md), [module guides](../../README.md#choose-a-module) and [examples](../../Examples/README.md). Walk through configuring a project, opening a window, handling events and drawing a first frame. Add short recipes for common tasks in every module, with required headers, CMake targets, runnable code, expected results and troubleshooting.
* **Look up an API.** Organize Markdown pages under `Documentation/Reference/` by module and index public symbols by name. Cover types, members, functions and enumerations from the [public headers](../../Include/Dune). Explain signatures, parameters, defaults, return values, errors, ownership, thread rules and platform limits where relevant. Link each topic to a usage example and its declaring header. Keep Doxygen contracts alongside the declarations.

Start with `Window`, `WaitEvent` and `PollEvent`. Show when to wait for input and when to poll while drawing. Extend coverage across Core, Window, Math, Renderer and Audio, adding new modules as they ship. Keep proposed APIs in the roadmap until implemented.

**Check** — Follow the first-app walkthrough from a clean checkout. Look up `WaitEvent` by name and reach the matching event loop example from its reference page. Check links and anchors, compare coverage against the public headers, and build the runnable examples with the documented module options. Record which platforms were exercised.

## 1.2 Text editing and timing

The original editing and timing items are joined by cursor styles, custom window hit testing and a confinement fix. None requires a task pool, asynchronous asset loading, filesystem watching or resource caching.

### 1.2.5 Text editing

Build a multiline editor in three parts. Keep the text buffer usable without a window or text engine.

1. **Core** — Store UTF-8 in a `TextBuffer`. Support insertion, selection, replacement, deletion, grapheme and word navigation, plus undo and redo with configurable history limits.
2. **Window** — Integrate [clipboard and input](../Modules/Window.md#mapping-inputs), shortcuts from 1.1.1 and IME candidate positioning. Keep pre-edit text separate. Apply each committed `EventText` once.
3. **Renderer** — Extend [TextLayout](../../Include/Dune/Renderer/Text.hpp) with UTF-8 hit testing, UTF-8/UTF-16 index conversion, visual line boundaries, bidirectional caret movement, caret bounds and selection rectangles. Preserve existing UTF-16 methods. Support empty documents and final empty lines following a line break.

**Check** — Test combining marks, emoji, mixed writing directions, wrapping, invalid offsets, history limits and undo after paste. In a multiline editor example, verify selection geometry and IME commit, cancellation and focus changes using the [typography checks](Verification.md#typography).

### 1.2.6 Timing and simulation

Extend [Core time](../../Include/Dune/Core/Time.hpp) with a fixed-step accumulator accepting elapsed durations, a maximum step count, elapsed-time clamping and an interpolation fraction. Specify how excess time is handled. Add countdown and repeating timers, pause/resume, time scaling, moving-average frame rates and frame-time percentiles. Preserve `FrameTimer` pacing and instantaneous FPS.

**Check** — Feed synthetic durations to [timing tests](../../Tests/Timing.cpp) without sleeping. Cover exact boundaries, zero time, long stalls, pause, invalid settings and bounded statistics. Run a fixed-step example with different frame intervals and compare equal amounts of simulated time.

### 1.2.7 Cursor styles

Extend the standard content cursors with move, grab, grabbing, resize axes and diagonals, busy, forbidden and help. Preserve the existing pointer, custom image, hidden and theme behavior. Report unavailable shapes explicitly.

**Check** — Cycle the styles over a live window and restore the arrow. Verify shape changes, unavailable requests and custom cursor replacement.

### 1.2.8 Custom window hit testing

Let a window classify logical client points as regular content, draggable title bar, or one of eight resize edges and corners. Connect this to interactive platform moves and resizing. Preserve normal button interaction in the client area and honor fixed-size windows. Report support through capabilities.

**Check** — Demonstrate a borderless window with draggable and clickable areas. Exercise edges, corners, callback replacement and removal, moves, fixed-size windows and unavailable operations.

### 1.2.9 Confined cursor speed

Fix excessive cursor speed while confined. Preserve normal system motion in the interior, clamp at the boundaries and avoid feeding warps back into movement. Keep relative mode independent and release confinement on focus loss or destruction.

**Check** — Exercise motion at standard and high display scales, edge contact and reversal, resize and focus changes. Compare against free pointer motion and record hardware checks separately.

## 1.3 Multimedia and device integration

Start audio capture and camera configuration independently. WAVE export and CPU image processing can use synthetic inputs immediately. Choose timestamp semantics for both capture paths early so [1.3.8](#138-media-synchronization) can compare them. Keep physical microphone and camera tests opt-in, including in [live presets](Verification.md#live-desktop-presets).

### 1.3.1 Microphone and audio capture

Add a move-only `AudioInput` alongside [AudioOutput](../../Include/Dune/Audio/Output.hpp). Enumerate inputs, open the default or an explicit device, configure sample rate, mono or multichannel layout and queue size. Read timestamped interleaved frames, report overruns, detect disconnection and support reopening.

Use Core Audio on macOS and the existing miniaudio backend on Windows and Linux. Preallocate a bounded queue. The capture callback publishes frames without allocation, blocking, logging, file I/O or exceptions. Stop the callback before releasing storage.

**Check** — Inject synthetic blocks to verify channel order, wraparound, overflow counts, timestamps and shutdown. Test permission denial, busy hardware, disconnect and reopen separately. Combine with [1.3.2](#132-audio-file-export) in a microphone recorder that saves only on explicit request.

### 1.3.2 Audio file export

Start with portable WAVE output for 16-bit and 24-bit integer PCM and 32-bit float. Provide a whole-buffer `SaveWav` and an incremental `AudioWriter` with explicit finalization and error reporting. Stream long recordings in bounded blocks outside the callback. Check frame alignment and RIFF size limits before writing. Prioritize FLAC next, then Ogg Vorbis and Opus where encoders are available. Check encoding support independently of [decoding support](../Modules/Audio.md#file-and-device-backends).

**Check** — Compare single and chunked writes, inspect headers and reopen through [ImportAudio](../../Include/Dune/Audio/Import.hpp). Verify frame counts, quantization, padding, size overflow, partial writes and close failures. Exercise export without a microphone using an offline mix.

### 1.3.4 Camera configuration

Extend [Camera](../../Include/Dune/Renderer/Camera.hpp) with format enumeration, resolution, frame rate, capture format and buffering preferences. Support exact and best-match requests. Report the negotiated mode, timestamps and available dropped-frame statistics. Preserve `Camera::Open(id)`, explicit device selection and ownership of returned images.

**Check** — Extend [Camera](../../Tests/Camera.cpp) with simulated mode lists, rejection of unavailable exact modes, best-match selection and size limits. Show requested and actual modes in the [camera example](../../Examples/Renderer/Camera.cpp). Verify on AVFoundation, Media Foundation and V4L2 with [physical devices](Verification.md#webcam-capture).

### 1.3.5 Camera controls

Use the device selected in [1.3.4](#134-camera-configuration). Query support, units, range, step and current value where available for autofocus, manual focus, exposure, white balance, brightness, contrast, saturation and zoom. Surface automatic/manual conflicts and unsupported controls explicitly.

**Check** — Test absent, read-only and out-of-range controls with a simulated device. In a camera control panel, change and read back a supported setting, restore the original value and handle disconnect during adjustment.

### 1.3.6 Image processing

Extend the existing [CPU image operations](../../Include/Dune/Renderer/Image.hpp) with resize, crop, rotate, flip, grayscale, sharpen, convolution, histogram, brightness, contrast and gamma correction. Specify edge handling, color space and alpha behavior. Validate dimensions, kernel bounds and scratch space before allocating. Keep these paths usable without a window, renderer instance or GPU.

**Check** — Use tiny reference images with translucent edges, single-pixel dimensions and asymmetric patterns. Test invalid crops, oversized output and nonfinite parameters. Demonstrate a headless photo edit and live webcam filters with the same operations.

### 1.3.7 Device discovery and hotplug

Report audio input and output connections, removals, default changes and capability changes in Audio. Report camera connections, removals and capability changes independently in Renderer. Allow headless clients to refresh snapshots and choose recovery without a Window event loop. Extend [output recovery](../Modules/Audio.md#real-time-ownership-and-recovery) and [camera reopening](../Modules/Camera.md#choose-a-camera-and-preview-it) without silently replacing an explicit device.

**Check** — Simulate duplicate notifications, stale identifiers, removal during capture and failed recovery. Use an audio device inspector and camera list to compare with the OS during a physical unplug, reconnect and default-device change. Build with each optional module alone.

### 1.3.8 Media synchronization

Combine [1.3.1](#131-microphone-and-audio-capture) and [1.3.4](#134-camera-configuration) in a client linking both targets. Express capture times against Core's monotonic `Clock`. Define the first audio frame's time, sample rate, video frame timestamp and sequence number. Distinguish device timestamps from arrival estimates and flag gaps or resets after loss or reopen.

**Check** — Feed synthetic audio and video at different rates with a known offset, jitter, dropped frames and clock drift. Verify frame-to-block matching and resynchronization after a gap. Demonstrate synchronized camera and microphone capture and report measured skew. Video encoding and decoding remain separate future work.

## 1.4 Desktop application development

### 1.4.2 Native dialogs

**Implemented.** See the [12 dialogs and test evidence](Roadmap.md#14-native-dialogs), [usage guide](../Modules/Window.md#native-dialogs), [API reference](../Reference/Window/Dialog.md) and [example](../../Examples/Window/Dialogs.cpp). Follow the [file dialog conventions](../Modules/Window.md#choose-files-and-directories) for main-thread ownership, a live parent window, bounded UTF-8 options and distinct results for selection, cancellation and failure. Keep native types private. Report `Unsupported` when the requested dialog is unavailable.

| Dialog | First behavior to verify |
| --- | --- |
| Information | Show a title and message, then return focus to the owner on dismissal. |
| Warning | Show a warning and let the user acknowledge it. |
| Error | Show an actionable failure message and return control to the application. |
| Yes/No confirmation | Return the selected answer. Closing the dialog must never imply Yes. |
| Save/Discard/Cancel | Keep edits on Cancel, dismissal, a cancelled Save As or a failed write. Discard requires an explicit choice. |
| Custom buttons | Return a stable button ID even when the desktop reorders the buttons. Test default and cancel actions. |
| Color picker | Start from a Core color, return the chosen color and preserve the original on cancellation. |
| Text input | Accept a Unicode value and distinguish an accepted empty string from cancellation. |
| Password input | Mask input, return a value only on acceptance and keep the value out of logs, errors and example output. |
| Progress | Show determinate and indeterminate progress. Keep the UI responsive and let the application handle a cancellation request. |
| About | Display the application's name, version and credits supplied by the caller. |
| Print | Let the user select a printer and supported settings. Verify the selection and cancellation paths without sending a print job. |

**Check** — Build a Window-only example with all optional modules disabled. Exercise the unsaved-document flow first. Test invalid options, wrong-thread calls, cancellation, keyboard dismissal and unavailable services. Verify that the owner still accepts input after dismissal. Record each [native backend](../Backends/Window.md#native-dialogs) separately.

## 1.5 Desktop application integration

**Implemented.** See the [API and guides](../Modules/Window.md#desktop-integration), [four examples](../../Examples/README.md#desktop-integration), [backend limits](../Backends/Window.md#desktop-integration) and [decision 036](../Decisions/Index.md#036--desktop-commands-and-services). The original requirements and checks follow. Use the [1.5 evidence](Roadmap.md#15-desktop-application-integration) and [desktop test plan](Verification.md#desktop-integration) for outstanding platform work.

### 1.5.1 Native menu bars

Describe menus with stable command IDs, labels, shortcuts, enabled and checked states, radio groups, separators, submenus and optional icons. Allow updates while the application runs. Let the desktop draw the menu, apply its theme and fonts, expose accessibility information and handle pointer tracking, highlighting and keyboard navigation. Queue the selected command for the application.

| Backend | Integration |
| --- | --- |
| macOS | Use `NSMenu` and `NSMenuItem` with key equivalents and target-action. Follow the key window in the application menu bar. Preserve host menus and integrate About, Settings and Quit with standard application roles. Deliver Quit once through `EventQuit`. |
| Windows | Attach an `HMENU` to each window with `SetMenu`. Map `WM_COMMAND` to stable IDs. Run `TranslateAcceleratorW` before `TranslateMessage` and skip normal dispatch for consumed messages. Account for DPI and client bounds when the bar changes. |
| X11 and Wayland | Dune owns the Xlib window or Wayland surface. The optional GTK dialog integration supplies no widget host for an embedded bar. Return `ErrorCode::Unsupported` when unavailable. Avoid reparenting windows or drawing a replacement bar with Renderer. |

**Check** — Switch focus between documents, update labels and shortcuts, toggle checks and radio groups, then move or destroy the owner. Exercise keyboard and pointer selection. Native tracking can run a nested event loop and pause rendering. Verify safe teardown and delivery exactly once after selection.

### 1.5.2 Native context menus

Reuse the menu model and command routing. Open a native popup for a specific window at a logical client position. Convert coordinates for the native backend and let the desktop place the popup near screen edges. Check popup support independently of menu bar support.

**Check** — Open near the edge of a scaled display, choose a nested item and verify the owner ID. Escape, an outside click or owner destruction must leave no pending selection.

### 1.5.3 Application commands and shortcuts

Give each action a stable ID independent of its label and menu position. Define application and focused-window scopes and resolve conflicts deterministically. Reuse [`dune::Shortcut`](../../Examples/Input/Shortcuts.cpp) and `Modifier::Primary`. Route menu, tray and keyboard activations through one `EventCommand` in the [shared event queue](../Modules/Window.md#running-the-event-loop). Use the owning window ID or zero for application commands. Enqueue in FIFO order and defer application code until event consumption.

**Check** — Bind Save to Command+S or Ctrl+S and switch windows. Verify disabled and unknown commands, shortcut rebinding, repeat handling and layout changes. A consumed accelerator must produce no duplicate command or stray text. Preserve key state and IME composition.

### 1.5.4 System appearance and theme detection

Expose a Window snapshot of light or dark appearance, accent, system colors (background, surface, text, selection and selected text), high contrast and reduced motion. Use Core's `Color` for available colors. Distinguish unavailable preferences from explicit off values. Send an application-level appearance event with the updated snapshot and changed fields, including changes to individual colors while the mode stays the same. Keep this available independently of the [1.6 GUI theme](#165-styling-and-themes).

**Check** — With optional modules disabled, read initial values and change mode, accent and other available system colors separately while running. Compare each event with a fresh snapshot. Record unavailable roles and event support per desktop.

### 1.5.5 Native notifications

Provide an API to send a title, body and optional icon through the desktop notification service. Expose service availability and permission status. Make permission requests explicit and avoid startup prompts. Distinguish accepted submission, denied access and service errors. Submission alone cannot confirm delivery. Expose activation and dismissal events where supported.

**Check** — Send an export completion notice. Test denied permission and missing services. Where supported, correlate activation and dismissal with the original notification on the main thread.

### 1.5.6 System tray and menu bar icons

Support Windows notification area icons, macOS status items and compatible Linux tray hosts. Provide a tooltip, click events and a menu using the shared command model. Define icon ownership and cleanup. Keep a live hidden window for the first background example to preserve [last-window event loop behavior](../Modules/Window.md#running-the-event-loop).

**Check** — Hide the window, restore it from the icon menu and quit. Verify icon removal, no stale callbacks and a clear error on desktops without a tray host.

### 1.5.8 Extended clipboard support

Preserve the text API. Add format discovery, RGBA pixels with dimensions and Core colors, file lists, HTML, rich text and named custom byte formats. Keep image transfer independent of Renderer. Expose clipboard change events where available. Bound dimensions, counts and byte sizes before allocating.

**Check** — Exchange data with another application, test malformed and oversized payloads and verify plain-text compatibility. On X11 and Wayland, exercise delayed transfers while pumping events, ownership changes and timeouts.

### 1.5.9 Open in browser

Provide `dune::OpenInBrowser(std::string_view url)` returning `std::expected<void, Error>`. Ask the desktop to open an absolute HTTP or HTTPS URL in the user’s default browser. Validate the URL before dispatch and pass it directly to the desktop service without shell interpretation. Success means the desktop accepted the request. Page loading remains the browser’s responsibility.

**Check** — Open online documentation from Help and verify that the browser receives the query string and fragment intact. Reject malformed URLs, embedded nulls and unsupported schemes before launch. Test an unavailable desktop service and a rejected launch request.

## 1.6 Immediate-mode GUI

**Implemented in Dune 1.6.0.** See the [release evidence](Roadmap.md#16-immediate-mode-gui), [user guide](../Modules/GUI.md), [public API](../Reference/GUI/GUI.md) and [showcase](../../Examples/README.md#immediate-mode-gui). The API is immediate-mode throughout. Applications submit the visible interface on each requested frame and own values, selections, documents, graphs and workspace data. Controls omitted from the frame disappear. Keep only the interaction state needed across submissions, such as focus, capture and a drag in progress, plus reusable rendering resources. Do not retain a widget tree or require widget objects, subscriptions or reconciliation.

Use a [GUIContext](../../Include/Dune/GUI.hpp) with the existing [Renderer](../../Include/Dune/Renderer.hpp). Here the renderer is drawing the scene in the same window and supplies text layout automatically.

```cpp
gui.BeginFrame(window, events, nullptr, &theme);
gui.Checkbox("Show grid", showGrid);
gui.Slider("Zoom", zoom, 0.25f, 4.f);
if (gui.Button("Reset zoom", { .primary = true })) {
  zoom = 1.f;
}
auto frame = gui.EndFrame();
auto drawn = renderer.DrawGUI(gui);
```

**Module boundary** — Keep the optional `Dune::GUI` dependent only on Window and Core. Compile the [drawing implementation](../../Source/Renderer/GUI.cpp) into Renderer when both modules are enabled. Let the client link both targets. This keeps both optional modules independently buildable and allows headless layout and input tests. No native widget toolkit is required.

**Verification** — Check GUI alone, Renderer alone, both enabled and both disabled. Exercise replay and offscreen drawing before recording [live desktop checks](Verification.md#live-desktop-presets) separately on macOS, Windows, X11 and Wayland. Include scaling, IME, system appearance updates and accessibility.

### 1.6.1 GUI foundation

Submit controls between frame boundaries. Route [Window events](../Modules/Window.md#running-the-event-loop) by stable window ID on the main thread. Return activation and edits during submission. Scope IDs independently of labels so repeated rows and translated controls remain distinct. Report which input the GUI consumed so a click cannot also activate the scene.

**Check** — Replay press, move and release across frames. Omit a captured control or close its window mid-press. Verify cancellation, no stale hit target and no duplicate activation in another window.

### 1.6.2 Layout system

Lay out rows, columns, grids and anchored content in logical units. Support intrinsic, fixed and flexible sizing, minimum and maximum bounds, alignment, margins, padding, spacing and nested clips. Use the same geometry for hit testing and drawing.

**Check** — Exercise long labels, narrow panes, nested scrolling and fractional scaling. Check pointer hits at shared edges and outside clipped content.

### 1.6.3 Basic widgets

Provide labels, images, text and image buttons, checkboxes, radio groups, switches, sliders, numeric drags, progress bars, separators and tooltips. Define normal, hovered, pressed, selected, focused and disabled states.

**Check** — Drive a settings panel by pointer and keyboard. Disabled controls ignore input. Releasing outside a button cancels activation.

### 1.6.4 Text input and editing

Offer single-line, multiline, numeric, search and password fields with placeholders. Reuse [Core editing and history](../Modules/TextBuffer.md), [Window composition](../Modules/Window.md#editing-text) and [Renderer caret and selection geometry](../Modules/Renderer.md#editing-geometry). Keep pre-edit text separate from committed data.

**Check** — Check IME candidate positioning, mixed-direction selection, clipboard shortcuts, undo and redo. Mask password input and keep it out of diagnostics.

### 1.6.5 Styling and themes

Use one Dune design across platforms, taking visual cues from macOS Golden Gate. Use readable system typography, quiet neutral surfaces, subtle dividers, gently rounded controls and a clear focus ring. Reserve accent color for primary actions, selections and active controls. Maintain legibility in light, dark and high-contrast variants.

Offer System (default), Light, Dark and custom themes. Accept a theme at context creation or frame submission, scoped style overrides for a group and per-widget options. Resolve from Dune defaults through system preferences, application theme, group and widget overrides in that order. Expose fonts, sizes, padding, margins, gaps, corner radii, borders, shadows and colors for each interaction state.

Read the [Window appearance snapshot](#154-system-appearance-and-theme-detection) at startup. On a change event, refresh only system-derived values and request a redraw for affected windows. Use Dune defaults for missing roles. Honor explicit light or dark choices and user overrides.

**Check** — Change only the accent, then change mode. Check live updates without polling, preserved overrides, nested style restoration, missing preferences and readable focus and selection colors.

### 1.6.6 Containers and navigation

Support panels, groups, collapsible sections, scroll regions, tabs, resizable split panes, floating panels, popups and modal overlays. Keep scroll offsets and open selections addressable by stable IDs. Constrain input to the topmost modal.

**Check** — Open a popup in a scrolled tab, resize the pane, dismiss with Escape and restore focus. Verify no input reaches covered controls.

### 1.6.7 Advanced widgets

Add combo boxes, dropdowns, list boxes, expandable trees, sortable and resizable tables, color pickers, toolbars, menu bars and context menus. Provide visible-range iteration for large lists and tables. Let applications bind Dune-drawn menus to [1.5 commands](#153-application-commands-and-shortcuts) explicitly.

**Check** — Filter and reorder a large tree by stable item ID. Verify keyboard selection, clipped rows and a single command per menu activation.

### 1.6.8 Input and accessibility

Support mouse, touch, keyboard, gamepad, Tab order, shortcuts and pointer capture. Emit roles, names, values, bounds, states and actions as controls are submitted. Use that frame’s accessibility data for platform bridges. Route assistive actions through the same activation path as other input.

**Check** — Complete a form by keyboard, exercise capture loss and inspect focus and activation with native assistive tools on each supported desktop. Record gaps by backend.

### 1.6.9 2D renderer integration

Submit ordered GUI drawing commands to Dune’s [2D renderer](../Modules/Renderer.md#frame-and-resource-contracts) for shapes, images, text and clipping. Convert logical coordinates and pixel scissors using the [drawing conventions](../Modules/Renderer.md#drawing-conventions). Respect renderer identity for textures and font resources. Preserve draw order when batching and balance transforms and clips.

**Check** — Compare reference regions on an offscreen software target. Check text, nested clips and input alignment over a live scene at multiple scales on available backends. Verify subsequent application drawing is unaffected.

### 1.6.10 Animation and transitions

Allow configurable durations and easing for hover, focus, disclosure and popup transitions. Use elapsed time and request frames while animating. Respect reduced motion and permit instant transitions.

**Check** — Replay known timestamps, reverse a transition and verify the final state. Check that an idle panel stops requesting animation frames.

### 1.6.11 GUI showcase

Build a runnable gallery and editor workspace with a live theme editor, settings form, file tree, property inspector, text editor, node canvas and layout and draw diagnostics. Include a small standalone example of the immediate-mode frame loop.

**Check** — Drag an asset from the tree onto the canvas, edit its properties in a docked inspector, switch themes and restore the workspace. Demonstrate every widget with keyboard and pointer input.

### 1.6.12 Docking and workspaces

Define dock spaces, tab groups, split targets, drop previews, resizable dividers and floating panels inside a Dune window. Let applications save, restore and reset layout data by stable panel IDs. Keep this data separate from widget submission. Validate sizes, nesting and references before allocation.

**Check** — Dock, reorder, float and redock panels. Restore into a smaller window with one panel missing. Reject malformed or cyclic layouts safely.

### 1.6.13 Drag and drop

Define drag sources, typed payloads, acceptance rules, previews and drop targets. Resolve nested targets, indicate rejected drops and support reordering and edge scrolling. Keep internal drags distinct from [desktop file drops](../Modules/Window.md#clipboard-and-file-drops).

**Check** — Drop once on the intended target. Cancel on Escape, focus loss or source removal without mutating application data. Reject mismatched payloads.

### 1.6.14 Node editor

Provide a pannable, zoomable canvas with a grid, nodes, input and output pins, link previews, selection rectangles and multi-node dragging. Submit graph elements each frame using application IDs. Return proposed moves, connections and removals so the application owns validation, graph data and undo.

**Check** — Connect compatible pins, reject an invalid link, box-select and move nodes, then undo. Confirm hit testing and link endpoints remain aligned after zooming, panning and docking.

## Recording progress

1. Pick one [roadmap item](Roadmap.md#planned-releases) and record its ID, the first behavior to implement and any unresolved contract. Follow [Contributing](../../CONTRIBUTING.md) for public headers, exports, Doxygen, examples and regression tests.
2. Run [local verification](Verification.md#configurations) for the affected preset, `all` and a build with optional features disabled. Check independent headers, examples, [static and shared consumers](Verification.md#installation-and-embedding), formatting, analysis and relevant sanitizer or fuzz tests.
3. Follow the [Markdown documentation requirement](../../CONTRIBUTING.md#markdown-documentation) in the same change and link the updated pages in the progress record. Update affected capability tables, [decisions](../Decisions/Index.md) and the [changelog](CHANGELOG.md). Update the roadmap row with the implementation status and link the evidence. Keep [native validation](Roadmap.md#native-evidence) separate from source coverage and synthetic checks.
4. Leave the next contributor a short record using the fields below. Preserve unresolved checks for Windows, Linux X11 and Linux Wayland until each runs on its own host.

| Item and status | Changes and tests | Evidence | Remaining work |
| --- | --- | --- | --- |
| ID, planned / in progress / implemented | Public contract, source, example and test links | Host, SDK, compiler, device or backend, commands and results | Skipped checks, limitations and next reproducible step |

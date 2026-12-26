# Local verification

Run commands from the repository root. Start with the [build requirements](../Guides/Build.md). No hosted CI or publishing workflow is defined.

## Configurations

The full matrix on Windows and Linux requires [stb and miniaudio](../Guides/Build.md#automatic-backend-selection). Use the `renderer` and `audio` presets to check each dependency independently. The `core` and `gui` presets need neither header. The `gui-renderer` preset has the same package requirements as `renderer`.

```sh
cmake --preset all
cmake --build --preset all
ctest --preset all
cmake -P Tests/Matrix.cmake
```

[Matrix.cmake](../../Tests/Matrix.cmake) runs Core/Window, Math, GUI, GUI with Renderer, Renderer, Audio, DataFormats, all modules, shared Release, Debug ASan+UBSan and Debug TSan. The final two presets require Clang or GCC sanitizer runtimes. Run individual supported presets on other toolchains. Separate ASan and TSan. A sanitizer run observes only the paths exercised. The headless tests never require a desktop, GPU or physical endpoint. Headless construction does not eliminate the *build-time* platform SDK requirement.

For the [module dependency handoff](Roadmap.md#module-dependency-handoff), use separate build trees for each provisioned package set. Run `ctest --preset renderer -R '^Renderer$'` with stb and `ctest --preset audio -R '^Audio(Codecs)?$'` with miniaudio after building the corresponding presets. These tests read the [image](../../Tests/Fixtures/Images.md) and [audio](../../Tests/Fixtures/Audio.md) fixtures directly from the source tree. On Linux repeat each preset with `cmake --fresh --preset <name> -DDUNE_WINDOW_BACKEND=Wayland` after checking X11. Supply any package paths again on fresh configuration. On MSVC run the first nine presets individually.

AudioCodecs decodes [compressed pulse fixtures](../../Tests/Fixtures/Audio.md) without opening a device. Vorbis and Opus need the [corresponding decoders](../Modules/Audio.md#file-and-device-backends). On macOS, a restricted process can fail conversion to floating-point PCM when system codec services are inaccessible. Rerun with codec access before recording a pass. To isolate PCM and mixer behavior use `ctest --preset audio -R '^Audio$'`.

### Isolate data formats

The `formats` preset exercises [document and table I/O](../Modules/DataFormats.md) with Math, GUI, Renderer and Audio off. The `core` preset excludes DataFormats. Each reader can be omitted from the library. For a JSON-only build run

```sh
cmake --preset formats -B Build/JsonOnly -DDUNE_DATA_YAML=OFF -DDUNE_DATA_TOML=OFF -DDUNE_DATA_CSV=OFF
cmake --build Build/JsonOnly --target DataFormatsTest DuneDataFormatsSettings
ctest --test-dir Build/JsonOnly -R '^DataFormats$' --output-on-failure
Build/JsonOnly/Examples/DuneDataFormatsSettings
```

Repeat in fresh directories for each of the other three switches and for all four off, including `-DDUNE_DATA_JSON=OFF` in those configurations. The [test](../../Tests/DataFormats.cpp) checks `Unsupported` for disabled codecs. Confirm the settings example can run with only the enabled codecs.

### Development controls

The standard CMake options panel lists the five optional [modules](../Guides/Build.md#standard-build). Advanced settings are for development. The presets above enable `DUNE_BUILD_TESTS` and `DUNE_BUILD_EXAMPLES`. `DUNE_TEST_LIVE` adds desktop and device checks to a test build. `DUNE_BUILD_FUZZERS` and `DUNE_SANITIZER` control [instrumented builds](#import-fuzzing). All are disabled by default.

To check headers, examples and the reference, use a standalone checkout. Put Doxygen on PATH before configuring to make the `DuneDocs` target available.

```sh
cmake --preset all
cmake --build --preset all --target DuneHeaders DuneExamples
cmake --build --preset all --target DuneDocs
```

`DuneHeaders` compiles each public source header independently. Open `Build/Presets/all/Documentation/html/index.html` for the reference. The [Doxyfile](../../Doxyfile) is a CMake template. Graphviz is unnecessary. The reference includes all source headers, even optional APIs. Check component availability against the installed package.

## Markdown reference

Readers can use the [checked-in reference](../Reference/README.md) directly. After changing public headers, configure the all preset to generate the version and export headers. From the project root with Python 3 and a C++23-capable `clang++` on PATH, run

```sh
cmake --preset all
python3 Documentation/Development/Reference.py
python3 Documentation/Development/Reference.py --check
```

Review the generated diff alongside the header contracts. Check relative paths and heading anchors in Markdown, then follow `WaitEvent` from the name index to its event loop example. Exercise the [first-frame walkthrough](../README.md#draw-your-first-frame) in a new project with a clean source tree. Run `FirstFrame --once` on a desktop and build the [recipes](../README.md#recipes) in their listed presets. Record the platform and any steps requiring physical input in the [roadmap](Roadmap.md#11-verification).

## Live desktop presets

Run the three commands below from a logged-in desktop. Replace `live-windows` with the preset for the current host. Use a compiler developer shell with Ninja and provision the [platform packages](../Guides/Build.md#automatic-backend-selection) first. These Release presets build all modules and examples, show test windows and queue silence to the default audio device.

```sh
cmake --preset live-windows
cmake --build --preset live-windows
ctest --preset live-windows
```

| Preset | Graphics and session requirements |
| --- | --- |
| `live-windows` | Windows SDK, Direct2D, Direct3D 11 hardware, desktop OpenGL and WGL |
| `live-x11` | X11 session, OpenGL with EGL, Vulkan SDK with glslc and Vulkan-Hpp, Vulkan hardware and Xlib presentation |
| `live-wayland` | Wayland session with libdecor, OpenGL with EGL and wayland-egl, the same Vulkan SDK and Wayland presentation |
| `live-macos` | AppKit, Metal and OpenGL. Add `-DDUNE_TEST_VULKAN=ON` at configure time to exercise an installed Vulkan SDK. |

Use the separate Linux presets to exercise both protocols. For a live build without the Vulkan SDK, pass `-DDUNE_TEST_VULKAN=OFF` at configure time. The OpenGL example and its test are skipped when the SDK is absent. Use CTest filters to omit unavailable devices, for example `ctest --preset live-macos -E '^AudioDevice$'`. Record skipped checks. Use the headless presets on machines without a desktop.

## Immediate-mode GUI

Use the [GUI guide](../Modules/GUI.md) and [showcase walkthrough](../../Examples/README.md#immediate-mode-gui). Run all four combinations in fresh build directories. Check standalone headers, examples and the CTest result for each.

```sh
for preset in core gui renderer gui-renderer
do
  cmake --preset "$preset"
  cmake --build --preset "$preset"
  cmake --build --preset "$preset" --target DuneHeaders DuneExamples
  ctest --preset "$preset"
done
Build/Presets/gui/Examples/DuneGUIReplay
Build/Presets/gui-renderer/Examples/DuneGUIShowcase --offscreen Build/Studio.qoi --workspace Build/Studio.dune --reset
Build/Presets/gui-renderer/Examples/DuneGUIShowcase --offscreen Build/Restored.qoi --workspace Build/Studio.dune
cmake -E compare_files Build/Studio.qoi Build/Restored.qoi
```

* [GUI](../../Tests/GUI.cpp) checks window routing, capture cancellation, touch, shortcuts, controller input, geometry, appearance and elapsed transitions. [GUIEditing](../../Tests/GUIEditing.cpp) replays composition, clipboard operations with a private string, masking, graphemes and undo. [GUINavigation](../../Tests/GUINavigation.cpp) covers popups, filtering and reordering 10,000 tree items, virtual rows, menus and typed transfers.
* [GUIWorkspace](../../Tests/GUIWorkspace.cpp) exercises docking and malformed layouts. Include the [fuzzer](#import-fuzzing). [GUINodes](../../Tests/GUINodes.cpp) checks proposed edits and link alignment. [GUIShowcase](../../Tests/GUIShowcase.cpp) replays the cross-panel workflow, including group movement and undo. It checks resubmission at different sizes and renders two Software views when text shaping is available.
* The [Renderer test](../../Tests/Renderer.cpp) checks overlay isolation with GUI disabled as well as enabled. [DrawGUI](../../Tests/DrawGUI.cpp) checks nested clips and scene state at scales 1, 1.25, 1.5 and 2. At each scale it samples both axes of a focused button flush with its clip. With a text provider it compares the selected pixels in a search field against the shaped whitespace span. It also checks context invalidation, both drawing overloads and resource ownership across moves. [LiveGUI](../../Tests/LiveGUI.cpp) compares automatic measurement against native layout, overrides the provider and checks fallback after renderer teardown. Run [MacGUI](../../Tests/MacGUI.mm) for native mouse events interleaved with simulated trackpad and direct contacts, AppKit marked text, candidate geometry, process-local appearance changes and accessibility actions. Run MetalGUI on a live Mac, Direct2DGUI on Windows and VulkanGUI in builds with `DUNE_TEST_VULKAN=ON`. Test optional Pango separately. Without a text backend the image checks still run, and the live panel may skip when text is unsupported.
* The [AT-SPI protocol test](../../Tests/GUIProtocol.cpp) uses a private socket pair when GIO is present. Repeat the GUI-only build with GIO absent. Replay must still work. Check [installed components](#installation-and-embedding) before native tests.

For [button checks](../Modules/GUI.md#buttons), launch `DuneGUIShowcase --buttons`. Compare the centered Workspace and Edit labels with the leading edge of their popup commands. Change the size, toggle the help label and try the disabled state. Tab to the selected segment, move with Left and Right and confirm a grouped action. Open the split menu with Space and dismiss it with Escape. Check that the main action fires only on its own activation. [GUI](../../Tests/GUI.cpp) also replays several keys in one batch. [GUINavigation](../../Tests/GUINavigation.cpp) checks menu alignment, split hit regions and drag ownership. [DrawGUI](../../Tests/DrawGUI.cpp) samples both shared edges around a selected segment at four scales.

For visual checks, open **Controls** in [Studio](../../Examples/README.md#immediate-mode-gui). Tab to the title field and select a range. Compare the first and last list rows, step left across the tabs and switch to high contrast. Resize the window and repeat at a fractional scale. Check the focus outline on all four sides and confirm the highlight moves with the selected item.

For a longer headless [Studio replay](../../Tests/GUIShowcase.cpp), run the following from the repository root. Four fixed seeds each drive 15,000 steps. Drags may span several frames. Each submission checks clipping, layer order, unique IDs, password privacy and a valid workspace snapshot. This replay uses a private clipboard.

```sh
cmake --preset shared
cmake --build --preset shared --target GUIShowcaseTest
Build/Presets/shared/Tests/GUIShowcaseTest --stress
```

Repeat with `asan` in place of `shared` to check memory safety. Run the longer replay separately from normal CTest timeouts.

On each of macOS, Windows, X11 and Wayland, build the matching [live preset](#live-desktop-presets). Run `LiveGUI` and `LiveAutoGUI` and both GUI examples with `--once`. Record the actual backend, OS, compiler, services, screen scales, input devices and any skipped checks.

1. With [Settings](../../Examples/GUI/Settings.cpp), move between monitors, resize, traverse in both directions, release outside a button and change focus during a drag. Confirm that background scene input receives only unconsumed events. On a Mac trackpad, hold a finger still after releasing the button. Hover must follow the cursor and capture must end on mouse-up. Drag a material into the canvas in Studio. Lift the finger and verify there is only one new node. Repeat using a real gamepad and a direct touch device where available.
2. In [Studio](../../Examples/GUI/Showcase.cpp), switch only the system accent, then change mode, contrast and motion settings. Check the Theme tab's explicit overrides. Verify the idle loop stops drawing. Open a menu in a scrolled pane, dismiss it with Escape and check restored focus. Compare editing and native candidate positioning across scales and mixed scripts using a real IME.
3. Inspect roles, names, focus, values, unavailable states and bounds using VoiceOver, Narrator and Orca respectively. Invoke an action and count one edit. Check that the password has no exposed value. Omit a captured control and close a window mid-press. Compare with [MacGUI](../../Tests/MacGUI.mm), [WinGUI](../../Tests/WinGUI.cpp) and the [bridge limitations](../Backends/Window.md#gui-accessibility).
4. Filter the tree, drag a material onto the graph, edit it and undo. Split, float, resize and redock the inspector. Save, relaunch at a smaller size and verify the clamped panel. Check rejected links after zoom and pan. Verify a desktop file drop remains a distinct Window event. Record host evidence in the [roadmap](Roadmap.md#16-immediate-mode-gui).

## Desktop foundations

Run the [live preset](#live-desktop-presets) for the actual host, then exercise the following cases. Record desktop, monitor scales, keyboard layouts, compositor or window manager and any unavailable capabilities.

1. In [Shortcuts](../../Examples/Input/Shortcuts.cpp), bind a position with F2, switch layouts and check the same position while the logical name changes. Try primary+S, repeat, release and focus loss. Use [TextInput](../../Examples/Input/TextInput.cpp) for copy, paste and IME commits.
2. Run [FileBrowser](../../Examples/Window/FileBrowser.cpp) with disposable Unicode filenames. Use O, M, S and D for one file, multiple files, save and directory selection. Check initial folder, filters, suggested name, cancellation and declining overwrite. Confirm the owner still works. The example prints the selection without writing it. Repeat on Linux with the FileChooser portal absent and with a working portal. [MacDialogs](../../Tests/MacDialogs.mm) checks cancellation and URL conversion separately.
3. Run [Animation](../../Examples/Window/Animation.cpp) and check input during a wait, exposure, minimize and restore. Check [EventLoop](../../Tests/EventLoop.cpp) for worker wake, timeouts, two windows, redraw coalescing and final teardown. Exercise controller, repeat and clipboard deadlines during idle waits.
4. In [MultipleWindows](../../Examples/Window/MultipleWindows.cpp), check focus and visibility against observed state. Resize repeatedly with aspect constraints, move between different scales, remove the saved display and restore. Verify the origin remains reachable. Toggle parenting and close the parent first. Check [capabilities](../Backends/Window.md) on each backend.
5. Compare [SystemInfo](../../Examples/Window/SystemInfo.cpp) from `core` and `all`. In the renderer build check explicit device failure and automatic fallback with GPU access limited. Repeat with GPU access and `--window` to check presentation. An offscreen probe alone only tests initialization.

## Desktop integration

Build the [four examples](../../Examples/README.md#desktop-integration) using the core preset. Run `ctest --preset core -R '^(Commands|Services|Tray|Clipboard)$'` without a display and run the [live preset](#live-desktop-presets) separately. Record the OS, compiler, display server, scale, installed SDKs, desktop services, authorization state and any skipped checks. See [native coverage](../Backends/Window.md#desktop-integration).

1. In [Commands](../../Examples/Window/Commands.cpp), edit one note and switch focus. Verify Save is enabled only on the dirty document. Try each of the bar, popup and primary+S on a fresh edit. Each should open one panel. Cancel and check the note remains dirty. Save to a disposable file and check its contents. Try repeats, keyboard layout changes, a physical binding and an active IME. Check [LiveCommands](../../Tests/LiveCommands.cpp), [MacMenus](../../Tests/MacMenus.mm), [Win32](../../Tests/Win32.cpp) or [GtkPrompts](../../Tests/GtkPrompts.cpp). Track a nested popup near a scaled screen edge and dismiss it by Escape and outside click. Test X11 with and without GTK, and with mismatched GDK display.
2. Choose Help or F1. Confirm the default browser receives `?from=dune#manuals` in the initial URL. [Commands tests](../../Tests/Commands.cpp) use an injected launch function to verify exact bytes, failure categories and rejection before dispatch. Repeat in a desktop session without a URL handler.
3. In [Services](../Modules/Services.md#try-the-example), inspect initial mode and individual colors. Change accent, contrast and motion independently, then compare event fields to fresh queries. With an authorized test account, exercise explicit permission, denial, submission, activation and dismissal. Compare IDs. Repeat without a service. [MacServices](../../Tests/MacServices.mm) changes only the test process's appearance.
4. In [Tray](../Modules/Tray.md), hide, restore and quit through the icon. Check the icon disappears after the final window and after move assignment. Test the missing-host path, taskbar restart and [TrayLive](../../Tests/TrayLive.cpp). On Linux record the StatusNotifier host and run [TrayProtocol](../../Tests/TrayProtocol.cpp) and [ServiceProtocol](../../Tests/ServiceProtocol.cpp) when GIO is present.
5. In a disposable session, [exchange clipboard data](../Modules/Clipboard.md) with a second application in both directions. Compare translucent pixels, file paths, markup and custom bytes containing NUL. Test unsupported and malformed formats and follow [transfer checks](#clipboard-file-drops-and-contacts) for delayed owners, timeouts and cancellation. [MacClipboard](../../Tests/MacClipboard.mm) uses a private pasteboard.

## Native dialogs

Run the [Window-only example](../../Examples/README.md#native-dialogs) with a disposable note. Exercise the [close sequence](../Modules/Window.md#closing-an-edited-document) before other prompts.

```sh
cmake --preset core
cmake --build --preset core --target DuneWindowDialogs DocumentTest PromptsTest
ctest --preset core -R '^(Document|Prompts)$'
Build/Presets/core/Examples/DuneWindowDialogs
```

[Document](../../Tests/Document.cpp) uses actual temporary files for a failed replacement and successful saves. [Prompts](../../Tests/Prompts.cpp) substitutes the desktop boundary for deterministic checks of all 12 APIs, including wrong thread and owner, reentry, unavailable services, bad replies, UTF-8 limits and progress exceptions. On each [live desktop](#live-desktop-presets) run Windows and the corresponding [MacPrompts](../../Tests/MacPrompts.mm), [Win32](../../Tests/Win32.cpp) or [GtkPrompts](../../Tests/GtkPrompts.cpp) test. The tests drive only their process's dialogs. The GTK test requires a GTK-enabled build and a compatible display.

1. Edit with T. Close the window and try Escape or Cancel, then Save and cancel Save As. Reopen T each time to verify the text survived and the owner has keyboard focus. Try a failed write where possible. Use a disposable destination for a successful save, inspect UTF-8 bytes and restart the program to try Discard.
2. Dismiss I, W and E and press another key. Check that Y defaults to No and Escape never implies Yes. For B check Retry (42) on Return, Cancel (99) on Escape and Skip (7) by label, regardless of visual order.
3. Accept and cancel C, then reopen and inspect the initial color. With T accept Unicode and an empty string. With K type only a dummy value. Check masking, cancellation and absence of the value in diagnostics and output.
4. Cancel G during each progress mode and allow another run to finish. Check name, version and credits with A. For P test cancellation and select a configured printer, two copies and a supported orientation. Check the returned values and that the queue stays unchanged. No printing or print-to-file operation is required.
5. On X11 and Wayland record GTK version, GDK display backend, compositor or window manager, transient parenting, focus and queued input. Repeat without GTK, without Unix print support and without the file portal. Confirm each missing service independently returns `Unsupported`. Check the [static package](#installation-and-embedding) with the matching system SDKs.

## Editing, simulation and pointer checks

Build the [core and renderer presets](#configurations) and their examples. Use a [live preset](#live-desktop-presets) for native dispatch.

```sh
ctest --preset core -R '^(TextBuffer|TextInput|TextCommands|Timing|Desktop)$'
ctest --preset renderer -R '^(Renderer|TextEditing|SystemFonts)$'
Build/Presets/core/Examples/DuneCoreEditing
Build/Presets/core/Examples/DuneCoreSimulation
Build/Presets/renderer/Examples/DuneRendererEditor --once
Build/Presets/renderer/Examples/DuneRendererCustomFrame --once
```

1. Check that [Editing](../../Examples/Core/Editing.cpp) restores the original selection and selects a complete emoji. [TextCommands](../../Tests/TextCommands.cpp) uses an in-memory clipboard with the production command handler. It covers undo, empty paste, failed cuts and history preservation without accessing the system clipboard. [TextInput](../../Tests/TextInput.cpp) covers composition and focus loss. To check the Unicode tables, follow the [generator instructions](ThirdPartyNotices.md#unicode-data) with the documented ICU release and compare the output with [UnicodeData.hpp](../../Source/Core/UnicodeData.hpp).
2. In [Editor](../../Examples/Renderer/Editor.cpp) without `--once`, select across lines, paste multiline text in a disposable clipboard session, undo once and redo. Try empty text, a trailing newline, wrapped mixed-direction text and Shift+arrows. Check candidate placement after scrolling and a scale change. Compose, cancel, change focus and commit with an actual IME. Check for one insertion per commit. Repeat the [typography checks](#typography) on CoreText, DirectWrite and Pango.
3. [Simulation](../../Examples/Core/Simulation.cpp) should print position 100 and four pulses at 125 and 50 fps. [Timing](../../Tests/Timing.cpp) tests the stall budget, retained fraction, pause, scaled intervals, timer boundaries and statistics without sleeping.
4. In [CustomFrame](../../Examples/Renderer/CustomFrame.cpp) without `--once`, drag the title strip and each edge and corner. Check the opposite edge stays anchored. Click the center to cycle 14 visible shapes and close with the red button. Check unsupported themes and ensure controls remain clickable. [Windows](../../Tests/Windows.cpp) exercises callback replacement, removal, exceptions, recursion, moves and fixed-size windows. [AppKit](../../Tests/AppKit.mm) sends a left-edge and a corner gesture through the native window. [Win32](../../Tests/Win32.cpp) checks native hit codes.
5. In [PointerModes](../../Examples/Input/PointerModes.cpp), press S to cycle shapes. Compare free and confined motion using the same physical mouse, distance and speed on each display scale. Observe absolute positions in the interior, overshoot all four edges, reverse by a small amount and try resizing and switching focus. Perform the remaining [pointer checks](#pointer-modes-and-frame-changes). The synthetic [Desktop](../../Tests/Desktop.cpp) and AppKit cases check positions and deltas without acquiring the system pointer. Record physical-device behavior separately.

## Window images and strokes

On Windows or X11 enable `DUNE_BUILD_TESTS`, `DUNE_TEST_LIVE` and `DUNE_BUILD_EXAMPLES`. Run `ctest --test-dir <build> -R "^(Windows|WindowImages)$" --output-on-failure` on a live desktop. [WindowImages](../../Tests/WindowImages.cpp) checks independent set, replacement and reset by drawing the Win32 handles onto white or reading the X11 property. The test also inspects native window styles or Motif hints before the icon checks. On X11 it checks opacity requests when advertised. A skip on X11 means the window manager did not advertise `_NET_WM_ICON`. Repeat with and without XRender development files in separate X11 build trees.

Open `DuneWindowMultipleWindows`, move the pointer between the windows and check transparency and the top-left hotspot. Press `r` in each window and check icon reset where supported. Close one window and check the other again. Press `f` to request focus on the other window, then repeat after closing it. On Wayland check both protocol-enabled and fallback builds. Verify cursor transparency, icon reset, rectangular padding and the `Unsupported` response without an icon manager. Check activation after a focused key press, cancellation on focus loss and closing the target while a token is pending. With Renderer enabled, run `Renderer` for stroke edge and dash coverage. Inspect the airship wake in [The Crossing](#renderer-showcase) on each available backend.

## Pointer modes and frame changes

Run `Windows` on a live desktop. It checks release requests, unavailable modes and hidden-window rejection where supported, plus repeated frame toggles and window moves. `AppKit` checks title, responder, content bounds, size limits, native identity and simulated fullscreen transition rejection. The automated checks avoid grabbing a user's desktop pointer.

Run [DuneInputPointerModes](../../Examples/Input/PointerModes.cpp) in a normal desktop session. Press Escape at any time to release or Q to quit.

1. Toggle decorations with D. Check that the title, size limits, resize policy and input still work after restoring them. On Win32 try a maximized window and expect `InvalidState`. On Linux compare floating and tiled windows. Use O to check opacity and reset it where available. On Windows the example requests a layered window. Run the Win32 test to check byte alpha and the default OpenGL window class separately.
2. With the pointer over the content, press C on a supporting backend and move to each edge. Check that absolute input stays inside, including after geometry changes. Switch to R and check for continuous logical deltas with no reversing spike on recenter or release.
3. Switch applications, minimize or close the owner. Check that the desktop pointer is free and returning to the window does not reacquire it. On Windows include a native menu and a multi-monitor DPI change. On X11 test rapid motion and a partly offscreen window. Follow the [Wayland checks](../Backends/Wayland.md#native-validation-still-needed) with and without the protocol tools.

## Displays, composition and controllers

Enable `DUNE_BUILD_TESTS`, `DUNE_TEST_LIVE` and `DUNE_BUILD_EXAMPLES` in a desktop session. Run `ctest --test-dir <build> -R "^(Events|Windows|Win32)$" --output-on-failure`. [Events](../../Tests/Events.cpp) covers refresh math, Wayland batches, controller normalization, XInput mappings and changes without hardware. [Windows](../../Tests/Windows.cpp) exercises snapshots before window creation and with two windows, gamepad ranges and final teardown. It runs on every desktop backend. [Win32](../../Tests/Win32.cpp) is Windows-only and uses synthetic input on two hidden windows.

1. Run [DuneWindowDisplays](../../Examples/Window/Displays.cpp) and repeat with `--watch`. Connect, rotate, mirror and disconnect a display. Change the mode, scale and primary where possible. Compare current Hz, physical mode dimensions and desktop bounds to the host. On X11 try both RandR and Xlib-only builds. Expect `Unsupported` without client support or a compatible server. Follow the [Wayland checks](../Backends/Wayland.md#output-snapshots) for integer scale, approximate geometry and no primary.
2. Run [DuneInputTextInput](../../Examples/Input/TextInput.cpp) on Windows with a live Japanese or Chinese IME. Compose, change candidates, commit, cancel, change input language and move focus. Ensure the old preview clears, native candidates work and committed Unicode arrives once. Repeat with supplementary characters. Check that plain typing does not create pre-edit updates.
3. Run [DuneInputGamepad](../../Examples/Input/Gamepad.cpp) before attaching a device. Connect during `WaitEvent`, move the left stick, press and release the lower face button, unplug, wait for the removal and reconnect. Verify a new ID. Repeat with two controllers. Check both X11 and Wayland with readable Linux joystick devices. Also check a build without joystick headers, and verify a permission error when every available pad is inaccessible.
4. For deliberate hardware testing on a supported controller, add `--vibrate` and press the lower face button for a short pulse. On Windows check replacement and unplug while vibrating, and pause the UI thread after a request to check that the pulse ends independently. On Linux verify only the matching pad responds and repeat without write access to its evdev sibling. In that case expect `Unsupported`. Automated tests do not request a real pulse.

5. Repeat the IME test on X11 and Wayland with two windows, including cancellation during a focus change and a run without protocol bindings. Test tilt, hover, pressure and tip release in DuneWindowMultipleWindows. On Wayland move a window 801 × 602 logical units onto a 125% output. With fractional scaling the framebuffer should be 1001 × 753. Test with and without viewporter.
6. Only in a session suited for display changes, run `DuneWindowDisplays --exclusive WIDTH HEIGHT` with an advertised resolution. F enters or exits, Q closes. Test switching applications, exiting and restoration of the original mode. Verify an unsupported mode leaves the desktop untouched. Wayland should refuse. Automated tests never request a real mode change.

## Clipboard, file drops and contacts

[Events](../../Tests/Events.cpp) checks local file URI handling, malformed UTF-8, remote paths and file and byte limits. [Contacts](../../Tests/Contacts.hpp) exercises Win32 and Linux contact tracking, normalized coordinates, pressure, tilt, frame limits and cancellation without a digitizer. The native [Win32 test](../../Tests/Win32.cpp) also checks orphan pointer messages. The automated tests leave the desktop clipboard alone.

1. In a disposable session with test data, run [DuneInputTextInput](../../Examples/Input/TextInput.cpp). Use Ctrl+C to replace the clipboard with a sample and Ctrl+V to check it. Try a second Dune process and a native editor in both directions. Check non-ASCII text, empty strings, selection replacement and owner shutdown. The sample reports pasted byte counts without printing the contents.
2. On X11, include a Latin-1 owner, incremental transfers, a receiver that stops responding and a copy that exceeds the [limits](../Backends/Window.md#linux-clipboard-and-drops). On Wayland, check keyboard focus, a fresh key or pointer button interaction, the case without a seat data device, focus loss during transfer and an abandoned pipe.
3. Drop local files containing spaces, plus signs, percent signs and Unicode. Confirm that each path is decoded once and routed to the intended window. Cancel a drag, close a target during a drop and try a remote URL. Check that the source files remain in place. No drop should open a file automatically.
4. On Windows run [DuneWindowMultipleWindows](../../Examples/Window/MultipleWindows.cpp) on a secondary display. Use two simultaneous contacts, then minimize or switch focus while touching the screen. Check cancellation and reuse of IDs. For pen input try hover, increasing pressure, tilt and release at 125% and 150% scaling. Compare logical pen coordinates with pointer coordinates. Native compatibility mouse or gesture messages may also arrive.
5. On Linux run [DuneWindowMultipleWindows](../../Examples/Window/MultipleWindows.cpp) with a touchscreen. Verify a contact at the window center reports approximately (0.5, 0.5) and dragging outside clamps the values. Touch both windows and close one. Check that subsequent samples go only to the surviving window. On X11 test builds with and without Xi, a server without 2.2 support and cancellation on unmap. On Wayland test seat touch removal, compositor gesture cancellation, ID reuse and high DPI. Press and release Shift alone, checking `Input().Modifiers()` after draining events each time. Repeat while switching keyboard focus.

## Renderer showcase

With Renderer, tests and examples enabled, run `ctest --test-dir <build> -R "^(Showcase|MetalShowcase)$" --output-on-failure`. [Showcase](../../Tests/Showcase.cpp) draws offscreen, compares individual layers, advances the animation and checks camera bounds, letterboxing, pause and reset. The Metal case requires `DUNE_TEST_LIVE`. The software scene is intentionally substantial. A Debug build under TSan took about 94 seconds on the M5.

Run [The Crossing](../../Examples/README.md#the-crossing) with `--software --once` on a desktop and `--metal --once` on a supported Mac. Save a reproducible headless frame with `--save Build/Software.qoi`. Repeat with `--metal --save Build/Metal.qoi`. Compare decoded RGBA channels. Record the count and location of differences beyond two byte levels. Very small transform differences at polygon or antialiasing boundaries can change individual coverage samples. Verify moving the pointer, wheel zoom, layer selection and pause in an interactive session.

## Batch and streaming regressions

Run `Batching` on every platform and `MetalBatching` on a supported Mac. [Batching.cpp](../../Tests/Batching.cpp) compares every channel with a frame flushed after each eligible draw. It checks the inline limit, disjoint and overlapping sprites, trilinear filtering, path and scissor changes, resource lifetime and a target transition. Run `DuneRendererFont` on Windows and macOS and compare the reported frame and metrics to the installed font. The Renderer test also checks vertical padding, hit tests and invalid dimensions.

Run `Audio` and `AudioCodecs` for streamed mixer voices, short queues, resampling, loops, starvation, repeated cancellation and asynchronous decode failures. Repeat under both sanitizer configurations. For output tests run `DuneAudioStreamPlayback` with a long silent WAVE and each [silent fixture](../../Tests/Fixtures/Audio.md). Record the input sample rate, starved voice frames and peak footprint. A zero voice counter does not measure output queue starvation or hardware gaps.

`AudioDevice` opens the default endpoint, rejects a nonexistent name without invalidating the old endpoint, reopens the default, selects it explicitly when unique and attempts a second unique endpoint if available. It queues only silence. Record whether the log actually confirms the additional output. Verify mono, stereo, quad, 5.1 and 7.1 routing with known speaker tests on matching hardware, and unplug/reconnect on a dedicated test device. Repeated recovery must neither leak endpoints nor access a released queue.

## Blend modes

Run `Renderer` on each backend and `Metal` on macOS. [Reference pixels](../../Tests/Renderer.cpp) cover opaque and translucent overlap, hidden RGB, saturation, mask rounding, clipped sprites, partial coverage and state reset. Run [DuneRendererBlendModes](../../Examples/Renderer/BlendModes.cpp) with `--once` to cycle all modes and exit, then with `--metal --once` on a supported Mac. Omit `--once` to inspect each mode by clicking. The title identifies the operation. The checkerboard should appear through erased regions.

## Texture sampling and QOI

Run `Renderer` on each platform and `Metal` on a supported Mac. The tests cover frame-relative addressing, negative coordinates, half-texel seams, transparent and odd-sized mip levels, invalidation through aliases and render targets, trilinear filtering and the QOI corpus. Run `DuneRendererTextureSampling Build/Sheet.qoi` with the destination directory already present. On macOS repeat with `--metal Build/MetalSheet.qoi`. Compare decoded RGBA values with one byte of tolerance per channel. Nearest, linear and trilinear results appear from left to right. The lower row deliberately minifies fine stripes.

## Static analysis and formatting

Use clang-format and clang-tidy from a recent LLVM distribution. On Homebrew the tools may be under `$(brew --prefix llvm)/bin`. Run analysis on translation units selected for the active target. Mac-specific compilation cannot check unbuilt Windows or Linux sources.

```sh
find Include Source Examples Tests Benchmarks \( -name '*.hpp' -o -name '*.cpp' -o -name '*.mm' \) \
  -print0 | xargs -0 clang-format --dry-run --Werror
clang-tidy -p Build/Presets/all Source/Core/*.cpp Source/Window/Window.cpp
```

## Installation and embedding

```sh
cmake --install Build/Presets/shared --prefix "$PWD/Build/StageShared"
cmake -DDUNE_PREFIX="$PWD/Build/StageShared" -DALL_MODULES=ON -P Tests/Consumer.cmake
cmake -S Tests/Consumer -B Build/Embedded -G Ninja -DDUNE_SOURCE="$PWD"
cmake --build Build/Embedded
ctest --test-dir Build/Embedded --output-on-failure
```

Repeat the install and client steps for the static `all` preset in a separate prefix. With `ALL_MODULES=ON`, [Consumer.cmake](../../Tests/Consumer.cmake) builds eight clients against the installed package. Four request the full component list, use the default import, request Renderer first, or request Window before Renderer. These check desktop integration, dialog, camera, font, image processing, capture and writer exports without opening hardware or a dialog. The Window-first case disables optional codec discovery for its first lookup. The fifth client supplies incomplete WebP, Vorbis, OpusFile, Ogg and Opus package configurations and checks that Window remains usable when optional components lack required targets. The [DataFormats client](../../Tests/Consumer/Formats.cpp) checks that importing DataFormats brings in Core alone. Both [GUI clients](../../Tests/Consumer/GUI.cpp) import GUI first and check that Renderer stays unimported. The DrawGUI case then adds Renderer and draws a completed frame. The full client draws a context.

Stage the `gui` and `renderer` presets separately. Each package should omit the other module’s headers and reject requests for that required component. Confirm a combined install exports just the GUI and Renderer targets for these features. For local embedding with all modules, add `-DALL_MODULES=ON -DDUNE_GUI=ON -DDUNE_RENDERER=ON -DDUNE_AUDIO=ON -DDUNE_DATA_FORMATS=ON -DDUNE_MATH=ON` to the embedded configure line.

```sh
cmake --install Build/Presets/gui --prefix "$PWD/Build/StageGUI"
cmake -DDUNE_PREFIX="$PWD/Build/StageGUI" -DGUI_ONLY=ON -P Tests/Consumer.cmake
```

Use a fresh install prefix if the source tree moves, because the consumer cache records the absolute path. Repeat the embedded build in a fresh directory with `-DUSE_FETCH_CONTENT=ON` for local FetchContent. Install `Build/Presets/core` separately and omit `ALL_MODULES` to check a minimal client. Missing required components must fail configuration.

## Import fuzzing

Use a Clang distribution with libFuzzer, including its matching runtimes. On this host Homebrew LLVM provided them. Build in an isolated tree. Use short, redistributable or locally generated valid samples and keep new failing inputs outside the tracked tree until reduced and added as regressions.

```sh
cmake -S . -B Build/Fuzz -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Debug \
  -DDUNE_RENDERER=ON -DDUNE_GUI=ON -DDUNE_AUDIO=ON -DDUNE_DATA_FORMATS=ON -DDUNE_BUILD_TESTS=ON -DDUNE_BUILD_FUZZERS=ON \
  -DDUNE_SANITIZER=address,undefined
cmake --build Build/Fuzz
ctest --test-dir Build/Fuzz --output-on-failure
mkdir -p Build/Fuzz/Images Build/Fuzz/Audio Build/Fuzz/Formats Build/Fuzz/Workspaces
cd Build/Fuzz
./FuzzImage Images ../../Tests/Fixtures/Images -seed=20261225 -runs=50000 -max_len=4096
./FuzzAudio Audio ../../Tests/Fixtures/Audio -seed=20261225 -runs=30000 -max_len=8192
./FuzzDataFormats Formats -seed=20261225 -runs=50000 -max_len=8192
echo 'DUNE-GUI 1 1 0 T 2 1 1 2' >Workspaces/Tabs
./FuzzWorkspace Workspaces -seed=20261226 -runs=100000 -max_len=65537
```

[FuzzWorkspace](../../Tests/FuzzWorkspace.cpp) checks bounded restore and stable encoding after a second restore. Add seeds containing nested splits, floating panels, duplicate references and cycles. It also builds with GUI as the only optional module.

[FuzzDataFormats](../../Tests/FuzzDataFormats.cpp) exercises document round trips, whole tables and chunked CSV/TSV input. Seed `Formats` with small configurations, tables, truncated escapes and a document longer than 4,096 bytes to exercise early rejection.

The first directory receives new mutations. Keep the source fixtures second so libFuzzer only reads them. Use empty output directories to repeat the initial seed set. The shared corpus covers PNG, BMP, GIF, JPEG, TGA, HDR, WebP, QOI, WAVE, FLAC, MP3, Vorbis and Opus. On macOS, supply stb and miniaudio separately and repeat with `-DDUNE_TEST_PORTABLE_CODECS=ON` and the optional packages. This check uses the Windows and Linux code paths. The production manifest filters these two packages to Windows and Linux. Run the corresponding CTest cases first to confirm successful decoding in the same environment. These are bounded regression runs. Platform libraries are not rebuilt with coverage instrumentation. [Audio import limits](../Modules/Audio.md#decoder-limits) document the WAVE truncation and FLAC comment regressions.

## Performance

```sh
cmake --preset shared
cmake --build --preset shared --target DuneBenchmark
Build/Presets/shared/DuneBenchmark
```

[Benchmark.cpp](../../Benchmarks/Benchmark.cpp) warms once, then times 21 operations on a steady clock and prints the median and nearest-rank 95th percentile in microseconds. The reported byte count is active data size, excluding allocator overhead, scratch storage, driver allocations and object headers. Each workload returns a checksum. GUI compares submitting all 100,000 labels against limiting submission to `VisibleGUIRows` in the same 640 × 480 viewport. Compare the command and element counts in the checksums. A third case measures a scrolling list box. These workloads measure CPU submission without drawing or native text. The default transform test updates 65,536 points. Renderer measures two 640 × 480 CPU frames separately. One draws 100 circles. The other strokes a two-segment route with width 3, round caps, a repeating 6-on/4-off pattern and single-sample coverage. Both include the clear. Their checksums count candidate pixels. Use the Renderer tests for pixel correctness. Audio adds 16 looping voices mixed into 4,096 stereo frames at 48 kHz, sharing one source buffer. Two more cases compare linear with windowed-sinc conversion from 48 to 44.1 kHz. Filter setup is outside the measurement. Compare identical configurations, compilers, hardware and power states. Record any new optimization against an unmodified baseline. There is no performance pass/fail threshold.

On a supported Mac run `Build/Presets/shared/DuneBenchmark --metal` to time 4,096 disjoint 8 × 8 translucent sprites on a 512 × 512 target, first with a boundary after every sprite and then with automatic batching. Each sample includes clear, encoding, GPU completion and full readback. The data size counts the target, texture and readback. The checksum samples the final pixel. Use MetalBatching for full image equivalence. The mixed and overlapping cases also compare 2,500 instances of varying width, include the instance data size and sum all final pixels. Record median, p95, dispatch count and peak process memory. Run `DuneRendererEffects` and `DuneRendererEffects --metal` to exercise masks and integer scaling. Expect different tints and edge coverage when the hardware path adds the example shader and MSAA.

## Native graphics

[BackendSelection](../../Tests/BackendSelection.cpp) simulates GPU failures without a device and checks the warning, single retry and exception propagation. On a live build, run `ctest --test-dir <build> -R '^(RendererDiscovery|AutoPresentation)$' --output-on-failure`. Compare `DuneRendererWindow --list-backends` with `DuneRendererWindow --auto`. The first checks offscreen support and the second opens a window. Verify that an explicit unavailable GPU request fails. Repeat on Linux with `-DDUNE_TEST_VULKAN=OFF -DCMAKE_DISABLE_FIND_PACKAGE_Vulkan=ON` in a fresh build directory to exercise Software fallback without the Vulkan SDK.

Use a [live preset](#live-desktop-presets). On Windows it exercises Direct2D and D3D11. To require the Vulkan SDK and run Vulkan device tests, add `-DDUNE_TEST_VULKAN=ON`. Select X11 and Wayland in separate Linux build directories. Run `ctest --test-dir <build> -R "Renderer|Batching|Showcase|Presentation|Vulkan|Direct2D|Native" --output-on-failure`. For the standalone integrations, configure `core` in a separate build directory with `-DDUNE_TEST_LIVE=ON` and any Vulkan override. On Vulkan use `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` and enable synchronization checks with `VK_LAYER_VALIDATE_SYNC=1` on recent SDKs. Compare with a build without shaderc. No runtime compiler should disable only custom HLSL shaders.

Test more than one live window, minimize and restore, resize across scale factors, switch displays and close during drawing. Validate the [presentation formats and queue limits](../Backends/Renderer.md#native-compute-backends). Check debug layer diagnostics. On a dedicated test device exercise removal and recreation of the renderer from retained CPU assets. Avoid fault injection on a shared desktop. Run `DuneBenchmark --vulkan` or `DuneBenchmark --direct2d` and record adapter, driver, peak process memory, dispatches and timings. Compare `DuneRendererShowcase --save Build/CPU.qoi` with the matching hardware flag. A driver pass on macOS does not establish correct X11, Wayland or Windows surface behavior.

## Typography

Run Renderer, SystemFonts and DuneRendererFont on each text backend. To require Pango on Linux or test it in place of CoreText on a Mac with the same packages, configure `-DDUNE_TEST_PANGO=ON` and test with `DISPLAY` and `WAYLAND_DISPLAY` unset. The test binary uses local fonts when available. Run `DuneRendererFont path/to/font.ttc 1` and verify the selected face. On a variable font inspect the listed ranges, then pass `0 wght=600 Build/Label.qoi` with a supported value. Test private font data after the caller overwrites its bytes. Verify unknown axes and malformed directories fail. Check hit tests at wrapping boundaries and mixed-direction runs with supplementary characters. Compare outlines and shadows with padded layouts. Verify that clearing an atlas releases its cached entries and that a new layout cannot alias a stale glyph from a different face.

Use `DuneRendererFont --list` and select a listed family and style with `--system`. Try a fabricated face to verify the error path. On Windows and macOS, use `--pick` to check the preview, choose a non-default style and cancel on a second run. The live `MacFontPicker` test automatically accepts and cancels its own dialog.

## Multimedia checks

After building the [all preset](#configurations), run the offline suite and examples. The export commands replace their destinations. Use disposable files.

```sh
ctest --preset all -R '^(AudioInput|AudioWriter|Camera|CameraDevices|ImageProcessing|Webcam|MediaSync)$'
Build/Presets/all/Examples/DuneAudioExport Build/TestExport.wav
Build/Presets/all/Examples/DuneAudioExport Build/TestExport.flac
Build/Presets/all/Examples/DuneRendererPhoto
Build/Presets/all/Examples/DuneMediaSync
```

* [AudioInput](../../Tests/AudioInput.cpp) feeds a synthetic queue under contention. Repeat with the separate ASan+UBSan and TSan presets. [AudioWriter](../../Tests/AudioWriter.cpp) checks incremental writes, headers, padding, output limits, injected I/O failures and decoding. Expect each [offline export](../Modules/AudioWriter.md) to reopen with 48,000 frames at 48 kHz. Repeat with `.ogg` and `.opus` when their encoders and decoders are present. Verify support with each package independently enabled and disabled, including installed static clients.
* [Camera](../../Tests/Camera.cpp) exercises matching, controls, loss and recovery on simulated devices. [CameraDevices](../../Tests/CameraDevices.cpp) checks snapshot differences and mode probe errors. [ImageProcessing](../../Tests/ImageProcessing.cpp) checks geometry, color, alpha and limits on small images. The [photo example](../../Examples/Renderer/Photo.cpp) should report a 160 × 160 thumbnail with 25,600 opaque pixels.
* [MediaSync](../../Tests/MediaSync.cpp) exercises jitter, drift, drops, rate changes and resets. The first video instant in the [example](../../Examples/Media/Sync.cpp) is 12 ms. Expect an offset of 96 frames into the block starting at audio frame 480 and a skew of 2 ms.

### Optional device checks

Keep microphone and camera capture opt-in, including in live presets. Obtain permission for the device and any recording first. Record the OS, backend, device, supported formats and permission outcome for each run.

1. Follow the [device inspectors](../Modules/Devices.md#watch-a-device-list). Compare a connection, removal, reconnection and system default switch with the OS. Repeat an unchanged refresh. Enable camera mode probing separately. Check a stale ID and confirm an explicitly selected endpoint never silently follows a replacement.
2. With recording permission, use the [five-second recorder](../Modules/AudioWriter.md#record-five-seconds) and a disposable destination. Reopen the result and compare rate and frame count with the report. Try denial, a busy input and an unplug mid-read. Check `DeviceLost`, a failed reopen and recovery after reconnection. Monitor for missing frames and a discontinuity at the first new block.
3. Use the [camera checks](#webcam-capture). Compare `--configure` and `--exact` with advertised and unavailable modes. Check buffer depth, timestamps and drops with a slow reader. With permission to change a setting, run [the control panel](../Modules/Camera.md#camera-controls), record the initial value and verify readback and restoration. Verify failure on disconnect and inspect the setting after reconnecting. Press F in Webcam to cycle the live filters.
4. With both permissions, run `Build/Presets/all/Examples/DuneMediaSync --live`. Compare estimated and device times, matches, unmatched frames and losses over five seconds. The program discards media. Skew measures the time from the matched audio block's start. Measuring physical latency requires an independent reference.

## Webcam capture

The [Camera test](../../Tests/Camera.cpp) uses synthetic inputs and never requests camera access. It checks row padding, bottom-up storage, color conversion, invalid dimensions, timeout, disconnection and image lifetime. The [Webcam test](../../Tests/Webcam.cpp) draws synthetic frames offscreen, checking aspect ratio, orientation, texture reuse and size changes. Keep physical capture opt-in, even with live presets.

Run `DuneRendererWebcam --once` to present a live frame without saving an image. With no arguments, check that the preview continues through wide and tall window sizes and stops when you press Escape.

With permission to use a test camera, follow the [camera guide](../Modules/Camera.md). Compare `--list` against the OS list, try a selected input with `--preview` and save one `.qoi` to a disposable file. Reopen it with `ImportImage` and check orientation, colors, alpha and dimensions. Test permission denial, busy devices, unplug during preview and reopening. Record the platform, device, selected format and results separately from synthetic tests.

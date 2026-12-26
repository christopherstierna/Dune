# Dune examples

Start with [BasicWindow](Window/BasicWindow.cpp) for events or [Window](Renderer/Window.cpp) for interactive drawing. Each example uses the public API. From the project root, choose the [preset](../Documentation/Guides/Build.md) that includes its module and build the named target.

```sh
cmake --preset renderer
cmake --build --preset renderer --target DuneRendererWindow
Build/Presets/renderer/Examples/DuneRendererWindow
```

Use `DuneExamples` to build every enabled example. Direct CMake builds need `DUNE_BUILD_EXAMPLES=ON`. Executables go in `Examples` under the build directory, with a configuration subdirectory for multi-config generators. Windows shared builds use `Bin` alongside the DLLs.

## Core, settings and system information

| Target | Source | Try it |
| --- | --- | --- |
| DuneCoreEditing | [Editing](Core/Editing.cpp) | Replace a selection, undo, redo and select a complete emoji in a UTF-8 buffer without a window. |
| DuneCoreSimulation | [Simulation](Core/Simulation.cpp) | Compare one second at 125 and 50 fps. Both runs take 100 fixed steps and count four timer pulses. |
| DuneCoreSettings | [Settings](Core/Settings.cpp) | Run with the core preset to print a settings path. `--save` creates the directory, replaces the example file and reads it back. |
| DuneWindowSystemInfo | [SystemInfo](Window/SystemInfo.cpp) | Prints OS and Window backend information. With Renderer enabled, inspect the offscreen backend and fallback reason. Add `--window` for live capabilities and a presentation check. |
| DuneDataFormatsSettings | [Settings](DataFormats/Settings.cpp) | Use the formats preset. Edit three documents and convert CSV to TSV. Pass a new directory to save and reload the settings. |

See the [application guide](../Documentation/README.md#recipes) for build commands and expected results.

## Windows and input

| Target | Source | Try it |
| --- | --- | --- |
| DuneWindowBasicWindow | [BasicWindow](Window/BasicWindow.cpp) | Close the window to end a blocking loop. |
| DuneWindowAnimation | [Animation](Window/Animation.cpp) | Watch a marker move in the title bar on timed redraws. Space pauses or resumes. |
| DuneWindowFileBrowser | [FileBrowser](Window/FileBrowser.cpp) | O opens a file, M selects multiple files, S chooses a save path, D selects a directory. Only prints paths or cancellation. |
| DuneWindowDialogs | [Dialogs](Window/Dialogs.cpp) | Edit an unsaved note and try [12 native dialogs](#native-dialogs) with Window alone. |
| DuneInputShortcuts | [Shortcuts](Input/Shortcuts.cpp) | Compare logical keys with physical positions. F2 rebinds movement. Try Command+S or Ctrl+S. |
| DuneWindowDisplays | [Displays](Window/Displays.cpp) | List displays and modes. Use `--watch` for changes, F for fullscreen, Q to quit. Use `--exclusive WIDTH HEIGHT` only for an intentional mode switch. |
| DuneWindowMultipleWindows | [MultipleWindows](Window/MultipleWindows.cpp) | Compare cursors, icons and touch or pen events in two windows. Trackpad contacts on macOS are labeled `indirect contact`. Press R to reset an icon and F to focus the other window. C centers, P restores, A and U constrain or release resizing, T toggles parenting. |
| DuneInputTextInput | [TextInput](Input/TextInput.cpp) | Compare pre-edit updates, cancellation and committed text. Drop local files where supported. Ctrl or Command with C replaces the clipboard with sample text. V with the same modifier checks the byte count and match. |
| DuneInputPointerModes | [PointerModes](Input/PointerModes.cpp) | Press S to cycle cursor styles, R for relative input, C for confinement, D for decorations and O for opacity. Escape releases the pointer. Q exits. |
| DuneInputGamepad | [Gamepad](Input/Gamepad.cpp) | Connect a gamepad, move the left stick and press the lower face button. Add `--vibrate` for a short pulse on supported devices. |

### Desktop integration

Build these [Window-only](../Documentation/Modules/Window.md#desktop-integration) examples from the project root.

```sh
cmake --preset core
cmake --build --preset core --target DuneWindowCommands DuneWindowServices DuneWindowClipboard DuneWindowTray
Build/Presets/core/Examples/DuneWindowCommands
```

| Target | Source | Try it |
| --- | --- | --- |
| DuneWindowCommands | [Commands](Window/Commands.cpp) | Command+E or Ctrl+E edits one of two notes. Check Save with the keyboard, native bar and right click. F1 opens online help. Closing either window exits and discards unsaved changes. |
| DuneWindowServices | [Services](Window/Services.cpp) | Inspect the system palette and vary the accent. P requests permission, N submits a sample notification. Use the [app bundle path](../Documentation/Modules/Services.md#try-the-example) on macOS. |
| DuneWindowTray | [Tray](Window/Tray.cpp) | Hide with H on supported desktops, restore with the icon or its menu, then choose Quit. See [host requirements](../Documentation/Modules/Tray.md). |
| DuneWindowClipboard | [Clipboard](Window/Clipboard.cpp) | Use a disposable clipboard. C replaces it with an image, V inspects formats and reads image dimensions. See [native representations](../Documentation/Modules/Clipboard.md#backend-details). |

## Native dialogs

Run [Dialogs](Window/Dialogs.cpp) in a desktop session with all optional modules off.

```sh
cmake --preset core
cmake --build --preset core --target DuneWindowDialogs
Build/Presets/core/Examples/DuneWindowDialogs
```

The window starts with an unsaved note. Close it or press Escape, then choose Cancel. Press T to edit the note, accepting Unicode text or an empty line. Try Save and cancel the file picker. Press T again to check that your changes survived. The [close handler](Window/Document.hpp) also keeps the note open after a failed write. Discard exits without writing. Save with a confirmed destination **replaces the selected file** with the note in UTF-8.

| Key | Try it |
| --- | --- |
| I, W, E | Read the help, warning or example error, then press another key to check focus. |
| Y, C | Confirm resetting the preview color to blue, choose a new color, then reopen the picker and cancel. The next picker starts with the last accepted color. |
| B | Try Return for Retry (ID 42), Skip (7) or Escape for Cancel (99). Check the ID in the terminal. |
| K | Use a dummy password to check masking. Only the result status is printed. |
| G | Watch the simulated export switch from indeterminate to measured progress or cancel it early. |
| A, P | View the application credits or inspect the printer settings. No print job is sent. |

See [native support](../Documentation/Backends/Window.md#native-dialogs) if a service is unavailable. Errors appear in the terminal. If the close prompt itself fails, Shift+D explicitly discards the note and exits.

## Immediate-mode GUI

Start with [Replay](GUI/Replay.cpp) for an isolated click or [Settings](GUI/Settings.cpp) for a complete window loop. Settings links `Dune::GUI` and `Dune::Renderer` and calls [`renderer.DrawGUI(ui)`](../Documentation/Modules/GUI.md#drawing-an-overlay) after submitting the controls. [Dune Studio](GUI/Showcase.cpp) combines a [dockable workspace](GUI/Showcase/Studio.hpp) with a [material graph](GUI/Showcase/Graph.hpp). See the [GUI guide](../Documentation/Modules/GUI.md) for the application data and lifetime contracts.

```sh
cmake --preset gui
cmake --build --preset gui --target DuneGUIReplay
Build/Presets/gui/Examples/DuneGUIReplay
cmake --preset gui-renderer
cmake --build --preset gui-renderer --target DuneGUISettings DuneGUIShowcase
Build/Presets/gui-renderer/Examples/DuneGUISettings
Build/Presets/gui-renderer/Examples/DuneGUIShowcase --workspace Build/Studio.dune
```

![Dune Studio with a material library, four linked nodes and the selected node’s inspector](GUI/Showcase/Preview.png)

1. Search or expand **Library**. Drag a material to the canvas or select one and choose **Add material**. Change its name, pigment and sheen in **Inspector**. Expand **Transform** and drag the numeric coordinates. Try Undo and Redo.
2. Drag between compatible pins. Click a link to remove it. Select a group by dragging in empty space, then drag a selected node. Use the wheel to zoom, middle drag or Space and drag to pan, and **Fit graph** to center the nodes. Open the canvas context menu with a secondary click.
3. In **Controls**, use Tab and Shift+Tab, the arrows and Space or Enter. Try the switches, radio group, document title, masked password, numeric field, speed drag, strength slider and progress bar. Hover or focus the image button for its tooltip. Activate it to float a tools panel. Dismiss **Apply** with Escape. Expand the preferences, choose a preset or a color, and drag the divider next to the list.
4. Type mixed-direction text into **Notes** and use primary+Z to undo. In **Table**, sort and resize the columns of a 100,000-row model. The program submits only visible rows. **Theme** edits the appearance, radius, text size, spacing, contrast and motion. **Metrics** reports the previous frame’s layout, drawing and focus.
5. Drag tabs onto other titles, edges or their own page to reorder, split or float. Drag floating titles to redock. If all panels float, drop one at the center or top edge to rebuild the dock. Choose **Workspace → Save layout** or close and reopen with the same path. Only panel placement is saved. Use **Reset panels** or launch with `--reset` to ignore a previous layout.

Open **Controls → Buttons** or launch `DuneGUIShowcase --buttons`. Pick one of the six [button styles](../Documentation/Modules/GUI.md#buttons) and change its size. Toggle **Show label** and **Disable preview** to inspect the help icon. Use **Previous**, **Reset** and **Next** to browse materials. The main split button adds the current material. Its arrow opens a menu to add another. Escape dismisses the menu.

![Studio button styles, size selector, icon preview and split material action](GUI/Showcase/Buttons.png)

A fresh workspace gives **Library** 20% of the width. Saved split positions take precedence. In **Controls**, use the arrow keys to move through the material tabs and list. Compare their highlights with text selected in the document title. Use **Theme** to check the same controls with larger text or high contrast.

At narrow window sizes, **Mode**, **Details** and **Stats** are the compact labels for **Appearance**, **Inspector** and **Metrics**. The interactive showcase saves its layout under the application state directory for `DuneStudio` unless you specify `--workspace FILE`. One-frame and offscreen runs save layout only with an explicit path. Use `--once` for a single window frame, `--software` for the CPU presenter, or `--metal`, `--direct2d` or `--vulkan` for an available hardware backend. The default live backend is Auto. To capture a settled gallery without a window, run `Build/Presets/gui-renderer/Examples/DuneGUIShowcase --gallery --dark --offscreen Build/Controls.qoi`. A `.png` path requests PNG export when available. The workspace preview uses Software with `--offscreen`. Add `--buttons --dark` to capture the button gallery. [Renderer text support](../Documentation/Guides/Build.md#automatic-backend-selection) is needed for drawn text.

## Renderer

CustomFrame and Editor require a [text engine](../Documentation/Backends/Renderer.md). Pass `--once` to either to draw one frame and exit.

| Target | Source | Try it |
| --- | --- | --- |
| DuneRendererCustomFrame | [CustomFrame](Renderer/CustomFrame.cpp) | Drag the title bar, resize from an edge or corner, click the center for the next cursor and use the red button or Escape to exit. |
| DuneRendererEditor | [Editor](Renderer/Editor.cpp) | Select with the pointer or Shift+arrows, type, paste and undo. IME previews appear below the caret. Undo or widen the window if the layout limit is exceeded. |
| DuneRendererWindow | [Window](Renderer/Window.cpp) | Use `--list-backends` to check offscreen support, then `--auto` to open a window and print the selected backend. Move the light with the mouse. Click to toggle antialiasing. |
| DuneRendererShowcase | [The Crossing](Renderer/Showcase.cpp) | Explore a [layered, animated landscape](#the-crossing) or save a headless frame. |
| DuneRendererPhoto | [Photo](Renderer/Photo.cpp) | Run without arguments to make a 160 × 160 thumbnail of a generated chart and print histogram counts. Pass `input-image Build/Thumb.qoi` to [process a photo](../Documentation/Modules/Renderer.md#cpu-image-processing) without a window or camera. |
| DuneRendererCameraDevices | [CameraDevices](Renderer/CameraDevices.cpp) | List camera IDs or use `--watch` to [monitor changes](../Documentation/Modules/Devices.md#watch-a-device-list) every two seconds. Ctrl+C stops the inspector. Adding `--modes` can open cameras and request permission. |
| DuneRendererWebcam | [Webcam](Renderer/Webcam.cpp) · [Drawing loop](Renderer/Webcam.hpp) | **Opens the default camera** on launch. Press F to change filters or Escape to exit. |
| DuneRendererCamera | [Camera](Renderer/Camera.cpp) | Use `--list` for video inputs. [Other options](#fonts-and-webcams) access the camera to inspect modes, configure a preview, adjust controls or export a frame. |
| DuneRendererFont | [Font](Renderer/Font.cpp) | List and select installed fonts, measure text or load a private font file. [Options below](#fonts-and-webcams). |
| DuneRendererBlendModes | [BlendModes](Renderer/BlendModes.cpp) | Click to cycle through 13 modes over a checkerboard. Use `--once` to render each once and exit. Add `--metal` on a supported Mac. |
| DuneRendererEffects | [Effects](Renderer/Effects.cpp) | Offscreen eclipse with blur, mask, instances, pixel scaling and a multi-contour fill. Add `--metal` for native coverage and a shader. Optional final QOI filename. |
| DuneRendererTextureSampling | [TextureSampling](Renderer/TextureSampling.cpp) | Compare clamp, mirror and repeat across three filters. Pass `sheet.qoi` to save or `--metal sheet.qoi` to use Metal. |

Window, Showcase, BlendModes, Effects and TextureSampling accept `--auto` as the first argument to try Metal on macOS, Direct2D on Windows or Vulkan on Linux, with software fallback during initialization. Request a specific backend with `--software`, `--metal`, `--direct2d` or `--vulkan` to require it. See the [backend matrix](../Documentation/Backends/Renderer.md). Camera and Font use native services independently of the drawing backend.

`DuneRendererWindow --list-backends` calls `Renderer::AvailableBackends()` and exits without opening a window. A GPU that passes this check may still lack presentation support for a particular window.

### Fonts and webcams

* **Webcam** — The [live preview](../Documentation/Modules/Camera.md#show-live-video) fits video to the window without stretching or cropping. Press F to cycle through mirror, grayscale, contrast, sharpen and the original frame. The preview uses Metal on macOS and software elsewhere. Add `--once` to present a single frame and exit. Both modes can request camera permission. Neither writes a file.
* **Camera** — `--list` prints device names and IDs. Append a quoted ID to any command below to select that camera. These commands can request **camera access**.
  * Use `--preview` for a live window or `--save Build/Frame.qoi` for one image. See [camera setup](../Documentation/Modules/Camera.md#platform-setup-and-limits) and [image formats](../Documentation/Backends/Renderer.md#codecs-and-text) for PNG and WebP support.
  * Use `--modes` to probe [capture modes](../Documentation/Modules/Camera.md#choose-a-mode). Run `--configure 1280 720 30` to compare the requested and negotiated settings in a preview. Use `--exact 1280 720 30` to require a match.
  * Use `--controls` to inspect [camera controls](../Documentation/Modules/Camera.md#camera-controls). Type `q` to exit unchanged or enter a control number and value. The example tries to restore the previous value. A disconnect or error can leave the setting changed.
* **Font** — `--list` reports family and style names. Pass `--system "Family" "Style" Build/Label.qoi` using an installed pair. On macOS and Windows `--pick Build/Label.qoi` opens a dialog. For private font files, pass a path and optional zero-based face number. For a variable font, append a coordinate and output file, for example `0 wght=600 Build/Label.qoi`.

Use an existing output directory. Saving replaces any file at the chosen path.

## Audio, math and animation

| Target | Source | Try it |
| --- | --- | --- |
| DuneAudioStreamPlayback | [StreamPlayback](Audio/StreamPlayback.cpp) | Pass a local file for background playback through a mixer at 48 kHz. Uses windowed sinc and retries a lost output. |
| DuneAudioOfflineMix | [OfflineMix](Audio/OfflineMix.cpp) | Process samples in memory without an output device. |
| DuneAudioExport | [Export](Audio/Export.cpp) | Pass `Build/Echo.wav` to [save and reopen](../Documentation/Modules/AudioWriter.md) a one-second stereo delay offline. The file is replaced. See [other encoders](../Documentation/Modules/AudioWriter.md#other-encoders) for `.flac`, `.ogg` and `.opus` support. |
| DuneAudioDevices | [Devices](Audio/Devices.cpp) | List inputs, outputs and formats without recording. Use `--watch` to [monitor changes](../Documentation/Modules/Audio.md#device-discovery-and-hotplug) once per second. Ctrl+C stops the inspector. |
| DuneAudioRecorder | [Recorder](Audio/Recorder.cpp) | Run without arguments for usage. `--record Build/Take.wav` **opens the microphone** and replaces the file with [five seconds of mono 24-bit WAVE](../Documentation/Modules/AudioWriter.md#record-five-seconds). Append a quoted input ID to choose a device. |
| DuneMathProjection | [Projection](Math/Projection.cpp) | Project a point, unproject a picking ray and find its first intersection with a box. |
| DuneAnimationKeyframes | [Keyframes](Animation/Keyframes.cpp) | Sample a timed track. |

Keyframes uses Core alone. The other programs in this group use the Audio or Math preset.

## Synchronize audio and video

[DuneMediaSync](Media/Sync.cpp) links Audio and Renderer. Its default run [matches simulated video timestamps to audio samples](../Documentation/Modules/Devices.md#match-a-video-frame-to-audio) without opening devices.

```sh
cmake --preset all
cmake --build --preset all --target DuneMediaSync
Build/Presets/all/Examples/DuneMediaSync
```

The first video frame lands 96 samples into the audio block that starts at frame 480. Add `--live` only for a five-second measurement with **both the camera and microphone**. The program reports matches, timing and losses without saving the captured media.

## Native graphics

| Target | Source | Try it |
| --- | --- | --- |
| DuneInteroperabilityMetal | [Metal](Interoperability/Metal.mm) | macOS only. Native animated clear color. Pass `--once` for one checked frame. |
| DuneInteroperabilityDirect3D | [Direct3D](Interoperability/Graphics/Direct3D.cpp) | Windows hardware D3D11 and DXGI clear. Add `--once`. |
| DuneInteroperabilityOpenGL | [OpenGL](Interoperability/Graphics/OpenGL.cpp) | Native OpenGL clear on WGL, AppKit or Linux EGL. Add `--once`. |
| DuneInteroperabilityVulkan | [Vulkan](Interoperability/Graphics/Vulkan.cpp) | Window-only surface, swapchain and clear with the Vulkan SDK. Add `--once`. |

These examples link only Window and the corresponding [platform SDKs](../Documentation/Guides/Interop.md). The available targets depend on the host and installed development files.

## The Crossing

[![The Crossing, rendered with Dune software](Renderer/Showcase/Preview.png)](Renderer/Showcase.cpp)

Build `DuneRendererShowcase` in a renderer-enabled tree. This example uses the public Renderer, Window and Core interfaces. It has no external assets, font requirement or Math dependency. The included preview is a software capture. The program generates its artwork at startup.

```sh
cmake --preset renderer -DCMAKE_BUILD_TYPE=Release
cmake --build --preset renderer --target DuneRendererShowcase
Build/Presets/renderer/Examples/DuneRendererShowcase
Build/Presets/renderer/Examples/DuneRendererShowcase --save Build/Crossing.qoi
```

| Control | Effect |
| --- | --- |
| Mouse and scroll wheel | Shift the foreground and zoom toward the pointer, from 1× to 2.5×. |
| 1 | Show the sky, planet, clouds, mountains and river as a single cached layer. |
| 2 | Add the moving airship, engine wake, shooting stars and water glints. |
| 3 | Show the full composition with foreground parallax and drifting embers. |
| Click or Space | Pause or resume time. The camera stays interactive. |
| R and Escape | R restores the initial view. Escape exits. |

The window title reports frame rate and final draw count. Each resize fits a 16∶9 camera inside the available framebuffer. [Artwork.hpp](Renderer/Showcase/Artwork.hpp) builds textures once. [Scene.hpp](Renderer/Showcase/Scene.hpp) draws each frame and handles controls. [Showcase.cpp](Renderer/Showcase.cpp) owns the render loop, backend choice and export. See the [rendering walkthrough](../Documentation/Modules/Renderer.md#the-crossing) for the individual passes.

Use `--once` to present one frame and exit. Interactive runs default to Metal on macOS and software elsewhere. `--save file.qoi` creates a 1280 × 720 frame without opening a window. `--save file.png` works with an available PNG writer. A capture defaults to software. Both modes accept the [renderer options](#renderer), including `--auto`. Use an existing output directory and choose a disposable path because saving replaces an existing file. Software builds with optimizations disabled can take several seconds to generate the initial textures.

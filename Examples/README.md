# Dune applications

Build the five applications from the project root using the [all preset](../Documentation/Guides/Build.md). Start with The Crossing. It generates its own artwork and needs no camera, microphone or fonts.

```sh
cmake --preset all
cmake --build --preset all --target DuneExamples
Build/Presets/all/Examples/DuneRendererShowcase
```

| Application | Executable | Smallest preset | What to try |
| --- | --- | --- | --- |
| [The Crossing](#the-crossing) | `DuneRendererShowcase` | `renderer` | Fly through a layered landscape and export a frame. |
| [Dune Studio](#immediate-mode-gui) | `DuneGUIShowcase` | `gui-renderer` | Build a material graph and arrange a dockable workspace. |
| [Editor](#editor) | `DuneRendererEditor` | `renderer` | Edit multilingual text, undo changes and save a note. |
| [Recorder](#recorder) | `DuneAudioRecorder` | `all` | Record a short voice memo, watch its peaks and save a WAVE file. |
| [Webcam](#webcam) | `DuneRendererWebcam` | `renderer` | Preview a live camera, switch filters or capture a still. |

Run the named executable from `Build/Presets/<preset>/Examples/`. Add `.exe` on Windows. Windows shared builds use `Bin` alongside the DLLs. Multi-config builds add a configuration directory. For direct CMake builds enable `DUNE_BUILD_EXAMPLES` and Renderer. Studio also needs GUI and Recorder needs GUI and Audio. Without Renderer, `DuneExamples` has no applications to build.

All five accept `--once` to present one frame and exit. **Webcam opens the camera even with this flag.** Editor, Studio and Recorder use [text rendering](../Documentation/Backends/Renderer.md#codecs-and-text).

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

Use `--once` to present one frame and exit. Interactive runs default to Metal on macOS and software elsewhere. `--save file.qoi` creates a 1280 × 720 frame without opening a window. `--save file.png` works with an available PNG writer. A capture defaults to software. Both modes accept `--auto`, `--software`, `--metal`, `--direct2d` or `--vulkan`. Use an existing output directory and choose a disposable path because saving replaces an existing file. Software builds with optimizations disabled can take several seconds to generate the initial textures.

## Immediate-mode GUI

[Dune Studio](GUI/Showcase.cpp) combines a [dockable workspace](GUI/Showcase/Studio.hpp) with a [material graph](GUI/Showcase/Graph.hpp). See the [GUI guide](../Documentation/Modules/GUI.md) for the application data and lifetime contracts.

```sh
Build/Presets/all/Examples/DuneGUIShowcase --workspace Build/Studio.dune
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

At narrow window sizes, **Mode**, **Details** and **Stats** are the compact labels for **Appearance**, **Inspector** and **Metrics**. The interactive showcase saves its layout under the application state directory for `DuneStudio` unless you specify `--workspace FILE`. One-frame and offscreen runs save layout only with an explicit path. Use `--once` for a single window frame, `--software` for the CPU presenter, or `--metal`, `--direct2d` or `--vulkan` for an available hardware backend. The default live backend is Auto. To capture a settled gallery without a window, run `Build/Presets/all/Examples/DuneGUIShowcase --gallery --dark --offscreen Build/Controls.qoi`. A `.png` path requests PNG export when available. The workspace preview uses Software with `--offscreen`. Add `--buttons --dark` to capture the button gallery. [Renderer text support](../Documentation/Guides/Build.md#automatic-backend-selection) is needed for drawn text.

## Editor

[Editor](Renderer/Editor.cpp) combines [UTF-8 editing](../Documentation/Modules/TextBuffer.md), [text layout](../Documentation/Modules/Renderer.md#editing-geometry) and [native dialogs](../Documentation/Modules/Window.md#closing-an-edited-document). Drag across lines or hold Shift while navigating. Type to replace, paste, undo or compose text. The caret scrolls into view. Undo or widen the window if the layout limit is exceeded.

Use Command+S on macOS or Ctrl+S elsewhere to choose a destination. Saving replaces that file with UTF-8 text. Close after editing to try Save, Discard or Cancel. Cancelling either dialog or failing to write keeps the note open. If the close prompt is unavailable, Shift+Escape explicitly discards the note and exits.

## Recorder

[Recorder](Audio/Recorder.cpp) starts with the microphone off. Choose **Record 5 seconds** to request [microphone access](../Documentation/Modules/Audio.md#audio-input). Watch the waveform fill from left to right. Each division spans one second. Red peaks reach full scale. Press **Stop** to finish early.

**Save WAVE** writes the take as mono 24-bit PCM to the selected destination, replacing an existing file. **New take** starts over. Save before recording again or closing the window. The [take](Audio/Take.hpp) stays in memory, so you can save another copy. A capture gap can shorten the recorded time relative to elapsed time.

## Webcam

[Webcam](Renderer/Webcam.cpp) opens the default camera on launch. Allow access if prompted. Press F to cycle through mirror, grayscale, contrast, sharpen and the original picture. Resize the window to see the [preview](Renderer/Webcam.hpp) preserve the aspect ratio. Escape or close stops capture. Previewing saves nothing.

* Use `--list` to list inputs without starting video. Use `--preview "device-id"` to select one or `--save Build/Frame.qoi` to replace a file with one unfiltered frame.
* See [camera modes](../Documentation/Modules/Camera.md#choose-a-mode) for `--modes`, `--configure` and `--exact`. The [control inspector](../Documentation/Modules/Camera.md#camera-controls) can change device settings. Restoration can fail if the camera disconnects.

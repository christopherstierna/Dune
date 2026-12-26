# Build an app with Dune 1.6.0

[First frame](#draw-your-first-frame) · [Recipes](#recipes) · [API by name](Reference/README.md) · [Examples](../Examples/README.md) · [Platform support](Development/Roadmap.md#native-evidence)

Use the [build guide](Guides/Build.md) to check SDKs and choose which modules to include. For a window with no drawing dependencies, start with the [first window](../README.md#run-your-first-window). For a blank project with a visible result, follow the steps below.

## Draw your first frame

Create an empty project directory. Put a clean Dune checkout in `external/Dune` beneath it. Use a C++23 compiler, CMake 3.25 or newer and Ninja. On macOS use the native SDK. On Windows and Linux first [provide the stb headers](Guides/Build.md#automatic-backend-selection). A window also needs a desktop session.

### Configure the project

Save this as `CMakeLists.txt` at the project root. Renderer brings in Window and Core. Dune leaves package installation to you.

```cmake
cmake_minimum_required(VERSION 3.25)
project(FirstFrame LANGUAGES CXX)
set(DUNE_RENDERER ON)
add_subdirectory(external/Dune)
add_executable(FirstFrame Main.cpp)
target_link_libraries(FirstFrame PRIVATE Dune::Renderer)
```

With a prebuilt package, replace the `set` and `add_subdirectory` lines with `find_package(Dune 1.6 CONFIG REQUIRED COMPONENTS Renderer)`. See [installation and linking](Guides/Build.md#application-integration).

### Open a window and draw

Save this as `Main.cpp` beside `CMakeLists.txt`. The circle changes color when you click. Escape and the window's close control both quit.

```cpp
#include <exception>
#include <iostream>
#include <string_view>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

int main(int argc, char **argv) try {
  using namespace dune;
  Window window{ "Click the circle", 480, 320 };
  Renderer canvas{ window };
  bool bright = true;
  do {
    const auto pixels = window.FramebufferSize();
    if (pixels.x && pixels.y) {
      canvas.BeginFrame();
      canvas.Clear({ 24, 32, 48 });
      canvas.FillCircle({ pixels.x * .5f, pixels.y * .5f }, 72 * window.ContentScale(),
                        bright ? Color::White : Color::Blue);
      if (auto result = canvas.EndFrame(); !result) {
        std::cerr << result.error().Message() << '\n';
        return 1;
      }
    }
    if (argc == 2 && std::string_view{ argv[1] } == "--once") {
      break;
    }
    const auto event = WaitEvent();
    if (!event || event.IsType<EventWindowCloseRequest>() || event.IsType<EventQuit>()) {
      break;
    }
    if (auto key = event.GetIf<EventKey>(); key && key->pressed && key->key == Key::Escape) {
      break;
    }
    if (auto button = event.GetIf<EventMouseButton>(); button && button->pressed) {
      bright = !bright;
    }
  } while (true);
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
```

### Run it

```sh
cmake -S . -B Build -G Ninja
cmake --build Build --target FirstFrame
Build/FirstFrame
```

On Windows run `Build\FirstFrame.exe`. Use `--once` to present the first frame and exit. Expect a white circle on a dark background. If configuration cannot find stb, set `STB_INCLUDE_DIR` to the directory containing `stb_image.h`. On a headless host use the [offscreen example](Modules/Renderer.md#a-first-frame).

1. Create [Window](Reference/Window/Window.md#window) first so the [Renderer](Reference/Renderer/Renderer.md#renderer) is destroyed before the window. Keep both on the main thread.
2. Start the frame, clear the previous pixels, draw and check `EndFrame()`. Coordinates here use framebuffer pixels. The scale converts a logical radius to pixels. A minimized window can have a zero-sized drawable.
3. [WaitEvent](Reference/Window/Event.md#waitevent) sleeps between updates. The next iteration repaints on exposure and resize. For many windows, route by `event.Window()`. A close request lets the application decide when to release the window.
4. For continuous motion, drain [PollEvent](Reference/Window/Event.md#pollevent) before drawing, as in [The Crossing](../Examples/Renderer/Showcase.cpp). For paced animation, use [WaitEventUntil](Reference/Window/Event.md#waiteventuntil) with a steady deadline. A worker can [wake the main thread](Modules/EventLoop.md#wait-for-input-or-a-deadline).

## Recipes

Build [two document windows with shared commands](Modules/Commands.md), [watch appearance and send notifications](Modules/Services.md), [restore a window from the tray](Modules/Tray.md) or [paste an image](Modules/Clipboard.md). The [desktop examples](../Examples/README.md#desktop-integration) use only Core and Window.

Run these from the **Dune checkout**. Each row links to a complete program. Choose its preset and executable in the three commands below. The `all` preset also builds every recipe when all [prerequisites](Guides/Build.md#prerequisites) are available.

```sh
cmake --preset formats
cmake --build --preset formats --target DuneDataFormatsSettings
Build/Presets/formats/Examples/DuneDataFormatsSettings
```

| Task and guide | Header and target | Preset and runnable program | Expected result and troubleshooting |
| --- | --- | --- | --- |
| [Replace a selection](Modules/TextBuffer.md) | `<Dune/Core/TextBuffer.hpp>` · `Dune::Core` | `core` · [DuneCoreEditing](../Examples/Core/Editing.cpp) | Undo restores the selection. Moving left selects one complete emoji. Use UTF-8 byte offsets. |
| [Replay a form without a window](Modules/GUI.md#frame-loop) | `<Dune/GUI.hpp>` · `Dune::GUI` | `gui` · [DuneGUIReplay](../Examples/GUI/Replay.cpp) | A click toggles the grid once and consumes both pointer transitions. |
| [Draw a settings panel](Modules/GUI.md#drawing-an-overlay) | `<Dune/GUI.hpp>` and `<Dune/Renderer.hpp>` · `Dune::GUI` and `Dune::Renderer` | `gui-renderer` · [DuneGUISettings](../Examples/GUI/Settings.cpp) | Tab to Zoom, adjust it with the arrow keys and activate Reset zoom. |
| [Build a dockable editor](Modules/GUI.md#docking-and-persistence) | `<Dune/GUI.hpp>` and `<Dune/Renderer.hpp>` · `Dune::GUI` and `Dune::Renderer` | `gui-renderer` · [DuneGUIShowcase](../Examples/GUI/Showcase.cpp) | Drag a material onto the graph, edit it and restore a saved panel layout. |
| [Simulate fixed steps](Modules/Core.md#fixed-step-simulation) | `<Dune/Core/Time.hpp>` · `Dune::Core` | `core` · [DuneCoreSimulation](../Examples/Core/Simulation.cpp) | Both runs reach position 100 with four pulses. Check the clamp and step budget when replaying stalls. |
| [Change cursor styles](Modules/Window.md#icons-and-cursors) | `<Dune/Window.hpp>` · `Dune::Window` | `core` · [DuneInputPointerModes](../Examples/Input/PointerModes.cpp) | Press S for each style and C for confinement. Availability depends on the desktop and theme. |
| [Design a custom frame](Modules/Window.md#custom-window-hit-testing) | `<Dune/Window.hpp>` and `<Dune/Renderer.hpp>` · `Dune::Renderer` | `renderer` · [DuneRendererCustomFrame](../Examples/Renderer/CustomFrame.cpp) | Drag the bar or resize from any corner. Without hit testing the example requests native decorations. |
| [Edit text across lines](Modules/Window.md#editing-text) | `<Dune/Window.hpp>` and `<Dune/Renderer.hpp>` · `Dune::Renderer` | `renderer` · [DuneRendererEditor](../Examples/Renderer/Editor.cpp) | Drag a selection, replace it and undo. Editor and CustomFrame require a [text engine](Backends/Renderer.md). |
| [Locate settings](Modules/Core.md#find-a-settings-directory) | `<Dune/Core.hpp>` · `Dune::Core` | `core` · [DuneCoreSettings](../Examples/Core/Settings.cpp) | Prints a path without creating it. Use `--save` only to create an example file. Check directory access on failure. |
| [Sample a timeline](Modules/Values.md) | `<Dune/Core/Animation.hpp>` · `Dune::Core` | `core` · [DuneAnimationKeyframes](../Examples/Animation/Keyframes.cpp) | Nine positions, returning to the start. Use strictly increasing key times. |
| [Bind a shortcut](Modules/EventLoop.md#bind-an-action) | `<Dune/Window.hpp>` · `Dune::Window` | `core` · [DuneInputShortcuts](../Examples/Input/Shortcuts.cpp) | Press F2 then a key to bind its position. Unknown means the mapping is unavailable. Use committed text for typing. |
| [Close an edited document](Modules/Window.md#closing-an-edited-document) | `<Dune/Window.hpp>` · `Dune::Window` | `core` · [DuneWindowDialogs](../Examples/Window/Dialogs.cpp) | Press Escape and cancel Save As. Press T to keep editing. Linux prompts need [GTK](Guides/Build.md#automatic-backend-selection). |
| [Pick a file](Modules/Window.md#choose-files-and-directories) | `<Dune/Window.hpp>` · `Dune::Window` | `core` · [DuneWindowFileBrowser](../Examples/Window/FileBrowser.cpp) | Press O and select or cancel. Linux needs a session portal and a build with GIO. |
| [Edit settings and convert CSV](Modules/DataFormats.md) | `<Dune/DataFormats.hpp>` · `Dune::DataFormats` | `formats` · [DuneDataFormatsSettings](../Examples/DataFormats/Settings.cpp) | Prints `Primary+S` and preserves `00123`. Check codec availability if output is missing. |
| [Pick a 3D box](Modules/Math.md) | `<Dune/Math.hpp>` · `Dune::Math` | `math` · [DuneMathProjection](../Examples/Math/Projection.cpp) | Prints the point where the ray enters the box. Keep depth conventions consistent when unprojecting. |
| [Draw a light](Modules/Renderer.md) | `<Dune/Renderer.hpp>` and `<Dune/Window.hpp>` · `Dune::Renderer` | `renderer` · [DuneRendererWindow](../Examples/Renderer/Window.cpp) | Move the pointer to move the light. Use `--list-backends` for an offscreen probe if the window fails. |
| [Mix an impulse](Modules/Audio.md) | `<Dune/Audio.hpp>` · `Dune::Audio` | `audio` · [DuneAudioOfflineMix](../Examples/Audio/OfflineMix.cpp) | Compares printed peaks for two rooms. This runs silently. Missing miniaudio on Windows or Linux is a build dependency. |

### Multimedia recipes

Append the options in the last column to the executable. Use disposable output paths because saving replaces files. Before live capture, check [microphone permissions](Modules/Audio.md#audio-input) and [camera setup](Modules/Camera.md#platform-setup-and-limits).

| Task and guide | Header and target | Preset and runnable program | Expected result and troubleshooting |
| --- | --- | --- | --- |
| [Process a photo](Modules/Renderer.md#cpu-image-processing) | `<Dune/Renderer/Image.hpp>` · `Dune::Renderer` | `renderer` · [DuneRendererPhoto](../Examples/Renderer/Photo.cpp) | A generated chart produces a 160 × 160 thumbnail and histogram counts without a window. Pass `input-image Build/Thumb.qoi` for file output. |
| [Export a mix](Modules/AudioWriter.md) | `<Dune/Audio/Writer.hpp>` · `Dune::Audio` | `audio` · [DuneAudioExport](../Examples/Audio/Export.cpp) | Pass `Build/Echo.wav` to save and reopen 48,000 frames at 48 kHz offline. Check [codec support](Modules/AudioWriter.md#other-encoders) for other formats. |
| [Inspect audio devices](Modules/Audio.md#device-discovery-and-hotplug) | `<Dune/Audio/Output.hpp>` · `Dune::Audio` | `audio` · [DuneAudioDevices](../Examples/Audio/Devices.cpp) | Lists device IDs, defaults and reported formats without recording. Use `--watch` to follow changes. |
| [Inspect cameras](Modules/Devices.md#watch-a-device-list) | `<Dune/Renderer/Devices.hpp>` · `Dune::Renderer` | `renderer` · [DuneRendererCameraDevices](../Examples/Renderer/CameraDevices.cpp) | Lists camera IDs. Use `--watch` for changes. Adding `--modes` can open cameras and request permission. |
| [Record a clip](Modules/AudioWriter.md#record-five-seconds) | `<Dune/Audio/Input.hpp>` and `<Dune/Audio/Writer.hpp>` · `Dune::Audio` | `audio` · [DuneAudioRecorder](../Examples/Audio/Recorder.cpp) | `--record Build/Take.wav` **opens the microphone** for five seconds of mono WAVE. Check the reported gaps and dropped frames. |
| [Choose a capture mode](Modules/Camera.md#choose-a-mode) | `<Dune/Renderer/Camera.hpp>` · `Dune::Renderer` | `renderer` · [DuneRendererCamera](../Examples/Renderer/Camera.cpp) | `--configure 1280 720 30` **opens the camera** and prints negotiated settings. If `--exact 1280 720 30` fails, probe the camera with `--modes`. |
| [Adjust camera controls](Modules/Camera.md#camera-controls) | `<Dune/Renderer/Camera.hpp>` · `Dune::Renderer` | `renderer` · [DuneRendererCamera](../Examples/Renderer/Camera.cpp) | `--controls` **opens the camera**. Type `q` to leave settings unchanged. A test write can persist if restoration fails. |
| [Filter live video](Modules/Camera.md#show-live-video) | `<Dune/Renderer.hpp>` and `<Dune/Window.hpp>` · `Dune::Renderer` | `renderer` · [DuneRendererWebcam](../Examples/Renderer/Webcam.cpp) | **Opens the camera on launch.** Press F to cycle through filters or Escape to exit. |
| [Match video to audio](Modules/Devices.md#match-a-video-frame-to-audio) | `<Dune/Audio/Input.hpp>` and `<Dune/Renderer/Camera.hpp>` · `Dune::Audio` and `Dune::Renderer` | `all` · [DuneMediaSync](../Examples/Media/Sync.cpp) | Simulated timestamps give a first offset of 96 samples. `--live` **opens the camera and microphone** for five seconds and reports timing and losses. |

For a specific type, method or enumerator, open the [name index](Reference/README.md). Each topic links to its declaring header and example. See [native graphics](Guides/Interop.md) for integrating another graphics API and [verification](Development/Verification.md) for test and hardware requirements.

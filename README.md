# Dune

**Dune 1.6.0** is a C++23 application framework for native desktop apps. Open windows, handle input and run your own event loop. Add an immediate-mode GUI, 2D drawing, image processing, camera capture, text, audio recording and playback, data formats or extended math as needed.

[Developer guide](Documentation/README.md) · [API by name](Documentation/Reference/README.md) · [Build and link](Documentation/Guides/Build.md) · [Examples](Examples/README.md) · [Module guides](#choose-a-module) · [Platform status](Documentation/Development/Roadmap.md#native-evidence) · [Changelog](Documentation/Development/CHANGELOG.md)

[![The Crossing, an interactive scene drawn with Dune](Examples/Renderer/Showcase/Preview.png)](Examples/README.md#the-crossing)

[The Crossing](Examples/Renderer/Showcase.cpp) draws this landscape from code. [Build and run the showcase](Examples/README.md#the-crossing) or save a frame without a display.

## Run an application

Use CMake 3.25+, Ninja and a C++23 compiler with `std::expected`. Check the [platform prerequisites](Documentation/Guides/Build.md#prerequisites) first. On Windows and Linux this preset needs stb. Dune never installs dependencies during configuration.

```sh
cmake --preset renderer
cmake --build --preset renderer --target DuneExamples
Build/Presets/renderer/Examples/DuneRendererShowcase
```

On Windows run `.\Build\Presets\renderer\Examples\DuneRendererShowcase.exe`. Move the pointer, scroll to zoom, press 1–3 to change layers or click to pause. Escape exits.

The same preset builds [Editor](Examples/README.md#editor) for writing and saving notes and [Webcam](Examples/README.md#webcam) for live video filters. Webcam opens the camera on launch. For all **five applications**, including [Dune Studio](Examples/README.md#immediate-mode-gui) and [Recorder](Examples/README.md#recorder), use the [all preset](Examples/README.md).

## Use Dune in your project

Put the Dune checkout under `external/Dune`. Save this as `CMakeLists.txt` alongside your `Main.cpp`.

```cmake
cmake_minimum_required(VERSION 3.25)
project(Hello LANGUAGES CXX)

add_subdirectory(external/Dune)
add_executable(Hello Main.cpp)
target_link_libraries(Hello PRIVATE Dune::Window)
```

Already installed Dune? Replace `add_subdirectory` with `find_package(Dune 1 CONFIG REQUIRED COMPONENTS Window)`. The [build guide](Documentation/Guides/Build.md#application-integration) covers installation, shared libraries, package paths and FetchContent.

### Main.cpp

```cpp
#include <exception>
#include <iostream>

#include <Dune/Dune.hpp>

int main() try {
  dune::Window window{ "Hello, Dune", 800, 500 };
  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
      break;
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
```

```sh
cmake -S . -B Build -G Ninja
cmake --build Build
Build/Hello
```

Keep windows and event handling on the main thread. `WaitEvent()` sleeps until there is work. For a continuously updating app, drain `PollEvent()` each frame. See [event loops and portable shortcuts](Documentation/Modules/EventLoop.md) and [draw your first frame](Documentation/README.md#draw-your-first-frame).

## Choose a module

Core and Window are always built. The five optional modules default to off. Enable them when configuring Dune and link their targets. For example, add `-DDUNE_RENDERER=ON` to the configure command and link `Dune::Renderer` to get drawing, images, fonts, camera capture and Window.

| Target | Configure | Header and guides |
| --- | --- | --- |
| `Dune::Core` | Always | [Core.hpp](Include/Dune/Core.hpp) · [Timing and errors](Documentation/Modules/Core.md) · [Text editing](Documentation/Modules/TextBuffer.md) · [Values and animation](Documentation/Modules/Values.md) |
| `Dune::Window` | Always | [Window.hpp](Include/Dune/Window.hpp) · [Windows and input](Documentation/Modules/Window.md) · [Desktop integration](Documentation/Modules/Window.md#desktop-integration) · [Native dialogs](Documentation/Modules/Window.md#native-dialogs) · [Custom frames](Documentation/Modules/Window.md#custom-window-hit-testing) · [Native graphics](Documentation/Guides/Interop.md) |
| `Dune::DataFormats` | `DUNE_DATA_FORMATS` | [DataFormats.hpp](Include/Dune/DataFormats.hpp) · [JSON, YAML, TOML, CSV and TSV](Documentation/Modules/DataFormats.md) |
| `Dune::Renderer` | `DUNE_RENDERER` | [Renderer.hpp](Include/Dune/Renderer.hpp) · [2D drawing](Documentation/Modules/Renderer.md) · [Image processing](Documentation/Modules/Renderer.md#cpu-image-processing) · [Webcams](Documentation/Modules/Camera.md) · [Fonts](Documentation/Modules/Renderer.md#system-fonts-and-font-picking) |
| `Dune::GUI` | `DUNE_GUI` | [GUI.hpp](Include/Dune/GUI.hpp) · [Controls and layout](Documentation/Modules/GUI.md) · [Docking](Documentation/Modules/GUI.md#docking-and-persistence) · [Node editor](Documentation/Modules/GUI.md#node-editor) |
| `Dune::Audio` | `DUNE_AUDIO` | [Audio.hpp](Include/Dune/Audio.hpp) · [Playback, mixing and streaming](Documentation/Modules/Audio.md) · [Microphones](Documentation/Modules/Audio.md#audio-input) · [Export](Documentation/Modules/AudioWriter.md) |
| `Dune::Math` | `DUNE_MATH` | [Math.hpp](Include/Dune/Math.hpp) · [Matrices, rotations and geometry](Documentation/Modules/Math.md) |

On Windows and Linux supply **stb** for Renderer and **miniaudio** for Audio. Linux text and font discovery use the optional Pango stack. macOS uses native frameworks. See [package requirements](Documentation/Guides/Build.md#automatic-backend-selection) and [renderer capabilities](Documentation/Backends/Renderer.md).

Rendering defaults to Software. Use `dune::Renderer canvas{ window, dune::RendererBackend::Auto };` to try the platform GPU with software fallback. See [choosing a backend](Documentation/Modules/Renderer.md#choosing-a-backend) for runtime discovery and explicit selection.

## Explore Dune Studio

[![Dune Studio with a material graph and docked panels](Examples/GUI/Showcase/Preview.png)](Examples/README.md#immediate-mode-gui)

Drag a material from Library into the canvas, change its color in Inspector and rearrange the panels. Open **Controls → Buttons** to try [button styles and actions](Documentation/Modules/GUI.md#buttons), or **Theme** to adjust typography and motion.

```sh
cmake --preset gui-renderer
cmake --build --preset gui-renderer --target DuneGUIShowcase
Build/Presets/gui-renderer/Examples/DuneGUIShowcase
```

See the [Studio walkthrough](Examples/README.md#immediate-mode-gui), [drawing an overlay](Documentation/Modules/GUI.md#drawing-an-overlay) and [replaying input without a display](Documentation/Modules/GUI.md#frame-loop).

## Development

See the [roadmap](Documentation/Development/Roadmap.md#planned-releases) for implementation status and the [1.6 verification record](Documentation/Development/Roadmap.md#16-immediate-mode-gui) for coverage and remaining desktop checks.

Run `cmake --preset all`, `cmake --build --preset all` and `ctest --preset all` to check all modules. Build the `DuneDocs` target with Doxygen available for the optional HTML reference. macOS has the broadest [native test coverage](Documentation/Development/Roadmap.md#native-evidence). Windows and Linux still need native validation.

[Contributing](CONTRIBUTING.md) · [Architecture](Documentation/Architecture/Overview.md) · [Design decisions](Documentation/Decisions/Index.md) · [Verification](Documentation/Development/Verification.md)

[MIT](LICENSE) © 2026 Christopher Stierna. Dependencies have [separate notices](Documentation/Development/ThirdPartyNotices.md).

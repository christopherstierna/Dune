# Dune

**Dune 1.0.0** is a C++23 application framework for native desktop apps. Open windows, handle input and run your own event loop. Add 2D drawing, webcam capture, text, audio or extended math as needed.

[Build and link](Documentation/Guides/Build.md) · [Examples](Examples/README.md) · [Module guides](#choose-a-module) · [Platform status](Documentation/Development/Roadmap.md#native-evidence) · [Changelog](Documentation/Development/CHANGELOG.md)

[![The Crossing, an interactive scene drawn with Dune](Examples/Renderer/Showcase/Preview.png)](Examples/README.md#the-crossing)

[The Crossing](Examples/Renderer/Showcase.cpp) draws this landscape from code. [Build and run the showcase](Examples/README.md#the-crossing) or save a frame without a display.

## Run your first window

Use CMake 3.25+, Ninja and a C++23 compiler with `std::expected`. On macOS use Apple Clang and the macOS SDK. On Windows use a Visual Studio developer shell. On Linux supply Xlib or the [Wayland development packages](Documentation/Guides/Build.md#prerequisites). Dune never installs dependencies during configuration.

Run these commands from the Dune directory in a desktop session.

```sh
cmake --preset core
cmake --build --preset core --target DuneWindowBasicWindow
Build/Presets/core/Examples/DuneWindowBasicWindow
```

On Windows, run `.\Build\Presets\core\Examples\DuneWindowBasicWindow.exe`. Close the window to quit.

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

Keep windows and event handling on the main thread. `WaitEvent()` sleeps until there is work. For a continuously updating app, drain `PollEvent()` each frame. See the [event loop guide](Documentation/Modules/Window.md).

## Choose a module

Core and Window are always built. The three optional modules default to off. Enable them when configuring Dune and link their targets. For example, add `-DDUNE_RENDERER=ON` to the configure command and link `Dune::Renderer` to get drawing, images, fonts, camera capture and Window.

| Target | Configure | Header and guides |
| --- | --- | --- |
| `Dune::Core` | Always | [Core.hpp](Include/Dune/Core.hpp) · [Timing and errors](Documentation/Modules/Core.md) · [Values and animation](Documentation/Modules/Values.md) |
| `Dune::Window` | Always | [Window.hpp](Include/Dune/Window.hpp) · [Windows and input](Documentation/Modules/Window.md) · [Native graphics](Documentation/Guides/Interop.md) |
| `Dune::Renderer` | `DUNE_RENDERER` | [Renderer.hpp](Include/Dune/Renderer.hpp) · [2D drawing](Documentation/Modules/Renderer.md) · [Webcams](Documentation/Modules/Camera.md) · [Fonts](Documentation/Modules/Renderer.md#system-fonts-and-font-picking) |
| `Dune::Audio` | `DUNE_AUDIO` | [Audio.hpp](Include/Dune/Audio.hpp) · [Playback, mixing and streaming](Documentation/Modules/Audio.md) |
| `Dune::Math` | `DUNE_MATH` | [Math.hpp](Include/Dune/Math.hpp) · [Matrices, rotations and geometry](Documentation/Modules/Math.md) |

On Windows and Linux supply **stb** for Renderer and **miniaudio** for Audio. Linux text and font discovery use the optional Pango stack. macOS uses native frameworks. See [package requirements](Documentation/Guides/Build.md#automatic-backend-selection) and [renderer capabilities](Documentation/Backends/Renderer.md).

Rendering defaults to Software. Use `dune::Renderer canvas{ window, dune::RendererBackend::Auto };` to try the platform GPU with software fallback. See [choosing a backend](Documentation/Modules/Renderer.md#choosing-a-backend) for runtime discovery and explicit selection.

### Try a camera or a font

```sh
cmake --preset renderer -DCMAKE_BUILD_TYPE=Release
cmake --build --preset renderer --target DuneRendererWebcam DuneRendererCamera DuneRendererFont
Build/Presets/renderer/Examples/DuneRendererWebcam
Build/Presets/renderer/Examples/DuneRendererCamera --list
Build/Presets/renderer/Examples/DuneRendererFont --list
```

[Webcam](Examples/Renderer/Webcam.cpp) opens the default camera in a resizable window. Grant camera access if prompted. Press Escape or close the window to stop. The preview saves nothing.

Use [Camera](Documentation/Modules/Camera.md) to select a device or write a snapshot with `--save Build/Frame.qoi`. In your application, `CaptureFrame()` returns an owning `dune::Image` on success. Use the [font example](Examples/Renderer/Font.cpp) with `--pick` on macOS and Windows, or `--system "Family" "Style"` with names from the list.

## Development

Run `cmake --preset all`, `cmake --build --preset all` and `ctest --preset all` to check all modules. Build the `DuneDocs` target with Doxygen available for the API reference. macOS has the broadest [native test coverage](Documentation/Development/Roadmap.md). Windows and Linux still need native validation.

[Contributing](CONTRIBUTING.md) · [Architecture](Documentation/Architecture/Overview.md) · [Design decisions](Documentation/Decisions/Index.md) · [Verification](Documentation/Development/Verification.md)

[MIT](LICENSE) © 2026 Christopher Stierna. Dependencies have [separate notices](Documentation/Development/ThirdPartyNotices.md).

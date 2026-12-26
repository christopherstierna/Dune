# Build an app with Dune 1.6.0

[First frame](#draw-your-first-frame) · [Recipes](#recipes) · [API by name](Reference/README.md) · [Examples](../Examples/README.md) · [Platform support](Development/Roadmap.md#native-evidence)

Use the [build guide](Guides/Build.md) to check SDKs and choose which modules to include. For a window with no drawing dependencies, start with the [first window](../README.md#maincpp). For a blank project with a visible result, follow the steps below.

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

The [five applications](../Examples/README.md) combine the modules in working windows. For a smaller piece of code, start with the guides below.

| Task | Guides |
| --- | --- |
| Run a desktop application | [Event waits and shortcuts](Modules/EventLoop.md), [commands](Modules/Commands.md), [appearance and notifications](Modules/Services.md), [tray icons](Modules/Tray.md), [clipboard](Modules/Clipboard.md) |
| Write a document editor | [Selections and undo](Modules/TextBuffer.md), [editing geometry](Modules/Renderer.md#editing-geometry), [file dialogs](Modules/Window.md#choose-files-and-directories), [save on close](Modules/Window.md#closing-an-edited-document) |
| Build an interface | [Replay a click](Modules/GUI.md#frame-loop), [draw controls](Modules/GUI.md#drawing-an-overlay), [dock panels](Modules/GUI.md#docking-and-persistence) |
| Animate a scene | [Timing](Modules/Core.md#fixed-step-simulation), [keyframes](Modules/Values.md), [projection](Modules/Math.md), [layered drawing](Modules/Renderer.md#the-crossing) |
| Store preferences | [Application folders](Modules/Core.md#find-a-settings-directory), [atomic writes](Modules/Core.md#read-and-replace-files), [documents and tables](Modules/DataFormats.md) |

### Multimedia recipes

Try [image processing](Modules/Renderer.md#cpu-image-processing), [camera modes and controls](Modules/Camera.md#choose-a-mode), [device changes and synchronization](Modules/Devices.md), [mixing and streaming](Modules/Audio.md) or [recording and export](Modules/AudioWriter.md).

For a specific type, method or enumerator, open the [name index](Reference/README.md). Each topic links to its declaring header and guide. See [native graphics](Guides/Interop.md) for integrating another graphics API and [verification](Development/Verification.md) for test and hardware requirements.

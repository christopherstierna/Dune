# Build and link Dune

Dune 1.6.0 is a C++23 application framework. Start with [prerequisites](#prerequisites), [build and install](#standard-build), then [link your app](#application-integration). To work directly with the source checkout, go to [embedding](#embedding). To run the examples or test multiple configurations, see [local verification](../Development/Verification.md).

## Prerequisites

Use CMake 3.25+ and a C++23 compiler and library with `std::expected`, `std::is_scoped_enum_v` and `std::to_underlying`. The presets and commands below use Ninja. For a different generator, omit `-G Ninja` in a fresh build directory. See the [roadmap](../Development/Roadmap.md) for native verification status.

| Platform | Required development files | Example vcpkg triplets |
| --- | --- | --- |
| macOS | Apple Clang and an SDK with AppKit, GameController, CoreHaptics and CoreGraphics. Use a macOS 14+ deployment target for libc++ features. | `arm64-osx`, `x64-osx` |
| Windows | Recent Visual Studio with C++23 library support and a recent Windows 10 or 11 SDK. Use a developer shell for Ninja. Declare per-monitor DPI awareness in the application manifest. | `x64-windows`, `arm64-windows`, `x64-windows-static` |
| Linux X11 | Modern GCC or Clang with a matching standard library and Xlib development files. | `x64-linux`, `arm64-linux` |
| Linux Wayland | Linux input headers, pkg-config, wayland-client, wayland-cursor, xkbcommon and libdecor-0. Windows also need a runtime decoration plugin. | `x64-linux`, `arm64-linux` |

On Windows and Linux, supply **stb** for Renderer and **miniaudio** for Audio before configuring. macOS uses native frameworks. The [package table](#automatic-backend-selection) covers optional formats and text support. Dune never downloads or installs dependencies during configuration.

## Standard build

Enable `DUNE_BUILD_EXAMPLES` and Renderer to build the [visual applications](../../Examples/README.md). The `DuneExamples` target includes Studio with GUI and Recorder with both GUI and Audio. Without Renderer this target is empty.

From the repository root, build and install Core and Window to a local prefix.

```sh
cmake -S . -B Build/Release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build Build/Release
cmake --install Build/Release --prefix Build/Install
```

Choose any combination of the following five switches at configuration time. They default to OFF. Link each target your application uses. CMake supplies its dependencies.

| Switch | Link target | Adds |
| --- | --- | --- |
| `-DDUNE_RENDERER=ON` | `Dune::Renderer` | Drawing, image I/O and processing, camera capture and controls, text and fonts. Links Window. |
| `-DDUNE_GUI=ON` | `Dune::GUI` | [Immediate-mode controls, layout and editing](../Modules/GUI.md), docking, typed drag and drop and graphs. Links Window. |
| `-DDUNE_AUDIO=ON` | `Dune::Audio` | Mixing, decoding, playback, [audio input](../Modules/Audio.md#audio-input), device discovery and [export](../Modules/AudioWriter.md). Links Core. |
| `-DDUNE_DATA_FORMATS=ON` | `Dune::DataFormats` | [JSON, YAML, TOML and delimited tables](../Modules/DataFormats.md). Links Core. |
| `-DDUNE_MATH=ON` | `Dune::Math` | Header-only matrices, quaternions and geometry. Links Core. |

Use `cmake --preset gui` for headless GUI tests and `cmake --preset gui-renderer` for the [showcase](../../Examples/README.md#immediate-mode-gui). The latter enables `-DDUNE_GUI=ON -DDUNE_RENDERER=ON`, which adds [`Renderer::DrawGUI`](../Modules/GUI.md#drawing-an-overlay) to Renderer. Link `Dune::GUI` and `Dune::Renderer` to submit and draw controls. GUI alone needs neither stb nor miniaudio. Renderer alone includes the overlay state API and has no GUI dependency.

For a shared build with all modules, use a separate build directory and install prefix.

```sh
cmake -S . -B Build/Shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DDUNE_GUI=ON -DDUNE_RENDERER=ON -DDUNE_AUDIO=ON -DDUNE_MATH=ON -DDUNE_DATA_FORMATS=ON
cmake --build Build/Shared
cmake --install Build/Shared --prefix Build/InstallShared
```

With a multi-configuration generator, add `--config Release` to build and install commands and `-C Release` to CTest. For shared Windows builds, put the DLLs on PATH or next to your executable.

## Application integration

Create a directory for your application with [Main.cpp](../../README.md#maincpp) and this `CMakeLists.txt`.

```cmake
cmake_minimum_required(VERSION 3.25)
project(Client LANGUAGES CXX)

find_package(Dune 1.6 CONFIG REQUIRED COMPONENTS Window)
add_executable(Client Main.cpp)
target_link_libraries(Client PRIVATE Dune::Window)
```

Run these commands from the application directory, replacing the path with the absolute installation prefix.

```sh
cmake -S . -B Build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/absolute/path/to/Dune/Build/Install
cmake --build Build
```

Add required components to `find_package` and their targets to `target_link_libraries`. For example, an app using all optional modules could use the following lines with the shared installation above.

```cmake
find_package(Dune 1.6 CONFIG REQUIRED COMPONENTS GUI Renderer Audio Math DataFormats)
add_executable(Client Main.cpp)
target_link_libraries(Client PRIVATE Dune::GUI Dune::Renderer Dune::Audio Dune::Math Dune::DataFormats)
```

With `COMPONENTS`, Dune imports the requested modules and their prerequisites. GUI and Renderer each import Window and Core independently. Request both with `COMPONENTS GUI Renderer` for a drawn interface. An audio-only client can request Audio without the desktop SDK dependencies of Window. A later `find_package` call can add components. Omit `COMPONENTS` to import every installed target.

Use `find_package(Dune 1.6 CONFIG REQUIRED COMPONENTS Window OPTIONAL_COMPONENTS Renderer)` if your application can run without Renderer. Check `Dune_Renderer_FOUND` before linking it. For a static installation this check also covers any codec targets required by that build.

Dune's targets select C++23, include directories, link dependencies and optional declarations in `<Dune/Dune.hpp>`. Leave the compile definitions to CMake. For narrower interfaces, include the [individual module headers](../../README.md). Window operations require a link to Window, directly or through GUI or Renderer.

### Embedding

With a local checkout at `external/Dune`, replace `find_package` with the following line. Set the module switches in the parent project or its presets before adding Dune.

```cmake
add_subdirectory(external/Dune)
```

For a local FetchContent integration use this instead.

```cmake
include(FetchContent)
FetchContent_Declare(Dune SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/Dune")
FetchContent_MakeAvailable(Dune)
```

The embedding project controls the toolchain and package policy before its first `project()`. [Tests/Consumer](../../Tests/Consumer/CMakeLists.txt) exercises each mode.

## Dependencies

### Automatic backend selection

Window uses AppKit on macOS and Win32 on Windows. Linux builds select X11 if Xlib development files are present, otherwise Wayland. To target a particular protocol, use the advanced Linux setting `-DDUNE_WINDOW_BACKEND=X11` or `-DDUNE_WINDOW_BACKEND=Wayland`. Use a separate build directory per protocol. Desktop access is only needed for windowing and live tests. Building and linking Dune never opens a device or display.

With Renderer enabled, Dune always builds Software. It links Metal from the macOS SDK or Direct2D and D3D11 from the Windows SDK. On Linux, [CMake](../../CMake/RendererGpu.cmake) looks for Vulkan 1.1 and `glslc` to build the embedded shaders. Without either, the normal Linux build includes only Software. An optional shaderc library enables custom Vulkan shaders. A Vulkan-enabled binary still needs its linked loader at startup. [Runtime selection and discovery](../Modules/Renderer.md#choosing-a-backend) take place after the application starts.

The [manifest features](../../vcpkg.json) describe packages to provision ahead of time. Enabling Renderer or Audio automatically searches for its dependencies. Disabled modules skip their searches. Existing installations outside vcpkg can be supplied through `CMAKE_PREFIX_PATH` or the directories `STB_INCLUDE_DIR` and `MINIAUDIO_INCLUDE_DIR` containing the corresponding headers.

| Configuration | Manifest feature | Discovery |
| --- | --- | --- |
| Core, Math and Window on macOS or Windows, all macOS modules | None required | Platform SDK and standard library |
| X11 | `x11` | Xlib, optional XRender cursors, RandR displays and XInput2 touch |
| Wayland | `wayland` | pkg-config for all four client libraries, including system libdecor |
| Renderer on Windows or Linux | `renderer-stb` | vcpkg Stb module or `stb_image.h` under include or include/stb |
| Audio on Windows or Linux | `audio-miniaudio` | `miniaudio.h` under include or include/miniaudio |
| DataFormats | None required | Independent built-in codecs, no parser SDK searches |
| Optional Linux desktop services | System SDK | pkg-config for gio-2.0 ≥ 2.44. Each service needs its own desktop handler. |
| Optional Linux [native dialogs](../Modules/Window.md#native-dialogs) | System SDK | pkg-config for `gtk+-3.0` ≥ 3.22, plus `gtk+-unix-print-3.0` ≥ 3.22 for printer settings |
| Optional WebP | `renderer-webp` | WebP CMake package or pkg-config for libwebp and libwebpdemux ≥ 1.0 |
| Optional Linux text and font discovery | `renderer-text` | pkg-config for pangocairo and pangoft2 ≥ 1.50, fontconfig and harfbuzz ≥ 2.6 |
| Optional Ogg Vorbis decoding | `audio-vorbis` | `Vorbis::vorbisfile` or pkg-config `vorbisfile` |
| Optional Ogg Vorbis encoding | `audio-vorbis` | `Vorbis::vorbisenc`, `Vorbis::vorbis` and `Ogg::ogg` or pkg-config `vorbisenc vorbis ogg` |
| Optional Ogg Opus decoding | `audio-opus` | `OpusFile::opusfile` or pkg-config `opusfile` |
| Optional Ogg Opus encoding | `audio-opus` | `Opus::opus` and `Ogg::ogg` or pkg-config `opus ogg` |

Audio includes WAVE and FLAC writers without extra packages. The [codec checks](../../CMake/AudioCodecs.cmake) detect each Ogg encoder independently of the decoders. Use `dune::SupportsAudioEncoding(format)` to check [export support](../Modules/AudioWriter.md) at runtime. A [static Audio installation](../../CMake/DuneConfig.cmake.in) requires the same enabled codec dependencies through the discovery route used at build time. With shared Audio, supply the linked libraries at runtime.

Window uses the system SDKs for [desktop integration](../Backends/Window.md#desktop-integration). Windows uses system shell, colorization, registry and address conversion libraries.

Linux discovers GIO for file selection, appearance, notifications, tray integration, browser launch and the optional [GUI accessibility bridge](../Backends/Window.md#gui-accessibility). GUI replay and submission work without GIO. Rendering GUI text on Linux requires the optional Renderer text packages in the table above. It discovers GTK 3 for [X11 context menus](../Backends/Window.md#desktop-integration) and the other [Window dialogs](../Backends/Window.md#native-dialogs) independently. Missing services return `Unsupported`. A static Linux installation requires the same enabled development packages when importing Window or Renderer. With shared Window, provide the linked libraries at runtime. Consumers requesting only Core, Audio, Math or DataFormats skip the Window dependencies. `DUNE_DATA_FORMATS` defaults to off. Its advanced `DUNE_DATA_JSON`, `DUNE_DATA_YAML`, `DUNE_DATA_TOML` and `DUNE_DATA_CSV` controls are independent and default to on. See [settings and tables](../Modules/DataFormats.md) for availability checks.

### vcpkg and package boundaries

Set `VCPKG_ROOT` to the root of your existing vcpkg checkout before configuration or pass `-DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake`. Standalone builds use the configured toolchain first, then `VCPKG_ROOT`. If neither is given, CMake uses ordinary package discovery. The top-level project sets `VCPKG_MANIFEST_INSTALL=OFF`.

The [manifest](../../vcpkg.json) pins a registry commit. If using a previously populated manifest directory, pass `-DVCPKG_INSTALLED_DIR=/absolute/path/to/vcpkg_installed`. Its child folder must match `VCPKG_TARGET_TRIPLET`. Set the triplet explicitly for cross-compilation, architecture overrides or a nondefault runtime. Keep the MSVC runtime consistent between client, Dune and packages. For static CRT builds pair a static triplet with `CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded$<$<CONFIG:Debug>:Debug>`.

For example, a developer choosing X11, Renderer and Audio can provision the dependencies manually and then configure Dune.

```sh
"$VCPKG_ROOT/vcpkg" install --triplet=x64-linux --x-feature=x11 --x-feature=renderer-stb --x-feature=audio-miniaudio
cmake -S . -B Build/Linux -G Ninja -DVCPKG_TARGET_TRIPLET=x64-linux \
  -DVCPKG_INSTALLED_DIR="$PWD/vcpkg_installed" -DDUNE_RENDERER=ON -DDUNE_AUDIO=ON
cmake --build Build/Linux
```

On Windows use a matching Windows triplet and omit the X11 feature. For Linux Wayland replace `x11` with `wayland` and select Wayland explicitly when both SDKs are installed. Linux platform ports can defer to system packages. The pinned registry lacks libdecor, so supply it from the OS along with the compositor integration. See [third-party notices](../Development/ThirdPartyNotices.md).

### Platform capabilities

* **macOS** uses Core Audio and AudioToolbox for Audio, with AVFoundation and Foundation for [microphone authorization](../../Source/Audio/Microphone.mm). Renderer uses ImageIO and CoreText, plus AVFoundation, CoreMedia and CoreVideo for [camera capture](../Modules/Camera.md). Add a nonempty `NSMicrophoneUsageDescription` to the host app’s Info.plist before opening a microphone and `NSCameraUsageDescription` before opening a camera. See how [the examples](../../Examples/CMakeLists.txt) embed usage descriptions for [Recorder](../../Examples/Audio/Recorder.plist) and [Webcam](../../Examples/Renderer/Camera.plist).
* **Windows** uses IMM32, User32 and XInput for composition, touch, pen and controllers. Renderer uses DirectWrite, Direct2D, WIC, COM and Media Foundation. Use a Windows SDK with IDWriteTextLayout4. Private fonts and variations require the corresponding DirectWrite interfaces at runtime.
* **Linux** uses V4L2 for cameras when `linux/videodev2.h` is available. CMake checks for `linux/joystick.h` for joystick input and Linux input headers enable evdev rumble. Without joystick support `Gamepads()` returns `Unsupported`. The renderer discovers [Pango](../Backends/Renderer.md#codecs-and-text) automatically. Without it `LayoutText` reports `Unsupported`.
* **X11** builds with Xlib alone. XRender enables custom cursors. Monitor enumeration needs Xrandr, Xrender and Xext development files and RandR 1.3+ at runtime. [Touch](../Backends/Window.md#touch-on-linux) needs Xi, Xext, Xfixes, XInput2.h and a server with XInput 2.2+. Check `Window::Capabilities()` for runtime support. X11 selections and drops use Xlib.
* **Wayland** can generate additional [protocol bindings](../Backends/Wayland.md#build-and-first-run) using an existing host `wayland-scanner`, `wayland-protocols` data and a C compiler. Clipboard and drops use the core data device interfaces and Threads.

PNG export on Windows and Linux uses `stb_image_write.h` when present. WebP import and export use an available [libwebp](../Backends/Renderer.md#codecs-and-text) package. Vorbis and Opus packages are detected independently. See the [audio format table](../Modules/Audio.md#file-and-device-backends) for native fallbacks.

### Graphics SDKs

macOS builds Metal using the native SDK. Windows builds the D3D11 and Direct2D path using the Windows SDK, DXGI and D3DCompiler. On Linux, [CMake](../../CMake/RendererGpu.cmake) adds Vulkan when a Vulkan 1.1+ SDK and `glslc` are present. The build compiles two HLSL kernels to SPIR-V. Runtime shader editing additionally needs a shared shaderc library and headers. See [native graphics](Interop.md) for using other APIs independently of Renderer and [verification](../Development/Verification.md#native-graphics) for SDK checks.

## Troubleshooting

* **Package missing** — Point `CMAKE_PREFIX_PATH` at the installation prefix. Check the compiler and target triplet. Static clients need matching SDKs for the components they import, including any X11 extensions, Vulkan or shaderc.
* **Component missing** — Enable the corresponding module when building Dune and install again. Use separate prefixes for different configurations to avoid stale headers.
* **Toolchain changed** — Configure a fresh build directory after changing compiler, architecture, toolchain, kernel development headers or triplet.
* **Window creation failed** — Check for an active session and the matching display server. On a headless host use the [headless test presets](../Development/Verification.md#configurations).

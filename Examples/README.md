# Dune examples

Start with [BasicWindow](Window/BasicWindow.cpp) for events or [Window](Renderer/Window.cpp) for interactive drawing. Each example uses the public API. From the project root, choose the [preset](../Documentation/Guides/Build.md) that includes its module and build the named target.

```sh
cmake --preset renderer
cmake --build --preset renderer --target DuneRendererWindow
Build/Presets/renderer/Examples/DuneRendererWindow
```

Use `DuneExamples` to build every enabled example. Direct CMake builds need `DUNE_BUILD_EXAMPLES=ON`. Executables go in `Examples` under the build directory, with a configuration subdirectory for multi-config generators. Windows shared builds use `Bin` alongside the DLLs.

## Windows and input

| Target | Source | Try it |
| --- | --- | --- |
| DuneWindowBasicWindow | [BasicWindow](Window/BasicWindow.cpp) | Close the window to end a blocking loop. |
| DuneWindowDisplays | [Displays](Window/Displays.cpp) | List displays and modes. Use `--watch` for changes, F for fullscreen, Q to quit. Use `--exclusive WIDTH HEIGHT` only for an intentional mode switch. |
| DuneWindowMultipleWindows | [MultipleWindows](Window/MultipleWindows.cpp) | Compare cursors, icons and touch or pen events in two windows. Press R to reset an icon and F to focus the other window. |
| DuneInputTextInput | [TextInput](Input/TextInput.cpp) | Compare pre-edit updates, cancellation and committed text. Drop local files where supported. Ctrl or Command with C replaces the clipboard with sample text. V with the same modifier checks the byte count and match. |
| DuneInputPointerModes | [PointerModes](Input/PointerModes.cpp) | Press R for relative input, C for confinement, D for decorations and O for opacity. Escape releases the pointer. Q exits. |
| DuneInputGamepad | [Gamepad](Input/Gamepad.cpp) | Connect a gamepad, move the left stick and press the lower face button. Add `--vibrate` for a short pulse on supported devices. |

## Renderer

| Target | Source | Try it |
| --- | --- | --- |
| DuneRendererWindow | [Window](Renderer/Window.cpp) | Use `--list-backends` to check offscreen support, then `--auto` to open a window and print the selected backend. Move the light with the mouse. Click to toggle antialiasing. |
| DuneRendererShowcase | [The Crossing](Renderer/Showcase.cpp) | Explore a [layered, animated landscape](#the-crossing) or save a headless frame. |
| DuneRendererWebcam | [Webcam](Renderer/Webcam.cpp) · [Drawing loop](Renderer/Webcam.hpp) | Run without arguments for live video. Resize the window or press Escape to exit. |
| DuneRendererCamera | [Camera](Renderer/Camera.cpp) | List video inputs, preview a live feed or export a frame. [Options below](#fonts-and-webcams). |
| DuneRendererFont | [Font](Renderer/Font.cpp) | List and select installed fonts, measure text or load a private font file. [Options below](#fonts-and-webcams). |
| DuneRendererBlendModes | [BlendModes](Renderer/BlendModes.cpp) | Click to cycle through 13 modes over a checkerboard. Use `--once` to render each once and exit. Add `--metal` on a supported Mac. |
| DuneRendererEffects | [Effects](Renderer/Effects.cpp) | Offscreen eclipse with blur, mask, instances, pixel scaling and a multi-contour fill. Add `--metal` for native coverage and a shader. Optional final QOI filename. |
| DuneRendererTextureSampling | [TextureSampling](Renderer/TextureSampling.cpp) | Compare clamp, mirror and repeat across three filters. Pass `sheet.qoi` to save or `--metal sheet.qoi` to use Metal. |

Window, Showcase, BlendModes, Effects and TextureSampling accept `--auto` as the first argument to try Metal on macOS, Direct2D on Windows or Vulkan on Linux, with software fallback during initialization. Request a specific backend with `--software`, `--metal`, `--direct2d` or `--vulkan` to require it. See the [backend matrix](../Documentation/Backends/Renderer.md). Camera and Font use native services independently of the drawing backend.

`DuneRendererWindow --list-backends` calls `Renderer::AvailableBackends()` and exits without opening a window. A GPU that passes this check may still lack presentation support for a particular window.

### Fonts and webcams

* **Webcam** — Opens the default camera and fits the video to the window without stretching or cropping. The preview uses Metal on macOS and software elsewhere. Add `--once` to present a single frame and exit. Both modes can request camera permission. Neither writes a file.
* **Camera** — `--list` prints device names and IDs. Use `--preview` for a live window or `--save Build/Frame.qoi` for one image. Append a quoted device ID to select it. Opening can request permission. See [camera setup](../Documentation/Modules/Camera.md) and [image formats](../Documentation/Backends/Renderer.md#codecs-and-text) for PNG and WebP support.
* **Font** — `--list` reports family and style names. Pass `--system "Family" "Style" Build/Label.qoi` using an installed pair. On macOS and Windows `--pick Build/Label.qoi` opens a dialog. For private font files, pass a path and optional zero-based face number. For a variable font, append a coordinate and output file, for example `0 wght=600 Build/Label.qoi`.

Use an existing output directory. Saving replaces any file at the chosen path.

## Audio, math and animation

| Target | Source | Try it |
| --- | --- | --- |
| DuneAudioStreamPlayback | [StreamPlayback](Audio/StreamPlayback.cpp) | Pass a local file for background playback through a mixer at 48 kHz. Uses windowed sinc and retries a lost output. |
| DuneAudioOfflineMix | [OfflineMix](Audio/OfflineMix.cpp) | Process samples in memory without an output device. |
| DuneMathProjection | [Projection](Math/Projection.cpp) | Project a point, unproject a picking ray and find its first intersection with a box. |
| DuneAnimationKeyframes | [Keyframes](Animation/Keyframes.cpp) | Sample a timed track. |

Keyframes uses Core alone. The other programs in this group use the Audio or Math preset.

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

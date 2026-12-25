# Architecture and invariants

Dune 1.0 is a C++23 application framework. See the [source compatibility policy](../Development/CHANGELOG.md#compatibility). Only declarations under `Include/Dune` outside `detail` are public. Use the C++23 component targets. An arrow means "links publicly to".

```text
Math (templates) ──→ Core ←── Audio
                      ↑
Renderer ─────────→ Window
```

* Core owns common values, timing, animation, logging and errors. Vectors, affine 2D transforms and colors have no dependency on extended Math.
* Window owns the native window and pumps application events on the main thread. The process queue routes value events by stable ID, independent of object address. Closing is a request. Native handles are borrowed until destruction. Move transfers ownership. No thread may concurrently manipulate a window. Pointer ownership stays with the focused native peer and is released on focus loss or teardown.
* Renderer owns per-instance drawing state, images, text and camera streams. [Capture and discovery](../Decisions/Index.md#023--camera-frames-and-installed-fonts) require no drawing context. Offscreen CPU work must never initialize the application or open a display. Bind a window only for presentation. Drop associated presentation resources before destroying their window. Aliases share [texture levels](../Decisions/Index.md#007--texture-sampling-and-mipmap-lifetime) and invalidate them together at update and render-target boundaries.
* Audio owns device and mixing state separately. Offline processing must work without hardware. The real-time path must avoid allocation, blocking and exceptions.
* No module initializer may open a device at load time. Acquire native state on demand, use RAII for partial construction and release dependents before providers. Value types can be used independently on separate threads. Synchronize shared mutation unless a more specific contract applies.
* Constructors throw on impossible construction. Use `std::expected<T, Error>` for routine operational errors, including import and unsupported requests. Use optional values for absence. Do not silently substitute backends or capabilities.
* Window coordinates are logical, with the origin at top left and positive y down. Framebuffer units are physical pixels. Rectangles are half open. Angles are radians unless explicitly converted. Core Color is byte sRGB with straight alpha. Audio gain is linear, unity 1. Wet fractions use [0,1]. Time uses chrono durations.
* SDK dependencies stay private. Prefer AppKit on macOS, Win32 on Windows, Xlib on X11 and xdg-shell on Wayland. Compositor-controlled features like absolute positioning require capability checks. Configure one window backend and the available renderer implementations at build time. [Renderer selection](../Decisions/Index.md#024--renderer-selection-and-discovery) happens once per instance. No public header should force a native include. Expose typed interop separately. No dependency may be installed automatically.

[Clipboard and drops](../Backends/Window.md#linux-clipboard-and-drops) belong to the Linux display connection. A pending transfer may retain a destination peer only until native teardown unregisters it. Drop payloads own their decoded paths. [Windows contacts](../../Source/Window/Win32Contacts.hpp) are local to the stable native peer, including when a public window moves. See the [transfer decision](../Decisions/Index.md#010--native-transfer-lifetimes).

[Linux contact tracking](../../Source/Window/LinuxContacts.hpp) fixes the normalization extent at touch begin. Wayland keeps pending samples until a frame boundary and removes peer references before teardown. X11 scopes its tracker to a single native window. [Initial opacity](../Decisions/Index.md#013--initial-opacity-and-windows-device-contexts) determines which Win32 class owns a window for its lifetime.

[GPU batches](../Decisions/Index.md#016--mixed-gpu-batches-and-color-storage) own copies of commands and retain sampled levels. Only mutually disjoint regions may share a dispatch. [Text layout](../Decisions/Index.md#018--native-shaping-and-a-bounded-glyph-page) retains shaped runs and shares frame bounds between native engines. Glyph pages keep weak layout identities and immutable masks. [Streamed voices](../Decisions/Index.md#012--stream-ownership-and-refill-timing) must refill outside rendering and callbacks. No decoder runs on the real-time path.

## Public layout

`<Dune/Dune.hpp>` includes Core and Window. Additional module headers `<Dune/Math.hpp>`, `<Dune/Renderer.hpp>`, `<Dune/Audio.hpp>` are selected by usage requirements of their own CMake targets. Link individual modules for narrower interfaces. Use namespace `dune`, PascalCase functions, types, enum values and files, camelCase variables and members, snake_case namespaces and UPPER_SNAKE_CASE macros. Use two spaces, attached braces, explicit control blocks, spaced initializers and identifier-side references. Document public declarations in headers.

## Source map and extension points

| Subsystem | Public entry and implementation | Invariants and tests |
| --- | --- | --- |
| Core | [Core.hpp](../../Include/Dune/Core.hpp), [Source/Core](../../Source/Core) | [Timing and log ownership](../Modules/Core.md), [values and interpolation](../Modules/Values.md). Tests Core and Values. |
| Window | [Window.hpp](../../Include/Dune/Window.hpp), [Source/Window](../../Source/Window) | [Event routing](../Modules/Window.md), [peer implementations](../Backends/Window.md). [Controller changes](../../Source/Window/GamepadEvents.hpp) share the application queue. Tests Events, Windows, [Win32](../../Tests/Win32.cpp), AppKit and [WindowImages](../../Tests/WindowImages.cpp) for Win32/X11 icon readback. |
| Native graphics | [Native.hpp](../../Include/Dune/Window/Native.hpp), [native examples](../../Examples/Interoperability) | [Borrowed objects and destruction order](../Guides/Interop.md). Test NativeMetal. |
| Math | [Math.hpp](../../Include/Dune/Math.hpp), [templates](../../Include/Dune/Math) | [Conventions and precision](../Modules/Math.md). Test Math. |
| Renderer | [Renderer.hpp](../../Include/Dune/Renderer.hpp), [Source/Renderer](../../Source/Renderer) | [Resources, commands and input limits](../Modules/Renderer.md). [Stroke geometry](../../Source/Renderer/Stroke.cpp) and path clip data are prepared once for both rasterizers. Both rasterizers apply the same [blend rules](../Modules/Renderer.md#blend-modes). Tests Renderer, Metal, Presentation and MetalPresentation. [Showcase](../../Tests/Showcase.cpp) also exercises the public rendering pipeline with the example artwork. |
| Webcam | [Camera.hpp](../../Include/Dune/Renderer/Camera.hpp), [adapters](../Modules/Camera.md) | [Frame conversion](../../Source/Renderer/CameraCapture.hpp) validates dimensions and row bounds. [Camera](../../Tests/Camera.cpp) and [preview](../../Tests/Webcam.cpp) tests use synthetic frames. |
| Fonts | [Text.hpp](../../Include/Dune/Renderer/Text.hpp), [catalog](../../Source/Renderer/SystemFonts.hpp) | [Selection and lifetime](../Modules/Renderer.md#system-fonts-and-font-picking). [SystemFonts](../../Tests/SystemFonts.cpp) runs headless. [MacFontPicker](../../Tests/MacFontPicker.mm) requires AppKit. |
| Audio | [Audio.hpp](../../Include/Dune/Audio.hpp), [Source/Audio](../../Source/Audio) | [Mixer routing, ring buffer and recovery](../Modules/Audio.md). Tests Audio, AudioCodecs and AudioDevice. An optional [decoder worker](../../Source/Audio/DecoderWorker.cpp) publishes immutable blocks to the control thread. |
| Packaging | [CMakeLists.txt](../../CMakeLists.txt), [CMake templates](../../CMake), [manifest](../../vcpkg.json) | [Build and client integration](../Guides/Build.md). Check [consumer](../../Tests/Consumer) and configuration matrix. |

The only private renderer-to-platform call across shared libraries is the [Wayland presentation bridge](../../Source/Window/WaylandSurface.hpp). It is compiled into Window only when that protocol and Renderer are selected. Its signature uses Core values and a borrowed native surface. This keeps wl_buffer lifetime in the window backend without introducing a public rendering dependency.

Each application owns its resource graph. Retain source assets when recovery matters. File readers and streams run outside real-time callbacks. Applications may use custom stream buffers or execute isolated CPU work on worker threads. Dune supplies no global resource cache or background scheduler. See [decisions](../Decisions/Index.md) for trade-offs.

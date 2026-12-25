# Changelog

## Unreleased

* Added [automatic renderer selection and discovery](../Modules/Renderer.md#choosing-a-backend) with `RendererBackend::Auto`, `Renderer::IsBackendSupported` and `Renderer::AvailableBackends`. Both constructors still default to Software. Existing enum values are unchanged. Add `Auto` to exhaustive switches over backend requests. `GetCapabilities().backend` always reports the concrete implementation.

## 1.0.0 · 2026-12-25

Dune is a C++23 application framework. This version establishes the public source compatibility policy. See [native coverage](Roadmap.md#native-evidence) before targeting a platform.

### New in 1.0

* [Webcam capture](../Modules/Camera.md) in Renderer. Enumerate video inputs, open a move-only stream and capture an owning `Image` with a timeout or nonblocking poll. Run [DuneRendererWebcam](../../Examples/Renderer/Webcam.cpp) for a live preview. macOS applications opening a camera need a camera usage description.
* [System font discovery and selection](../Modules/Renderer.md#system-fonts-and-font-picking) with `SystemFonts`, `FindSystemFont`, `TextStyle::fontFace` and a modal `PickFont` dialog on macOS and Windows. Linux uses programmatic selection with Pango.

### Fixes

* The umbrella header now compiles with undefined-macro warnings treated as errors even when modules are disabled. The installed CMake package checks that a codec package supplies all required targets before loading a component.
* Audio playback now completes on the correct output frame when converting sample rates at normal speed. Spatialization rejects unknown attenuation models even when the source and listener coincide.
* Linux opens an explicitly selected camera directly and distinguishes permissions, busy devices and disconnection during format selection.

### Migrating from the development snapshot

* Rebuild applications with the new headers and binaries. The shared library major version and the layouts of `Sound` and `TextStyle` changed. Use `find_package(Dune 1 CONFIG REQUIRED COMPONENTS Window)` and list every component you use. This loads only those targets and their prerequisites. Omit `COMPONENTS` to import everything installed. A Window client of a full static package no longer needs unrelated codec SDKs.
* Choose `DUNE_RENDERER`, `DUNE_AUDIO` and `DUNE_MATH`. All default to off. Linux chooses X11 when available, otherwise Wayland. An advanced Linux override remains available.
* Use `DUNE_TEST_LIVE` in a test build for the former window, audio device, Metal, Direct2D and OpenGL integration switches. Keep this off on headless hosts. Build `DuneBenchmark` or `DuneDocs` explicitly in a standalone checkout instead of setting `DUNE_BUILD_BENCHMARKS` or `DUNE_BUILD_DOCS`. See [development controls](Verification.md#development-controls).
* [Examples](../../Examples/README.md) now group related techniques. Use Displays for fullscreen, MultipleWindows for touch and pen events, Projection for picking, and Font for text and private font files. Replace scripts targeting retired demos with the current example targets or module tests.

### Earlier development history

* Added [oriented box intersections and closest points](../Modules/Math.md#geometry-and-sampling). Improved geometry at extreme scales and refraction near normal incidence.
* Fixed clipping for distant line and polygon endpoints, Win32 display restoration, DirectWrite variable font metrics and right-to-left placement, and Direct2D swapchain teardown.
* Added optional Wayland window icons and user-initiated focus requests. Added [live test presets](Verification.md#live-desktop-presets) for macOS, Windows, X11 and Wayland.
* Fixed streaming completion across decoder switches and fractional-rate readiness estimates. The portable PNG writer rejects rows wider than 4,194,303 pixels before opening a file.

* Added [background decoding, resampling, multichannel PCM and device recovery](../Modules/Audio.md). Stereo and synchronous defaults remain. Rebuild consumers of `Sound` and `AudioFifo`.
* Added validated Ogg Vorbis and Opus streaming, `AudioStream::Format` and `FrameCount`. Optional Xiph packages are automatically detected. See [codec support](../Modules/Audio.md#file-and-device-backends).
* Added optional WebP still and first-frame decoding, exact lossless `SaveWebP`, and PNG export with stb_image_write. Static Renderer consumers need the same enabled WebP packages.

* Added optional exclusive fullscreen on AppKit, Win32 and X11, Core Graphics cursor confinement, Linux composition, activation, pen and evdev rumble, and fractional Wayland surfaces. Rebuild consumers of `WindowCapabilities`. See [window contracts](../Modules/Window.md).

* Added `RendererBackend::Vulkan` and `RendererBackend::Direct2D`, [native graphics examples](../Guides/Interop.md) and GPU parity checks. Update exhaustive backend switches. Static clients must resolve the producer’s detected Vulkan and shaderc dependencies.
* Added four working formats, RGBA and BGRA conversion, integer views, masks, multi-contour paths, anisotropic sampling, non-indexed triangles, instanced sprites and [effects](../Modules/Renderer.md#color-masks-and-effects). Metal supports trusted color shaders, hardware shape coverage and adjustable vsync. Rebuild consumers of the renderer constructors and update exhaustive switches over `TextureFilter`.
* Metal now [groups disjoint draws](../Modules/Renderer.md#automatic-batching). Added `Renderer::FlushBatch()`, `RendererCapabilities::maxBatchDraws` and `RenderStatistics::batches`. The draw counter retains its original meaning.
* Added [Linux touch events](../Backends/Window.md#touch-on-linux) on Wayland and X11 with optional XInput 2.2. Wayland input snapshots now track standalone modifier updates. Static X11 clients need Xi, Xext and Xfixes development files when touch was compiled in.
* Added optional `WindowConfig::opacity` for macOS, supporting X11 window managers and Win32. Windows requires an explicit initial value to use `SetOpacity`. Leave it unset for OpenGL interoperation.
* Added [vertical alignment and font metrics](../Modules/Renderer.md#text-layout) and DirectWrite layout for installed Windows fonts. Added optional PangoCairo coverage on Linux. [Private fonts](../Modules/Renderer.md#variations-effects-and-atlases), TTC indices, variation axes, optional kerning and ligatures, shaped glyph metrics, CPU atlases, outlines and shadows extend the text API. Rebuild consumers of `TextStyle`.
* Added [mixer-integrated streaming](../Modules/Audio.md) with `AudioBus::AddStream` and `Sound::Refill`. Refill on the mixer thread between blocks. Existing `MixInto` remains available.
* Rebuild clients and libraries together. `WindowConfig`, `TextStyle`, `RenderStatistics`, `RendererCapabilities` and `Sound` have changed binary layouts.
* Added [The Crossing](../../Examples/README.md#the-crossing), an interactive renderer example with cached layers, animated lighting, camera controls and headless capture.
* Implemented Linux clipboard text and copy-only local file drops on X11 and Wayland. [Transfers](../Modules/Window.md#clipboard-and-file-drops) require a live window and are limited to 4 MiB. Wayland also requires a data device and keyboard focus for clipboard access.
* Win32 now emits [touch and pen events](../Backends/Window.md#touch-and-pen-on-windows) through the existing Window API. Touch is normalized to the digitizer display. Pen positions use logical client units. Native compatibility mouse events can still occur.
* Added 11 [blend modes](../Modules/Renderer.md#blend-modes) to software and Metal and `RendererCapabilities::SupportsBlendMode`. The original `SourceOver` and `Replace` values are unchanged. Update exhaustive switches over `BlendMode`.
* Added monitor snapshots and change events on Wayland and on X11 with optional RandR. Static X11 consumers need the same enabled X11 components as the producer. See [build dependencies](../Guides/Build.md#automatic-backend-selection).
* Added Win32 IME pre-edit events alongside committed UTF-8 input, XInput gamepad input and vibration, and read-only Linux joystick support on X11 and Wayland. Applications can now receive controller events with window ID zero on those backends.
* Added `Window::SetDecorated` and `SetCursorConfined`. Relative motion and confinement now have Win32, X11 and optional [Wayland protocol](../Backends/Wayland.md) implementations. AppKit supports relative input and frame changes. X11 also implements `SetOpacity` on window managers advertising the property.
* Added `Sprite::sampleRect`, per-axis `TextureAddress`, `Renderer::GenerateMipmaps`, `Texture::MipLevelCount` and whole-texture `TextureFilter::Trilinear`. Existing sprites default to clamped nearest filtering. See [sampling and mipmap invalidation](../Modules/Renderer.md#texture-sampling).
* Added bounded QOI image import and portable `SaveQoi` screenshot output with no additional image dependencies.
* Added `Renderer::Stroke` with caps, joins, miter limits and dash patterns, plus `PushClipPath` for nested even-odd polygon clips. Existing line calls keep their original blending behavior.
* Added `Window::SetIcon` and `ResetIcon` for Win32 and supporting X11 window managers. Custom RGBA cursors now have Win32 and optional XRender implementations. See the [build guide](../Guides/Build.md#automatic-backend-selection) for static X11 consumers.
* Rebuild applications against the new headers and libraries together. `Sprite`, `WindowCapabilities` and `RendererCapabilities` gained fields, changing their binary layouts.
* Audio imports and streams now reject empty paths, embedded NULs, malformed RIFF chunks and incomplete PCM frames. WAVE files must contain one format chunk followed by one nonempty data chunk, with at most 4,096 total chunks. The existing `maxMetadataBytes` limit also covers [WAVE metadata](../Modules/Audio.md#decoder-limits). Raise it for files with large ancillary chunks.
* Windows and Linux builds now find stb with `DUNE_RENDERER=ON` and miniaudio with `DUNE_AUDIO=ON`. Remove `DUNE_RENDERER_STB` and `DUNE_AUDIO_MINIAUDIO` from local CMake presets and scripts. [Supply the required headers](../Guides/Build.md#automatic-backend-selection) before configuring.
* Added Core, Window and opt-in Math, Renderer and Audio targets, module headers, native integration and installation support.
* Added local presets, headless and device tests, examples, benchmarks, importer fuzz targets and generated API reference support.
* Added initial platform implementations with differing feature sets. See the [roadmap](Roadmap.md) for tested scope and outstanding work.

## Compatibility

Dune follows semantic versioning for its public C++ source API and CMake module targets. Patch versions fix defects, and minor versions can add compatible features. Deprecations include a documented replacement for at least one minor version before removal in a major version. Private headers, `detail` namespaces, native implementation details and example targets carry no compatibility guarantee.

Use matching headers and libraries. Rebuild consumers when upgrading Dune or changing the compiler, standard library, triplet, linkage or build settings. Binary compatibility across builds is not guaranteed.

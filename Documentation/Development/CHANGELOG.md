# Changelog

## Unreleased

* [Five visual applications](../../Examples/README.md) replace the individual demonstration targets. Build `DuneExamples` with the `all` preset for the complete set. Renderer alone builds The Crossing, Editor and Webcam. GUI adds Studio. GUI and Audio together add Recorder. Library APIs and module dependencies are unchanged.
* Use `DuneRendererWebcam` for the former `DuneRendererCamera` options. Editor now handles Save As and close decisions. `DuneAudioRecorder` replaces its command-line recording mode with explicit Record and Save controls. Use the [module guides](../../README.md#choose-a-module) for focused snippets and [live tests](Verification.md#native-graphics) for native graphics.

## 1.6.0 · 2026-12-26

[All 14 GUI items](Roadmap.md#16-immediate-mode-gui) are implemented. Start with the [frame loop](../Modules/GUI.md#frame-loop) or [Dune Studio](../../Examples/README.md#immediate-mode-gui).

* Submit immediate-mode controls in logical units. Use scoped IDs, responsive layouts, themes, elapsed transitions, command menus, virtualized lists and tables, focus and capture. Read consumed events and [accessibility data](../Backends/Window.md#gui-accessibility) after submission.
* Choose from six [button styles](../Modules/GUI.md#buttons) and three button sizes. Add labeled or icon-only actions, toggles, split buttons, segmented selectors and joined action groups. Top-level menu labels are centered. Popup commands remain left-aligned.
* Edit caller-owned UTF-8 documents with pre-edit, selection, clipboard shortcuts, masking and undo. Call [Renderer::DrawGUI](../Modules/GUI.md#drawing-an-overlay) for shaped text and ordered GUI overlays.
* Dock and float panels, [restore bounded layouts](../Modules/GUI.md#docking-and-persistence), exchange typed payloads and validate [graph edit proposals](../Modules/GUI.md#node-editor) in the application.

### Upgrading from 1.5

Existing module defaults and dependencies are unchanged. Rebuild clients and libraries together. Enable `DUNE_GUI` and link `Dune::GUI` for submission. Enable `DUNE_RENDERER` as well and link [both GUI and Renderer](../Guides/Build.md#application-integration) for drawing. Renderer also adds `PushOverlay` and `PopOverlay` for general drawing. `EventTouch` gains a trailing `indirect` flag, defaulting to false. AppKit marks trackpad contacts so they cannot move the GUI pointer or hold down a control. Three-field aggregate initializers still work. Update structured bindings to include the new field. Event alternatives and native command APIs are unchanged. GUI menus return IDs for explicit dispatch. Check the [verification record](Roadmap.md#16-immediate-mode-gui) for untested platforms.

### Migrating from the 1.6 GUI preview

Rebuild applications and libraries together. `GUIOptions` gains trailing `variant`, `size` and `showLabel` fields. Existing `.primary = true` still selects the primary style. An explicit non-default variant takes precedence. Update structured bindings of `GUIOptions` to account for the new fields.

The [default theme](../Modules/GUI.md#themes-and-motion) uses 12 × 6 control padding, 12-unit panel insets, 8-unit gaps and 32-unit standard controls. Recheck fixed row and popup heights if you sized them for the preview. Narrow buttons preserve space for their captions. Focus rings stay within controls, and text selection follows the shaped text at fractional display scales. Studio uses a 20% initial library pane and keeps saved split ratios.

Replace `Dune::GUIRenderer` with `Dune::GUI` and `Dune::Renderer`. Include `<Dune/GUI.hpp>` and `<Dune/Renderer.hpp>`. Remove the separate painter and call `renderer.DrawGUI(ui)` or `renderer.DrawGUI(frame)` after `ui.EndFrame()`. A live window automatically uses its renderer for text layout. For shaped offscreen layout, set `input.text = &renderer.GUIText()`. Move image bindings to `renderer.BindGUIImage` and `renderer.UnbindGUIImage`. Binding a foreign texture now throws `std::invalid_argument` immediately.

## 1.5.0 · 2026-12-26

All eight [desktop integration items](Roadmap.md#15-desktop-application-integration) live in `Dune::Window`.

* Register [document and application commands](../Modules/Commands.md). Share shortcuts, labels, enabled state and check marks across native bars and context menus. Launch an absolute HTTP or HTTPS link through the desktop.
* Read [system colors and accessibility preferences](../Modules/Services.md), follow changes and explicitly request notification permission where available. Restore a hidden window from a [tray or status icon](../Modules/Tray.md).
* Discover [clipboard representations](../Modules/Clipboard.md), exchange images, file lists, HTML, rich text and custom bytes, and observe clipboard changes. Existing text functions retain their signatures.

### Upgrading from 1.4

Rebuild clients and libraries together. Update exhaustive event visitors for `EventCommand`, `EventTrayClick`, `EventClipboardChanged`, `EventAppearanceChanged` and `EventNotification`. Update structured bindings of `WindowCapabilities` for the appended `menuBar` and `contextMenu` fields. Registered shortcuts consume matching key presses. Remove duplicate manual handlers when adopting commands. Bundle macOS applications for notification access. Check [service requirements](../Backends/Window.md#desktop-integration) and handle unavailable operations independently.

## 1.4.0 · 2026-12-26

[Roadmap item 1.4.2](Roadmap.md#14-native-dialogs) adds [12 native dialogs](../Modules/Window.md#native-dialogs) to `Dune::Window`. Try saving a note in [Editor](../../Examples/README.md#editor).

* Show information, warnings and errors. Ask Yes/No or Save/Discard/Cancel and bind custom buttons to application IDs. Dismissal never confirms Yes or discards edits.
* Pick an sRGB color, edit a Unicode line or request masked input. Cancellation stays distinct from an accepted empty string.
* Poll progress while displaying a cancellable modal dialog, show application details and select printer settings without starting a print job.
* Fixed AppKit keyboard focus after cancelling Save As in the edited-document flow.

### Upgrading from 1.3

Rebuild libraries and clients together. Existing file and font signatures are unchanged. Window now rejects nested Window dialogs with `InvalidState`. On Linux, CMake independently detects the [system GTK 3 and Unix print SDKs](../Guides/Build.md#automatic-backend-selection). A static client linking Window needs the packages enabled in that build. File selection continues to use the GIO portal. Check [backend limits](../Backends/Window.md#native-dialogs) before relying on parenting or printer availability.

## 1.3.0 · 2026-12-25

All seven [1.3 roadmap items](Roadmap.md#13-verification) are implemented. The [multimedia checks](Verification.md#multimedia-checks) separate offline tests from optional hardware checks.

* Read timestamped, interleaved samples from [AudioInput](../Modules/Audio.md#audio-input). Inspect queue occupancy, count overruns and explicitly reopen an endpoint after loss.
* [Export audio](../Modules/AudioWriter.md) with `SaveWav`, an incremental `AudioWriter` or `SaveAudio`. Built-in output covers PCM16, PCM24 and float32 WAVE plus 16-bit stereo FLAC. Ogg Vorbis and Opus depend on separately detected encoders. Check `SupportsAudioEncoding` before choosing a format.
* [Select camera modes](../Modules/Camera.md#choose-a-mode), inspect the negotiated format and buffering, collect timestamped frames and count known drops. Query ranges and adjust supported [camera controls](../Modules/Camera.md#camera-controls).
* [Process CPU images](../Modules/Renderer.md#cpu-image-processing) with crop, rotation, flip, resize, grayscale, convolution, sharpening, histograms and tonal adjustments. Press F in [Webcam](../../Examples/Renderer/Webcam.cpp) to preview filters.
* [Monitor audio and camera devices](../Modules/Devices.md) independently of a window event loop. Use Core's `CaptureStamp` to [match video frames to audio](../Modules/Devices.md#match-a-video-frame-to-audio) in a client linking both modules.

### Upgrading from 1.2

Rebuild libraries and clients together. `AudioDeviceInfo` appends `id`, `formats` and `sampleRate`. `AudioOutputConfig` appends `deviceId`. Update structured bindings to match. An explicit audio name must be unique. After a successful open, `Reopen()` pins that choice to the resolved ID. Handle `DeviceLost` for a missing output. Omit both selectors to follow the current default on reopen.

Existing calls to `Camera::Open()` and `Camera::Open(id)` still work. Code taking the function's address now needs a target type to select the overload. On macOS, supply the relevant [microphone](../Modules/Audio.md#audio-input) and [camera](../Modules/Camera.md#platform-setup-and-limits) usage descriptions before requesting capture.

## 1.2.0 · 2026-12-25

All five [1.2 roadmap items](Roadmap.md#12-verification) are implemented. The [desktop checks](Verification.md#editing-simulation-and-pointer-checks) describe the remaining native validation.

* Edit multiline UTF-8 with [TextBuffer](../Modules/TextBuffer.md). Select and replace graphemes, step by word, and undo or redo edits under configurable limits. [TextInput](../Modules/Window.md#editing-text) handles shortcuts, clipboard transfers, pre-edit and committed text. `Window::SetTextInputRect` supplies the logical caret rectangle to a supporting input method.
* Use [TextLayout editing geometry](../Modules/Renderer.md#editing-geometry) for UTF-8 hit testing, UTF-16 conversion, line ranges, bidirectional caret movement and selection highlights. See [Editor](../../Examples/Renderer/Editor.cpp).
* Drive a [fixed-step simulation](../Modules/Core.md#fixed-step-simulation) with elapsed durations, bounded catch-up and interpolation. Added countdown and repeating timers, pause, time scaling and rolling frame statistics. `FrameTimer` pacing and instantaneous FPS are unchanged.
* Added [cursor styles](../Modules/Window.md#icons-and-cursors) for moving, grabbing, dragging, resizing, waiting, forbidden actions and help. [Custom hit tests](../Modules/Window.md#custom-window-hit-testing) identify content, draggable regions and eight resize zones. Fixed-size windows ignore custom resize results.
* Fixed excessive [confined pointer speed](../Modules/Window.md#pointer-modes) on macOS. AppKit keeps normal system acceleration, uses absolute positions inside the window and corrects boundary crossings. Relative mode stays independent.

### Upgrading from 1.1

Rebuild clients and libraries together. `WindowCapabilities` appends `hitTest` and `textInputRect`, affecting layout and structured bindings. Existing `Cursor` values retain their numbers. Extend exhaustive switches for the new shapes and handle `Unsupported` when a desktop or theme lacks one.

The existing UTF-16 layout APIs remain available. On a supported text engine `LayoutText("")` now returns a transparent editable line. A trailing line break leaves a final editable line. Check the source string directly if an application previously relied on an empty layout error. Core editing and simulation need no new runtime packages.

## 1.1.0 · 2026-12-25

See the [desktop guide](../README.md), [API index](../Reference/README.md) and [verification record](Roadmap.md#11-verification) for runnable examples and platform coverage.

* Added [portable keyboard input and event loop controls](../Modules/EventLoop.md). Bind logical or physical keys, match primary shortcuts, wake the UI from a worker, schedule a deadline and request coalesced redraws.
* Added [native file and directory dialogs](../Modules/Window.md#choose-files-and-directories) and [window management](../Modules/Window.md#observe-and-restore-windows) including observed state, transient parents, aspect constraints and monitor-aware placement. Check backend capabilities before requesting optional operations.
* Added [Core directories, host information and file I/O](../Modules/Core.md#find-a-settings-directory) with bounded byte and UTF-8 reads and optional atomic file replacement.
* Added [renderer initialization diagnostics](../Modules/Renderer.md#diagnose-initialization) with explicit failures, automatic fallback reasons and available device information. The system viewer also builds without Renderer.
* Added optional [DataFormats](../Modules/DataFormats.md) for JSON, a YAML configuration subset, typed TOML and streaming CSV/TSV. Enable `DUNE_DATA_FORMATS` and link `Dune::DataFormats`. The built-in codecs can be disabled independently.

* Added [automatic renderer selection and discovery](../Modules/Renderer.md#choosing-a-backend) with `RendererBackend::Auto`, `Renderer::IsBackendSupported` and `Renderer::AvailableBackends`. Both constructors still default to Software. Existing enum values are unchanged. Add `Auto` to exhaustive switches over backend requests. `GetCapabilities().backend` always reports the concrete implementation.

### Upgrading from 1.0

Rebuild clients and libraries together. `EventKey` preserves its original five aggregate arguments, including both native codes. New fields affect structured bindings and the layouts of event, input and capability types. Update exhaustive event visitors for `EventWindowRedraw`, `EventWindowExposed`, `EventWindowMinimized` and `EventWindowRestored`. Committed text still arrives separately. Existing applications can keep using `WaitEvent` and `PollEvent`.

On Linux, CMake discovers GIO for the [file chooser portal](../Backends/Window.md#native-dialogs) when available. Static consumers of a portal-enabled Window build need the same development package. A build without GIO or a session without the required portal returns `Unsupported` for the unavailable dialog. DataFormats defaults to off and adds no parser package requirement.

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
* Grouped related techniques in the former Displays, MultipleWindows, Projection and Font examples. See the [current applications](../../Examples/README.md) for available targets.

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

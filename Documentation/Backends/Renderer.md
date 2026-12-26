# Renderer backend matrix

See the [renderer guide](../Modules/Renderer.md) for coordinates, ownership and usage. Runtime evidence below covers the macOS Apple M5 development host. “Tested” means the automated cases exercised that operation, without implying exhaustive visual or driver coverage.

| Feature | Software | Metal | Direct2D + D3D11 | Vulkan |
| --- | --- | --- | --- | --- |
| [Runtime discovery](../Modules/Renderer.md#choosing-a-backend) | Always available | Tested on macOS | Source only | Tested on macOS |
| [Auto selection](../Modules/Renderer.md#choosing-a-backend) | Fallback tested offscreen on macOS | Preferred on macOS, tested | Preferred on Windows, unverified | Preferred on Linux, unverified |
| [Device diagnostics](../Modules/Renderer.md#diagnose-initialization) | Empty metadata and fallback tested on macOS | Apple M5 name and vendor tested offscreen, no driver field | DXGI adapter name, vendor and [driver version](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiadapter-checkinterfacesupport) where available, unverified | Apple M5 name, vendor and raw driver version tested offscreen on macOS |
| Offscreen rendering | Tested on macOS | Tested | Source only | Tested on macOS |
| Window presentation | AppKit smoke tested. Win32, X11 and Wayland code unverified on target. | AppKit smoke tested | Source only | Tested on macOS |
| RGBA8 and [13 blend modes](../Modules/Renderer.md#blend-modes), including coverage-aware masks | Tested | Tested | Source only | Tested on macOS |
| Affine transforms, split-screen cameras, nested scissors | Tested | Tested | Source only | Tested on macOS |
| Rounded rectangles, ellipses, polylines, cubic curves and polygon fills | Tested | Tested | Source only | Tested on macOS |
| Styled strokes, repeating dashes, nested even-odd path clips | Tested on macOS | Tested | Source only | Tested on macOS |
| Indexed triangles, two-stop gradients, four-sample shape coverage | Tested | Tested | Source only | Tested on macOS |
| Texture uploads, subregion writes, render targets, readback | Tested | Tested | Source only | Tested on macOS |
| Nearest and linear filtering, atlas frames, nine-slice | Tested | Tested | Source only | Tested on macOS |
| Per-axis clamp, repeat and mirrored repeat | Tested | Tested | Source only | Tested on macOS |
| Full mip chains and whole-texture trilinear filtering | Tested | CPU generation and Metal filtering tested | Source only | Tested on macOS |
| [Renderer::DrawGUI](../Modules/GUI.md#drawing-an-overlay) | Joined button edges, focus, selection, clipping and live AppKit presentation passed | Same pixel checks and live Studio passed | Source only | Same pixel checks with Pango on macOS and SDK 1.4.370.0 passed |
| [The Crossing](../../Examples/README.md#the-crossing) | Headless and AppKit tested | Headless and AppKit tested | Source only | Tested on macOS |
| [Automatic batching](../Modules/Renderer.md#automatic-batching) | Immediate, one draw per batch | Up to 21 mixed-size draws and instancing tested | Source only | Tested on macOS |
| Four RGBA8 formats, dynamic masks, multiple contours, pixel-perfect views and anisotropic taps | Tested | Tested | Source only | Tested on macOS |
| [Shader bodies, hardware coverage and vsync control](../Modules/Renderer.md#color-masks-and-effects) | Unavailable | MSL, hardware coverage and CAMetalLayer setting tested | HLSL and DXGI presentation interval, no hardware MSAA | HLSL with optional shaderc, immediate mode if supported, no hardware MSAA |

The portable CPU path has no graphics API requirement. AppKit software presentation keeps a snapshot on a CALayer. X11 copies to an XImage for TrueColor visuals. Win32 transfers a top-down DIB. The latter two presenters discard alpha, so use an opaque background. X11 protocol errors can arrive asynchronously after `EndFrame()`. The X11 presenter has passed a syntax check against local Xlib headers only. Win32 compilation and both native runtime checks remain outstanding.

Wayland passes a physical-size snapshot to the Window backend. It lazily allocates up to three premultiplied ARGB8888 shared memory buffers. Only a compositor release permits reuse. A resize during submission reports `InvalidArgument` for stale dimensions. Sustained backpressure can report `InvalidState` after 100 ms. Pump events and retry with a fresh frame. Renderer-side dispatch passed a syntax check. Native Linux compilation and runtime validation are pending.

The Metal implementation requires Apple GPU family 4 or newer with tier 2 read-write textures and shared texture storage. It compiles built-in compute kernels at initialization. Hardware presentation converts into a premultiplied BGRA drawable. Texture dimensions are limited to 16,384 per axis, subject to device memory. Only `RendererBackend::Auto` allows a retry with Software during construction.

All rasterizers implement [styled strokes and path clips](../Modules/Renderer.md#styled-strokes-and-path-clips). Tests cover long lines and polygons entering the frame from far outside the viewport, signed dash offsets, closed seams, short segments, translucent overlap, clipping of sprites and antialiased shapes, stack limits and Metal geometry beyond the 4 KiB inline limit. Windows and Linux share the software implementation and await native testing.

Metal retains up to four shared large-stroke buffers. A buffer stays unavailable for reuse until its command buffer completes. New frames release sampled bindings. `GetCapabilities` reports working format, mask and tap limits, instancing and device-dependent features. Presentation timing, physical display behavior and device loss still require hardware-specific tests.

## Native compute backends

[Direct2D](../../Source/Renderer/Direct2D.cpp) requires a Windows hardware D3D11 device at feature level 11.0. [HLSL](../../Source/Renderer/Raster.hlsl) computes the same packed RGBA8 results as the CPU reference. Only window renderers create DXGI swapchains. A same-device [DXGI surface](https://learn.microsoft.com/en-us/windows/win32/api/d2d1_1/nf-d2d1_1-id2d1devicecontext-createbitmapfromdxgisurface%28idxgisurface_constd2d1_bitmap_properties1_id2d1bitmap1%29) transfers associated display pixels to Direct2D. Texture dimensions are capped at 8,192 per axis. On macOS, both shader entry points compiled with DXC’s 2018 and 2021 HLSL dialects and with glslc. Both Vulkan outputs passed SPIR-V validation. Windows must still verify the runtime shader model 5 compiler, resize, presentation and readback.

[Vulkan](../../Source/Renderer/Vulkan.cpp) requires Vulkan 1.1, ten storage-buffer bindings, coherent host-visible memory and a hardware compute queue. The square texture limit is derived from the storage range, capped at 16,384. A [window surface](../../Source/Renderer/VulkanSurface.cpp) additionally needs that queue to present, swapchain support, an RGBA8 or BGRA8 sRGB-space format, and transfer-destination images. FIFO is the default. Disabling vsync requires Immediate mode. Two fenced slots hold commands, one MiB of upload space each and up to 512 dispatches each. A full slot submits without discarding the active target. Presentation uses [one completion semaphore per swapchain image](https://docs.vulkan.org/guide/latest/swapchain_semaphore_reuse.html). The implementation accepts Xlib, Wayland and, for SDK testing, Apple and Win32 hosts.

A transfer or presentation error includes the native diagnostic. Pump events after an extent change and redraw at the current framebuffer size. A lost surface or device needs a fresh renderer and new resources. Readback tests inspect the offscreen target before desktop composition. See [native verification](../Development/Verification.md#native-graphics).

## Codecs and text

| Service | Scope | Evidence and limits |
| --- | --- | --- |
| ImageIO import and PNG export | macOS SDK | [PNG, BMP, GIF, baseline and progressive JPEG, TGA and Radiance HDR](../../Tests/Fixtures/Images.md) passed file, memory and stream tests, including pixel checks, truncated headers and resource limits. PNG round-trip passed. GIF returns the first frame only. Color conversion may round low-alpha channels. No automatic EXIF rotation. Native WebP support without libwebp depends on the system. |
| stb_image | Required automatically by Renderer on Windows and Linux. See [package discovery](../Guides/Build.md#automatic-backend-selection). | PNG, JPEG, BMP, TGA, GIF and HDR converted to RGBA8. No ICC conversion. `stb_image_write.h` beside `stb_image.h` enables PNG export. The pinned headers passed the portable suite on macOS. On GCC and non-MSVC Clang, [the stb translation unit](../../Source/Renderer/Stb.cpp) uses `-fwrapv` for the integer JPEG transform. Malformed files can produce garbage pixels. Native Windows and Linux tests pending. |
| [WebP](../../Source/Renderer/WebP.cpp) | Optional libwebp and libwebpdemux on all platforms | Still images and the first composited animation frame. Exact lossless export preserves hidden RGB. CMake and pkg-config detection passed on macOS. |
| [QOI](../../Source/Renderer/Qoi.cpp) | Portable file output and file, stream and memory import | macOS tests covered [all six chunk types](../../Tests/Fixtures/Images.md), linear RGB conversion, bounds, malformed streams and lossless RGBA round trips. Windows and Linux execution pending. |
| CoreText | macOS SDK | Tested mixed scripts, UTF-16 hit testing, UTF-8 editing geometry, TTF, OTF, TTC face selection, variable weights, glyph metrics, atlas reuse, outlines and shadows. |
| [DirectWrite](../../Source/Renderer/DirectWrite.cpp) | Current Windows SDK | Installed families, [private memory font loader](https://learn.microsoft.com/en-us/windows/win32/api/dwrite_3/nf-dwrite_3-idwriteinmemoryfontfileloader-createinmemoryfontfilereference) via IDWriteFactory5, axes via IDWriteTextLayout4, shaped run visitor, cluster-based editing and single-tint WIC glyphs. Native tests pending. |
| [Pango](../../Source/Renderer/Pango.cpp) | Optional Linux PangoCairo and PangoFT2 ≥ 1.50, HarfBuzz ≥ 2.6, Fontconfig | Alternate macOS build tested the FreeType backend with private font files, variables, metrics, atlas, bidi, editing geometry, alignment and rasterization. Linux memfd and native font matching pending. |

[Text editing geometry](../Modules/Renderer.md#editing-geometry) combines Core grapheme boundaries with visual positions from the native engine. [CoreText](../../Source/Renderer/AppKit.mm) enumerates logical caret edges, [Pango](../../Source/Renderer/Pango.cpp) walks character extents with run direction and [DirectWrite](../../Source/Renderer/DirectWrite.cpp) queries cluster hit-test metrics and per-line baselines. When a ligature supplies only one advance, the [shared geometry code](../../Source/Renderer/TextEditing.cpp) subdivides it between grapheme boundaries. A private zero-width marker supplies otherwise missing empty lines on engines that need it. Its glyphs and indices stay outside the public document. [TextEditing](../../Tests/TextEditing.cpp) passed on macOS with CoreText and a separate Pango build. Repeat the checks with native Linux fonts and DirectWrite.

On Linux an anonymous descriptor under `/proc/self/fd` provides the file interface required by an isolated Fontconfig map. The layout keeps the descriptor open. No user font is installed or registered globally. The macOS validation path uses an anonymous temporary file under `/dev/fd`. Pango and DirectWrite rasterize single-tint coverage. CoreText uses the native paragraph colors. All atlases use white alpha masks.

Without a suitable codec or text backend the corresponding operation reports `ErrorCode::Unsupported`. No codec, font or window is initialized to create and modify an ordinary CPU image.

## CPU image processing

All drawing backends share [Image operations](../../Source/Renderer/ImageProcessing.cpp). The [photo example](../../Examples/Renderer/Photo.cpp) needs no GPU, window or camera. The [webcam preview](../../Examples/Renderer/Webcam.hpp) uses the same filters before uploading each frame. See [CPU image processing](../Modules/Renderer.md#cpu-image-processing) for edge, alpha and color rules.

| Operation | Implementation and limits |
| --- | --- |
| Crop, flip, resize and rotate | Pixel copies retain hidden RGB. Linear sampling blends premultiplied colors in linear light. Resize clamps edges. Rotation samples transparent black outside the source. |
| Grayscale, brightness, contrast, gamma and histogram | Grayscale uses linear luminance. Adjustments use straight sRGB channels. Histograms include hidden RGB and count alpha separately. |
| Convolution and sharpening | Clamp edges, account for neighbor opacity and preserve center alpha. Require finite weights and odd kernel dimensions up to 15 × 15. |

Image-producing edits validate default image limits and return independent storage. Scratch space is constant. [ImageProcessing](../../Tests/ImageProcessing.cpp) and [Webcam](../../Tests/Webcam.cpp) passed with synthetic inputs on macOS. A high-resolution live feed can drop frames when conversion or filtering outruns the frame budget.

## Webcam and font selection

These [camera](../Modules/Camera.md) and [font](../Modules/Renderer.md#system-fonts-and-font-picking) services are independent of the chosen drawing backend.

| Host | Video frames | System fonts | Verification |
| --- | --- | --- | --- |
| macOS | [AVFoundation](../../Source/Renderer/CameraApple.mm), BGRA | CoreText catalog and AppKit dialog | Before 1.3, a camera delivered a 1920 × 1080 image and [live Metal preview](../../Examples/Renderer/Webcam.cpp) on Apple silicon. Installed faces and the font dialog were also tested. Physical 1.3 capture checks remain open. |
| Windows | [Media Foundation](../../Source/Renderer/CameraWindows.cpp), RGB32 | DirectWrite catalog and Win32 dialog | Native build and runtime pending. |
| Linux X11 and Wayland | [V4L2](../../Source/Renderer/CameraLinux.cpp), progressive YUYV or MJPEG | Pango discovery and programmatic selection. No native dialog. | Pango tested on macOS. Linux devices and desktop packages pending. |

[Camera mode negotiation](../Modules/Camera.md#choose-a-mode) distinguishes the requested native encoding from the converted, top-down RGBA8 image. Exact requests reject substitutions. Queue depth is a preference. Query the actual depth and [capture timing](../Modules/Camera.md#capture-time-and-loss) on the stream. An unavailable [control](../Modules/Camera.md#camera-controls) returns `Unsupported`.

| Adapter | Buffering and timing | Control limits |
| --- | --- | --- |
| AVFoundation | Retains the newest BGRA buffer by default. Counts evictions and late-frame notices. Uses the session clock on macOS 12.3 or later when available, otherwise callback arrival. | Offers automatic and locked focus, exposure and white balance where both states are available. Other numeric controls are unavailable through this adapter. |
| Media Foundation | Queues asynchronous reads, one by default. Uses arrival estimates. A stream tick signals a gap and a format change requires reopening. | Requires the selected source to expose camera control or video processing interfaces. Native mode probes may open the source. |
| V4L2 | Requests four mapped buffers by default. Tracks sequence gaps and uses monotonic timestamps when available, otherwise dequeue time. Stepwise mode lists show representative values. | Requires single-plane streaming and device access. Driver control flags can make a setting inactive, automatic or read-only. |

[Camera](../../Tests/Camera.cpp) and [CameraDevices](../../Tests/CameraDevices.cpp) passed on macOS with simulated streams and snapshots. A separate probe used synthetic AVFoundation sample buffers. Media Foundation and V4L2 probes used substitute interfaces on macOS. Repeat the [native checks](../Development/Verification.md#webcam-capture) with actual devices before drawing conclusions about permissions, format negotiation, control restoration or unplug behavior.

## Verification

The independent [Renderer test](../../Tests/Renderer.cpp) verified camera, polygon clip and mask restoration on Software, Metal and Vulkan. It also checked shader bindings and parameters on backends with custom shaders. [DrawGUI](../../Tests/DrawGUI.cpp) checks pixel-center scissors, single shared dividers around a selected segment, full focus strokes at group edges and shaped text selection at scales 1, 1.25, 1.5 and 2, ordered drawing, movement of the renderer, foreign images, mixed-direction text, eviction of oversized text runs and preservation of scene transforms, clips, alpha masks and blending. [LiveGUI](../../Tests/LiveGUI.cpp) submits a panel over a scene, supplies synthetic composition and checks automatic text layout, explicit overrides and renderer replacement. The [Studio test](../../Tests/GUIShowcase.cpp) draws at 1× and 1.25×, including a narrow, high-contrast workspace with larger text. The [showcase](../../Examples/GUI/Showcase.cpp) also ran with Pango and Vulkan on macOS. Native DirectWrite, D3D11 and both Linux presentation protocols still require their own hosts. GUI layout and event replay remain available without Renderer. A missing [text engine](#codecs-and-text) leaves drawn text unavailable.

A headless software build requires only the normal Dune platform development tools.

```sh
cmake -S . -B Build/RendererChecks -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DDUNE_RENDERER=ON -DDUNE_BUILD_TESTS=ON -DDUNE_BUILD_EXAMPLES=ON
cmake --build Build/RendererChecks
ctest --test-dir Build/RendererChecks --output-on-failure -R '^(Renderer|Camera|CameraDevices|ImageProcessing|Webcam|SystemFonts|TextEditing)$'
Build/RendererChecks/Examples/DuneRendererFont --list
Build/RendererChecks/Examples/DuneRendererTextureSampling Build/RendererChecks/Sheet.qoi
```

On Windows run `Renderer` and `DuneRendererFont` with the SDK and stb available. Check the same tests with static and shared builds. The tests compare each padded paragraph against its natural bitmap on the same host, with separate checks for tint, spacing, invalid input, memory fonts and variable axes. Font substitution and exact rasterization can vary by host. Check the Windows example with an existing COM apartment and on a fresh worker thread to verify application ownership.

On an Apple GPU with a logged-in desktop session, enable the extra checks.

```sh
cmake -S . -B Build/RendererChecks -DDUNE_TEST_LIVE=ON
cmake --build Build/RendererChecks
ctest --test-dir Build/RendererChecks --output-on-failure -R 'Renderer|Metal|Presentation'
```

The Metal, Vulkan and Direct2D test programs each run the same frame and resource checks as software and compare a 48 × 48 mixed scene to the CPU reference with one byte of tolerance per channel. The presentation smoke tests submit ten frames and resize a live window and check target readback. They do not capture the desktop compositor's output. See [import fuzzing](../Development/Verification.md#import-fuzzing) for the six image seeds and [the verification log](../Development/Roadmap.md#verification-log-and-handoff) for results. Inspect [the interactive example](../../Examples/Renderer/Window.cpp) separately for resizing, display scaling and subjective visual quality.

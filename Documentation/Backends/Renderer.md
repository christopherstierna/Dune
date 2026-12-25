# Renderer backend matrix

See the [renderer guide](../Modules/Renderer.md) for coordinates, ownership and usage. Runtime evidence below covers the macOS Apple M5 development host. “Tested” means the automated cases exercised that operation, without implying exhaustive visual or driver coverage.

| Feature | Software | Metal | Direct2D + D3D11 | Vulkan |
| --- | --- | --- | --- | --- |
| [Runtime discovery](../Modules/Renderer.md#choosing-a-backend) | Always available | Tested on macOS | Source only | Tested on macOS |
| [Auto selection](../Modules/Renderer.md#choosing-a-backend) | Fallback tested offscreen on macOS | Preferred on macOS, tested | Preferred on Windows, unverified | Preferred on Linux, unverified |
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
| CoreText | macOS SDK | Tested mixed scripts, UTF-16 hit testing, TTF, OTF, TTC face selection, variable weights, glyph metrics, atlas reuse, outlines and shadows. |
| [DirectWrite](../../Source/Renderer/DirectWrite.cpp) | Current Windows SDK | Installed families, [private memory font loader](https://learn.microsoft.com/en-us/windows/win32/api/dwrite_3/nf-dwrite_3-idwriteinmemoryfontfileloader-createinmemoryfontfilereference) via IDWriteFactory5, axes via IDWriteTextLayout4, shaped run visitor and single-tint WIC glyphs. Native tests pending. |
| [Pango](../../Source/Renderer/Pango.cpp) | Optional Linux PangoCairo and PangoFT2 ≥ 1.50, HarfBuzz ≥ 2.6, Fontconfig | Alternate macOS build tested the FreeType backend with private font files, variables, metrics, atlas, bidi, alignment and rasterization. Linux memfd and native font matching pending. |

On Linux an anonymous descriptor under `/proc/self/fd` provides the file interface required by an isolated Fontconfig map. The layout keeps the descriptor open. No user font is installed or registered globally. The macOS validation path uses an anonymous temporary file under `/dev/fd`. Pango and DirectWrite rasterize single-tint coverage. CoreText uses the native paragraph colors. All atlases use white alpha masks.

Without a suitable codec or text backend the corresponding operation reports `ErrorCode::Unsupported`. No codec, font or window is initialized to create and modify an ordinary CPU image.

## Webcam and font selection

These [camera](../Modules/Camera.md) and [font](../Modules/Renderer.md#system-fonts-and-font-picking) services are independent of the chosen drawing backend.

| Host | Video frames | System fonts | Verification |
| --- | --- | --- | --- |
| macOS | [AVFoundation](../../Source/Renderer/CameraApple.mm), BGRA | CoreText catalog and AppKit dialog | 1920 × 1080 capture, [live Metal preview](../../Examples/Renderer/Webcam.cpp), synthetic frames, installed faces and live dialog tested on Apple silicon. Denial and hot unplug pending. |
| Windows | [Media Foundation](../../Source/Renderer/CameraWindows.cpp), RGB32 | DirectWrite catalog and Win32 dialog | Native build and runtime pending. |
| Linux X11 and Wayland | [V4L2](../../Source/Renderer/CameraLinux.cpp), progressive YUYV or MJPEG | Pango discovery and programmatic selection. No native dialog. | Pango tested on macOS. Linux devices and desktop packages pending. |

## Verification

A headless software build requires only the normal Dune platform development tools.

```sh
cmake -S . -B Build/RendererChecks -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DDUNE_RENDERER=ON -DDUNE_BUILD_TESTS=ON -DDUNE_BUILD_EXAMPLES=ON
cmake --build Build/RendererChecks
ctest --test-dir Build/RendererChecks --output-on-failure -R '^(Renderer|Camera|SystemFonts)$'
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

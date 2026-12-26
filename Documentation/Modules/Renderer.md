# Renderer

Enable `DUNE_RENDERER=ON`, link `Dune::Renderer` and include `<Dune/Renderer.hpp>`. The renderer links Window and its transitive Core dependency. Extended Math is optional. Windows and Linux builds [require stb](../Guides/Build.md#automatic-backend-selection) for image import. macOS selects ImageIO automatically. The [backend matrix](../Backends/Renderer.md) records supported operations and the tests performed on each host.

## A first frame

```cpp
#include <iostream>

#include <Dune/Renderer.hpp>

int main() try {
  dune::Renderer canvas{ dune::Size2u{ 240, 160 } };
  canvas.BeginFrame();
  canvas.Clear(dune::Color::White);
  canvas.SetAntialiasing(true);
  canvas.FillCircle({ 120, 80 }, 48, dune::Color::Blue);
  if (auto result = canvas.EndFrame(); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  std::cout << canvas.Statistics().candidatePixels << " pixels considered\n";
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
```

This offscreen example needs no window or display connection. Replace the first argument with a live `Window &` to present on supported platforms. Both constructors default to `RendererBackend::Software`.

| Example | What to try |
| --- | --- |
| [The Crossing](../../Examples/Renderer/Showcase.cpp) | Explore an animated composition. Press 1, 2 and 3 to see the layers. [Controls and export](../../Examples/README.md#the-crossing). |
| [Window](../../Examples/Renderer/Window.cpp) | Pass `--list-backends` to check availability or `--auto` to open a window and print the selected backend. |
| [TextureSampling](../../Examples/Renderer/TextureSampling.cpp) | Pass `sheet.qoi` for a comparison of addressing and filtering, or `--metal sheet.qoi` on a supported Mac. |
| [Photo](../../Examples/Renderer/Photo.cpp) | Make a [thumbnail](#cpu-image-processing) on the CPU and inspect its histogram. |
| [Webcam](../../Examples/Renderer/Webcam.cpp) | [Show live video](Camera.md#show-live-video) with a single texture. Press F to cycle CPU filters. |
| [Camera](../../Examples/Renderer/Camera.cpp) | [Capture a frame](Camera.md) to an `Image` and save or display it. |
| [Font](../../Examples/Renderer/Font.cpp) | [Choose a system font](#system-fonts-and-font-picking), load a private face or export a text sample. |

## Choosing a backend

Pass `RendererBackend::Auto` to try the platform GPU first. With a live window on the main thread, use the resulting capabilities to choose drawing options.

```cpp
dune::Renderer canvas{ window, dune::RendererBackend::Auto };
const auto caps = canvas.GetCapabilities();
if (caps.backend == dune::RendererBackend::Software) {
  std::cout << "Drawing on the CPU\n";
}
```

`Auto` tries Metal on macOS, Direct2D on Windows or Vulkan on Linux. It attempts the requested window or offscreen size directly. If the GPU backend is missing or cannot initialize that target, Dune writes the reason to stderr and retries once with Software. Invalid arguments, host memory exhaustion and software initialization failures still throw. A request for a specific backend always requires that implementation. A renderer keeps its [backend and resources](#frame-and-resource-contracts) for its lifetime, including after a presentation error.

For a settings menu, use `dune::Renderer::AvailableBackends()` to list concrete implementations in declaration order, starting with Software. To check a single option, use `dune::Renderer::IsBackendSupported(dune::RendererBackend::Vulkan)`. Unknown values return false. `Auto` is always supported as a selection policy and is omitted from the list.

GPU checks create and release a 1 × 1 offscreen renderer. They can compile shaders and query drivers. Run them when opening the settings menu and keep the result until you need to refresh it. The snapshot cannot predict [presentation support](../Backends/Renderer.md#native-compute-backends), larger surface limits or future device loss. You can construct an automatic renderer without probing first.

## Diagnose initialization

Use [Renderer::ProbeBackend](../../Include/Dune/Renderer.hpp) for an owned report from a temporary 1 × 1 offscreen renderer. For the actual surface, `Renderer::TryCreate` takes the same arguments as either constructor and returns `std::expected<Renderer, Error>`. Explicit requests stay strict. The factory reports `Unsupported` for a missing implementation, `InvalidArgument` for bad options or dimensions, `InvalidState` for a moved-from window and `Platform` for a native failure. Allocation failure can still throw.

```cpp
// Include <Dune/Renderer.hpp> and <iostream>. This probe requires no display.
auto probe = dune::Renderer::ProbeBackend(dune::RendererBackend::Auto);
if (!probe) {
  std::cerr << probe.error().Message() << '\n';
} else {
  if (probe->fallback) {
    std::cerr << probe->fallback->reason.Message() << '\n';
  }
  std::cout << probe->device.name.value_or("No adapter name") << '\n';
}
```

Call `renderer.Diagnostics()` on the renderer's thread to inspect the existing device. The result owns the original `requested` policy and actual `backend`. After an automatic retry, `fallback` identifies the failed GPU backend and contains its `Error`. The selection and warning still occur once, during construction. Adapter `name`, `vendor` and `driverVersion` are optional and absent for Software. Vulkan driver versions are raw decimal values whose encoding varies by vendor. See the [backend matrix](../Backends/Renderer.md).

`windowAttached` distinguishes a window target from an offscreen probe. Check `EndFrame()` separately for presentation errors. The [system information viewer](../../Examples/Window/SystemInfo.cpp) prints selection details, including unavailable fields. Pass `--metal`, `--direct2d`, `--vulkan` or `--software` to test an explicit request. On a desktop, add `--window` to submit a live frame and close the window when done.

```sh
cmake --preset renderer
cmake --build --preset renderer --target DuneWindowSystemInfo
Build/Presets/renderer/Examples/DuneWindowSystemInfo
```

## The Crossing

[Build and run the showcase](../../Examples/README.md#the-crossing) to see these passes together.

1. [Generate the sky](../../Examples/Renderer/Showcase/Artwork.hpp). A CPU image shades a sphere and projects cloud bands over it. Upload it once and build its mip chain. Draw the planet's rings into a separate transparent texture with `DestinationOut` holes. Sample one half behind the planet and one in front. The globe uses trilinear filtering and the ring atlas uses linear sampling.
2. **Cache the landscape.** Layer gradients and silhouetted mountains, then clip ripples to the river's Bézier contour. Tile a small noise texture with `Repeat` and `Overlay` to give the surface a grain. Draw the settlement and plants into a separate foreground target. Every target frame ends before its texture is sampled.
3. **Assemble the airship.** Use a path clip for the fabric panels, `Multiply` for the underside and `Screen` for the highlight. Render at twice its nominal size. Generate mipmaps after the final draw to keep the fine details stable as the sprite moves.
4. [Compose the frame](../../Examples/Renderer/Showcase/Scene.hpp). Fit the camera to a centered viewport. Animate the ship transform, the dashed wake's stroke offset, engine glow and reflections. Apply different pointer offsets to the airship and the foreground. All textures belong to the same renderer. The title counts only the current frame's draws.

## Frame and resource contracts

* Keep the renderer on one thread. Use the application main thread when attached to a window. The window must remain alive at the same address until renderer destruction. Use one presenter per window.
* `BeginFrame()` selects the default surface and follows current window framebuffer dimensions. A resize recreates the surface with transparent pixels. Skip frames while a window has no drawable area. `BeginFrame(target)` selects a render texture and retains it through the frame.
* Each frame starts with identity transform, full clip, source-over blending and single-sample coverage. Pixel contents persist until cleared or resized. `Clear` ignores drawing state. Nested frames and unmatched pops throw `std::logic_error`. Invalid geometry, foreign textures and feedback loops throw `std::invalid_argument`. Earlier successful draws remain after a parameter error.
* `EndFrame()` submits work and returns an expected result. The frame closes even on presentation failure. Device loss on Metal can also surface later at readback, update or the following frame. Recreate the renderer and all its textures from application-owned source images on device failure. There is no automatic replacement of a failed device.
* `Image` owns ordinary top-down CPU pixels. Copies are deep. `CreateTexture` snapshots an image. `Texture` copies share one resource. Each `Sprite` retains its texture. A `RenderTexture` exposes the same resource for sampling via `AsTexture()`. Rendering into a texture while sampling it is forbidden. Use two targets for feedback effects.
* Textures retain a shared identity distinct from the renderer address. Moving a renderer preserves its texture associations. Releasing texture handles after renderer destruction is safe. Using one in a different renderer fails even if the original renderer's address is reused. Only destruction and reassignment are valid on a moved-from renderer.
* `UpdateTexture` and `ReadPixels` work between frames and synchronize outstanding GPU work as needed. Reuse resources and avoid readback inside a hot loop. For a screenshot, check the result of `ReadPixels()` and pass the image to `SaveQoi` on any platform or `SavePng` with ImageIO or the portable stb writer.

## Drawing an overlay

Call `PushOverlay` inside an active frame to draw in target pixels across the full target, even under a camera, nested path clips, a mask or a custom shader. The fresh state uses the identity transform and source-over blending. `PopOverlay` restores the previous stacks, masks, blend mode, shader bindings and antialiasing. Pixel contents and statistics remain shared. Nested overlays work in last-in, first-out order. Popping an empty stack throws `std::logic_error`. EndFrame discards remaining saved state.

```cpp
#include <Dune/Renderer.hpp>

int main() {
  using namespace dune;
  Renderer canvas{ Size2u{ 240, 160 } };
  canvas.BeginFrame();
  canvas.Clear(Color::White);
  canvas.PushTransform(Transform2D::Translation({ 60, 30 }));
  canvas.PushOverlay();
  canvas.FillRect({ 8, 8, 20, 20 }, Color::Blue);
  canvas.PopOverlay();
  canvas.FillRect({ 8, 8, 20, 20 }, Color::Red);
  canvas.PopTransform();
  return canvas.EndFrame() ? 0 : 1;
}
```

With both GUI and Renderer enabled, [`renderer.DrawGUI(ui)`](GUI.md#drawing-an-overlay) handles this pair and applies the GUI's content scale automatically. Call it after `ui.EndFrame()` while the renderer frame is active. You can also pass a completed `GUIFrame` to `DrawGUI`. For [text geometry](#editing-geometry), `ui.BeginFrame(window, events)` uses the renderer attached to the window. Offscreen, set `GUIInput::text` to `&renderer.GUIText()`.

## Drawing conventions

Positions are physical pixels, with (0,0) at top left and positive y downward. Pixel centers are half-integers. For logical coordinates push a uniform scale from `Window::ContentScale()`. The rightmost transform applies first. `WorldToScreen` and `ScreenToWorld` use the current stack during the frame. `PushClip` intersects a half-open **pixel** scissor with its parent, independent of the transform. Drawing rejects singular transforms and extreme coordinates or inverse coefficients above 10¹⁵ in absolute value. Use smaller coordinates for pixel precision.

Use `SetCamera` to replace the base transform and viewport. It centers the selected world point on the viewport, applies the inverse camera rotation and scales world units into pixels. Zoom 2 maps one world unit to two physical pixels. A clockwise camera rotation turns the apparent scene counterclockwise. Complete any local transform and clip pushes before changing cameras. Draw a background rectangle to clear an individual viewport because `Clear` always affects the entire target. Use `ResetCamera` before drawing a screen overlay.

```cpp
const dune::Rectu left{ 0, 0, 120, 160 };
dune::Camera2D camera{ .center = { 12, 4 }, .zoom = 2 };
canvas.SetCamera(camera, left);
canvas.FillCircle({ 12, 4 }, 8, dune::Color::Red);
canvas.ResetCamera();
```

Outside a frame, `camera.ScreenToWorld(pixel, left)` converts an absolute framebuffer position to world units. Multiply the logical cursor position by the current window content scale first.

## Blend modes

Use `canvas.SetBlendMode(mode)` inside a frame. `canvas.GetCapabilities().SupportsBlendMode(mode)` reports support. All renderer backends implement the 13 modes. `BeginFrame` restores `SourceOver`. An unknown value throws `std::invalid_argument` and leaves the active mode unchanged. `Clear` always replaces the entire target.

By default, Dune stores straight-alpha RGBA8 and interpolates gradients in encoded sRGB. Choose another working space with the [format argument](#color-masks-and-effects). Blends and filtering operate in that working space using premultiplied intermediate values. Channel values are normalized to [0,1].

| Mode | Result inside the covered area |
| --- | --- |
| `SourceOver` | Draw over existing pixels. A transparent source leaves them unchanged. |
| `Replace` | Copy all source channels, including zero alpha. At antialiased edges, copy the source color with its opacity multiplied by coverage. |
| `Add` | Add the two premultiplied colors and their alphas, saturating each component at 1 before returning to straight alpha. |
| `Multiply`, `Screen`, `Overlay` | Blend overlapping channels by product, inverted product of complements, or a combination selected by the destination channel. Overlay multiplies below the midpoint and screens above it. |
| `Darken`, `Lighten`, `Difference`, `Exclusion` | In the overlap take the minimum, maximum, absolute difference or `s + d - 2sd` of source and destination channels. |
| `DestinationOver` | Place the source behind existing pixels. |
| `DestinationOut`, `DestinationIn` | Erase or retain the destination according to source opacity. Source RGB is ignored. |

The seven color modes from `Multiply` through `Exclusion` keep source-over alpha and blend only the overlap. For destination masks, let `a` be source opacity and `c` be coverage. Multiply destination alpha by `1 - c*a` for `DestinationOut` or `1 - c*(1-a)` for `DestinationIn`. Uncovered and clipped pixels stay unchanged. To mask a whole layer, draw a sprite that spans it, including transparent texels. [BlendModes](../../Examples/Renderer/BlendModes.cpp) draws into a transparent render target and places the result over a checkerboard.

## Automatic batching

Automatic GPU batches hold up to `GetCapabilities().maxBatchDraws` consecutive draws. Destination rectangles must be disjoint and the two sampled levels, active masks, shader bindings and clip coordinates must match. Dimensions can vary while the padded grid stays within twice the total covered bounds. A batch holds up to 512 geometry vertices. Large strokes use a separate buffer. Software renders immediately with a limit of one.

`DrawInstances(prototype, instances)` shares texture and sampling settings. Each `SpriteInstance` supplies its own position, origin, scale, rotation and tint. The batcher preserves order across instances, triangles and surrounding draws. `FillTriangles` accepts either a sequence of triples or indexed vertices. Check [Batching](../../Tests/Batching.cpp) for comparisons against explicit boundaries.

`Statistics().draws` counts nonempty operations, including clears. `Statistics().batches` includes the currently open group. Call `FlushBatch()` during a frame to force a boundary for comparisons. It neither commits the frame nor waits for hardware. The renderer ends the last group automatically before presentation. Run [Effects](../../Examples/Renderer/Effects.cpp) with `--metal` on a supported Mac to compare the counters with software.

## Color, masks and effects

`Renderer{size, backend, PixelFormat::Rgba8LinearPremultiplied}` selects linear-light blending and associated storage. `Rgba8Linear` retains straight alpha. `Rgba8SrgbPremultiplied` associates encoded channels. Public `Color` and `Image` values, texture updates and readbacks stay straight sRGB. Eight-bit linear storage loses precision near black and association loses color precision at low opacity. Zero alpha cannot preserve hidden RGB in associated formats. `Image::FromPixels` and `CopyPixels` convert RGBA or BGRA buffers with an optional byte stride. Row padding is untouched.

Use `PushAlphaMask(texture)` to multiply coverage by the alpha of a texture matching the active target in size. Up to four masks multiply, independently of local transforms. Pair each with `PopAlphaMask()`. Sampling the target itself is invalid. `Clear` bypasses clips, masks and effects. A new frame resets them. For soft edges, `image.Blurred(sigma)` convolves premultiplied linear channels with a separable Gaussian using clamped borders. `ApplyColorMatrix` applies four rows of RGBA weights and a normalized offset to straight encoded pixels.

On supporting window backends `SetVsync(false)` requests presentation without a vertical wait between frames. The compositor can still throttle presentation. `SetMultisampling(true)` during a frame enables four hardware shape coverage samples on supported Metal devices. It resolves a coverage mask before one center color evaluation. Sprites still use the selected texture filter. `SetAntialiasing` provides portable four-point coverage.

Compile trusted Metal function bodies with `CreateShader` between frames. The function returns a `float4` and receives straight working-space `color`, framebuffer `pixel`, shape-space `local`, four `uniforms` vectors and a read-only `image` for the first sampled texture level. A non-sprite uses a fallback texel. Direct2D and Vulkan with shaderc accept an HLSL function body returning `float4` with the same `color`, `pixel`, `local` and `uniforms` names. Use `unpackColor(image[y * sourceSize.x + x])` for an HLSL texture lookup. Keep texture reads in range. Color runs after tinting and before coverage and compositing. `SetShader` copies parameters during a frame and `ResetShader` restores normal paint. Do not compile untrusted input. Check errors and `customShaders`. [Effects](../../Examples/Renderer/Effects.cpp) also works without programmable hardware.

## CPU image processing

Link `Dune::Renderer` and include [Image.hpp](../../Include/Dune/Renderer/Image.hpp). These edits work on ordinary RGBA pixels without a window, renderer instance or GPU. They return an independent image in `std::expected<Image, Error>`. The original stays available on success and failure.

The [Photo example](../../Examples/Renderer/Photo.cpp) takes a centered square crop, resizes it to 160 × 160, turns it clockwise, adjusts the tones and sharpens the result. Run it without arguments for a generated color chart. Supply an input and a destination to save a thumbnail. [SaveQoi](#import-and-typography) replaces an existing destination.

```sh
cmake --preset renderer
cmake --build --preset renderer --target DuneRendererPhoto
Build/Presets/renderer/Examples/DuneRendererPhoto
Build/Presets/renderer/Examples/DuneRendererPhoto Tests/Fixtures/Images/Chunks.qoi Build/Thumbnail.qoi
```

For example, reduce two opaque pixels to one and count its red value. Linear-light interpolation gives sRGB byte 188 for the midpoint between black and white.

```cpp
#include <iostream>
#include <Dune/Renderer/Image.hpp>

int main() {
  dune::Image pair{ { 2, 1 }, dune::Color::Black };
  pair.At({ 1, 0 }) = dune::Color::White;
  auto midpoint = pair.Resized({ 1, 1 });
  if (!midpoint) {
    std::cerr << midpoint.error().Message() << '\n';
    return 1;
  }
  std::cout << midpoint->Histogram().red[188] << '\n'; // 1
}
```

| Edit | Sampling, color and alpha rules |
| --- | --- |
| `Cropped({x,y,width,height})` | Copy the half-open rectangle in pixels, including hidden RGB. It must fit entirely inside the source. |
| `Flipped(FlipAxis::Horizontal)` | Mirror left to right. Use `Vertical` to exchange the top and bottom. All four bytes move together. |
| `Resized({width,height})` | Map pixel centers to the source with clamped edges. The default `ImageFilter::Linear` blends the four nearest samples in premultiplied linear light. Choose `ImageFilter::Nearest` to copy one exact pixel. For large reductions, blur the source first to reduce aliasing. |
| `Rotated(radians)` | Rotate clockwise about the center and expand to the enclosing integer size. Use the same filter choices as resize, with transparent black outside the source. Angles within 0.000001 radians of a multiple of 90° preserve exact pixel bytes. |
| `Grayscale()` | Compute luminance from linear RGB with weights 0.2126, 0.7152 and 0.0722, then encode to sRGB. Preserve alpha. |
| `Adjusted({.brightness = .05f, .contrast = 1.2f, .gamma = 1.1f})` | On each normalized straight sRGB channel, scale around 0.5 by contrast, add brightness, clamp to [0,1] and raise to the power 1/gamma. Preserve alpha. Brightness is in [-1,1], contrast is nonnegative, gamma is positive and all three are finite. |
| `Convolved(weights, {width,height})` | Supply one finite float per tap, row-major, with odd sides from 1 to 15. The first coefficient samples the bottom-right neighbor of the centered footprint. Edges clamp. Weights are unnormalized. Clamp the final linear RGB sum before converting to sRGB. |
| `Sharpened(amount)` | Add the center's difference from each of its four axial neighbors, scaled by a finite amount in [0,8]. The default is 1. The convolution edge and alpha rules apply. |
| `Histogram()` | Return 256 counts per channel as `red`, `green`, `blue` and `alpha`. Count all pixels, including RGB under zero alpha. An empty image has all-zero bins. |

Convolution and sharpening keep the center pixel's opacity. Before weighting each neighbor, blend its linear RGB over the center RGB using the neighbor's opacity. A fully transparent neighbor therefore contributes the center color, preventing hidden RGB from bleeding into visible pixels. For a blur that also softens the alpha boundary, use [Blurred](#color-masks-and-effects).

The new image-producing operations check the default [image limits](#import-and-typography) before allocating output. Invalid parameters or empty input give `InvalidArgument`. An output beyond 16,384 pixels on either axis or 33,554,432 pixels total gives `LimitExceeded`. Scratch space is constant. Runtime is linear in output pixels, multiplied by the number of taps for convolution. Histograms scan the source once.

In the [webcam preview](../../Examples/Renderer/Webcam.hpp), press F to cycle through mirror, grayscale, contrast, sharpen and the original frame. These filters operate on the captured image before texture upload. On high-resolution feeds, expensive filters can lower the preview frame rate. The preview does not save images.

## Texture sampling

Sprites default to nearest sampling with clamped edges. For pixel art call `SetPixelPerfect({320,180})` on a target at least that large. It returns a centered, integer-scaled viewport and clips to it. Clear the bars first and use integer sprite positions. `Image::ApplyAlphaMask` multiplies image opacity by an equally sized mask before uploading.

`Sprite::source` selects an integer frame in the texture and determines the sprite's unscaled size. `sampleRect` changes which texels appear inside that same area. Its coordinates are relative to the frame's upper-left corner, with texel centers at half-integer positions. Omit it for a one-to-one mapping. Use positive extents, finite edges from −4,194,304 through 4,194,304 and negative sprite scale for flipping.

```cpp
// Fill a 256 × 64 strip using four repetitions of one 64 × 64 atlas frame.
canvas.Draw(dune::Sprite{
    .texture = atlas,
    .source = dune::Rectu{ 64, 0, 64, 64 },
    .scale = { 4, 1 },
    .filter = dune::TextureFilter::Linear,
    .addressX = dune::TextureAddress::Repeat,
    .sampleRect = dune::Rectf{ 0, 0, 256, 64 } });
```

`addressX` and `addressY` independently select `Clamp`, `Repeat` or `MirroredRepeat`. Clamp extends the edge. Repeat wraps to the opposite edge. Mirrored repeat reverses every second tile and duplicates the edge texel at each turn. Nearest and linear filtering apply these rules to each lookup inside the selected frame, including negative offsets and bilinear taps at a seam. Adjacent atlas frames never contribute.

For minification, call `GenerateMipmaps(texture)` between frames and check the returned result. The renderer halves each dimension, rounding down to at least one, until it reaches 1 × 1. Each level uses an area-weighted average in premultiplied encoded sRGB and stores straight RGBA8. `MipLevelCount()` includes the original. A 1 × 1 texture already has a complete chain. A successful update or opening the render texture for drawing discards the lower levels for all aliases. Regenerate after finishing changes. Generation on Metal reads back once, reduces on the CPU and uploads each level. Reusing the chain avoids that synchronization.

`TextureFilter::Trilinear` samples two neighboring levels with bilinear filtering and blends in premultiplied space. The level is the base-two logarithm of the larger of the two screen-axis texel footprints, clamped to the available range. It accounts for the transform, camera and sampling rectangle. Use the entire texture with a complete chain. A missing chain or atlas subframe throws `std::invalid_argument`. Use nearest or linear filtering for nine-slice panels. See the [design decision](../Decisions/Index.md#007--texture-sampling-and-mipmap-lifetime).

`TextureFilter::Anisotropic` also requires a complete whole-texture chain. It estimates the major and minor texture-space footprint axes, chooses a level from the minor width with a tap budget, then averages up to eight trilinear samples along the major axis.

## Styled strokes and path clips

A `Path` holds a single contour. Pass an array of paths to `FillPath` or `PushClipPaths` for a single even-odd test across contours. Holes do not depend on winding. Each contour in a multi-contour operation consumes one additional vertex slot. Curves flatten to at most 4,096 segments each. Choose subdivisions to fit the operation's vertex budget. `FillPolygon` closes a contour and applies the even-odd rule. `Stroke` paints its segments, caps and joins as a single shape, including at self-intersections. The existing `DrawPolyline` and `DrawBezier` calls still draw separate round-capped segments, so translucent overlaps can darken.

During a frame, this draws a dashed curve through a triangular clip. Include `<array>` for the point and dash storage.

```cpp
const std::array mask{ dune::Vector2f{ 10, 90 }, dune::Vector2f{ 120, 10 },
                       dune::Vector2f{ 230, 90 } };
constexpr std::array lengths{ 12.f, 8.f };
dune::Path curve{ { 0, 60 } };
curve.CubicTo({ 80, 10 }, { 160, 110 }, { 240, 60 });
canvas.PushClipPath(mask);
canvas.Stroke(curve.Points(), { .width = 4, .cap = dune::StrokeCap::Round,
                                .join = dune::StrokeJoin::Round, .dashes = lengths },
              dune::Color::Blue);
canvas.PopClip();
```

* Widths, dash lengths and phase use local units before the transform. A positive offset starts farther along the pattern. Negative offsets wrap. Borrowed dash storage must survive the call. Use an empty pattern for a solid line or positive, finite on/off pairs. Each exposed dash end gets a cap. A painted interval crossing a corner gets a join.
* Butt caps end at the endpoint. Square and round caps extend by half the width. The default miter join falls back to a bevel when the tip distance exceeds `miterLimit` times the half-width. A round join follows a circular arc. For a closed contour the first and last painted intervals join when both touch the seam.
* `PushClipPath` copies transformed vertices into framebuffer space. Later transform changes leave the clip fixed. Each contour closes implicitly. Path and rectangle clips intersect in push order and share `PopClip`. Each shape sample must lie inside every clip. Sprites use the pixel center. `Clear` ignores all clips.
* Query `GetCapabilities()` for limits. A stroke accepts up to 4,096 input points, 256 dash lengths and 4,096 painted segments after splitting. Open strokes need two vertices and closed strokes need three after duplicate removal. Each polygon fill accepts 512 vertices. Up to eight simultaneous clip paths share a budget of 512 vertices, with at least three per path. Exceeding these limits throws before submission. Tiny dashes that cannot advance at the current distance are rejected.

## Import and typography

`ImportImage` takes a filesystem path, input stream or borrowed byte span. It decodes only the first frame. The default `ImageLimits` allows 64 MiB of input, 16,384 pixels per axis and 33,554,432 output pixels. The stream path buffers bytes with a checked running length. It reads at most one byte past the budget to detect oversized input. File paths with embedded NUL characters are rejected before native I/O. Metadata is checked before requesting decoded pixels, and output dimensions are checked again. These bounds cover Dune allocations and accepted dimensions. They cannot bound the decoder's internal scratch buffers or guarantee that a native decoder rejects every damaged asset. Keep the platform decoder current. See [available codecs](../Backends/Renderer.md#codecs-and-text).

Dune recognizes `qoif` data before platform decoding. [QOI](../../Source/Renderer/Qoi.cpp) import checks the complete chunk stream, expanded count and end marker before allocating pixels. Linear RGB inputs convert to sRGB. `SaveQoi(image, path)` streams lossless straight RGBA, preserving RGB under zero alpha. It replaces an existing file. Check for I/O errors, which may leave a partial file.

When libwebp and libwebpdemux are available, `ImportImage` checks the RIFF size and canvas dimensions before decoding a still or the first composited frame of an animation. `SaveWebP(image, path)` preserves every RGBA byte up to 16,383 pixels per axis. It returns `Unsupported` without these libraries. The portable codec does not apply profiles or orientation tags. `SavePng` uses ImageIO on Apple systems or the optional stb writer elsewhere. The stb path caps raw input at 256 MiB and row width at 4,194,303 pixels to keep the encoder’s per-row filter score representable. Encoders may allocate compressed output and scratch storage. Check the result before using the file.

### System fonts and font picking

`SystemFonts()` lists installed faces without opening a display. The sorted snapshot owns each family and style name. Call it again to refresh after installing or removing fonts. On Linux this requires the [Pango text backend](../Backends/Renderer.md#codecs-and-text). A system with no installed faces can return an empty list. Missing backend support returns `ErrorCode::Unsupported`.

Use the [Font example](../../Examples/Renderer/Font.cpp) with `--list` to see the names on this host. Try `--system "Helvetica" "Bold" Build/Label.qoi` with a family and style from your list. To make a selection in code, pass both names into the layout while the strings are alive.

```cpp
auto fonts = dune::SystemFonts();
if (!fonts) {
  std::cerr << fonts.error().Message() << '\n';
} else if (auto font = dune::FindSystemFont(*fonts, "Helvetica", "Bold")) {
  auto label = dune::LayoutText("Welcome", {
      .fontName = font->family, .pixelSize = 32, .fontFace = font->style });
  if (label) {
    auto image = label->Rasterize();
  }
}
```

`FindSystemFont` ignores ASCII case. Omit the style to prefer a regular face, with the first face in that family as a fallback. A missing family or explicitly requested style returns an empty optional. Keep the returned spelling when passing names to a backend. Setting `fontFace` requires a matching installed face, so a stale selection can return `Unsupported`. To allow substitution, use `fontName` alone. Missing glyphs still use native fallback. Use `faceIndex` for private font data and leave `fontFace` empty.

On the main thread, pass a live window to `PickFont` to open a modal dialog. Keep the window alive until the call returns. The dialog runs a nested native event loop. AppKit shows family and style menus with a preview. Windows shows the system font dialog for available scalable TrueType faces and converts the selection to DirectWrite names. Set the em size separately in Dune, even if the native dialog shows a size field. Try `DuneRendererFont --pick Build/Label.qoi` on either desktop.

```cpp
auto choice = dune::PickFont(window);
if (!choice) {
  std::cerr << choice.error().Message() << '\n';
} else if (*choice) {
  const auto &font = **choice;
  auto label = dune::LayoutText("Preview", {
      .fontName = font.family, .pixelSize = 24, .fontFace = font.style });
} // Cancelling leaves the optional empty.
```

The Pango backend has no native picker. `PickFont` returns `Unsupported` there. Use the same snapshot with your own controls or choose a face with `--system`. The catalog skips names that cannot be used by the layout API. It reports `LimitExceeded` above 65,536 entries or 16 MiB of name data before removing duplicates.

### Text layout

`LayoutText` takes UTF-8 without embedded NUL and returns a reusable paragraph. Specify an installed font name in `TextStyle::fontName` or provide borrowed TTF, OTF or collection bytes as `fontData`. The layout retains what it needs. Use a zero-based `faceIndex` with a collection. `FaceCount()` reports its size. CoreText, DirectWrite and optional Pango have different [version requirements](../Backends/Renderer.md#codecs-and-text). Missing installed fonts use system fallback. Native shaping handles script direction, combining marks, kerning and ligatures. The `kerning` and `ligatures` fields control optional features, subject to font and script support.

Set `pixelSize` to the em height in physical pixels. A nonzero `width` enables wrapping. A nonzero `height` sets the exact bitmap height. A paragraph too tall for the box returns `InvalidArgument`. Omitting either dimension uses its measured value.

```cpp
auto label = dune::LayoutText("Score", {
    .pixelSize = 24, .width = 180, .alignment = dune::TextAlignment::Center,
    .height = 64, .verticalAlignment = dune::VerticalTextAlignment::Center });
if (label) {
  const auto font = label->Metrics();
  const auto firstBaseline = label->CharacterPosition(0);
  auto bitmap = label->Rasterize();
}
```

`verticalAlignment` places the paragraph as one block. `Top` is the default. `Center` leaves an odd extra pixel below the text. `Bottom` puts all extra space above it. The padding stays transparent. `HitTest` maps points in the padding to the nearest line and rejects points outside the box. Character positions and hit tests use UTF-16 code-unit indices, which can differ from UTF-8 byte and grapheme offsets. Position queries return a baseline and use the primary caret in bidirectional text.

`Metrics()` returns the primary font's ascent, descent, suggested line gap, cap height and x-height in pixels. Use `CharacterPosition` to locate a specific line because fallback glyphs and added spacing can change its baseline. On Windows, explicit line spacing selects a uniform advance based on the primary font. Windows rasterization draws grayscale coverage to a software bitmap and applies the requested color. Neither measurement nor rasterization requires a window. Upload a rasterized image once and reuse the texture until text, scale or style changes.

Keep a layout and its aliases on one thread. A single layout accepts up to 1 MiB UTF-8, 32 MiB font data, 4096 bytes each for the font name and style, and 4096-pixel em size. Raster area is limited to the default image pixel and dimension budgets. Text must fit the constrained frame. Tight typographic extents may clip overhanging glyphs. No font files ship with Dune.

### Editing geometry

Use [TextLayout](../Reference/Renderer/Text.md#textlayout) with a [Core text buffer](TextBuffer.md) to keep selection in **UTF-8 byte offsets**. Build a layout after each edit or wrap-width change. Keep that layout for mouse movement, caret movement and drawing. The first editing query builds a geometry cache shared by copies of that layout. Keep the layout and its copies on the same thread.

`LayoutText("")` gives one editable line, no glyphs and a transparent raster. A final line break produces another editable line. `Lines()` returns borrowed visual lines in top-to-bottom order. Each line provides a half-open byte range excluding its line terminator, typographic bounds and a baseline. A soft wrap shares the same offset between the adjacent lines. A hard break leaves a gap for its UTF-8 bytes.

The following program needs `Dune::Renderer` with a [text backend](../Backends/Renderer.md#codecs-and-text). It runs without a window. The caret advances past the base letter and its combining accent to byte 3. The second line starts at byte 4.

```cpp
#include <iostream>

#include <Dune/Renderer/Text.hpp>

int main() {
  using namespace dune;
  auto layout = LayoutText("e\u0301\nDune", { .width = 240 });
  if (!layout) {
    std::cerr << layout.error().Message() << '\n';
    return 1;
  }
  auto next = layout->MoveCaret({}, CaretDirection::Right);
  if (!next || layout->Lines().size() != 2) {
    return 1;
  }
  std::cout << next->offset << ' ' << layout->Lines()[1].start << '\n';
}
```

* `ToUtf8(index)` converts UTF-16 code units to UTF-8 bytes. `ToUtf16(offset)` reverses that conversion. Both include the end of the string and reject out-of-range indices, split UTF-8 scalars or split surrogate pairs. These conversions work at **scalar** boundaries. Editing methods require **grapheme** boundaries, keeping a combining sequence or joined emoji together. Invalid editing positions return `std::nullopt`.
* `HitTestUtf8(point)` returns the nearest valid `TextCaret`. Convert logical pointer coordinates to layout pixels, subtract the drawing origin and account for scrolling first. The point must lie in the half-open pixel box. Vertical padding maps to the closest line.
* Keep both fields of `TextCaret`. At a soft wrap or change of direction, `{offset, true}` selects the preceding logical text's trailing edge and `{offset, false}` selects the following text's leading edge. If only one position exists both resolve to it. `MoveCaret` follows visual stops from left to right across each line, then onto the next line. Left reverses that order. Coincident positions on a line are skipped and movement stops at the outer edges. Use the buffer's logical navigation when reading order matters.
* `CaretBounds(caret)` returns a one-pixel-wide insertion rectangle. `SelectionRects(anchor, caret)` accepts byte offsets in either order and returns owned rectangles sorted by row and x. A selection across mixed right-to-left and left-to-right runs can yield several rectangles per row. A selected line break has a one-pixel marker. Equal offsets yield no rectangles. Clip highlights and carets to the editor viewport. Typographic bounds may extend slightly outside the raster, including the caret after the last glyph.

Run [DuneRendererEditor](../../Examples/Renderer/Editor.cpp) for the complete event loop. See [TextEditing tests](../../Tests/TextEditing.cpp) for reversed selections, empty paragraphs, bidirectional runs and wrap affinity. If the text backend is unavailable, `LayoutText` reports `Unsupported`. The Core buffer remains usable.

### Variations, effects and atlases

Inspect `layout.Axes()` for supported four-character OpenType tags, ranges and defaults. Set `style.variations` to a span such as `std::array{dune::FontVariation{"wght", 600}}` kept alive through the call. Use at most 32 distinct tags. Unknown axes return `Unsupported` and out-of-range values return `InvalidArgument`. `Glyphs()` borrows visual glyph metrics, including fallback face, source cluster, baseline position, advance and local ink box. Glyph IDs and face numbers are meaningful only in their own layout. One input character can yield several glyphs and several characters can share a glyph.

Use `layout.Rasterize({.outlineWidth=2, .shadowOffset={3,4}, .shadowBlur=2, .shadowColor={0,0,0,140}})` for a circular outline and soft drop shadow. Effects use the rendered alpha, including any foreground opacity. Both radii are limited to 32 pixels. Keep extra room around the text because effects are clipped to the layout box and do not alter hit testing.

For repeated single-tint text, keep the same layout or a copy. [GlyphAtlas](../../Source/Renderer/GlyphAtlas.cpp) packs individual shaped masks and caches repeated glyphs per face in that layout. Pack the page on the CPU before uploading. Keep placements and the uploaded texture to avoid more rasterization. Upload changed pages between frames. Each placement uses a rounded pixel origin and a transparent gutter. For exact native placement or multicolor glyphs, use paragraph rasterization.

```cpp
dune::GlyphAtlas page{{512, 256}};
auto label = dune::LayoutText("ABBA", {.pixelSize = 32}).value();
auto run = page.Add(label).value();
auto texture = canvas.CreateTexture(page.Page()).value();
canvas.BeginFrame();
canvas.DrawGlyphs(texture, run, {12, 8}, dune::Color::White);
canvas.EndFrame().value();
```

The default page is 1,024 × 1,024 pixels and the default entry limit is 4,096. A full page returns `LimitExceeded` and retains successful inserts. Start another page, or clear this one and rebuild all placements. Labels and the CPU atlas have no renderer dependency. The uploaded texture follows ordinary renderer identity rules.

## Implementation and extension

| Responsibility | Location |
| --- | --- |
| Public commands and resource types | [Renderer.hpp](../../Include/Dune/Renderer.hpp), [Image.hpp](../../Include/Dune/Renderer/Image.hpp), [Text.hpp](../../Include/Dune/Renderer/Text.hpp) |
| Automatic selection, initialization and discovery | [BackendSelection.hpp](../../Source/Renderer/BackendSelection.hpp), [Renderer.cpp](../../Source/Renderer/Renderer.cpp) |
| State machine, ownership, clipping, transforms, primitive bounds, dispatch | [Renderer.cpp](../../Source/Renderer/Renderer.cpp) |
| [Webcam acquisition](Camera.md) | [Camera.cpp](../../Source/Renderer/Camera.cpp), [conversion and waits](../../Source/Renderer/CameraCapture.hpp) |
| Camera transforms, compound geometry, sprite animation and nine-slice | [Drawing.cpp](../../Source/Renderer/Drawing.cpp) |
| Dash splitting, caps, joins and bounds hierarchy | [Stroke.cpp](../../Source/Renderer/Stroke.cpp) |
| Parameter layout, internal interfaces | [Internal.hpp](../../Source/Renderer/Internal.hpp) |
| Portable coverage, sampling, composition | [Software.cpp](../../Source/Renderer/Software.cpp) |
| Apple GPU commands and matching shader equations | [Metal.mm](../../Source/Renderer/Metal.mm) |
| Image budgets, stream and memory loading, text validation | [Image.cpp](../../Source/Renderer/Image.cpp) |
| CPU geometry, convolution, tone adjustments and histograms | [ImageProcessing.cpp](../../Source/Renderer/ImageProcessing.cpp), [reference tests](../../Tests/ImageProcessing.cpp) |
| Portable QOI import and output | [Qoi.cpp](../../Source/Renderer/Qoi.cpp) |
| ImageIO, CoreText and software layer | [AppKit.mm](../../Source/Renderer/AppKit.mm) |
| Editing geometry and Unicode offsets | [TextEditing.cpp](../../Source/Renderer/TextEditing.cpp), [native edge map](../../Source/Renderer/TextEditing.hpp) |
| Text contracts, installed face matching and effects | [Text.cpp](../../Source/Renderer/Text.cpp), [SystemFonts.hpp](../../Source/Renderer/SystemFonts.hpp) |
| Linux Pango, HarfBuzz and Cairo | [Pango.cpp](../../Source/Renderer/Pango.cpp) |
| Windows text layout and software bitmap rendering | [DirectWrite.cpp](../../Source/Renderer/DirectWrite.cpp) |
| Win32 DIB, X11 TrueColor transfer and Wayland presentation dispatch | [Desktop.cpp](../../Source/Renderer/Desktop.cpp) |
| Wayland shared memory and release callbacks | [WaylandBuffer.hpp](../../Source/Window/WaylandBuffer.hpp), [Wayland.cpp](../../Source/Window/Wayland.cpp) |

Prefer composing new primitives from existing draws when blend and coverage semantics agree. For a new coverage rule, calculate conservative local bounds, validate before dispatch and extend the CPU, MSL and HLSL rasterizers. Keep the host and Metal command layouts in lockstep. Each submitted shape covers a clipped rectangle of candidates. CPU work scales with rectangle area and, for polygon fills, edge count. Metal uses one dispatch per [batch](#automatic-batching) and one command buffer submission per frame. A serial encoder preserves order between groups. The counters exclude the separate presentation pass. Use the [benchmark](../Development/Verification.md#performance) to measure elapsed time.

For a new decoder, isolate platform dependencies, inspect encoded metadata before allocating, validate final dimensions and update the codec table. Extend the [image fixtures](../../Tests/Fixtures/Images.md) shared by [Renderer.cpp tests](../../Tests/Renderer.cpp) and [FuzzImage](../../Tests/FuzzImage.cpp). Check file, stream and memory imports, truncated inputs and limits. See the [backend verification guide](../Backends/Renderer.md#verification).

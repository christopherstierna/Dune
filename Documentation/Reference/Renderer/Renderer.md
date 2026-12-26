# Renderer · Dune Renderer

[API index](../README.md) · [Renderer guide](../../Modules/Renderer.md) · [Renderer/Window example](../../../Examples/Renderer/Window.cpp)

Link `Dune::Renderer` and include [`<Dune/Renderer.hpp>`](../../../Include/Dune/Renderer.hpp). Keep each renderer and its resources together. Window presentation runs on the main thread. Offscreen software drawing needs no display. Frame coordinates use physical pixels.

## RendererBackend

```cpp
enum class RendererBackend
```

A concrete implementation is required unless the caller opts into Auto.

| Enumerator | Contract |
| --- | --- |
| `Software` | Portable CPU rasterization. |
| `Metal` | Hardware compute pipeline on supported Macs. |
| `Direct2D` | Windows D3D11 compute with Direct2D presentation. |
| `Vulkan` | Vulkan 1.1 compute with native swapchain presentation when built with the SDK. |
| `Auto` | Try Metal on macOS, Direct2D on Windows or Vulkan on Linux, then Software. |

## RendererDeviceInfo

```cpp
struct RendererDeviceInfo
```

Owned adapter information. Missing metadata and software rendering leave individual fields empty.

| Member | Contract |
| --- | --- |
| `std::optional<std::string> name` | Native adapter name. |
| `std::optional<std::string> vendor` | Manufacturer name or decimal vendor ID. |
| `std::optional<std::string> driverVersion` | Platform-specific version, raw decimal value on Vulkan. |

## RendererFallback

```cpp
struct RendererFallback
```

An unsuccessful concrete attempt made by automatic selection.

| Member | Contract |
| --- | --- |
| `RendererBackend backend` | Native backend that failed. |
| `Error reason` | Failure category and owned initialization message. |

## RendererDiagnostics

```cpp
struct RendererDiagnostics
```

Owned initialization snapshot. Success is specific to the target used at construction.

| Member | Contract |
| --- | --- |
| `RendererBackend requested` | Original request, possibly Auto. |
| `RendererBackend backend` | Actual implementation, fixed for the renderer's lifetime. |
| `bool windowAttached` | A window was attached. Use EndFrame to check a presentation. |
| `RendererDeviceInfo device` | Best-effort metadata from the selected device. |
| `std::optional<RendererFallback> fallback` | Present only after a failed automatic GPU attempt. |

## BlendMode

```cpp
enum class BlendMode
```

Compositing in the selected renderer color space. Color blends from Multiply to Exclusion use source-over alpha and affect only the overlap of source and destination. Destination masks apply only within the covered primitive and current clip.

| Enumerator | Contract |
| --- | --- |
| `SourceOver` | Standard source-over composition. |
| `Replace` | Copy, including alpha. |
| `Add` | Add premultiplied colors and alpha, saturating each channel. |
| `Multiply` | Multiply each source and destination channel. |
| `Screen` | Invert, multiply and invert again. |
| `Overlay` | Multiply over dark destination channels and screen over light ones. |
| `Darken` | Take the smaller channel value. |
| `Lighten` | Take the larger channel value. |
| `Difference` | Absolute channel difference. |
| `Exclusion` | Lower-contrast difference, s + d - 2sd. |
| `DestinationOver` | Draw the source behind the existing pixels. |
| `DestinationOut` | Erase the destination in proportion to source opacity. |
| `DestinationIn` | Retain the destination in proportion to source opacity. |

## TextureFilter

```cpp
enum class TextureFilter
```

Filtering applied to sprite samples before tinting.

| Enumerator | Contract |
| --- | --- |
| `Nearest` | Pixel-aligned sampling. |
| `Linear` | Bilinear sampling in premultiplied space. |
| `Trilinear` | Blend bilinear samples from adjacent mip levels of a whole texture. |
| `Anisotropic` | Average trilinear taps across the major footprint axis. Requires whole-texture mipmaps. |

## TextureAddress

```cpp
enum class TextureAddress : unsigned
```

How out-of-frame texel coordinates map back into the selected sprite source.

| Enumerator | Contract |
| --- | --- |
| `Clamp` | Extend the nearest edge texel. |
| `Repeat` | Tile the source. |
| `MirroredRepeat` | Reverse every other tile, repeating the edge texel. |

## RendererCapabilities

```cpp
struct RendererCapabilities
```

Runtime limits of this instance. Unsupported operations never select another backend.

| Member | Contract |
| --- | --- |
| `RendererBackend backend` | Actual implementation, never Auto. |
| `bool hardwareAccelerated` | Draws execute on the GPU. |
| `bool presentation` | Renderer is attached to a window. |
| `unsigned maxTextureDimension = 16384` | Per axis, still subject to available memory. |
| `unsigned maxPolygonVertices = 512` | Per fill. |
| `PixelFormat format = PixelFormat::Rgba8Srgb` | Working storage format for this instance. |
| `bool softwareAvailable = true` | CPU backend is built in. |
| `bool linearFiltering = true` | Nearest is always available. |
| `bool sourceOver = true` | Replace is always available. |
| `bool renderTargets = true` | Offscreen textures can receive draws. |
| `bool scissor = true` | Nested screen-space rectangles. |
| `bool coverageSampling = true` | Four-sample shape antialiasing. |
| `bool customShaders = false` | User-supplied shader programs. |
| `bool multisampling = false` | Hardware multisampled targets. |
| `bool programmableVsync = false` | Presentation timing can be controlled. |
| `unsigned maxStrokePoints = 4096` | Input vertices in one styled stroke. |
| `unsigned maxStrokeSegments = 4096` | Visible centerline segments after dash splitting. |
| `unsigned maxDashLengths = 256` | Total on and off lengths in a repeating pattern. |
| `unsigned maxClipPaths = 8` | Simultaneous path clips. Rectangular clips do not count. |
| `unsigned maxClipVertices = 512` | Combined vertices of all active path clips. |
| `bool textureAddressing = true` | Independent clamp, repeat and mirrored repeat per axis. |
| `bool mipmaps = true` | Explicit full-chain generation and trilinear filtering. |
| `unsigned maxAnisotropy = 8` | Maximum number of major-axis samples per pixel. |
| `unsigned maxAlphaMasks = 4` | Maximum simultaneous framebuffer alpha masks. |
| `bool instancing = false` | Disjoint sprite instances can share one grid. |
| `unsigned maxBatchDraws = 1` | Maximum draws in one raster pass. One means immediate drawing. |
| `constexpr bool SupportsBlendMode(BlendMode mode) const noexcept` | Test a blend mode before selecting it. Unknown enum values return false. |

## RenderStatistics

```cpp
struct RenderStatistics
```

Counters for the current or most recently submitted frame.

| Member | Contract |
| --- | --- |
| `std::size_t draws{}` | Nonempty drawing operations including clears. |
| `std::size_t candidatePixels{}` | Pixels in clipped primitive bounds before coverage testing. |
| `std::size_t batches{}` | Raster groups including any open group. Excludes window presentation. |

## ShaderParameters

```cpp
using ShaderParameters = std::array<Vector4f, 4>
```

Four float4 uniforms copied at bind time. Use finite values.

## Shader

```cpp
class Shader
```

Compiled native color shader owned by one renderer. Copies share the pipeline.

| Member | Contract |
| --- | --- |
| `Shader(const Shader &) = default` | Copy the shared resource handle. |
| `Shader(Shader &&) noexcept = default` | Transfer ownership from the source. |
| `Shader &operator=(const Shader &) = default` | Copy the shared resource handle. |
| `Shader &operator=(Shader &&) noexcept = default` | Transfer ownership from the source. |

## Texture

```cpp
class Texture
```

Reference-counted renderer resource. Copies alias updates. Safe to release after renderer destruction but usable only on its originating instance.

| Member | Contract |
| --- | --- |
| `Size2u Size() const noexcept` | Physical dimensions, or zero after move. |
| `unsigned MipLevelCount() const noexcept` | Resident levels including the base image, or zero after move. |

## RenderTexture

```cpp
class RenderTexture
```

Offscreen texture which can also be the destination of BeginFrame.

| Member | Contract |
| --- | --- |
| `Texture AsTexture() const noexcept` | Share the completed pixels for sampling in another frame. |

## Sprite

```cpp
struct Sprite
```

A drawable sharing a texture. Rotation and scaling are applied about the local origin.

| Member | Contract |
| --- | --- |
| `Texture texture` | Source retained for this sprite's lifetime. |
| `std::optional<Rectu> source = {}` | Atlas frame, defaulting to the whole texture. |
| `Vector2f position{}` | Location of the origin in local drawing coordinates. |
| `Vector2f origin{}` | Pivot in frame pixels. |
| `Vector2f scale{ 1, 1 }` | Negative factors flip an axis. |
| `float rotation{}` | Clockwise radians in y-down space. |
| `Color tint = Color::White` | Multiply each channel, including alpha. |
| `TextureFilter filter = TextureFilter::Nearest` | Sampling method. |
| `TextureAddress addressX = TextureAddress::Clamp` | Horizontal texel addressing. |
| `TextureAddress addressY = TextureAddress::Clamp` | Vertical texel addressing. |
| `std::optional<Rectf> sampleRect = {}` | Sampling rectangle in texels relative to source, defaulting to the entire frame. Extents must be positive and all edges within ±2^22. Does not resize the sprite. |

## SpriteInstance

```cpp
struct SpriteInstance
```

Per-instance attributes for DrawInstances. The texture and sampling state are shared.

| Member | Contract |
| --- | --- |
| `Vector2f position{}` | Pivot location in local drawing coordinates. |
| `Vector2f origin{}` | Pivot in frame pixels. |
| `Vector2f scale{ 1, 1 }` | Negative values mirror an axis. |
| `float rotation{}` | Clockwise radians. |
| `Color tint = Color::White` | Multiply the sampled color and opacity. |

## SpriteFrame

```cpp
struct SpriteFrame
```

A rectangular atlas selection with a positive display interval.

| Member | Contract |
| --- | --- |
| `Rectu region` | Pixel rectangle for Sprite::source. |
| `std::chrono::microseconds duration` | Time displayed before advancing. |

## SpriteAnimation

```cpp
class SpriteAnimation
```

Immutable timeline for an atlas. Sample with elapsed time from any clock. Assign RegionAt() to Sprite::source. Texture bounds are checked on Draw().

| Member | Contract |
| --- | --- |
| `explicit SpriteAnimation(std::vector<SpriteFrame> frames)` | Require nonempty rectangles and positive durations with a representable sum. |
| `std::chrono::microseconds Duration() const noexcept` | Duration of one complete pass. |
| `Rectu RegionAt(std::chrono::microseconds elapsed, bool loop = true) const` | Wrap elapsed time when looping or clamp it to the nearest end. O(log n). |

## SliceInsets

```cpp
struct SliceInsets
```

Margins for nine-slice scaling, in source pixels and local destination units.

| Member | Contract |
| --- | --- |
| `unsigned left{}, top{}, right{}, bottom{}` | Fixed-size edges. |

## StrokeCap

```cpp
enum class StrokeCap
```

Termination of each open line or dash.

| Enumerator | Contract |
| --- | --- |
| `Butt` | End at the endpoint. |
| `Square` | Extend by half the width. |
| `Round` | End in a semicircle. |

## StrokeJoin

```cpp
enum class StrokeJoin
```

Outer corner of two connected segments.

| Enumerator | Contract |
| --- | --- |
| `Miter` | Intersect the offset edges, beveling beyond the miter limit. |
| `Bevel` | Connect the outer edges directly. |
| `Round` | Connect the outer edges with a circular arc. |

## StrokeStyle

```cpp
struct StrokeStyle
```

Local-space stroke parameters. All numeric values must be finite.

| Member | Contract |
| --- | --- |
| `float width = 1` | Positive full width, centered on the path. |
| `StrokeCap cap = StrokeCap::Butt` | Applied at exposed ends, including dash ends. |
| `StrokeJoin join = StrokeJoin::Miter` | Applied where a visible run crosses a vertex. |
| `float miterLimit = 4` | Maximum tip distance in half-widths, at least one. |
| `std::span<const float> dashes{}` | Borrow positive on/off pairs until Stroke returns. Empty for solid. |
| `float dashOffset = 0` | Signed distance into the repeating pattern at the first vertex. |
| `bool closed = false` | Connect the last vertex to the first, joining any continuous dash. |

## Path

```cpp
class Path
```

A reusable, single-contour polyline. Curves are flattened as they are appended. Use FillPolygon(path.Points(), paint) to close and fill the contour.

| Member | Contract |
| --- | --- |
| `explicit Path(Vector2f start)` | Set the first vertex in local coordinates. |
| `Path &LineTo(Vector2f end)` | Append a line segment. |
| `Path &CubicTo(Vector2f first, Vector2f second, Vector2f end, unsigned segments = 32)` | Append a cubic Bézier sampled uniformly in parameter space. |
| `Path &Arc(Vector2f center, float radius, float start, float sweep, unsigned segments = 32)` | Connect to the arc start and sweep in radians. A positive sweep is clockwise. |
| `std::span<const Vector2f> Points() const noexcept` | Borrow vertices until the next mutation, move or destruction. |

## LinearGradient

```cpp
struct LinearGradient
```

Two-color ramp clamped outside the specified interval.

| Member | Contract |
| --- | --- |
| `Vector2f from, to` | Distinct local positions. |
| `Color start, end` | Straight sRGB endpoints. |

## RadialGradient

```cpp
struct RadialGradient
```

Circular ramp in local coordinates.

| Member | Contract |
| --- | --- |
| `Vector2f center` | Position of the inner color. |
| `float radius` | Positive distance to the outer color. |
| `Color inner, outer` | Straight sRGB endpoints. |

## Paint

```cpp
using Paint = std::variant<Color, LinearGradient, RadialGradient>
```

Gradient coordinates are evaluated before the drawing transform.

## Camera2D

```cpp
struct Camera2D
```

A 2D view centered on a world position. Increasing zoom magnifies the scene. The camera rotates clockwise, so the apparent motion of the world is counterclockwise.

| Member | Contract |
| --- | --- |
| `Vector2f center{}` | World position mapped to the center of the viewport. |
| `float zoom = 1` | Positive physical pixels per world unit. |
| `float rotation{}` | Clockwise camera rotation in radians. |
| `Transform2D View(Rectu viewport) const` | Compute the world-to-pixel transform for a nonempty viewport. Throws std::invalid_argument on a nonfinite, zero or noninvertible configuration. |
| `Vector2f ScreenToWorld(Vector2f pixel, Rectu viewport) const` | Convert an absolute framebuffer position to world space, including outside the viewport. |
| `Vector2f WorldToScreen(Vector2f world, Rectu viewport) const` | Project a world position to absolute framebuffer pixels. |

## Renderer

See [frame ownership and invalidation](../../Modules/Renderer.md#frame-and-resource-contracts), [diagnostics](../../Modules/Renderer.md#diagnose-initialization), [GUI drawing](../../Modules/GUI.md#drawing-an-overlay) and the [backend matrix](../../Backends/Renderer.md).

```cpp
class Renderer
```

Single-threaded rendering context. Construct, use and destroy window-bound renderers on the main thread. A frame cannot be nested. Invalid drawing parameters throw std::invalid_argument and sequencing errors throw std::logic_error. Both constructors default to Software. Auto reports a GPU initialization failure to stderr and retries with Software. Once constructed, a renderer never switches backend.

| Member | Contract |
| --- | --- |
| `static bool IsBackendSupported(RendererBackend backend) noexcept` | Test offscreen availability now. Software and Auto always return true. Unknown values return false. GPU checks create and release a 1x1 renderer without opening a window. Success does not guarantee presentation or support for a larger surface. |
| `static std::vector<RendererBackend> AvailableBackends()` | Return a fresh snapshot of concrete offscreen backends in declaration order, starting with Software. Excludes Auto. GPU probes can compile shaders, so avoid per-frame calls. |
| `static std::expected<RendererDiagnostics, Error> ProbeBackend(RendererBackend backend)` | Initialize a temporary 1x1 offscreen target and return its diagnostics, including Auto fallback. The same errors as TryCreate apply. A successful probe cannot establish window presentation support. |
| `static std::expected<Renderer, Error> TryCreate(Size2u size, RendererBackend backend = RendererBackend::Software, PixelFormat format = PixelFormat::Rgba8Srgb)` | Create an offscreen renderer. Returns Unsupported for a missing implementation, InvalidArgument for invalid options or size, and Platform for a native failure. Allocation failure may throw. Only Auto permits a retry with Software. Explicit requests remain strict. |
| `static std::expected<Renderer, Error> TryCreate(Window &window, RendererBackend backend = RendererBackend::Software, PixelFormat format = PixelFormat::Rgba8Srgb)` | As above, attaching to a live main-thread window. Keep the window in place until renderer teardown. Passing a closed or moved-from window returns InvalidState. |
| `RendererDiagnostics Diagnostics() const` | Return owned selection details on the renderer's thread without re-probing or changing devices. |
| `explicit Renderer(Size2u size, RendererBackend backend = RendererBackend::Software, PixelFormat format = PixelFormat::Rgba8Srgb)` | Allocate a transparent offscreen surface. Throws if the backend cannot initialize. |
| `explicit Renderer(Window &window, RendererBackend backend = RendererBackend::Software, PixelFormat format = PixelFormat::Rgba8Srgb)` | Attach to a live window. The window must remain in place and outlive this instance. |
| `~Renderer()` | Release presentation resources without presenting a partially drawn frame. |
| `Renderer(Renderer &&) noexcept` | Transfer all textures and active drawing state. The source may only be reassigned or destroyed. |
| `Renderer &operator=(Renderer &&) noexcept` | Replace this context and take over the source renderer and its associated resources. |
| `Renderer(const Renderer &) = delete` | Deleted overload. |
| `Renderer &operator=(const Renderer &) = delete` | Deleted overload. |
| `RendererCapabilities GetCapabilities() const` | Query supported operations without synchronizing with the GPU. |
| `RenderStatistics Statistics() const` | Current or most recently submitted work. |
| `Size2u Size() const` | Dimensions of the current target or default surface, in physical pixels. |
| `std::expected<Texture, Error> CreateTexture(const Image &image)` | Upload a snapshot. Later changes to the image are independent. |
| `std::expected<RenderTexture, Error> CreateRenderTexture(Size2u size)` | Allocate a transparent render target owned by this renderer. |
| `std::expected<void, Error> UpdateTexture(const Texture &texture, const Image &image, Vector2u offset = {})` | Replace a subrectangle between frames. Changes are visible to all aliases. |
| `std::expected<void, Error> GenerateMipmaps(const Texture &texture)` | Build a complete chain down to 1x1 between frames, synchronizing Metal if necessary. All aliases share the levels. A successful update or BeginFrame on this target discards them. |
| `std::expected<Image, Error> ReadPixels() const` | Snapshot the default surface between frames. Synchronizes outstanding GPU work. |
| `std::expected<Image, Error> ReadPixels(const Texture &texture) const` | Snapshot an associated texture between frames. |
| `void BeginFrame()` | Reset transform, blend, clips and statistics. Contents persist unless resized. |
| `void BeginFrame(const RenderTexture &target)` | Draw to an offscreen texture. Sampling it in the same frame is an error. |
| `std::expected<void, Error> EndFrame()` | Finish this frame and present the default surface if window-bound. |
| `void FlushBatch()` | End the current automatic group of draws without submitting the frame or waiting for the GPU. Useful for measuring unbatched performance. Requires a frame. Immediate backends have no pending work. |
| `std::expected<void, Error> SetVsync(bool enabled)` | Set the presentation interval between frames on supported window backends. |
| `std::expected<Shader, Error> CreateShader(std::string_view body)` | Compile a trusted native shader function body between frames, up to 64 KiB. See the renderer guide for the backend language and available arguments. Unsupported backends and compilation errors return a diagnostic. |
| `void SetShader(const Shader &shader, const ShaderParameters &parameters = {})` | Transform straight RGBA after sampling and tinting, before coverage and blending. Requires an active frame and a shader from this renderer. Rebinding ends a batch. |
| `void ResetShader()` | Restore the default paint function. Clear always bypasses user shaders. |
| `void PushAlphaMask(const Texture &mask)` | Multiply draw coverage by a same-sized texture's alpha in framebuffer space. Multiple active masks multiply. The stack is independent of clips and transforms. Invalid size, feedback, foreign textures or exceeding maxAlphaMasks throw. |
| `void PopAlphaMask()` | Remove the last alpha mask. An empty stack throws std::logic_error. |
| `std::expected<void, Error> SetMultisampling(bool enabled)` | Enable four-sample hardware shape coverage on supported devices during this frame. Supersedes SetAntialiasing while enabled. Sprites sample at center. |
| `void Clear(Color color)` | Replace every pixel, ignoring transform, blending and clip. |
| `void SetBlendMode(BlendMode mode)` | Set compositing until changed or the next frame. Unknown modes throw std::invalid_argument and leave the previous mode in effect. |
| `void SetAntialiasing(bool enabled)` | Use four subpixel coverage samples for shapes. Off by default. Sprites use their own filter. |
| `void SetCamera(const Camera2D &camera, std::optional<Rectu> viewport = {})` | Replace the base transform and clip. The viewport defaults to the full framebuffer. Call during a frame with no outstanding transform or clip pushes. |
| `Rectu SetPixelPerfect(Size2u logicalSize)` | Center a logical canvas using the largest integer zoom that fits, with a matching clip. Returns the occupied pixel rectangle. Use integer positions and nearest filtering. Invalid or oversized dimensions throw. Same stack requirements as SetCamera. |
| `void ResetCamera()` | Restore the default pixel coordinate system and full clip with no outstanding pushes. |
| `void PushOverlay()` | Save the current drawing state and start a full-target, identity, source-over overlay. Suspends cameras, clips, transforms, masks, shaders and antialiasing until PopOverlay. The active target, pixels and statistics are shared. Requires an active frame. |
| `void PopOverlay()` | Restore the saved drawing state, discarding changes to it inside the overlay. An unmatched pop throws std::logic_error. EndFrame discards remaining saved states. |
| `std::expected<void, Error> DrawGUI(const GUIContext &context)` | Draw the last completed submission in an active renderer frame. Requires GUI and Renderer. Returns InvalidState before EndFrame or after the next BeginFrame or Cancel. Restores scene state even if drawing fails. Check GUIFrame::error separately. |
| `std::expected<void, Error> DrawGUI(const GUIFrame &frame)` | Draw a borrowed GUI frame in order, applying its scale and clips. Requires GUI and Renderer. Missing image keys, invalid input, inactive frames and unavailable text services return errors. |
| `void BindGUIImage(std::uint64_t key, const Texture &texture)` | Bind or replace a GUI image until unbound or renderer destruction. Requires GUI and Renderer. Throws std::invalid_argument for a zero key or a texture outside this renderer. |
| `void UnbindGUIImage(std::uint64_t key)` | Remove a GUI image binding if present. Requires GUI and Renderer. |
| `GUITextEngine &GUIText()` | Text layout for offscreen GUIInput::text. Live windows select it automatically. Requires GUI and Renderer. The borrowed engine follows renderer moves and shares the drawing cache. |
| `void PushTransform(Transform2D transform)` | Append a local transform. Singular and nonfinite transforms are rejected. |
| `void PopTransform()` | Restore the previous transform. Requires a matching push. |
| `Vector2f WorldToScreen(Vector2f point) const` | Convert a logical drawing position to target pixels. |
| `Vector2f ScreenToWorld(Vector2f point) const` | Apply the inverse of the current drawing transform. |
| `void PushClip(Rectu region)` | Intersect a physical pixel scissor with the current clip. |
| `void PushClipPath(std::span<const Vector2f> vertices)` | Intersect the current clip with an even-odd polygon of at least three points. Copies local coordinates through the current transform at push time. Accepts Path::Points(). Exceeding the active path or vertex budget throws std::invalid_argument and leaves the current clip intact. |
| `void PushClipPaths(std::span<const Path> contours)` | Intersect with the even-odd union of closed contours. Multiple contours use one additional vertex slot each. One PopClip restores the parent. |
| `void PopClip()` | Restore the parent clip. Requires a matching push. |
| `void DrawPoint(Vector2f point, Color color)` | Cover a unit square at the given local top-left. |
| `void FillRect(Rectf bounds, const Paint &paint, float radius = 0)` | Fill a rectangle. Radius is clamped to half the shortest edge. |
| `void FillEllipse(Vector2f center, Vector2f radii, const Paint &paint)` | Fill an ellipse with strictly positive radii. |
| `void FillCircle(Vector2f center, float radius, const Paint &paint)` | Fill a circle of positive radius. |
| `void FillPolygon(std::span<const Vector2f> vertices, const Paint &paint)` | Fill a closed contour using the even-odd rule. See RendererCapabilities for limits. |
| `void FillPath(std::span<const Path> contours, const Paint &paint)` | Fill closed contours together using even-odd parity, including holes. Multiple contours use one extra vertex slot each. At least three points per contour. |
| `void FillTriangle(Vector2f a, Vector2f b, Vector2f c, const Paint &paint)` | Fill the triangle spanned by three local points. |
| `void DrawLine(Vector2f from, Vector2f to, float width, const Paint &paint)` | Draw a round-capped segment. Coincident endpoints produce a disk. |
| `void DrawPolyline(std::span<const Vector2f> points, float width, const Paint &paint)` | Draw connected round-capped segments. Translucent joins accumulate coverage. |
| `void Stroke(std::span<const Vector2f> points, const StrokeStyle &style, const Paint &paint)` | Stroke a polyline or Path::Points() in a single blend, including self-intersections. Consecutive duplicates and a repeated closing vertex on closed paths are ignored. Requires at least two vertices after cleanup, three for a closed contour. Invalid style, geometry or exceeding RendererCapabilities limits throws std::invalid_argument before drawing. The renderer retains no input spans. |
| `void DrawBezier(Vector2f start, Vector2f first, Vector2f second, Vector2f end, float width, const Paint &paint, unsigned segments = 32)` | Draw a cubic Bézier using uniform parameter subdivision, from 1 to 4096 segments. |
| `void FillTriangles(std::span<const Vector2f> vertices, std::span<const unsigned> indices, const Paint &paint)` | Draw indexed triangles. Indices must be valid and form complete triples. |
| `void FillTriangles(std::span<const Vector2f> vertices, const Paint &paint)` | Draw a non-indexed triangle list in consecutive groups of three. |
| `void DrawNineSlice(const Texture &texture, Rectu source, SliceInsets insets, Rectf destination, Color tint = Color::White, TextureFilter filter = TextureFilter::Nearest)` | Stretch a frame while preserving the four corners and edge thicknesses. The inner source and destination rectangles must be nonempty. Use nearest or linear filtering. Trilinear does not support atlas subframes. |
| `void Draw(const Sprite &sprite)` | Draw a textured quad. Source rectangles must fit entirely inside the texture. Trilinear requires the full texture and a complete mip chain. Invalid sampling options or an unavailable chain throw std::invalid_argument before drawing. |
| `void DrawGlyphs(const Texture &atlas, std::span<const GlyphPlacement> glyphs, Vector2f position = {}, Color tint = Color::White)` | Draw a sequence returned by GlyphAtlas::Add using its uploaded page. The translation is relative to the original paragraph's top-left. Masks use the supplied tint. |
| `void DrawInstances(const Sprite &prototype, std::span<const SpriteInstance> instances)` | Draw in input order. Each instance replaces the prototype's transform and tint. Compatible disjoint draws share one instanced GPU dispatch. Completed draws remain if an invalid instance is encountered. No instance data is retained. |

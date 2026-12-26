#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <Dune/Core/Error.hpp>
#include <Dune/Core/Transform.hpp>
#include <Dune/Renderer/Camera.hpp>
#include <Dune/Renderer/Devices.hpp>
#include <Dune/Renderer/Image.hpp>
#include <Dune/Renderer/Text.hpp>

namespace dune {
class Window;
#if defined(DUNE_RENDERER_GUI)
class GUIContext;
struct GUIFrame;
class GUITextEngine;
#endif
namespace detail {
struct Surface;
struct RendererIdentity;
struct GpuShader;
} // namespace detail

/// @defgroup Renderer Renderer
/// @brief Immediate 2D drawing in physical pixels. No display required for offscreen use.
/// @{

/// A concrete implementation is required unless the caller opts into Auto.
enum class RendererBackend {
  Software, ///< Portable CPU rasterization.
  Metal,    ///< Hardware compute pipeline on supported Macs.
  Direct2D, ///< Windows D3D11 compute with Direct2D presentation.
  Vulkan,   ///< Vulkan 1.1 compute with native swapchain presentation when built with the SDK.
  Auto      ///< Try Metal on macOS, Direct2D on Windows or Vulkan on Linux, then Software.
};
/// Owned adapter information. Missing metadata and software rendering leave individual fields empty.
struct RendererDeviceInfo {
  std::optional<std::string> name;          ///< Native adapter name.
  std::optional<std::string> vendor;        ///< Manufacturer name or decimal vendor ID.
  std::optional<std::string> driverVersion; ///< Platform-specific version, raw decimal value on Vulkan.
};

/// An unsuccessful concrete attempt made by automatic selection.
struct RendererFallback {
  RendererBackend backend; ///< Native backend that failed.
  Error reason;            ///< Failure category and owned initialization message.
};

/// Owned initialization snapshot. Success is specific to the target used at construction.
struct RendererDiagnostics {
  RendererBackend requested;                ///< Original request, possibly Auto.
  RendererBackend backend;                  ///< Actual implementation, fixed for the renderer's lifetime.
  bool windowAttached;                      ///< A window was attached. Use EndFrame to check a presentation.
  RendererDeviceInfo device;                ///< Best-effort metadata from the selected device.
  std::optional<RendererFallback> fallback; ///< Present only after a failed automatic GPU attempt.
};

/// Compositing in the selected renderer color space. Color blends from Multiply to Exclusion use
/// source-over alpha and affect only the overlap of source and destination.
/// Destination masks apply only within the covered primitive and current clip.
enum class BlendMode {
  SourceOver,      ///< Standard source-over composition.
  Replace,         ///< Copy, including alpha.
  Add,             ///< Add premultiplied colors and alpha, saturating each channel.
  Multiply,        ///< Multiply each source and destination channel.
  Screen,          ///< Invert, multiply and invert again.
  Overlay,         ///< Multiply over dark destination channels and screen over light ones.
  Darken,          ///< Take the smaller channel value.
  Lighten,         ///< Take the larger channel value.
  Difference,      ///< Absolute channel difference.
  Exclusion,       ///< Lower-contrast difference, s + d - 2sd.
  DestinationOver, ///< Draw the source behind the existing pixels.
  DestinationOut,  ///< Erase the destination in proportion to source opacity.
  DestinationIn    ///< Retain the destination in proportion to source opacity.
};
/// Filtering applied to sprite samples before tinting.
enum class TextureFilter {
  Nearest,    ///< Pixel-aligned sampling.
  Linear,     ///< Bilinear sampling in premultiplied space.
  Trilinear,  ///< Blend bilinear samples from adjacent mip levels of a whole texture.
  Anisotropic ///< Average trilinear taps across the major footprint axis. Requires whole-texture mipmaps.
};
/// How out-of-frame texel coordinates map back into the selected sprite source.
enum class TextureAddress : unsigned {
  Clamp,         ///< Extend the nearest edge texel.
  Repeat,        ///< Tile the source.
  MirroredRepeat ///< Reverse every other tile, repeating the edge texel.
};
/// Runtime limits of this instance. Unsupported operations never select another backend.
struct RendererCapabilities {
  RendererBackend backend;                     ///< Actual implementation, never Auto.
  bool hardwareAccelerated;                    ///< Draws execute on the GPU.
  bool presentation;                           ///< Renderer is attached to a window.
  unsigned maxTextureDimension = 16384;        ///< Per axis, still subject to available memory.
  unsigned maxPolygonVertices = 512;           ///< Per fill.
  PixelFormat format = PixelFormat::Rgba8Srgb; ///< Working storage format for this instance.
  bool softwareAvailable = true;               ///< CPU backend is built in.
  bool linearFiltering = true;                 ///< Nearest is always available.
  bool sourceOver = true;                      ///< Replace is always available.
  bool renderTargets = true;                   ///< Offscreen textures can receive draws.
  bool scissor = true;                         ///< Nested screen-space rectangles.
  bool coverageSampling = true;                ///< Four-sample shape antialiasing.
  bool customShaders = false;                  ///< User-supplied shader programs.
  bool multisampling = false;                  ///< Hardware multisampled targets.
  bool programmableVsync = false;              ///< Presentation timing can be controlled.
  unsigned maxStrokePoints = 4096;             ///< Input vertices in one styled stroke.
  unsigned maxStrokeSegments = 4096;           ///< Visible centerline segments after dash splitting.
  unsigned maxDashLengths = 256;               ///< Total on and off lengths in a repeating pattern.
  unsigned maxClipPaths = 8;                   ///< Simultaneous path clips. Rectangular clips do not count.
  unsigned maxClipVertices = 512;              ///< Combined vertices of all active path clips.
  bool textureAddressing = true;               ///< Independent clamp, repeat and mirrored repeat per axis.
  bool mipmaps = true;                         ///< Explicit full-chain generation and trilinear filtering.
  unsigned maxAnisotropy = 8;                  ///< Maximum number of major-axis samples per pixel.
  unsigned maxAlphaMasks = 4;                  ///< Maximum simultaneous framebuffer alpha masks.
  bool instancing = false;                     ///< Disjoint sprite instances can share one grid.
  unsigned maxBatchDraws = 1; ///< Maximum draws in one raster pass. One means immediate drawing.

  /// Test a blend mode before selecting it. Unknown enum values return false.
  [[nodiscard]] constexpr bool SupportsBlendMode(BlendMode mode) const noexcept {
    return mode == BlendMode::SourceOver ? sourceOver
                                         : mode >= BlendMode::Replace && mode <= BlendMode::DestinationIn;
  }
};

/// Counters for the current or most recently submitted frame.
struct RenderStatistics {
  std::size_t draws{};           ///< Nonempty drawing operations including clears.
  std::size_t candidatePixels{}; ///< Pixels in clipped primitive bounds before coverage testing.
  std::size_t batches{};         ///< Raster groups including any open group. Excludes window presentation.
};

/// Four float4 uniforms copied at bind time. Use finite values.
using ShaderParameters = std::array<Vector4f, 4>;

/// Compiled native color shader owned by one renderer. Copies share the pipeline.
class DUNE_RENDERER_API Shader {
public:
  Shader(const Shader &) = default;
  Shader(Shader &&) noexcept = default;
  Shader &operator=(const Shader &) = default;
  Shader &operator=(Shader &&) noexcept = default;

private:
  friend class Renderer;
  Shader(std::shared_ptr<detail::RendererIdentity> owner, std::shared_ptr<detail::GpuShader> program);
  std::shared_ptr<detail::RendererIdentity> owner;
  std::shared_ptr<detail::GpuShader> program;
};

/// Reference-counted renderer resource. Copies alias updates. Safe to release after
/// renderer destruction but usable only on its originating instance.
class DUNE_RENDERER_API Texture {
public:
  /// Physical dimensions, or zero after move.
  [[nodiscard]] Size2u Size() const noexcept;
  /// Resident levels including the base image, or zero after move.
  [[nodiscard]] unsigned MipLevelCount() const noexcept;

private:
  friend class Renderer;
  explicit Texture(std::shared_ptr<detail::Surface> surface);
  std::shared_ptr<detail::Surface> surface;
};

/// Offscreen texture which can also be the destination of BeginFrame.
class DUNE_RENDERER_API RenderTexture {
public:
  /// Share the completed pixels for sampling in another frame.
  [[nodiscard]] Texture AsTexture() const noexcept;

private:
  friend class Renderer;
  explicit RenderTexture(Texture texture);
  Texture texture;
};

/// A drawable sharing a texture. Rotation and scaling are applied about the local origin.
struct Sprite {
  Texture texture;                                 ///< Source retained for this sprite's lifetime.
  std::optional<Rectu> source = {};                ///< Atlas frame, defaulting to the whole texture.
  Vector2f position{};                             ///< Location of the origin in local drawing coordinates.
  Vector2f origin{};                               ///< Pivot in frame pixels.
  Vector2f scale{ 1, 1 };                          ///< Negative factors flip an axis.
  float rotation{};                                ///< Clockwise radians in y-down space.
  Color tint = Color::White;                       ///< Multiply each channel, including alpha.
  TextureFilter filter = TextureFilter::Nearest;   ///< Sampling method.
  TextureAddress addressX = TextureAddress::Clamp; ///< Horizontal texel addressing.
  TextureAddress addressY = TextureAddress::Clamp; ///< Vertical texel addressing.
  /// Sampling rectangle in texels relative to source, defaulting to the entire frame.
  /// Extents must be positive and all edges within ±2^22. Does not resize the sprite.
  std::optional<Rectf> sampleRect = {};
};

/// Per-instance attributes for DrawInstances. The texture and sampling state are shared.
struct SpriteInstance {
  Vector2f position{};       ///< Pivot location in local drawing coordinates.
  Vector2f origin{};         ///< Pivot in frame pixels.
  Vector2f scale{ 1, 1 };    ///< Negative values mirror an axis.
  float rotation{};          ///< Clockwise radians.
  Color tint = Color::White; ///< Multiply the sampled color and opacity.
};

/// A rectangular atlas selection with a positive display interval.
struct SpriteFrame {
  Rectu region;                       ///< Pixel rectangle for Sprite::source.
  std::chrono::microseconds duration; ///< Time displayed before advancing.
};

/// Immutable timeline for an atlas. Sample with elapsed time from any clock.
/// Assign RegionAt() to Sprite::source. Texture bounds are checked on Draw().
class DUNE_RENDERER_API SpriteAnimation {
public:
  /// Require nonempty rectangles and positive durations with a representable sum.
  explicit SpriteAnimation(std::vector<SpriteFrame> frames);
  /// Duration of one complete pass.
  [[nodiscard]] std::chrono::microseconds Duration() const noexcept;
  /// Wrap elapsed time when looping or clamp it to the nearest end. O(log n).
  [[nodiscard]] Rectu RegionAt(std::chrono::microseconds elapsed, bool loop = true) const;

private:
  std::vector<SpriteFrame> frames;
};

/// Margins for nine-slice scaling, in source pixels and local destination units.
struct SliceInsets {
  unsigned left{}, top{}, right{}, bottom{}; ///< Fixed-size edges.
};

/// Termination of each open line or dash.
enum class StrokeCap {
  Butt,   ///< End at the endpoint.
  Square, ///< Extend by half the width.
  Round   ///< End in a semicircle.
};

/// Outer corner of two connected segments.
enum class StrokeJoin {
  Miter, ///< Intersect the offset edges, beveling beyond the miter limit.
  Bevel, ///< Connect the outer edges directly.
  Round  ///< Connect the outer edges with a circular arc.
};

/// Local-space stroke parameters. All numeric values must be finite.
struct StrokeStyle {
  float width = 1;                     ///< Positive full width, centered on the path.
  StrokeCap cap = StrokeCap::Butt;     ///< Applied at exposed ends, including dash ends.
  StrokeJoin join = StrokeJoin::Miter; ///< Applied where a visible run crosses a vertex.
  float miterLimit = 4;                ///< Maximum tip distance in half-widths, at least one.
  std::span<const float> dashes{}; ///< Borrow positive on/off pairs until Stroke returns. Empty for solid.
  float dashOffset = 0;            ///< Signed distance into the repeating pattern at the first vertex.
  bool closed = false;             ///< Connect the last vertex to the first, joining any continuous dash.
};

/// A reusable, single-contour polyline. Curves are flattened as they are appended.
/// Use FillPolygon(path.Points(), paint) to close and fill the contour.
class DUNE_RENDERER_API Path {
public:
  /// Set the first vertex in local coordinates.
  explicit Path(Vector2f start);
  /// Append a line segment.
  Path &LineTo(Vector2f end);
  /// Append a cubic Bézier sampled uniformly in parameter space.
  Path &CubicTo(Vector2f first, Vector2f second, Vector2f end, unsigned segments = 32);
  /// Connect to the arc start and sweep in radians. A positive sweep is clockwise.
  Path &Arc(Vector2f center, float radius, float start, float sweep, unsigned segments = 32);
  /// Borrow vertices until the next mutation, move or destruction.
  [[nodiscard]] std::span<const Vector2f> Points() const noexcept;

private:
  std::vector<Vector2f> points;
};

/// Two-color ramp clamped outside the specified interval.
struct LinearGradient {
  Vector2f from, to; ///< Distinct local positions.
  Color start, end;  ///< Straight sRGB endpoints.
};
/// Circular ramp in local coordinates.
struct RadialGradient {
  Vector2f center;    ///< Position of the inner color.
  float radius;       ///< Positive distance to the outer color.
  Color inner, outer; ///< Straight sRGB endpoints.
};
/// Gradient coordinates are evaluated before the drawing transform.
using Paint = std::variant<Color, LinearGradient, RadialGradient>;

/// A 2D view centered on a world position. Increasing zoom magnifies the scene.
/// The camera rotates clockwise, so the apparent motion of the world is counterclockwise.
struct DUNE_RENDERER_API Camera2D {
  Vector2f center{}; ///< World position mapped to the center of the viewport.
  float zoom = 1;    ///< Positive physical pixels per world unit.
  float rotation{};  ///< Clockwise camera rotation in radians.

  /// Compute the world-to-pixel transform for a nonempty viewport.
  /// Throws std::invalid_argument on a nonfinite, zero or noninvertible configuration.
  [[nodiscard]] Transform2D View(Rectu viewport) const;
  /// Convert an absolute framebuffer position to world space, including outside the viewport.
  [[nodiscard]] Vector2f ScreenToWorld(Vector2f pixel, Rectu viewport) const;
  /// Project a world position to absolute framebuffer pixels.
  [[nodiscard]] Vector2f WorldToScreen(Vector2f world, Rectu viewport) const;
};

/// Single-threaded rendering context. Construct, use and destroy window-bound
/// renderers on the main thread. A frame cannot be nested. Invalid drawing parameters
/// throw std::invalid_argument and sequencing errors throw std::logic_error.
/// Both constructors default to Software. Auto reports a GPU initialization failure
/// to stderr and retries with Software. Once constructed, a renderer never switches backend.
/// @code
/// dune::Renderer canvas{dune::Size2u{64, 64}};
/// canvas.BeginFrame();
/// canvas.Clear(dune::Color::White);
/// canvas.FillCircle({32,32}, 24, dune::Color::Black);
/// auto result = canvas.EndFrame();
/// @endcode
class DUNE_RENDERER_API Renderer {
public:
  /// Test offscreen availability now. Software and Auto always return true. Unknown values
  /// return false. GPU checks create and release a 1x1 renderer without opening a window.
  /// Success does not guarantee presentation or support for a larger surface.
  [[nodiscard]] static bool IsBackendSupported(RendererBackend backend) noexcept;
  /// Return a fresh snapshot of concrete offscreen backends in declaration order, starting
  /// with Software. Excludes Auto. GPU probes can compile shaders, so avoid per-frame calls.
  [[nodiscard]] static std::vector<RendererBackend> AvailableBackends();

  /// Initialize a temporary 1x1 offscreen target and return its diagnostics, including Auto fallback.
  /// The same errors as TryCreate apply. A successful probe cannot establish window presentation support.
  [[nodiscard]] static std::expected<RendererDiagnostics, Error> ProbeBackend(RendererBackend backend);
  /// Create an offscreen renderer. Returns Unsupported for a missing implementation, InvalidArgument
  /// for invalid options or size, and Platform for a native failure. Allocation failure may throw.
  /// Only Auto permits a retry with Software. Explicit requests remain strict.
  [[nodiscard]] static std::expected<Renderer, Error>
  TryCreate(Size2u size, RendererBackend backend = RendererBackend::Software,
            PixelFormat format = PixelFormat::Rgba8Srgb);
  /// As above, attaching to a live main-thread window. Keep the window in place until renderer teardown.
  /// Passing a closed or moved-from window returns InvalidState.
  [[nodiscard]] static std::expected<Renderer, Error>
  TryCreate(Window &window, RendererBackend backend = RendererBackend::Software,
            PixelFormat format = PixelFormat::Rgba8Srgb);
  /// Return owned selection details on the renderer's thread without re-probing or changing devices.
  [[nodiscard]] RendererDiagnostics Diagnostics() const;

  /// Allocate a transparent offscreen surface. Throws if the backend cannot initialize.
  explicit Renderer(Size2u size, RendererBackend backend = RendererBackend::Software,
                    PixelFormat format = PixelFormat::Rgba8Srgb);
  /// Attach to a live window. The window must remain in place and outlive this instance.
  explicit Renderer(Window &window, RendererBackend backend = RendererBackend::Software,
                    PixelFormat format = PixelFormat::Rgba8Srgb);
  /// Release presentation resources without presenting a partially drawn frame.
  ~Renderer();
  /// Transfer all textures and active drawing state. The source may only be reassigned or destroyed.
  Renderer(Renderer &&) noexcept;
  /// Replace this context and take over the source renderer and its associated resources.
  Renderer &operator=(Renderer &&) noexcept;
  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  /// Query supported operations without synchronizing with the GPU.
  [[nodiscard]] RendererCapabilities GetCapabilities() const;
  /// Current or most recently submitted work.
  [[nodiscard]] RenderStatistics Statistics() const;
  /// Dimensions of the current target or default surface, in physical pixels.
  [[nodiscard]] Size2u Size() const;

  /// Upload a snapshot. Later changes to the image are independent.
  [[nodiscard]] std::expected<Texture, Error> CreateTexture(const Image &image);
  /// Allocate a transparent render target owned by this renderer.
  [[nodiscard]] std::expected<RenderTexture, Error> CreateRenderTexture(Size2u size);
  /// Replace a subrectangle between frames. Changes are visible to all aliases.
  [[nodiscard]] std::expected<void, Error> UpdateTexture(const Texture &texture, const Image &image,
                                                         Vector2u offset = {});
  /// Build a complete chain down to 1x1 between frames, synchronizing Metal if necessary.
  /// All aliases share the levels. A successful update or BeginFrame on this target discards them.
  [[nodiscard]] std::expected<void, Error> GenerateMipmaps(const Texture &texture);
  /// Snapshot the default surface between frames. Synchronizes outstanding GPU work.
  [[nodiscard]] std::expected<Image, Error> ReadPixels() const;
  /// Snapshot an associated texture between frames.
  [[nodiscard]] std::expected<Image, Error> ReadPixels(const Texture &texture) const;

  /// Reset transform, blend, clips and statistics. Contents persist unless resized.
  void BeginFrame();
  /// Draw to an offscreen texture. Sampling it in the same frame is an error.
  void BeginFrame(const RenderTexture &target);
  /// Finish this frame and present the default surface if window-bound.
  [[nodiscard]] std::expected<void, Error> EndFrame();
  /// End the current automatic group of draws without submitting the frame or waiting for the GPU.
  /// Useful for measuring unbatched performance. Requires a frame. Immediate backends have no pending work.
  void FlushBatch();
  /// Set the presentation interval between frames on supported window backends.
  [[nodiscard]] std::expected<void, Error> SetVsync(bool enabled);

  /// Compile a trusted native shader function body between frames, up to 64 KiB.
  /// See the renderer guide for the backend language and available arguments.
  /// Unsupported backends and compilation errors return a diagnostic.
  [[nodiscard]] std::expected<Shader, Error> CreateShader(std::string_view body);
  /// Transform straight RGBA after sampling and tinting, before coverage and blending.
  /// Requires an active frame and a shader from this renderer. Rebinding ends a batch.
  void SetShader(const Shader &shader, const ShaderParameters &parameters = {});
  /// Restore the default paint function. Clear always bypasses user shaders.
  void ResetShader();

  /// Multiply draw coverage by a same-sized texture's alpha in framebuffer space.
  /// Multiple active masks multiply. The stack is independent of clips and transforms.
  /// Invalid size, feedback, foreign textures or exceeding maxAlphaMasks throw.
  void PushAlphaMask(const Texture &mask);
  /// Remove the last alpha mask. An empty stack throws std::logic_error.
  void PopAlphaMask();
  /// Enable four-sample hardware shape coverage on supported devices during
  /// this frame. Supersedes SetAntialiasing while enabled. Sprites sample at center.
  [[nodiscard]] std::expected<void, Error> SetMultisampling(bool enabled);

  /// Replace every pixel, ignoring transform, blending and clip.
  void Clear(Color color);
  /// Set compositing until changed or the next frame. Unknown modes throw
  /// std::invalid_argument and leave the previous mode in effect.
  void SetBlendMode(BlendMode mode);
  /// Use four subpixel coverage samples for shapes. Off by default. Sprites use their own filter.
  void SetAntialiasing(bool enabled);
  /// Replace the base transform and clip. The viewport defaults to the full framebuffer.
  /// Call during a frame with no outstanding transform or clip pushes.
  void SetCamera(const Camera2D &camera, std::optional<Rectu> viewport = {});
  /// Center a logical canvas using the largest integer zoom that fits, with a matching clip.
  /// Returns the occupied pixel rectangle. Use integer positions and nearest filtering.
  /// Invalid or oversized dimensions throw. Same stack requirements as SetCamera.
  Rectu SetPixelPerfect(Size2u logicalSize);
  /// Restore the default pixel coordinate system and full clip with no outstanding pushes.
  void ResetCamera();
  /// Save the current drawing state and start a full-target, identity, source-over overlay.
  /// Suspends cameras, clips, transforms, masks, shaders and antialiasing until PopOverlay.
  /// The active target, pixels and statistics are shared. Requires an active frame.
  void PushOverlay();
  /// Restore the saved drawing state, discarding changes to it inside the overlay.
  /// An unmatched pop throws std::logic_error. EndFrame discards remaining saved states.
  void PopOverlay();
#if defined(DUNE_RENDERER_GUI)
  /// Draw the last completed submission in an active renderer frame. Requires GUI and Renderer.
  /// Returns InvalidState before EndFrame or after the next BeginFrame or Cancel.
  /// Restores scene state even if drawing fails. Check GUIFrame::error separately.
  [[nodiscard]] std::expected<void, Error> DrawGUI(const GUIContext &context);
  /// Draw a borrowed GUI frame in order, applying its scale and clips. Requires GUI and Renderer.
  /// Missing image keys, invalid input, inactive frames and unavailable text services return errors.
  [[nodiscard]] std::expected<void, Error> DrawGUI(const GUIFrame &frame);
  /// Bind or replace a GUI image until unbound or renderer destruction. Requires GUI and Renderer.
  /// Throws std::invalid_argument for a zero key or a texture outside this renderer.
  void BindGUIImage(std::uint64_t key, const Texture &texture);
  /// Remove a GUI image binding if present. Requires GUI and Renderer.
  void UnbindGUIImage(std::uint64_t key);
  /// Text layout for offscreen GUIInput::text. Live windows select it automatically.
  /// Requires GUI and Renderer. The borrowed engine follows renderer moves and shares the drawing cache.
  [[nodiscard]] GUITextEngine &GUIText();
#endif
  /// Append a local transform. Singular and nonfinite transforms are rejected.
  void PushTransform(Transform2D transform);
  /// Restore the previous transform. Requires a matching push.
  void PopTransform();
  /// Convert a logical drawing position to target pixels.
  [[nodiscard]] Vector2f WorldToScreen(Vector2f point) const;
  /// Apply the inverse of the current drawing transform.
  [[nodiscard]] Vector2f ScreenToWorld(Vector2f point) const;
  /// Intersect a physical pixel scissor with the current clip.
  void PushClip(Rectu region);
  /// Intersect the current clip with an even-odd polygon of at least three points.
  /// Copies local coordinates through the current transform at push time.
  /// Accepts Path::Points(). Exceeding the active path or vertex budget throws
  /// std::invalid_argument and leaves the current clip intact.
  void PushClipPath(std::span<const Vector2f> vertices);
  /// Intersect with the even-odd union of closed contours. Multiple contours
  /// use one additional vertex slot each. One PopClip restores the parent.
  void PushClipPaths(std::span<const Path> contours);
  /// Restore the parent clip. Requires a matching push.
  void PopClip();

  /// Cover a unit square at the given local top-left.
  void DrawPoint(Vector2f point, Color color);
  /// Fill a rectangle. Radius is clamped to half the shortest edge.
  void FillRect(Rectf bounds, const Paint &paint, float radius = 0);
  /// Fill an ellipse with strictly positive radii.
  void FillEllipse(Vector2f center, Vector2f radii, const Paint &paint);
  /// Fill a circle of positive radius.
  void FillCircle(Vector2f center, float radius, const Paint &paint);
  /// Fill a closed contour using the even-odd rule. See RendererCapabilities for limits.
  void FillPolygon(std::span<const Vector2f> vertices, const Paint &paint);
  /// Fill closed contours together using even-odd parity, including holes.
  /// Multiple contours use one extra vertex slot each. At least three points per contour.
  void FillPath(std::span<const Path> contours, const Paint &paint);
  /// Fill the triangle spanned by three local points.
  void FillTriangle(Vector2f a, Vector2f b, Vector2f c, const Paint &paint);
  /// Draw a round-capped segment. Coincident endpoints produce a disk.
  void DrawLine(Vector2f from, Vector2f to, float width, const Paint &paint);
  /// Draw connected round-capped segments. Translucent joins accumulate coverage.
  void DrawPolyline(std::span<const Vector2f> points, float width, const Paint &paint);
  /// Stroke a polyline or Path::Points() in a single blend, including self-intersections.
  /// Consecutive duplicates and a repeated closing vertex on closed paths are ignored.
  /// Requires at least two vertices after cleanup, three for a closed contour.
  /// Invalid style, geometry or exceeding RendererCapabilities limits throws
  /// std::invalid_argument before drawing. The renderer retains no input spans.
  void Stroke(std::span<const Vector2f> points, const StrokeStyle &style, const Paint &paint);
  /// Draw a cubic Bézier using uniform parameter subdivision, from 1 to 4096 segments.
  void DrawBezier(Vector2f start, Vector2f first, Vector2f second, Vector2f end, float width,
                  const Paint &paint, unsigned segments = 32);
  /// Draw indexed triangles. Indices must be valid and form complete triples.
  void FillTriangles(std::span<const Vector2f> vertices, std::span<const unsigned> indices,
                     const Paint &paint);
  /// Draw a non-indexed triangle list in consecutive groups of three.
  void FillTriangles(std::span<const Vector2f> vertices, const Paint &paint);
  /// Stretch a frame while preserving the four corners and edge thicknesses.
  /// The inner source and destination rectangles must be nonempty.
  /// Use nearest or linear filtering. Trilinear does not support atlas subframes.
  void DrawNineSlice(const Texture &texture, Rectu source, SliceInsets insets, Rectf destination,
                     Color tint = Color::White, TextureFilter filter = TextureFilter::Nearest);
  /// Draw a textured quad. Source rectangles must fit entirely inside the texture.
  /// Trilinear requires the full texture and a complete mip chain. Invalid sampling
  /// options or an unavailable chain throw std::invalid_argument before drawing.
  void Draw(const Sprite &sprite);
  /// Draw a sequence returned by GlyphAtlas::Add using its uploaded page.
  /// The translation is relative to the original paragraph's top-left. Masks use the supplied tint.
  void DrawGlyphs(const Texture &atlas, std::span<const GlyphPlacement> glyphs, Vector2f position = {},
                  Color tint = Color::White);
  /// Draw in input order. Each instance replaces the prototype's transform and tint.
  /// Compatible disjoint draws share one instanced GPU dispatch. Completed draws
  /// remain if an invalid instance is encountered. No instance data is retained.
  void DrawInstances(const Sprite &prototype, std::span<const SpriteInstance> instances);

private:
  struct Data;
  std::unique_ptr<Data> data;
};
/// @}
} // namespace dune

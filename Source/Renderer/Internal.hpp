#pragma once

#include "TextEditing.hpp"

#include <array>

#include <Dune/Renderer.hpp>
#include <Dune/Window/Native.hpp>

namespace dune::detail {
static_assert(sizeof(Color) == 4);

class Gpu;
#ifdef DUNE_RENDERER_VULKAN
std::unique_ptr<Gpu> CreateVulkan(std::optional<NativeHandle> host);
#endif
#ifdef _WIN32
std::unique_ptr<Gpu> CreateDirect2D(HWND__ *host);
#endif

struct TextFrame {
  Size2u size;
  unsigned contentHeight;
  unsigned top;
};

std::expected<TextFrame, Error> FitText(double width, double height, const TextStyle &style);

struct TextEngine {
  TextFrame bounds;
  FontMetrics metrics;
  unsigned faceCount{ 1 };
  std::vector<FontAxis> axes;
  std::vector<GlyphMetrics> glyphs;
  std::string source;
  mutable std::optional<TextIndices> indices;
  mutable std::unique_ptr<TextGeometry> geometry;

  const TextIndices &Indices() const;
  const TextGeometry &Geometry() const;
  virtual void CollectGeometry(TextGeometry &map) const = 0;

  TextEngine(TextFrame bounds, FontMetrics metrics) : bounds(bounds), metrics(metrics) {}
  virtual ~TextEngine() = default;
  virtual std::size_t LineCount() const = 0;
  virtual std::optional<std::size_t> HitTest(Vector2f point) const = 0;
  virtual std::optional<Vector2f> CharacterPosition(std::size_t index) const = 0;
  virtual std::expected<Image, Error> Rasterize() const = 0;
  virtual std::expected<Image, Error> Mask(const GlyphMetrics &glyph, Size2u size, Vector2f origin) const = 0;
};
inline constexpr std::size_t MaxGlyphs = 1024 * 1024;
std::expected<void, Error> CheckAxes(std::span<const FontAxis> axes, std::span<const FontVariation> settings);
#if defined(__APPLE__) || defined(_WIN32) || defined(DUNE_RENDERER_PANGO)
std::expected<std::shared_ptr<TextEngine>, Error> ShapeText(std::string_view text, TextStyle style);
#endif
[[nodiscard]] bool FitsImageLimits(Size2u size, ImageLimits limits);
#ifdef DUNE_RENDERER_STB
[[nodiscard]] std::expected<Image, Error> DecodeStb(std::span<const std::byte> bytes, ImageLimits limits);
#endif
#ifdef DUNE_RENDERER_WEBP
[[nodiscard]] std::expected<Image, Error> DecodeWebP(std::span<const std::byte> bytes, ImageLimits limits);
[[nodiscard]] std::expected<void, Error> EncodeWebP(const Image &image, const std::filesystem::path &path);
#endif
[[nodiscard]] std::expected<Image, Error> DecodeQoi(std::span<const unsigned char> bytes, ImageLimits limits);
[[nodiscard]] std::expected<void, Error> EncodeQoi(const Image &image, const std::filesystem::path &path);

inline constexpr float ContourHeader = 0x1p60f;
enum class Shape : unsigned { Rectangle, Ellipse, Segment, Polygon, Sprite, Stroke };
enum class Shade : unsigned { Solid, Linear, Radial };

// Shared CPU/Metal parameter block. Keep each row aligned to one Metal float4.
// Shape coordinates are local. Clip contours and dispatch bounds are in pixels.
struct alignas(16) DrawCommand {
  Vector4f matrix{}; // inverse linear part
  Vector2f offset{}; // inverse translation
  float radius{};
  unsigned vertexCount{};
  Vector4f geometry{}; // local rectangle or two segment endpoints
  Vector4f gradient{};
  Vector4f start{};
  Vector4f end{};
  Rectu region{};
  Shape shape{};
  Shade shade{};
  BlendMode blend{};
  unsigned flags{}; // bit 0: linear filter, bit 1: four coverage samples, bit 2: mipmapped
  std::array<unsigned, RendererCapabilities{}.maxClipPaths> clipEnds{}; // Exclusive ends, zero terminates.
  Vector4f sampling{}; // sprite offset/scale or segment normal/bias
  TextureAddress addressX{};
  TextureAddress addressY{};
  float mipFraction{};
  unsigned vertexOffset{};
};
static_assert(sizeof(BlendMode) == sizeof(unsigned));
static_assert(sizeof(DrawCommand) == 192);
static_assert(sizeof(Vector2f) == 8);

// Keep both corners through clipping. Reconstructing high as low + width
// loses visible pixels when the opposite edge is far outside the viewport.
struct GeometryBounds {
  Vector2f low, high;
};

// Renderer-owned scratch. A preorder node stores minimum, maximum, then
// {exclusive subtree end, leaf flag}. Each four-vector leaf record is a positively oriented
// convex quad, a triangle with the final vertex repeated, or a circular
// sector (center, first inward normal, center, second inward normal).
// Up to three records and fewer than two nodes per segment. End indices
// remain exactly representable in float in both rasterizers.
static_assert(RendererCapabilities{}.maxStrokeSegments * 18 < (1u << 24));
struct StrokeGeometry {
  struct Segment {
    Vector2d start, end, direction;
    bool connected; // Continues the previous painted segment, including across a closed seam.
  };
  std::vector<Segment> segments;
  std::vector<Vector2f> vertices;

  GeometryBounds Build(std::span<const Vector2f> points, const StrokeStyle &style,
                       const RendererCapabilities &limits);
};

// Device resources can outlive the renderer. Backends retain any native device
// lifetime needed for release. Renderer checks identity before passing handles.
struct GpuTexture {
  virtual ~GpuTexture() = default;
};

struct GpuShader {
  virtual ~GpuShader() = default;
};

struct Bindings {
  std::array<std::shared_ptr<GpuTexture>, RendererCapabilities{}.maxAlphaMasks> masks;
  std::shared_ptr<GpuShader> shader;
  ShaderParameters parameters{};
};

struct Batch {
  // 4 KiB command and point budgets also fit Metal's inline arguments.
  static constexpr unsigned Limit = 4096 / sizeof(DrawCommand);
  std::array<DrawCommand, Limit> commands{};
  std::array<Vector2f, 512> vertices{}, clips{};
  unsigned count{}, vertexCount{}, clipCount{};
  Size2u grid{};
  std::uint64_t area{};
  std::shared_ptr<GpuTexture> source, next;
};

inline std::optional<std::string> VendorName(unsigned id) {
  switch (id) {
  case 0:
    return std::nullopt;
  case 0x1002:
    return "AMD";
  case 0x106b:
    return "Apple";
  case 0x10de:
    return "NVIDIA";
  case 0x8086:
    return "Intel";
  default:
    return std::to_string(id);
  }
}

class Gpu {
public:
  using Status = std::expected<void, Error>;
  virtual ~Gpu() = default;
  virtual RendererDeviceInfo DeviceInfo() const = 0;
  virtual std::shared_ptr<GpuTexture> Upload(const Image &image) = 0;
  virtual Status Update(GpuTexture &texture, const Image &image, Vector2u offset) = 0;
  virtual std::expected<Image, Error> Read(const GpuTexture &texture) = 0;
  virtual void Begin(const GpuTexture &target) = 0;
  virtual void Abort() noexcept = 0;
  virtual Status End(bool present, PixelFormat format) = 0;
  virtual Status SetVsync(bool enabled) = 0;
  virtual std::expected<std::shared_ptr<GpuShader>, Error> Compile(std::string_view) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No shader compiler" });
  }
  virtual bool SupportsShaders() const noexcept {
    return false;
  }
  virtual bool SupportsVsync() const noexcept {
    return false;
  }
  virtual unsigned Limit() const noexcept {
    return RendererCapabilities{}.maxTextureDimension;
  }
  virtual bool DeviceLost() const noexcept {
    return false;
  }
  virtual bool SupportsMsaa() const noexcept {
    return false;
  }
  // Binding changes require an explicit FlushBatch at the API boundary.
  Bindings bindings;

  // Returns true for the first draw in a new dispatch. Retains the sampled
  // levels and copies all borrowed spans before returning to the caller.
  bool Draw(DrawCommand command, std::span<const Vector2f> vertices,
            const std::shared_ptr<GpuTexture> &source, const std::shared_ptr<GpuTexture> &next,
            std::span<const Vector2f> clips);
  void FlushBatch();

private:
  virtual void Encode(const Batch &batch, std::span<const Vector2f> geometry) = 0;
  void Submit(std::span<const Vector2f> vertices);
  Batch batch;
};

// Shared, area-weighted reduction of straight RGBA8 in premultiplied space.
Image Downsample(const Image &source, bool associated);
void Rasterize(Image &target, const DrawCommand &command, std::span<const Vector2f> vertices,
               const Image *source, const Image *next, std::span<const Vector2f> clipVertices,
               std::span<const Image *const> masks);

#if defined(_WIN32) || defined(DUNE_RENDERER_X11) || defined(DUNE_RENDERER_WAYLAND)
class Desktop {
public:
  explicit Desktop(NativeHandle handle);
  ~Desktop();
  std::expected<void, Error> Present(const Image &image);

private:
  struct State;
  std::unique_ptr<State> state;
};
#endif

#ifdef __APPLE__
std::expected<Image, Error> DecodeImageIO(std::span<const std::byte> bytes, ImageLimits limits);
std::expected<void, Error> EncodeImageIO(const Image &image, const std::filesystem::path &path);

class Layer {
public:
  explicit Layer(void *view);
  ~Layer();
  std::expected<void, Error> Present(const Image &image);

private:
  struct State;
  std::unique_ptr<State> state;
};

std::unique_ptr<Gpu> CreateMetal(void *view);
#endif
} // namespace dune::detail

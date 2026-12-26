#include "BackendSelection.hpp"
#include "ColorStorage.hpp"
#include "Internal.hpp"
#if defined(DUNE_RENDERER_GUI)
#include "../Window/Peer.hpp"
#include "GUI.hpp"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

#include <Dune/Core/Log.hpp>
#include <Dune/Window.hpp>

namespace dune {
namespace detail {
// No renderer address or global registry. Even a texture surviving its renderer
// keeps this identity alive, so later renderer allocations cannot reuse it.
struct RendererIdentity {};
struct Surface {
  Size2u size;
  std::shared_ptr<RendererIdentity> owner;
  std::optional<Image> image;
  std::vector<std::shared_ptr<Surface>> mipmaps; // Lower levels only, shared by all aliases.
  std::shared_ptr<GpuTexture> gpu;
};
} // namespace detail
namespace {
using detail::DrawCommand;
using detail::Shade;
using detail::Shape;
using detail::Surface;
constexpr unsigned maxDimension = 16384;

bool ValidSize(Size2u size, unsigned limit = maxDimension) {
  return size.x && size.y && size.x <= limit && size.y <= limit;
}

void Validate(Vector2f point) {
  // Keeps distance and projection calculations finite, including squared lengths.
  if (!(std::abs(point.x) <= 1.e15f && std::abs(point.y) <= 1.e15f)) {
    throw std::invalid_argument("Non-finite or excessive coordinate");
  }
}

bool ValidAddress(TextureAddress mode) {
  return mode == TextureAddress::Clamp || mode == TextureAddress::Repeat ||
         mode == TextureAddress::MirroredRepeat;
}

bool ValidRange(float start, float extent) {
  // Leave room for half-texel offsets and adjacent integer taps.
  constexpr float limit = 0x1p22f;
  // Subtract the larger term first so a tiny excess at the limit cannot round away.
  return start >= -limit && extent > 0 && std::min(start, extent) <= limit - std::max(start, extent);
}

Rectu Full(Size2u size) {
  return { 0, 0, size.x, size.y };
}

Rectu PixelBounds(Vector2f low, Vector2f high, Rectu scissor) {
  // Clip before converting to unsigned, including for large offscreen geometry.
  auto clamp = [](float position, unsigned origin, unsigned extent) {
    return static_cast<unsigned>(
        std::clamp(position, static_cast<float>(origin), static_cast<float>(origin + extent)));
  };
  const unsigned x = clamp(std::floor(low.x), scissor.x, scissor.width);
  const unsigned y = clamp(std::floor(low.y), scissor.y, scissor.height);
  return { x, y, clamp(std::ceil(high.x), scissor.x, scissor.width) - x,
           clamp(std::ceil(high.y), scissor.y, scissor.height) - y };
}

Rectu ScreenBounds(detail::GeometryBounds box, const Transform2D &transform, Rectu scissor) {
  const auto [start, end] = box;
  Validate(start);
  Validate(end);
  if (start.x >= end.x || start.y >= end.y || scissor.Empty()) {
    return {};
  }

  Vector2f low = transform.TransformPoint(start);
  Validate(low);
  auto high = low;
  for (auto corner : { Vector2f{ start.x, end.y }, Vector2f{ end.x, start.y }, end }) {
    auto point = transform.TransformPoint(corner);
    Validate(point);
    low = { std::min(low.x, point.x), std::min(low.y, point.y) };
    high = { std::max(high.x, point.x), std::max(high.y, point.y) };
  }

  return PixelBounds(low, high, scissor);
}

Vector4f Channels(Color color) {
  return { color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f };
}

float Footprint(DrawCommand &command, const Transform2D &inverse) {
  const float a = inverse.a * command.sampling.z, b = inverse.b * command.sampling.w;
  const float c = inverse.c * command.sampling.z, d = inverse.d * command.sampling.w;
  if (!(command.flags & 8)) {
    return std::max({ 1.f, std::hypot(a, b), std::hypot(c, d) });
  }

  // Singular values of the screen-to-texel Jacobian. Sample along the
  // longest axis and use the residual footprint to select the mip levels.
  const double xx = double(a) * a + double(c) * c;
  const double yy = double(b) * b + double(d) * d;
  const double xy = double(a) * b + double(c) * d;
  const double major = std::sqrt((xx + yy + std::hypot(xx - yy, 2 * xy)) * .5);
  const double minor = major > 0 ? std::abs(double(a) * d - double(b) * c) / major : 0.;
  const double residual = std::max({ 1., minor, major / RendererCapabilities{}.maxAnisotropy });
  const auto taps = static_cast<unsigned>(
      std::clamp(std::ceil(major / residual), 1., static_cast<double>(RendererCapabilities{}.maxAnisotropy)));
  const double angle = .5 * std::atan2(2 * xy, xx - yy);
  // Keep the tap positions safely representable even at absurd minification.
  const double step = std::min(major, double(0x1p22f)) / taps;
  command.gradient = { static_cast<float>(std::cos(angle) * step), static_cast<float>(std::sin(angle) * step),
                       static_cast<float>(taps), 0 };
  return static_cast<float>(residual);
}

void ApplyPaint(DrawCommand &command, const Paint &paint) {
  if (const auto *linear = std::get_if<LinearGradient>(&paint)) {
    Validate(linear->from);
    Validate(linear->to);
    const auto delta = linear->to - linear->from;
    const auto squared = Dot(delta, delta);
    if (!(squared > 0)) {
      throw std::invalid_argument("Gradient needs distinct endpoints");
    }

    command.shade = Shade::Linear;
    command.start = Channels(linear->start);
    command.end = Channels(linear->end);
    command.gradient = { linear->from.x, linear->from.y, delta.x / squared, delta.y / squared };
  } else if (const auto *radial = std::get_if<RadialGradient>(&paint)) {
    Validate(radial->center);
    if (!(radial->radius > 0 && std::isfinite(radial->radius))) {
      throw std::invalid_argument("Expected a positive gradient radius");
    }

    command.shade = Shade::Radial;
    command.start = Channels(radial->inner);
    command.end = Channels(radial->outer);
    command.gradient = { radial->center.x, radial->center.y, radial->radius, 0 };
  } else {
    command.start = Channels(std::get<Color>(paint));
  }
}
} // namespace

Texture::Texture(std::shared_ptr<Surface> surface) : surface(std::move(surface)) {}
Size2u Texture::Size() const noexcept {
  return surface ? surface->size : Size2u{};
}
unsigned Texture::MipLevelCount() const noexcept {
  return surface ? 1 + static_cast<unsigned>(surface->mipmaps.size()) : 0;
}
RenderTexture::RenderTexture(Texture texture) : texture(std::move(texture)) {}
Texture RenderTexture::AsTexture() const noexcept {
  return texture;
}

namespace detail {
struct DrawingState {
  struct Clip {
    Rectu bounds;
    unsigned paths{};
  };
  std::vector<Transform2D> transforms;
  std::vector<Clip> clips;
  std::array<Vector2f, RendererCapabilities{}.maxClipVertices> clipVertices;
  std::array<unsigned, RendererCapabilities{}.maxClipPaths> clipEnds{};
  BlendMode blend{};
  bool antialias{}, multisample{};
  std::array<std::shared_ptr<Surface>, RendererCapabilities{}.maxAlphaMasks> masks;
  std::array<const Image *, RendererCapabilities{}.maxAlphaMasks> cpuMasks{};
  unsigned maskCount{};
};
} // namespace detail

struct Renderer::Data : detail::DrawingState {
  // Multiple contours share the even-odd test. A header before each contour
  // gives the length so the first edge starts at that contour's last point.
  // Its x value is outside the validated coordinate range in both spaces.
  struct Contours {
    std::array<Vector2f, RendererCapabilities{}.maxPolygonVertices> points;
    unsigned count{};
    Vector2f low{}, high{};

    explicit Contours(std::span<const Path> paths, const Transform2D &transform) {
      if (paths.empty()) {
        throw std::invalid_argument("At least one contour is required");
      }
      bool first = true;
      for (const auto &path : paths) {
        const auto vertices = path.Points();
        if (vertices.size() < 3 || vertices.size() >= points.size() - count) {
          throw std::invalid_argument("Invalid contour or path vertex budget exceeded");
        }
        points[count++] = { detail::ContourHeader, static_cast<float>(vertices.size()) };
        for (auto vertex : vertices) {
          Validate(vertex);
          const auto pixel = transform.TransformPoint(vertex);
          Validate(pixel);
          if (first) {
            low = high = pixel;
            first = false;
          }
          low = { std::min(low.x, pixel.x), std::min(low.y, pixel.y) };
          high = { std::max(high.x, pixel.x), std::max(high.y, pixel.y) };
          points[count++] = pixel;
        }
      }
    }
  };

  std::shared_ptr<detail::RendererIdentity> owner = std::make_shared<detail::RendererIdentity>();
  Window *window{};
  RendererCapabilities capabilities;
  RendererBackend requested{};
  std::optional<RendererFallback> fallback;
  RenderStatistics statistics{};
  std::shared_ptr<Surface> screen;
  std::shared_ptr<Surface> active;
  detail::StrokeGeometry stroke;
  struct Overlay {
    detail::DrawingState drawing;
    detail::Bindings bindings;
  };
  std::vector<Overlay> overlays;
  std::unique_ptr<detail::Gpu> gpu;
#if defined(DUNE_RENDERER_GUI)
  std::shared_ptr<detail::GUIResources> gui;
  detail::GUIResources &GUI() {
    if (!gui) {
      gui = std::make_shared<detail::GUIResources>();
    }
    return *gui;
  }
#endif
#ifdef __APPLE__
  std::unique_ptr<detail::Layer> layer;
#elif defined(_WIN32) || defined(DUNE_RENDERER_X11) || defined(DUNE_RENDERER_WAYLAND)
  std::unique_ptr<detail::Desktop> desktop;
#endif

  static std::unique_ptr<Data> Create(Size2u size, RendererBackend backend, Window *window,
                                      PixelFormat format) {
    if (!detail::ValidFormat(format)) {
      throw std::invalid_argument("Unknown target pixel format");
    }
    if (!ValidSize(size)) {
      throw std::invalid_argument("Invalid renderer dimensions");
    }
    std::optional<RendererFallback> failure;
    auto result = detail::SelectBackend(
        backend,
        [=](RendererBackend selected) { return std::make_unique<Data>(size, selected, window, format); },
        [&](RendererFallback reason, std::string_view warning) {
          failure = std::move(reason);
          Logger{}.Write(Severity::Warning, warning);
        });
    result->requested = backend;
    result->fallback = std::move(failure);
    return result;
  }

  Data(Size2u size, RendererBackend backend, Window *window, PixelFormat format)
      : window(window), capabilities{ backend, backend != RendererBackend::Software, window != nullptr } {
    capabilities.format = format;
    switch (backend) {
    case RendererBackend::Software:
      if (window) {
#ifdef __APPLE__
        layer = std::make_unique<detail::Layer>(std::get<AppKitHandle>(window->Handle()).view);
#elif defined(_WIN32) || defined(DUNE_RENDERER_X11) || defined(DUNE_RENDERER_WAYLAND)
        desktop = std::make_unique<detail::Desktop>(window->Handle());
#else
        throw detail::UnsupportedBackend("Software presentation is unavailable on this window backend");
#endif
      }
      break;
    case RendererBackend::Metal:
#ifdef __APPLE__
      gpu = detail::CreateMetal(window ? std::get<AppKitHandle>(window->Handle()).view : nullptr);
      break;
#else
      throw detail::UnsupportedBackend("Metal rendering requires macOS and a compatible GPU");
#endif
    case RendererBackend::Vulkan:
#ifdef DUNE_RENDERER_VULKAN
      gpu = detail::CreateVulkan(window ? std::optional{ window->Handle() } : std::nullopt);
      break;
#else
      throw detail::UnsupportedBackend("Vulkan rendering requires a build with the Vulkan SDK and glslc");
#endif
    case RendererBackend::Direct2D:
#ifdef _WIN32
      gpu = detail::CreateDirect2D(window ? std::get<Win32Handle>(window->Handle()).window : nullptr);
      break;
#else
      throw detail::UnsupportedBackend("Direct2D rendering requires Windows and a D3D11 GPU");
#endif
    default:
      throw std::invalid_argument("Unknown rendering backend");
    }
    if (gpu) {
      capabilities.maxTextureDimension = gpu->Limit();
      if (!ValidSize(size, capabilities.maxTextureDimension)) {
        throw std::invalid_argument("Surface exceeds GPU texture limit");
      }
      capabilities.maxBatchDraws = detail::Batch::Limit;
      capabilities.programmableVsync = window && gpu->SupportsVsync();
      capabilities.instancing = true;
      capabilities.customShaders = gpu->SupportsShaders();
      capabilities.multisampling = gpu->SupportsMsaa();
    }
    screen = CreateSurface(Image{ size });
  }

  // Forward render-target storage directly into the CPU surface. The GPU path
  // uploads from the original buffer without first copying its pixels.
  template <class Source> std::shared_ptr<Surface> CreateSurface(Source &&image) const {
    auto result = std::make_shared<Surface>();
    result->owner = owner;
    result->size = image.Size();
    if (gpu) {
      result->gpu = gpu->Upload(image);
      return result;
    }
    result->image = std::forward<Source>(image);
    return result;
  }

  void Begin(const std::shared_ptr<Surface> &target) {
    if (active) {
      throw std::logic_error("A frame is already active");
    }
    if (!target || target->owner != owner) {
      throw std::invalid_argument("Foreign or empty target");
    }

    transforms.assign(1, Transform2D{});
    clips.assign(1, Clip{ Full(target->size) });
    statistics = {};
    blend = BlendMode::SourceOver;
    antialias = multisample = false;

    if (gpu) {
      gpu->Begin(*target->gpu);
    }
    target->mipmaps.clear();
    active = target;
  }

  void RequireFrame() const {
    if (!active) {
      throw std::logic_error("BeginFrame required before drawing");
    }
  }

  void SetView(Transform2D matrix, Rectu viewport) {
    RequireFrame();
    if (transforms.size() != 1 || clips.size() != 1) {
      throw std::logic_error("Pop transforms and clips before changing cameras");
    }
    transforms.front() = matrix;
    clips.front().bounds = viewport;
  }

  void Submit(DrawCommand command, std::span<const Vector2f> vertices = {}, const Surface *source = nullptr,
              std::span<const Vector2f> contours = {}, const Surface *next = nullptr) {
    if (command.region.Empty()) {
      return;
    }
    if (detail::Associated(capabilities.format)) {
      command.flags |= 16;
    }
    if (detail::Linear(capabilities.format)) {
      const auto linear = [](Vector4f channels) {
        const auto color = ToLinear({ detail::ToByte(channels.x), detail::ToByte(channels.y),
                                      detail::ToByte(channels.z), detail::ToByte(channels.w) });
        return Vector4f{ color.r, color.g, color.b, color.a };
      };
      command.start = linear(command.start);
      command.end = linear(command.end);
    }
    if (gpu) {
      if (gpu->Draw(command, vertices, source ? source->gpu : nullptr, next ? next->gpu : nullptr,
                    contours)) {
        ++statistics.batches;
      }
    } else {
      detail::Rasterize(*active->image, command, vertices, source ? &*source->image : nullptr,
                        next ? &*next->image : nullptr, contours, std::span{ cpuMasks }.first(maskCount));
      ++statistics.batches;
    }

    ++statistics.draws;
    statistics.candidatePixels += static_cast<std::size_t>(command.region.width) * command.region.height;
  }

  void Draw(DrawCommand command, detail::GeometryBounds bounds, const Paint &paint,
            std::span<const Vector2f> vertices = {}, const Surface *source = nullptr,
            Transform2D local = {}) {
    RequireFrame();
    const auto transform = transforms.back() * local;
    const auto inverse = transform.Inverse();
    if (!inverse) {
      throw std::invalid_argument("Degenerate drawing transform");
    }

    ApplyPaint(command, paint);
    Validate({ inverse->a, inverse->b });
    Validate({ inverse->c, inverse->d });
    Validate({ inverse->tx, inverse->ty });
    command.matrix = { inverse->a, inverse->b, inverse->c, inverse->d };
    command.offset = { inverse->tx, inverse->ty };
    command.vertexCount = static_cast<unsigned>(vertices.size());
    command.region = ScreenBounds(bounds, transform, clips.back().bounds);
    command.blend = blend;
    command.flags |= maskCount << 8;
    if (gpu && gpu->bindings.shader) {
      command.flags |= 64;
    }
    if (multisample && !source) {
      command.flags |= 32;
    } else if (antialias && !source) {
      command.flags |= 2;
    }
    const auto paths = clips.back().paths;
    std::copy_n(clipEnds.begin(), paths, command.clipEnds.begin());
    const auto count = paths ? clipEnds[paths - 1] : 0;
    const Surface *next = nullptr;
    if (source && (command.flags & 4)) {
      const auto &levels = source->mipmaps;
      const float lod = std::min(std::log2(Footprint(command, *inverse)), static_cast<float>(levels.size()));
      const auto level = static_cast<unsigned>(lod);
      command.mipFraction = lod - static_cast<float>(level);
      if (command.mipFraction > 0) {
        next = levels[level].get();
      }
      if (level > 0) {
        source = levels[level - 1].get();
      }
    }
    Submit(command, vertices, source, std::span{ clipVertices }.first(count), next);
  }
};

bool Renderer::IsBackendSupported(RendererBackend backend) noexcept {
  if (backend == RendererBackend::Software || backend == RendererBackend::Auto) {
    return true;
  }
  if (backend < RendererBackend::Metal || backend > RendererBackend::Vulkan) {
    return false;
  }
  try {
    const Renderer probe{ Size2u{ 1, 1 }, backend };
    return true;
  } catch (const std::exception &) {
    return false;
  }
}

std::vector<RendererBackend> Renderer::AvailableBackends() {
  std::vector result{ RendererBackend::Software };
  for (auto backend : { RendererBackend::Metal, RendererBackend::Direct2D, RendererBackend::Vulkan }) {
    if (IsBackendSupported(backend)) {
      result.push_back(backend);
    }
  }
  return result;
}

std::expected<RendererDiagnostics, Error> Renderer::ProbeBackend(RendererBackend backend) {
  auto renderer = TryCreate(Size2u{ 1, 1 }, backend);
  if (!renderer) {
    return std::unexpected(renderer.error());
  }
  return renderer->Diagnostics();
}

std::expected<Renderer, Error> Renderer::TryCreate(Size2u size, RendererBackend backend, PixelFormat format) {
  return detail::TryInitialize([&] { return Renderer{ size, backend, format }; });
}

std::expected<Renderer, Error> Renderer::TryCreate(Window &window, RendererBackend backend,
                                                   PixelFormat format) {
  if (!window.IsOpen()) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Renderer needs a live window" });
  }
  return detail::TryInitialize([&] { return Renderer{ window, backend, format }; });
}

RendererDiagnostics Renderer::Diagnostics() const {
  return { data->requested, data->capabilities.backend, data->window != nullptr,
           data->gpu ? data->gpu->DeviceInfo() : RendererDeviceInfo{}, data->fallback };
}

Renderer::Renderer(Size2u size, RendererBackend backend, PixelFormat format)
    : data(Data::Create(size, backend, nullptr, format)) {}
Renderer::Renderer(Window &window, RendererBackend backend, PixelFormat format)
    : data(Data::Create(window.FramebufferSize(), backend, &window, format)) {
#if defined(DUNE_RENDERER_GUI)
  data->gui = std::make_shared<detail::GUIResources>();
  detail::WindowPeer::TextEngineFor(window) = data->gui;
#endif
}
Renderer::~Renderer() = default;
Renderer::Renderer(Renderer &&) noexcept = default;
Renderer &Renderer::operator=(Renderer &&) noexcept = default;
RendererCapabilities Renderer::GetCapabilities() const {
  return data->capabilities;
}
RenderStatistics Renderer::Statistics() const {
  return data->statistics;
}
Size2u Renderer::Size() const {
  return data->active ? data->active->size : data->screen->size;
}

std::expected<Texture, Error> Renderer::CreateTexture(const Image &image) {
  if (!ValidSize(image.Size(), data->capabilities.maxTextureDimension)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Texture dimensions outside supported range" });
  }

  try {
    if (data->capabilities.format != PixelFormat::Rgba8Srgb) {
      return Texture{ data->CreateSurface(detail::EncodePixels(image, data->capabilities.format)) };
    }
    return Texture{ data->CreateSurface(image) };
  } catch (const std::exception &error) {
    return std::unexpected(Error{ ErrorCode::Platform, error.what() });
  }
}

std::expected<RenderTexture, Error> Renderer::CreateRenderTexture(Size2u size) {
  if (!ValidSize(size, data->capabilities.maxTextureDimension)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Target dimensions outside supported range" });
  }
  try {
    return RenderTexture{ Texture{ data->CreateSurface(Image{ size }) } };
  } catch (const std::exception &error) {
    return std::unexpected(Error{ ErrorCode::Platform, error.what() });
  }
}

std::expected<void, Error> Renderer::UpdateTexture(const Texture &texture, const Image &image,
                                                   Vector2u offset) {
  if (data->active) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Texture updates require a completed frame" });
  }

  const auto size = texture.Size();
  const auto patch = image.Size();
  if (!texture.surface || texture.surface->owner != data->owner || !ValidSize(patch) || offset.x >= size.x ||
      offset.y >= size.y || patch.x > size.x - offset.x || patch.y > size.y - offset.y) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Foreign texture or invalid update region" });
  }
  std::optional<Image> converted;
  if (data->capabilities.format != PixelFormat::Rgba8Srgb) {
    converted.emplace(detail::EncodePixels(image, data->capabilities.format));
  }
  const auto &storage = converted ? *converted : image;
  if (data->gpu) {
    auto result = data->gpu->Update(*texture.surface->gpu, storage, offset);
    if (result) {
      texture.surface->mipmaps.clear();
    }
    return result;
  }
  auto destination = texture.surface->image->Pixels();
  for (unsigned y = 0; y < patch.y; ++y) {
    std::copy_n(storage.Pixels().data() + y * patch.x, patch.x,
                destination.data() + (offset.y + y) * size.x + offset.x);
  }
  texture.surface->mipmaps.clear();
  return {};
}

std::expected<void, Error> Renderer::GenerateMipmaps(const Texture &texture) {
  if (data->active) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Mipmap generation requires a completed frame" });
  }
  const auto &surface = texture.surface;
  if (!surface || surface->owner != data->owner) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Foreign or empty texture" });
  }
  if (!surface->mipmaps.empty() || surface->size == Size2u{ 1, 1 }) {
    return {};
  }

  try {
    std::vector<std::shared_ptr<Surface>> levels;
    std::optional<Image> staging;
    if (!surface->image) {
      auto base = data->gpu->Read(*surface->gpu);
      if (!base) {
        return std::unexpected(base.error());
      }
      staging = std::move(*base);
    }
    const Image *previous = staging ? &*staging : &*surface->image;
    while (previous->Size() != Size2u{ 1, 1 }) {
      Image lower = detail::Downsample(*previous, detail::Associated(data->capabilities.format));
      if (staging) {
        // Keep only the most recent GPU upload in CPU memory for the next reduction.
        staging = std::move(lower);
        levels.push_back(data->CreateSurface(*staging));
        previous = &*staging;
      } else {
        levels.push_back(data->CreateSurface(std::move(lower)));
        previous = &*levels.back()->image;
      }
    }
    surface->mipmaps = std::move(levels);
    return {};
  } catch (const std::exception &error) {
    return std::unexpected(Error{ ErrorCode::Platform, error.what() });
  }
}

std::expected<Image, Error> Renderer::ReadPixels() const {
  return ReadPixels(Texture{ data->screen });
}
std::expected<Image, Error> Renderer::ReadPixels(const Texture &texture) const {
  if (data->active) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Readback requires a completed frame" });
  }
  if (!texture.surface || texture.surface->owner != data->owner) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Foreign or empty texture" });
  }
  std::expected<Image, Error> result = data->gpu ? data->gpu->Read(*texture.surface->gpu)
                                                 : std::expected<Image, Error>{ *texture.surface->image };
  if (result) {
    detail::DecodePixels(*result, data->capabilities.format);
  }
  return result;
}

void Renderer::BeginFrame() {
  if (data->active) {
    throw std::logic_error("A frame is already active");
  }
  if (data->window) {
    const auto size = data->window->FramebufferSize();
    if (!ValidSize(size, data->capabilities.maxTextureDimension)) {
      throw std::runtime_error("Window framebuffer is not drawable");
    }
    if (size != data->screen->size) {
      data->screen = data->CreateSurface(Image{ size });
    }
  }
  data->Begin(data->screen);
}

void Renderer::BeginFrame(const RenderTexture &target) {
  data->Begin(target.texture.surface);
}

std::expected<void, Error> Renderer::EndFrame() {
  data->RequireFrame();
  data->overlays.clear();
  auto target = std::move(data->active);
  data->maskCount = 0;
  data->masks = {};
  data->cpuMasks = {};
  if (data->gpu) {
    try {
      data->gpu->FlushBatch();
      data->gpu->bindings = {};
      return data->gpu->End(data->window && target == data->screen, data->capabilities.format);
    } catch (const std::exception &exception) {
      data->gpu->bindings = {};
      data->gpu->Abort();
      return std::unexpected(
          Error{ data->gpu->DeviceLost() ? ErrorCode::DeviceLost : ErrorCode::Platform, exception.what() });
    }
  }
  if (!data->window || target != data->screen) {
    return {};
  }
  std::optional<Image> converted;
  if (data->capabilities.format != PixelFormat::Rgba8Srgb) {
    converted = *target->image;
    detail::DecodePixels(*converted, data->capabilities.format);
  }
  const auto &image = converted ? *converted : *target->image;
#ifdef __APPLE__
  if (data->layer && target == data->screen) {
    return data->layer->Present(image);
  }
#elif defined(_WIN32) || defined(DUNE_RENDERER_X11) || defined(DUNE_RENDERER_WAYLAND)
  if (data->desktop && target == data->screen) {
    return data->desktop->Present(image);
  }
#endif
  return {};
}

std::expected<void, Error> Renderer::SetVsync(bool enabled) {
  if (data->active) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Change vsync between frames" });
  }
  if (!data->capabilities.programmableVsync) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No adjustable presentation interval" });
  }
  return data->gpu->SetVsync(enabled);
}

void Renderer::FlushBatch() {
  data->RequireFrame();
  if (data->gpu) {
    data->gpu->FlushBatch();
  }
}

Shader::Shader(std::shared_ptr<detail::RendererIdentity> owner, std::shared_ptr<detail::GpuShader> program)
    : owner(std::move(owner)), program(std::move(program)) {}

std::expected<Shader, Error> Renderer::CreateShader(std::string_view body) {
  if (data->active) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Compile shaders between frames" });
  }
  if (!data->capabilities.customShaders) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No native shader compiler on this backend" });
  }
  if (body.empty() || body.size() > 65536 || body.find('\0') != std::string_view::npos) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid shader source or length" });
  }
  auto result = data->gpu->Compile(body);
  if (!result) {
    return std::unexpected(result.error());
  }
  return Shader{ data->owner, std::move(*result) };
}

void Renderer::SetShader(const Shader &shader, const ShaderParameters &parameters) {
  data->RequireFrame();
  if (!shader.program || shader.owner != data->owner) {
    throw std::invalid_argument("Foreign or empty shader");
  }
  for (const auto &row : parameters) {
    if (!std::isfinite(row.x) || !std::isfinite(row.y) || !std::isfinite(row.z) || !std::isfinite(row.w)) {
      throw std::invalid_argument("Nonfinite shader uniform");
    }
  }
  FlushBatch();
  data->gpu->bindings.shader = shader.program;
  data->gpu->bindings.parameters = parameters;
}

void Renderer::ResetShader() {
  data->RequireFrame();
  if (data->gpu) {
    FlushBatch();
    data->gpu->bindings.shader.reset();
  }
}

void Renderer::PushAlphaMask(const Texture &mask) {
  data->RequireFrame();
  if (!mask.surface || mask.surface->owner != data->owner || mask.surface == data->active ||
      mask.Size() != Size() || data->maskCount == data->masks.size()) {
    throw std::invalid_argument("Invalid mask or mask limit exceeded");
  }
  FlushBatch();
  const auto i = data->maskCount++;
  data->masks[i] = mask.surface;
  if (data->gpu) {
    data->gpu->bindings.masks[i] = mask.surface->gpu;
  } else {
    data->cpuMasks[i] = &*mask.surface->image;
  }
}

void Renderer::PopAlphaMask() {
  data->RequireFrame();
  if (!data->maskCount) {
    throw std::logic_error("Empty alpha mask stack");
  }
  FlushBatch();
  const auto i = --data->maskCount;
  data->masks[i].reset();
  if (data->gpu) {
    data->gpu->bindings.masks[i].reset();
  } else {
    data->cpuMasks[i] = nullptr;
  }
}

std::expected<void, Error> Renderer::SetMultisampling(bool enabled) {
  if (!data->active) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Select sampling inside a frame" });
  }
  if (enabled && !data->capabilities.multisampling) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No hardware MSAA coverage" });
  }
  if (data->multisample != enabled) {
    FlushBatch();
    data->multisample = enabled;
  }
  return {};
}

void Renderer::Clear(Color color) {
  data->RequireFrame();
  if (data->active->image) {
    std::ranges::fill(data->active->image->Pixels(), detail::EncodePixel(color, data->capabilities.format));
    ++data->statistics.draws;
    ++data->statistics.batches;
    data->statistics.candidatePixels += data->active->image->Pixels().size();
    return;
  }

  DrawCommand command;
  command.matrix = { 1, 0, 0, 1 };
  command.geometry = { 0, 0, static_cast<float>(Size().x), static_cast<float>(Size().y) };
  command.start = Channels(color);
  command.region = Full(Size());
  command.blend = BlendMode::Replace;
  data->Submit(command);
}

void Renderer::SetBlendMode(BlendMode mode) {
  data->RequireFrame();
  if (!data->capabilities.SupportsBlendMode(mode)) {
    throw std::invalid_argument("Unknown blend mode");
  }
  data->blend = mode;
}

void Renderer::SetAntialiasing(bool enabled) {
  data->RequireFrame();
  data->antialias = enabled;
}

void Renderer::SetCamera(const Camera2D &camera, std::optional<Rectu> viewport) {
  data->RequireFrame();
  const auto full = Full(Size());
  const auto region = viewport.value_or(full);
  if (Intersection(full, region) != region) {
    throw std::invalid_argument("Camera viewport must fit inside the target");
  }
  data->SetView(camera.View(region), region);
}

Rectu Renderer::SetPixelPerfect(Size2u logicalSize) {
  data->RequireFrame();
  const auto size = Size();
  if (!logicalSize.x || !logicalSize.y || logicalSize.x > size.x || logicalSize.y > size.y) {
    throw std::invalid_argument("Pixel-perfect canvas must fit at 1x");
  }
  const auto scale = std::min(size.x / logicalSize.x, size.y / logicalSize.y);
  const auto width = logicalSize.x * scale;
  const auto height = logicalSize.y * scale;
  const Rectu viewport{ (size.x - width) / 2, (size.y - height) / 2, width, height };
  const auto zoom = static_cast<float>(scale);
  const Vector2f origin{ static_cast<float>(viewport.x), static_cast<float>(viewport.y) };
  data->SetView(Transform2D::Translation(origin) * Transform2D::Scaling({ zoom, zoom }), viewport);
  return viewport;
}

void Renderer::ResetCamera() {
  data->SetView(Transform2D{}, Full(Size()));
}

#if defined(DUNE_RENDERER_GUI)
GUITextEngine &Renderer::GUIText() {
  return data->GUI();
}

void Renderer::BindGUIImage(std::uint64_t key, const Texture &texture) {
  if (!key || !texture.surface || texture.surface->owner != data->owner) {
    throw std::invalid_argument("Invalid GUI image binding");
  }
  data->GUI().images.insert_or_assign(key, texture);
}

void Renderer::UnbindGUIImage(std::uint64_t key) {
  if (data->gui) {
    data->gui->images.erase(key);
  }
}

std::expected<void, Error> Renderer::DrawGUI(const GUIFrame &frame) {
  if (!(frame.scale > 0 && frame.scale <= 16)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid GUI frame scale" });
  }
  try {
    PushOverlay();
    std::expected<void, Error> result;
    try {
      result = data->GUI().Render(*this, frame);
    } catch (...) {
      PopOverlay();
      throw;
    }
    PopOverlay();
    return result;
  } catch (const std::invalid_argument &error) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, error.what() });
  } catch (const std::logic_error &error) {
    return std::unexpected(Error{ ErrorCode::InvalidState, error.what() });
  } catch (const std::exception &error) {
    return std::unexpected(Error{ ErrorCode::Platform, error.what() });
  }
}
#endif

void Renderer::PushOverlay() {
  data->RequireFrame();
  Data::Overlay overlay;
  overlay.drawing.transforms.emplace_back();
  overlay.drawing.clips.push_back({ Full(Size()) });
  FlushBatch();
  data->overlays.push_back(std::move(overlay));
  auto &saved = data->overlays.back();
  std::swap(saved.drawing, static_cast<detail::DrawingState &>(*data));
  if (data->gpu) {
    std::swap(saved.bindings, data->gpu->bindings);
  }
}

void Renderer::PopOverlay() {
  data->RequireFrame();
  if (data->overlays.empty()) {
    throw std::logic_error("Empty overlay stack");
  }
  auto restore = [&] {
    auto &saved = data->overlays.back();
    static_cast<detail::DrawingState &>(*data) = std::move(saved.drawing);
    if (data->gpu) {
      data->gpu->bindings = std::move(saved.bindings);
    }
    data->overlays.pop_back();
  };
  try {
    FlushBatch();
  } catch (...) {
    restore();
    throw;
  }
  restore();
}

void Renderer::PushTransform(Transform2D transform) {
  data->RequireFrame();
  const auto next = data->transforms.back() * transform;
  if (!next.Inverse()) {
    throw std::invalid_argument("Expected an invertible transform");
  }
  data->transforms.push_back(next);
}

void Renderer::PopTransform() {
  data->RequireFrame();
  if (data->transforms.size() == 1) {
    throw std::logic_error("Empty transform stack");
  }
  data->transforms.pop_back();
}

Vector2f Renderer::WorldToScreen(Vector2f point) const {
  data->RequireFrame();
  return data->transforms.back().TransformPoint(point);
}
Vector2f Renderer::ScreenToWorld(Vector2f point) const {
  data->RequireFrame();
  return data->transforms.back().Inverse()->TransformPoint(point);
}

void Renderer::PushClip(Rectu region) {
  data->RequireFrame();
  const auto parent = data->clips.back();
  data->clips.push_back({ Intersection(parent.bounds, region).value_or(Rectu{}), parent.paths });
}

void Renderer::PushClipPath(std::span<const Vector2f> vertices) {
  data->RequireFrame();
  const auto parent = data->clips.back();
  const auto start = parent.paths ? data->clipEnds[parent.paths - 1] : 0;
  if (parent.paths == data->clipEnds.size() || vertices.size() < 3 ||
      vertices.size() > data->clipVertices.size() - start) {
    throw std::invalid_argument("Invalid clip contour or path clip limit exceeded");
  }

  // Only write past the active prefix. Failed pushes cannot change prior clips.
  auto end = start;
  Vector2f low{}, high{};
  for (auto vertex : vertices) {
    Validate(vertex);
    const auto pixel = data->transforms.back().TransformPoint(vertex);
    Validate(pixel);
    if (end == start) {
      low = high = pixel;
    }
    low = { std::min(low.x, pixel.x), std::min(low.y, pixel.y) };
    high = { std::max(high.x, pixel.x), std::max(high.y, pixel.y) };
    data->clipVertices[end++] = pixel;
  }
  const auto bounds = PixelBounds(low, high, parent.bounds);
  data->clipEnds[parent.paths] = end;
  data->clips.push_back({ bounds, parent.paths + 1 });
}
void Renderer::PushClipPaths(std::span<const Path> paths) {
  data->RequireFrame();
  if (paths.size() == 1) {
    PushClipPath(paths.front().Points());
    return;
  }
  const Data::Contours contours{ paths, data->transforms.back() };
  const auto parent = data->clips.back();
  const auto start = parent.paths ? data->clipEnds[parent.paths - 1] : 0;
  if (parent.paths == data->clipEnds.size() || contours.count > data->clipVertices.size() - start) {
    throw std::invalid_argument("Path clip limit exceeded");
  }
  std::copy_n(contours.points.begin(), contours.count, data->clipVertices.begin() + start);
  data->clipEnds[parent.paths] = start + contours.count;
  data->clips.push_back({ PixelBounds(contours.low, contours.high, parent.bounds), parent.paths + 1 });
}

void Renderer::PopClip() {
  data->RequireFrame();
  if (data->clips.size() == 1) {
    throw std::logic_error("Empty clipping stack");
  }
  data->clips.pop_back();
}

void Renderer::DrawPoint(Vector2f point, Color color) {
  FillRect({ point.x, point.y, 1, 1 }, color);
}

void Renderer::FillRect(Rectf bounds, const Paint &paint, float radius) {
  if (bounds.Empty() || !(radius >= 0 && std::isfinite(radius))) {
    throw std::invalid_argument("Invalid rectangle or corner radius");
  }
  DrawCommand command;
  command.geometry = { bounds.x, bounds.y, bounds.width, bounds.height };
  command.radius = std::min(radius, std::min(bounds.width, bounds.height) * .5f);
  data->Draw(command, { { bounds.x, bounds.y }, { bounds.x + bounds.width, bounds.y + bounds.height } },
             paint);
}

void Renderer::FillEllipse(Vector2f center, Vector2f radii, const Paint &paint) {
  if (!(radii.x > 0 && radii.y > 0)) {
    throw std::invalid_argument("Radii must be positive");
  }
  DrawCommand command;
  command.shape = Shape::Ellipse;
  command.geometry = { center.x, center.y, radii.x, radii.y };
  data->Draw(command, { center - radii, center + radii }, paint);
}
void Renderer::FillCircle(Vector2f center, float radius, const Paint &paint) {
  FillEllipse(center, { radius, radius }, paint);
}

void Renderer::FillPolygon(std::span<const Vector2f> vertices, const Paint &paint) {
  if (vertices.size() < 3 || vertices.size() > data->capabilities.maxPolygonVertices) {
    throw std::invalid_argument("Invalid polygon vertex count");
  }
  auto low = vertices.front(), high = low;
  for (auto point : vertices) {
    Validate(point);
    low = { std::min(low.x, point.x), std::min(low.y, point.y) };
    high = { std::max(high.x, point.x), std::max(high.y, point.y) };
  }
  DrawCommand command;
  command.shape = Shape::Polygon;
  data->Draw(command, { low, high }, paint, vertices);
}
void Renderer::FillPath(std::span<const Path> paths, const Paint &paint) {
  data->RequireFrame();
  if (paths.size() == 1) {
    FillPolygon(paths.front().Points(), paint);
    return;
  }
  const Data::Contours contours{ paths, {} };
  DrawCommand command;
  command.shape = Shape::Polygon;
  data->Draw(command, { contours.low, contours.high }, paint,
             std::span{ contours.points }.first(contours.count));
}

void Renderer::FillTriangle(Vector2f a, Vector2f b, Vector2f c, const Paint &paint) {
  FillPolygon(std::array{ a, b, c }, paint);
}

void Renderer::DrawLine(Vector2f from, Vector2f to, float width, const Paint &paint) {
  Validate(from);
  Validate(to);
  if (!(width > 0)) {
    throw std::invalid_argument("Expected a positive line width");
  }
  DrawCommand command;
  command.shape = Shape::Segment;
  command.geometry = { from.x, from.y, to.x, to.y };
  // Precompute the signed distance equation in double. Projecting each sample
  // onto a very long segment in float can lose its entire perpendicular offset.
  const double dx = double(to.x) - from.x, dy = double(to.y) - from.y;
  const double length = std::hypot(dx, dy);
  if (length > 0) {
    const double bias = (double(from.x) * to.y - double(from.y) * to.x) / length;
    command.sampling = { static_cast<float>(-dy / length), static_cast<float>(dx / length),
                         static_cast<float>(bias), 0 };
  }
  command.radius = width * .5f;
  data->Draw(command,
             { { std::min(from.x, to.x) - command.radius, std::min(from.y, to.y) - command.radius },
               { std::max(from.x, to.x) + command.radius, std::max(from.y, to.y) + command.radius } },
             paint);
}

void Renderer::DrawPolyline(std::span<const Vector2f> points, float width, const Paint &paint) {
  if (points.size() < 2) {
    throw std::invalid_argument("Expected at least two points");
  }
  for (std::size_t i = 1; i < points.size(); ++i) {
    DrawLine(points[i - 1], points[i], width, paint);
  }
}

void Renderer::Stroke(std::span<const Vector2f> points, const StrokeStyle &style, const Paint &paint) {
  data->RequireFrame();
  const auto bounds = data->stroke.Build(points, style, data->capabilities);
  DrawCommand command;
  command.shape = Shape::Stroke;
  command.radius = style.width * .5f;
  data->Draw(command, bounds, paint, data->stroke.vertices);
}

void Renderer::DrawGlyphs(const Texture &atlas, std::span<const GlyphPlacement> glyphs, Vector2f position,
                          Color tint) {
  data->RequireFrame();
  for (const auto &glyph : glyphs) {
    Draw(Sprite{
        .texture = atlas, .source = glyph.region, .position = position + glyph.position, .tint = tint });
  }
}

void Renderer::DrawInstances(const Sprite &prototype, std::span<const SpriteInstance> instances) {
  data->RequireFrame();
  Sprite sprite = prototype;
  for (const auto &instance : instances) {
    sprite.position = instance.position;
    sprite.origin = instance.origin;
    sprite.scale = instance.scale;
    sprite.rotation = instance.rotation;
    sprite.tint = instance.tint;
    Draw(sprite);
  }
}

void Renderer::Draw(const Sprite &sprite) {
  data->RequireFrame();
  const bool aniso = sprite.filter == TextureFilter::Anisotropic;
  const bool trilinear = aniso || sprite.filter == TextureFilter::Trilinear;
  if ((!trilinear && sprite.filter != TextureFilter::Linear && sprite.filter != TextureFilter::Nearest) ||
      !ValidAddress(sprite.addressX) || !ValidAddress(sprite.addressY)) {
    throw std::invalid_argument("Unknown texture sampling mode");
  }
  const auto &surface = sprite.texture.surface;
  if (!surface || surface->owner != data->owner || surface == data->active) {
    throw std::invalid_argument("Cannot sample a foreign, empty or active texture");
  }
  const auto full = Full(surface->size);
  const auto source = sprite.source.value_or(full);
  if (source.Empty() || Intersection(source, full) != source) {
    throw std::invalid_argument("Sprite source is outside the texture");
  }

  const auto local = Transform2D::Translation(sprite.position) * Transform2D::Rotation(sprite.rotation) *
                     Transform2D::Scaling(sprite.scale) * Transform2D::Translation(-sprite.origin);
  DrawCommand command;
  command.shape = Shape::Sprite;
  command.geometry = { static_cast<float>(source.x), static_cast<float>(source.y),
                       static_cast<float>(source.width), static_cast<float>(source.height) };
  if (trilinear && (source != full || (surface->mipmaps.empty() && surface->size != Size2u{ 1, 1 }))) {
    throw std::invalid_argument("Mip filtering requires a whole texture with mipmaps");
  }
  const auto rect = sprite.sampleRect.value_or(Rectf{ 0, 0, command.geometry.z, command.geometry.w });
  if (!ValidRange(rect.x, rect.width) || !ValidRange(rect.y, rect.height)) {
    throw std::invalid_argument("Invalid texture sampling rectangle");
  }
  command.sampling = { rect.x, rect.y, rect.width / command.geometry.z, rect.height / command.geometry.w };
  command.addressX = sprite.addressX;
  command.addressY = sprite.addressY;
  command.flags =
      (sprite.filter == TextureFilter::Nearest ? 0u : 1u) | (trilinear ? 4u : 0u) | (aniso ? 8u : 0u);
  data->Draw(command, { {}, { command.geometry.z, command.geometry.w } }, sprite.tint, {}, surface.get(),
             local);
}
} // namespace dune

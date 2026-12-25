#include "Internal.hpp"

#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <atomic>
#include <cstring>
#include <stdexcept>

namespace dune::detail {
#ifdef DUNE_RENDERER_VULKAN
namespace vk {
std::shared_ptr<void> AttachMetalLayer(void *view) {
  @autoreleasepool {
    NSView *host = (__bridge NSView *)view;
    host.wantsLayer = YES;
    auto layer = [CAMetalLayer layer];
    layer.frame = host.bounds;
    layer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
    layer.contentsScale = host.window.backingScaleFactor;
    layer.opaque = NO;
    [host.layer addSublayer:layer];
    return { (__bridge_retained void *)layer, [](void *handle) {
              auto owned = (__bridge_transfer CAMetalLayer *)handle;
              [owned removeFromSuperlayer];
            } };
  }
}

void ResizeMetalLayer(void *pointer, Size2u size) {
  auto layer = (__bridge CAMetalLayer *)pointer;
  layer.drawableSize = CGSizeMake(size.x, size.y);
}
} // namespace vk
#endif
namespace {
// One thread owns one pixel. Serial dispatches within a frame preserve draw order.
// The host clips dispatch bounds and validates every geometry and source range.
// Mirror Software.cpp's coverage, sampling and straight-alpha equations here.
constexpr auto kernels = R"metal(
#include <metal_stdlib>
using namespace metal;

struct DrawCommand {
  float4 matrix;
  float2 offset;
  float radius;
  uint vertexCount;
  float4 geometry;
  float4 gradient;
  float4 start;
  float4 end;
  uint4 region;
  uint shape;
  uint shade;
  uint blend;
  uint flags;
  uint clipEnds[8];
  float4 sampling;
  uint addressX;
  uint addressY;
  float mipFraction;
  uint vertexOffset;
};
enum Shape : uint { Rectangle, Ellipse, Segment, Polygon, Sprite, Stroke };
enum Shade : uint { Solid, Linear, Radial };
enum BlendMode : uint { SourceOver, Replace, Add, Multiply, Screen, Overlay, Darken, Lighten,
                        Difference, Exclusion, DestinationOver, DestinationOut, DestinationIn };

float2 toLocal(constant DrawCommand &draw, float2 point) {
  return draw.matrix.xy * point.x + draw.matrix.zw * point.y + draw.offset;
}

float cross2(float2 a, float2 b) {
  return a.x * b.y - a.y * b.x;
}

bool insidePolygon(device const float2 *vertices, uint count, float2 point) {
  bool inside = false;
  float2 previous = vertices[count - 1];
  for (uint i = 0; i < count; ++i) {
    float2 current = vertices[i];
    if (current.x == 0x1p60f) {
      previous = vertices[i + uint(current.y)];
      continue;
    }
    if ((current.y > point.y) != (previous.y > point.y)) {
      // Center the edge test at the sample. This preserves the nearby
      // endpoint's precision and uses the same products in either winding.
      float left = (point.x - current.x) * (previous.y - point.y);
      float right = (point.y - current.y) * (previous.x - point.x);
      if (previous.y > current.y ? left < right : left > right) {
        inside = !inside;
      }
    }
    previous = current;
  }
  return inside;
}

bool insideClips(constant DrawCommand &draw, float2 pixel, device const float2 *clips) {
  uint start = 0;
  for (uint i = 0; i < 8 && draw.clipEnds[i]; ++i) {
    uint end = draw.clipEnds[i];
    if (!insidePolygon(clips + start, end - start, pixel)) {
      return false;
    }
    start = end;
  }
  return true;
}

bool contains(constant DrawCommand &draw, float2 point, device const float2 *vertices) {
  float4 g = draw.geometry;
  float2 delta = point - g.xy;
  switch (draw.shape) {
  case Rectangle: {
    if (!all(delta >= 0.0f) || !all(delta < g.zw)) {
      return false;
    }
    float2 edge = max(0.0f, draw.radius - min(delta, g.zw - delta));
    return dot(edge, edge) <= draw.radius * draw.radius;
  }
  case Ellipse: {
    float2 normalized = delta / g.zw;
    return dot(normalized, normalized) <= 1;
  }
  case Segment: {
    float2 axis = g.zw - g.xy;
    if (dot(delta, axis) <= 0) {
      return dot(delta, delta) <= draw.radius * draw.radius;
    }
    float2 tail = point - g.zw;
    if (dot(tail, axis) >= 0) {
      return dot(tail, tail) <= draw.radius * draw.radius;
    }
    return abs(dot(point, draw.sampling.xy) + draw.sampling.z) <= draw.radius;
  }
  case Polygon:
    return insidePolygon(vertices, draw.vertexCount, point);
  case Stroke: {
    uint i = 0;
    while (i < draw.vertexCount) {
      float2 low = vertices[i], high = vertices[i + 1], node = vertices[i + 2];
      uint end = uint(node.x);
      if (any(point < low) || any(point > high)) {
        i = end;
        continue;
      }
      i += 3;
      if (node.y == 0) {
        continue;
      }
      for (; i < end; i += 4) {
        float2 a = vertices[i], b = vertices[i + 1], c = vertices[i + 2], d = vertices[i + 3];
        if (all(a == c)) {
          float2 displacement = point - a;
          if (dot(displacement, displacement) <= draw.radius * draw.radius &&
              dot(displacement, b) >= 0 && dot(displacement, d) >= 0) {
            return true;
          }
        } else if (cross2(b - a, point - a) >= 0 && cross2(c - b, point - b) >= 0 &&
                   cross2(d - c, point - c) >= 0 && cross2(a - d, point - d) >= 0) {
          return true;
        }
      }
    }
    return false;
  }
  case Sprite:
    return all(point >= 0.0f) && all(point < g.zw);
  }
  return false;
}

float4 premultiply(float4 color) {
  return float4(color.rgb * color.a, color.a);
}

float4 toStraight(float4 color) {
  return color.a > 0 ? float4(color.rgb / color.a, color.a) : float4(0);
}

float3 blendChannels(float3 s, float3 d, uint mode) {
  switch (mode) {
  case Multiply: return s * d;
  case Screen: return s + d - s * d;
  case Overlay: return select(1 - 2 * (1 - s) * (1 - d), 2 * s * d, d <= 0.5f);
  case Darken: return min(s, d);
  case Lighten: return max(s, d);
  case Difference: return abs(s - d);
  case Exclusion: return s + d - 2 * s * d;
  default: return s;
  }
}

float4 composite(float4 source, float4 backdrop, uint mode) {
  if (mode == Add) {
    return toStraight(saturate(premultiply(source) + premultiply(backdrop)));
  }
  if (mode == DestinationOver) {
    return toStraight(premultiply(backdrop) + premultiply(source) * (1 - backdrop.a));
  }
  if (mode != SourceOver) {
    source.rgb = source.rgb * (1 - backdrop.a) + blendChannels(source.rgb, backdrop.rgb, mode) * backdrop.a;
  }
  return toStraight(premultiply(source) + premultiply(backdrop) * (1 - source.a));
}

int addressTexel(int coordinate, int extent, uint mode) {
  if (mode == 0) {
    return clamp(coordinate, 0, extent - 1);
  }
  int period = mode == 1 ? extent : 2 * extent;
  int index = coordinate % period;
  if (index < 0) {
    index += period;
  }
  return index < extent ? index : period - index - 1;
}

float4 texel(texture2d<float, access::read> image, constant DrawCommand &draw, int2 size, int2 location) {
  int2 index(addressTexel(location.x, size.x, draw.addressX),
             addressTexel(location.y, size.y, draw.addressY));
  float4 value = image.read(uint2(draw.geometry.xy) + uint2(index));
  if (draw.flags & 1u) {
    return (draw.flags & 16u) ? value : premultiply(value);
  }
  return (draw.flags & 16u) ? toStraight(value) : value;
}

float4 sampleLevel(texture2d<float, access::read> image, constant DrawCommand &draw, float2 position) {
  int2 size = int2(draw.geometry.zw);
  if (draw.flags & 4u) {
    size = int2(image.get_width(), image.get_height());
    position *= float2(size) / draw.geometry.zw;
  }
  if (!(draw.flags & 1u)) {
    return texel(image, draw, size, int2(floor(position)));
  }
  position -= 0.5f;
  int2 base = int2(floor(position));
  float2 f = fract(position);
  float4 row0 = mix(texel(image, draw, size, base),
                    texel(image, draw, size, base + int2(1,0)), f.x);
  float4 row1 = mix(texel(image, draw, size, base + int2(0,1)),
                    texel(image, draw, size, base + int2(1,1)), f.x);
  return mix(row0, row1, f.y);
}

float4 shade(constant DrawCommand &draw, float2 point, texture2d<float, access::read> image,
             texture2d<float, access::read> next) {
  if (draw.shape == Sprite) {
    float2 coord = fma(point, draw.sampling.zw, draw.sampling.xy);
    uint count = (draw.flags & 8u) ? uint(draw.gradient.z) : 1u;
    float4 color = 0.0f;
    for (uint i = 0; i < count; ++i) {
      float2 position = coord + draw.gradient.xy * (float(i) - float(count - 1) * 0.5f);
      float4 value = sampleLevel(image, draw, position);
      if (draw.mipFraction > 0) {
        value = mix(value, sampleLevel(next, draw, position), draw.mipFraction);
      }
      color += value;
    }
    color /= float(count);
    return ((draw.flags & 1u) ? toStraight(color) : color) * draw.start;
  }
  if (draw.shade == Solid) {
    return draw.start;
  }
  float2 delta = point - draw.gradient.xy;
  float t = draw.shade == Radial ? length(delta) / draw.gradient.z : dot(delta, draw.gradient.zw);
  return mix(draw.start, draw.end, saturate(t));
}

float4 duneEffect(float4 color, float2 pixel, float2 local, constant float4 *uniforms,
                  texture2d<float, access::read> image) {
  /*DUNE_EFFECT*/ return color;
}

// Each invocation covers a nonoverlapping command rectangle. Resolve the
// four hardware coverage samples first, then composite once in raster.
struct CoverageVertex {
  float4 position [[position]];
  uint index [[flat]];
};

vertex CoverageVertex coverageVertex(uint corner [[vertex_id]], uint instance [[instance_id]],
                                     constant DrawCommand *draws [[buffer(0)]],
                                     constant float2 &size [[buffer(1)]]) {
  uint4 r = draws[instance].region;
  float2 point = float2(r.xy + uint2(corner & 1u, corner >> 1u) * r.zw);
  return { float4(point / size * float2(2, -2) + float2(-1, 1), 0, 1), instance };
}

fragment float coverageFragment(CoverageVertex input [[stage_in]], uint sampleIndex [[sample_id]],
                                constant DrawCommand *draws [[buffer(0)]],
                                device const float2 *vertices [[buffer(1)]],
                                device const float2 *clips [[buffer(2)]],
                                constant float2 *positions [[buffer(3)]]) {
  constant DrawCommand &draw = draws[input.index];
  float2 p = floor(input.position.xy) + positions[sampleIndex];
  return insideClips(draw, p, clips) &&
         contains(draw, toLocal(draw, p), vertices + draw.vertexOffset) ? 1.f : 0.f;
}

kernel void raster(texture2d<float, access::read_write> target [[texture(0)]],
                   texture2d<float, access::read> source [[texture(1)]],
                   texture2d<float, access::read> next [[texture(2)]],
                   texture2d<float, access::read> mask0 [[texture(3)]],
                   texture2d<float, access::read> mask1 [[texture(4)]],
                   texture2d<float, access::read> mask2 [[texture(5)]],
                   texture2d<float, access::read> mask3 [[texture(6)]],
                   texture2d<float, access::read> resolved [[texture(7)]],
                   constant DrawCommand *draws [[buffer(0)]],
                   device const float2 *vertices [[buffer(1)]],
                   device const float2 *clips [[buffer(2)]],
                   constant float4 *uniforms [[buffer(3)]],
                   uint3 coordinate [[thread_position_in_grid]]) {
  constant DrawCommand &draw = draws[coordinate.z];
  if (any(coordinate.xy >= draw.region.zw)) {
    return;
  }
  vertices += draw.vertexOffset;
  uint2 pixel = draw.region.xy + coordinate.xy;
  float2 center = float2(pixel) + 0.5f;
  float2 point = toLocal(draw, center);
  float coverage = 0;
  if (draw.flags & 32u) {
    coverage = resolved.read(pixel).r;
  } else if (draw.flags & 2u) {
    for (uint i = 0; i < 4; ++i) {
      float2 offset = float2((i & 1u) ? 0.25f : -0.25f, (i & 2u) ? 0.25f : -0.25f);
      coverage += insideClips(draw, center + offset, clips) &&
                  contains(draw, toLocal(draw, center + offset), vertices) ? 0.25f : 0.0f;
    }
  } else {
    coverage = insideClips(draw, center, clips) && contains(draw, point, vertices) ? 1.0f : 0.0f;
  }
  uint masks = draw.flags >> 8u;
  if (masks >= 1u) { coverage *= mask0.read(pixel).a; }
  if (masks >= 2u) { coverage *= mask1.read(pixel).a; }
  if (masks >= 3u) { coverage *= mask2.read(pixel).a; }
  if (masks >= 4u) { coverage *= mask3.read(pixel).a; }
  if (coverage == 0) {
    return;
  }
  float4 color = shade(draw, point, source, next);
  if (draw.flags & 64u) {
    color = saturate(duneEffect(color, center, point, uniforms, source));
  }
  bool associated = (draw.flags & 16u) != 0;
  if (draw.blend == DestinationIn || draw.blend == DestinationOut) {
    float erase = draw.blend == DestinationIn ? 1 - color.a : color.a;
    if (erase <= 0) {
      return;
    }
    color = target.read(pixel);
    if (associated) {
      color = toStraight(color);
    }
    color.a *= 1 - coverage * erase;
    if (color.a * 255.0f < 0.5f) {
      color = float4(0);
    }
  } else {
    color.a *= coverage;
    if (draw.blend != Replace && (draw.blend != SourceOver || color.a < 1)) {
      if (color.a <= 0) {
        return;
      }
      float4 backdrop = target.read(pixel);
      color = composite(color, associated ? toStraight(backdrop) : backdrop, draw.blend);
    }
  }
  if (associated) {
    color = premultiply(color);
  }
  target.write(floor(saturate(color) * 255.0f + 0.5f) / 255.0f, pixel);
}

kernel void present(texture2d<float, access::read> source [[texture(0)]],
                    texture2d<float, access::write> drawable [[texture(1)]],
                    constant uint &format [[buffer(0)]],
                    uint2 pixel [[thread_position_in_grid]]) {
  float4 value = source.read(pixel);
  if (format & 2u) {
    value = toStraight(value);
  }
  if (format & 1u) {
    float3 c = value.rgb;
    value.rgb = select(1.055f * pow(c, float3(1.f / 2.4f)) - 0.055f, c * 12.92f, c <= 0.0031308f);
  }
  drawable.write(premultiply(value), pixel);
}
)metal";

std::string MetalError(NSError *error, const char *fallback) {
  const char *message = error.localizedDescription.UTF8String;
  return message ? message : fallback;
}

id<MTLComputePipelineState> Pipeline(id<MTLDevice> device, id<MTLLibrary> library, NSString *name) {
  NSError *error = nil;
  auto function = [library newFunctionWithName:name];
  if (!function) {
    throw std::runtime_error("Metal kernel missing from compiled library");
  }
  auto result = [device newComputePipelineStateWithFunction:function error:&error];
  if (!result) {
    throw std::runtime_error(MetalError(error, "Cannot create compute pipeline"));
  }
  return result;
}

void Dispatch(id<MTLComputeCommandEncoder> encoder, NSUInteger width, NSUInteger height,
              NSUInteger depth = 1) {
  [encoder dispatchThreads:MTLSizeMake(width, height, depth) threadsPerThreadgroup:MTLSizeMake(8, 8, 1)];
}
} // namespace

class Metal final : public Gpu {
public:
  explicit Metal(void *view);
  ~Metal() override;
  RendererDeviceInfo DeviceInfo() const override;
  std::shared_ptr<GpuTexture> Upload(const Image &image) override;
  Status Update(GpuTexture &texture, const Image &image, Vector2u offset) override;
  std::expected<Image, Error> Read(const GpuTexture &texture) override;
  void Begin(const GpuTexture &target) override;
  void Encode(const Batch &batch, std::span<const Vector2f> vertices) override;
  void Abort() noexcept override;
  Status End(bool present, PixelFormat format) override;
  Status SetVsync(bool enabled) override;
  bool SupportsShaders() const noexcept override {
    return true;
  }
  bool SupportsVsync() const noexcept override {
    return true;
  }
  bool SupportsMsaa() const noexcept override;
  std::expected<std::shared_ptr<GpuShader>, Error> Compile(std::string_view body) override;
  void Coverage(const Batch &group, std::span<const Vector2f> vertices, id<MTLBuffer> geometry);

private:
  struct State;
  std::unique_ptr<State> state;
};

std::unique_ptr<Gpu> CreateMetal(void *view) {
  return std::make_unique<Metal>(view);
}

struct MetalTexture final : GpuTexture {
  id<MTLTexture> texture;
};

struct Metal::State {
  id<MTLDevice> device;
  id<MTLCommandQueue> queue;
  id<MTLComputePipelineState> raster;
  id<MTLComputePipelineState> present;
  id<MTLRenderPipelineState> coverage;
  id<MTLTexture> resolved, samples;

  // Never reuse a range until the referencing command buffer has completed.
  // Overflow remains transient, so retained storage is bounded by four strokes.
  struct GeometrySlot {
    id<MTLBuffer> buffer;
    __weak id<MTLCommandBuffer> owner;
  };
  std::array<GeometrySlot, 4> geometry{};
  MTLSamplePosition positions[4]{};
  id<MTLCommandBuffer> commands;
  id<MTLCommandBuffer> last;
  id<MTLComputeCommandEncoder> encoder;
  id<MTLTexture> target;
  std::shared_ptr<GpuTexture> fallback;
  CAMetalLayer *layer;
  std::shared_ptr<std::atomic_bool> failed = std::make_shared<std::atomic_bool>(false);

  ~State() {
    if (encoder) {
      [encoder endEncoding];
    }
    [layer removeFromSuperlayer];
  }

  bool Synchronize() const {
    [last waitUntilCompleted];
    return !failed->load() && last.status != MTLCommandBufferStatusError;
  }
};

RendererDeviceInfo Metal::DeviceInfo() const {
  @autoreleasepool {
    RendererDeviceInfo info;
    if (const char *name = state->device.name.UTF8String; name && *name) {
      info.name = name;
    }
    // Construction requires the Apple GPU family. Metal exposes no separate driver version.
    info.vendor = "Apple";
    return info;
  }
}

Metal::Metal(void *view) : state(std::make_unique<State>()) {
  @autoreleasepool {
    state->device = MTLCreateSystemDefaultDevice();
    if (!state->device || ![state->device supportsFamily:MTLGPUFamilyApple4] ||
        state->device.readWriteTextureSupport < MTLReadWriteTextureTier2) {
      throw std::runtime_error("Metal rendering requires an Apple GPU with tier 2 read-write textures");
    }

    state->queue = [state->device newCommandQueue];
    if (!state->queue) {
      throw std::runtime_error("Cannot allocate a Metal command queue");
    }

    NSError *error = nil;
    NSString *source = [NSString stringWithUTF8String:kernels];
    if (!source) {
      throw std::runtime_error("Invalid Metal shader source");
    }
    auto library = [state->device newLibraryWithSource:source options:nil error:&error];
    if (!library) {
      throw std::runtime_error(MetalError(error, "Cannot compile Metal library"));
    }
    state->raster = Pipeline(state->device, library, @"raster");
    state->present = Pipeline(state->device, library, @"present");
    if ([state->device supportsTextureSampleCount:4]) {
      auto descriptor = [[MTLRenderPipelineDescriptor alloc] init];
      descriptor.vertexFunction = [library newFunctionWithName:@"coverageVertex"];
      descriptor.fragmentFunction = [library newFunctionWithName:@"coverageFragment"];
      descriptor.colorAttachments[0].pixelFormat = MTLPixelFormatR8Unorm;
      descriptor.rasterSampleCount = 4;
      state->coverage = [state->device newRenderPipelineStateWithDescriptor:descriptor error:&error];
      [state->device getDefaultSamplePositions:state->positions count:4];
    }
    state->fallback = Upload(Image{ { 1, 1 } });

    if (view) {
      NSView *host = (__bridge NSView *)view;
      host.wantsLayer = YES;
      auto layer = [CAMetalLayer layer];
      layer.frame = host.bounds;
      layer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
      layer.device = state->device;
      layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
      layer.framebufferOnly = NO;
      layer.opaque = NO;
      [host.layer addSublayer:layer];
      state->layer = layer;
    }
  }
}

Metal::~Metal() = default;

std::shared_ptr<GpuTexture> Metal::Upload(const Image &image) {
  @autoreleasepool {
    auto dimensions = image.Size();
    auto descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                         width:dimensions.x
                                                                        height:dimensions.y
                                                                     mipmapped:NO];
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite;

    auto result = std::make_shared<MetalTexture>();
    result->texture = [state->device newTextureWithDescriptor:descriptor];
    if (!result->texture) {
      throw std::runtime_error("Metal texture allocation failed");
    }

    [result->texture replaceRegion:MTLRegionMake2D(0, 0, dimensions.x, dimensions.y)
                       mipmapLevel:0
                         withBytes:image.Pixels().data()
                       bytesPerRow:dimensions.x * sizeof(Color)];
    return result;
  }
}

std::expected<void, Error> Metal::Update(GpuTexture &handle, const Image &image, Vector2u offset) {
  auto &texture = static_cast<MetalTexture &>(handle);
  if (!state->Synchronize()) {
    return std::unexpected(Error{ ErrorCode::DeviceLost, "Metal command failed before texture update" });
  }

  const auto size = image.Size();
  [texture.texture replaceRegion:MTLRegionMake2D(offset.x, offset.y, size.x, size.y)
                     mipmapLevel:0
                       withBytes:image.Pixels().data()
                     bytesPerRow:size.x * sizeof(Color)];
  return {};
}

std::expected<Image, Error> Metal::Read(const GpuTexture &handle) {
  const auto &texture = static_cast<const MetalTexture &>(handle);
  if (!state->Synchronize()) {
    return std::unexpected(Error{ ErrorCode::DeviceLost, "Metal command failed before readback" });
  }

  const Size2u size{ static_cast<unsigned>(texture.texture.width),
                     static_cast<unsigned>(texture.texture.height) };
  Image image{ size };
  [texture.texture getBytes:image.Pixels().data()
                bytesPerRow:size.x * sizeof(Color)
                 fromRegion:MTLRegionMake2D(0, 0, size.x, size.y)
                mipmapLevel:0];
  return image;
}

void Metal::Begin(const GpuTexture &handle) {
  const auto &target = static_cast<const MetalTexture &>(handle);
  @autoreleasepool {
    if (state->failed->load()) {
      throw std::runtime_error("Metal device lost, recreate renderer");
    }
    state->commands = [state->queue commandBuffer];
    state->encoder = [state->commands computeCommandEncoder];
    if (!state->encoder) {
      throw std::runtime_error("Unable to start a Metal frame");
    }

    state->target = target.texture;
    [state->encoder setComputePipelineState:state->raster];
    [state->encoder setTexture:state->target atIndex:0];
  }
}

Gpu::Status Metal::SetVsync(bool enabled) {
  if (!state->layer) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Vsync requires a presentation layer" });
  }
  state->layer.displaySyncEnabled = enabled;
  return {};
}

struct MetalShader final : GpuShader {
  id<MTLComputePipelineState> pipeline;
};

bool Metal::SupportsMsaa() const noexcept {
  return state->coverage != nil;
}

std::expected<std::shared_ptr<GpuShader>, Error> Metal::Compile(std::string_view body) {
  @autoreleasepool {
    std::string source{ kernels };
    constexpr std::string_view marker = "/*DUNE_EFFECT*/ return color;";
    source.replace(source.find(marker), marker.size(), body);
    NSString *code = [NSString stringWithUTF8String:source.c_str()];
    if (!code) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Shader source must be UTF-8" });
    }
    NSError *error = nil;
    auto library = [state->device newLibraryWithSource:code options:nil error:&error];
    if (!library) {
      return std::unexpected(
          Error{ ErrorCode::InvalidData, MetalError(error, "Could not compile Metal shader") });
    }
    try {
      auto shader = std::make_shared<MetalShader>();
      shader->pipeline = Pipeline(state->device, library, @"raster");
      return shader;
    } catch (const std::exception &exception) {
      return std::unexpected(Error{ ErrorCode::Platform, exception.what() });
    }
  }
}

void Metal::Coverage(const Batch &group, std::span<const Vector2f> vertices, id<MTLBuffer> geometry) {
  const auto width = state->target.width, height = state->target.height;
  if (state->resolved.width != width || state->resolved.height != height) {
    auto description = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                          width:width
                                                                         height:height
                                                                      mipmapped:NO];
    description.storageMode = MTLStorageModePrivate;
    description.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    auto resolved = [state->device newTextureWithDescriptor:description];
    description.textureType = MTLTextureType2DMultisample;
    description.usage = MTLTextureUsageRenderTarget;
    description.sampleCount = 4;
    auto samples = [state->device newTextureWithDescriptor:description];
    if (!resolved || !samples) {
      throw std::runtime_error("Cannot allocate 4x Metal coverage targets");
    }
    state->samples = samples;
    state->resolved = resolved;
  }
  [state->encoder endEncoding];
  state->encoder = nil;
  auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
  auto attachment = pass.colorAttachments[0];
  attachment.texture = state->samples;
  attachment.resolveTexture = state->resolved;
  attachment.loadAction = MTLLoadActionDontCare;
  attachment.storeAction = MTLStoreActionMultisampleResolve;
  auto render = [state->commands renderCommandEncoderWithDescriptor:pass];
  if (!render) {
    throw std::runtime_error("Cannot create Metal multisample pass");
  }
  const Vector2f size{ static_cast<float>(width), static_cast<float>(height) };
  const auto length = group.count * sizeof(DrawCommand);
  [render setRenderPipelineState:state->coverage];
  [render setVertexBytes:group.commands.data() length:length atIndex:0];
  [render setVertexBytes:&size length:sizeof(size) atIndex:1];
  [render setFragmentBytes:group.commands.data() length:length atIndex:0];
  if (geometry) {
    [render setFragmentBuffer:geometry offset:0 atIndex:1];
  } else {
    [render setFragmentBytes:vertices.data() length:vertices.size_bytes() atIndex:1];
  }
  [render setFragmentBytes:group.clips.data()
                    length:std::max(1u, group.clipCount) * sizeof(Vector2f)
                   atIndex:2];
  [render setFragmentBytes:state->positions length:sizeof(state->positions) atIndex:3];
  [render drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:group.count];
  [render endEncoding];
  state->encoder = [state->commands computeCommandEncoder];
  if (!state->encoder) {
    throw std::runtime_error("Cannot resume Metal rasterization");
  }
  [state->encoder setTexture:state->target atIndex:0];
}

void Metal::Encode(const Batch &group, std::span<const Vector2f> vertices) {
  @autoreleasepool {
    const Vector2f unused{};
    if (vertices.empty()) {
      vertices = { &unused, 1 };
    }
    id<MTLBuffer> geometry = nil;
    if (vertices.size_bytes() > 4096) {
      for (auto &slot : state->geometry) {
        auto owner = slot.owner;
        if (owner && owner.status < MTLCommandBufferStatusCompleted) {
          continue;
        }
        if (slot.buffer.length < vertices.size_bytes()) {
          slot.buffer = [state->device newBufferWithLength:vertices.size_bytes()
                                                   options:MTLResourceStorageModeShared];
        }
        geometry = slot.buffer;
        if (geometry) {
          slot.owner = state->commands;
          std::memcpy(geometry.contents, vertices.data(), vertices.size_bytes());
        }
        break;
      }
      if (!geometry) {
        geometry = [state->device newBufferWithBytes:vertices.data()
                                              length:vertices.size_bytes()
                                             options:MTLResourceStorageModeShared];
      }
      if (!geometry) {
        throw std::runtime_error("Cannot allocate Metal geometry buffer");
      }
    }
    const auto flags = group.commands[0].flags;
    if (flags & 32) {
      Coverage(group, vertices, geometry);
    }

    auto encoder = state->encoder;
    const auto texture = [&](const std::shared_ptr<GpuTexture> &image) {
      return static_cast<const MetalTexture &>(*(image ? image : state->fallback)).texture;
    };
    auto pipeline =
        bindings.shader ? static_cast<const MetalShader &>(*bindings.shader).pipeline : state->raster;
    [encoder setComputePipelineState:pipeline];
    [encoder setTexture:texture(group.source) atIndex:1];
    [encoder setTexture:texture(group.next) atIndex:2];
    for (unsigned i = 0; i < bindings.masks.size(); ++i) {
      [encoder setTexture:texture(bindings.masks[i]) atIndex:3 + i];
    }
    [encoder setTexture:((flags & 32) ? state->resolved : texture(nullptr)) atIndex:7];
    [encoder setBytes:group.commands.data() length:group.count * sizeof(DrawCommand) atIndex:0];
    if (geometry) {
      [encoder setBuffer:geometry offset:0 atIndex:1];
    } else {
      [encoder setBytes:vertices.data() length:vertices.size_bytes() atIndex:1];
    }
    [encoder setBytes:group.clips.data() length:std::max(1u, group.clipCount) * sizeof(Vector2f) atIndex:2];
    [encoder setBytes:bindings.parameters.data() length:sizeof(ShaderParameters) atIndex:3];
    Dispatch(encoder, group.grid.x, group.grid.y, group.count);
  }
}

void Metal::Abort() noexcept {
  [state->encoder endEncoding];
  state->encoder = nil;
  state->target = nil;
  state->commands = nil;
}

std::expected<void, Error> Metal::End(bool present, PixelFormat format) {
  @autoreleasepool {
    id<CAMetalDrawable> drawable = nil;
    if (present) {
      auto width = state->target.width, height = state->target.height;
      state->layer.drawableSize = CGSizeMake(width, height);
      drawable = [state->layer nextDrawable];
      if (drawable) {
        [state->encoder setComputePipelineState:state->present];
        const auto storage = static_cast<unsigned>(format);
        [state->encoder setBytes:&storage length:sizeof(storage) atIndex:0];
        [state->encoder setTexture:state->target atIndex:0];
        [state->encoder setTexture:drawable.texture atIndex:1];
        Dispatch(state->encoder, width, height);
      }
    }

    [state->encoder endEncoding];
    if (drawable) {
      [state->commands presentDrawable:drawable];
    }
    // Avoid capturing the renderer. The callback may outlive its owner.
    auto failed = state->failed;
    [state->commands addCompletedHandler:^(id<MTLCommandBuffer> result) {
      if (result.status == MTLCommandBufferStatusError) {
        failed->store(true);
      }
    }];
    [state->commands commit];
    state->last = state->commands;
    state->encoder = nil;
    state->target = nil;
    state->commands = nil;
    if (failed->load()) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Metal command buffer failure" });
    }
    if (present && !drawable) {
      return std::unexpected(Error{ ErrorCode::Platform, "No Metal drawable available" });
    }
    return {};
  }
}
} // namespace dune::detail

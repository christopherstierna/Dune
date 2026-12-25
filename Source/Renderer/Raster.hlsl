// Shared Direct3D 11 and Vulkan compute rasterizer. See Internal.hpp for
// command packing. Each thread owns one pixel of one disjoint rectangle.
// Resources are packed RGBA8 words. No typed UAV loads or float atomics.
#ifdef DUNE_SPIRV
[[vk::push_constant]]
cbuffer Parameters {
#else
cbuffer Parameters : register(b10) {
#endif
  uint2 outputSize;
  uint2 sourceSize;
  uint2 nextSize;
  uint storageFormat;
  uint blueFirst;
  float4 uniforms[4];
};

StructuredBuffer<uint> image : register(t1);

float4 unpackColor(uint value) {
  return float4(uint4(value, value >> 8, value >> 16, value >> 24) & 255u) / 255.0f;
}

uint packColor(float4 value) {
  // GPU reciprocal approximations can put exact half-byte ties (such as
  // two equal-alpha colors in Add) a few float ULPs below the midpoint.
  uint4 bytes = uint4(floor(saturate(value) * 255.0f + 0.50003f));
  return bytes.x | (bytes.y << 8) | (bytes.z << 16) | (bytes.w << 24);
}

float4 premultiply(float4 color) {
  return float4(color.rgb * color.a, color.a);
}

float4 toStraight(float4 color) {
  return color.a > 0 ? float4(color.rgb / color.a, color.a) : float4(0,0,0,0);
}

// HLSL 2021 requires a scalar condition for ?:, while shader model 5
// lacks the newer select intrinsic. Select each channel independently.
float3 selectChannels(bool3 condition, float3 yes, float3 no) {
  return float3(condition.x ? yes.x : no.x, condition.y ? yes.y : no.y, condition.z ? yes.z : no.z);
}

#ifdef DUNE_PRESENT
#ifdef DUNE_SPIRV
RWStructuredBuffer<uint> converted : register(u0);
#else
RWTexture2D<float4> converted : register(u0);
#endif

[numthreads(8,8,1)]
void main(uint3 coordinate : SV_DispatchThreadID) {
  if (any(coordinate.xy >= outputSize)) {
    return;
  }
  uint address = coordinate.y * outputSize.x + coordinate.x;
  float4 value = unpackColor(image[address]);
  if (storageFormat & 2u) {
    value = toStraight(value);
  }
  if (storageFormat & 1u) {
    float3 c = value.rgb;
    value.rgb = selectChannels(c <= 0.0031308f, c * 12.92f,
                               1.055f * pow(abs(c), 1.0f / 2.4f) - 0.055f);
  }
  value = premultiply(value);
#ifdef DUNE_SPIRV
  converted[address] = packColor(blueFirst ? value.bgra : value);
#else
  converted[coordinate.xy] = saturate(value);
#endif
}
#else

struct DrawCommand {
  float4 basis;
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

RWStructuredBuffer<uint> target : register(u0);
StructuredBuffer<uint> nextLevel : register(t2);
StructuredBuffer<uint> mask0 : register(t3);
StructuredBuffer<uint> mask1 : register(t4);
StructuredBuffer<uint> mask2 : register(t5);
StructuredBuffer<uint> mask3 : register(t6);
StructuredBuffer<DrawCommand> draws : register(t7);
StructuredBuffer<float2> vertices : register(t8);
StructuredBuffer<float2> clips : register(t9);

static const uint Rectangle = 0, Ellipse = 1, Segment = 2, Polygon = 3, Sprite = 4, Stroke = 5;
static const uint Solid = 0, Radial = 2;
static const uint SourceOver = 0, Replace = 1, Add = 2, Multiply = 3, Screen = 4, Overlay = 5;
static const uint Darken = 6, Lighten = 7, Difference = 8, Exclusion = 9;
static const uint DestinationOver = 10, DestinationOut = 11, DestinationIn = 12;

float2 toLocal(DrawCommand draw, float2 p) {
  return draw.basis.xy * p.x + draw.basis.zw * p.y + draw.offset;
}

float cross2(float2 a, float2 b) {
  return a.x * b.y - a.y * b.x;
}

bool insidePolygon(StructuredBuffer<float2> points, uint baseIndex, uint count, float2 p) {
  bool inside = false;
  float2 previous = points[baseIndex + count - 1];
  for (uint i = 0; i < count; ++i) {
    float2 current = points[baseIndex + i];
    if (current.x == 1152921504606846976.0f) {
      previous = points[baseIndex + i + uint(current.y)];
      continue;
    }
    if ((current.y > p.y) != (previous.y > p.y)) {
      // Center the edge test at the sample. This preserves the nearby
      // endpoint's precision and uses the same products in either winding.
      float left = (p.x - current.x) * (previous.y - p.y);
      float right = (p.y - current.y) * (previous.x - p.x);
      if (previous.y > current.y ? left < right : left > right) {
        inside = !inside;
      }
    }
    previous = current;
  }
  return inside;
}

bool insideClips(DrawCommand draw, float2 pixel) {
  uint start = 0;
  for (uint i = 0; i < 8; ++i) {
    uint end = draw.clipEnds[i];
    if (!end) { break; }
    if (!insidePolygon(clips, start, end - start, pixel)) {
      return false;
    }
    start = end;
  }
  return true;
}

bool contains(DrawCommand draw, float2 p) {
  float4 g = draw.geometry;
  float2 delta = p - g.xy;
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
    float2 tail = p - g.zw;
    if (dot(tail, axis) >= 0) {
      return dot(tail, tail) <= draw.radius * draw.radius;
    }
    return abs(dot(p, draw.sampling.xy) + draw.sampling.z) <= draw.radius;
  }
  case Polygon:
    return insidePolygon(vertices, draw.vertexOffset, draw.vertexCount, p);
  case Stroke: {
    uint i = 0;
    while (i < draw.vertexCount) {
      float2 low = vertices[draw.vertexOffset + i], high = vertices[draw.vertexOffset + i + 1], node = vertices[draw.vertexOffset + i + 2];
      uint end = uint(node.x);
      if (any(p < low) || any(p > high)) {
        i = end;
        continue;
      }
      i += 3;
      if (node.y == 0) {
        continue;
      }
      for (; i < end; i += 4) {
        float2 a = vertices[draw.vertexOffset + i], b = vertices[draw.vertexOffset + i + 1], c = vertices[draw.vertexOffset + i + 2], d = vertices[draw.vertexOffset + i + 3];
        if (all(a == c)) {
          float2 displacement = p - a;
          if (dot(displacement, displacement) <= draw.radius * draw.radius &&
              dot(displacement, b) >= 0 && dot(displacement, d) >= 0) {
            return true;
          }
        } else if (cross2(b - a, p - a) >= 0 && cross2(c - b, p - b) >= 0 &&
                   cross2(d - c, p - c) >= 0 && cross2(a - d, p - d) >= 0) {
          return true;
        }
      }
    }
    return false;
  }
  case Sprite:
    return all(p >= 0.0f) && all(p < g.zw);
  }
  return false;
}

float3 blendChannels(float3 s, float3 d, uint mode) {
  switch (mode) {
  case Multiply: return s * d;
  case Screen: return s + d - s * d;
  case Overlay: return selectChannels(d <= 0.5f, 2 * s * d, 1 - 2 * (1 - s) * (1 - d));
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

float4 texel(StructuredBuffer<uint> level, uint2 dimensions, DrawCommand draw, int2 size, int2 location) {
  int2 index = int2(addressTexel(location.x, size.x, draw.addressX),
             addressTexel(location.y, size.y, draw.addressY));
  uint2 pos = uint2(draw.geometry.xy) + uint2(index);
  float4 value = unpackColor(level[pos.y * dimensions.x + pos.x]);
  if (draw.flags & 1u) {
    return (draw.flags & 16u) ? value : premultiply(value);
  }
  return (draw.flags & 16u) ? toStraight(value) : value;
}

float4 sampleLevel(StructuredBuffer<uint> level, uint2 dimensions, DrawCommand draw, float2 position) {
  int2 size = int2(draw.geometry.zw);
  if (draw.flags & 4u) {
    size = int2(dimensions);
    position *= float2(size) / draw.geometry.zw;
  }
  if (!(draw.flags & 1u)) {
    return texel(level, dimensions, draw, size, int2(floor(position)));
  }
  position -= 0.5f;
  int2 base = int2(floor(position));
  float2 f = frac(position);
  float4 row0 = lerp(texel(level, dimensions, draw, size, base),
                    texel(level, dimensions, draw, size, base + int2(1,0)), f.x);
  float4 row1 = lerp(texel(level, dimensions, draw, size, base + int2(0,1)),
                    texel(level, dimensions, draw, size, base + int2(1,1)), f.x);
  return lerp(row0, row1, f.y);
}

float4 shade(DrawCommand draw, float2 p) {
  if (draw.shape == Sprite) {
    float2 coord = mad(p, draw.sampling.zw, draw.sampling.xy);
    uint count = (draw.flags & 8u) ? uint(draw.gradient.z) : 1u;
    float4 color = 0.0f;
    for (uint i = 0; i < count; ++i) {
      float2 position = coord + draw.gradient.xy * (float(i) - float(count - 1) * 0.5f);
      float4 value = sampleLevel(image, sourceSize, draw, position);
      if (draw.mipFraction > 0) {
        value = lerp(value, sampleLevel(nextLevel, nextSize, draw, position), draw.mipFraction);
      }
      color += value;
    }
    color /= float(count);
    return ((draw.flags & 1u) ? toStraight(color) : color) * draw.start;
  }
  if (draw.shade == Solid) {
    return draw.start;
  }
  float2 delta = p - draw.gradient.xy;
  float t = draw.shade == Radial ? length(delta) / draw.gradient.z : dot(delta, draw.gradient.zw);
  return lerp(draw.start, draw.end, saturate(t));
}


// Compiled only from caller-trusted source code. The buffer "image" holds
// packed texels of the first sampled mip. The fallback is one pixel.
float4 duneEffect(float4 color, float2 pixel, float2 local) {
  /*DUNE_EFFECT*/ return color;
}

[numthreads(8,8,1)]
void main(uint3 coordinate : SV_DispatchThreadID) {
  DrawCommand draw = draws[coordinate.z];
  if (any(coordinate.xy >= draw.region.zw)) {
    return;
  }
  uint2 pixel = draw.region.xy + coordinate.xy;
  uint address = pixel.y * outputSize.x + pixel.x;
  float2 center = float2(pixel) + 0.5f;
  float2 p = toLocal(draw, center);
  float coverage = 0.0f;
  if (draw.flags & 2u) {
    for (uint i = 0; i < 4; ++i) {
      float2 delta = float2((i & 1u) ? 0.25f : -0.25f, (i & 2u) ? 0.25f : -0.25f);
      coverage += insideClips(draw, center + delta) &&
                  contains(draw, toLocal(draw, center + delta)) ? 0.25f : 0.0f;
    }
  } else {
    coverage = insideClips(draw, center) && contains(draw, p) ? 1.0f : 0.0f;
  }
  uint masks = draw.flags >> 8u;
  if (masks >= 1u) { coverage *= (mask0[address] >> 24) / 255.0f; }
  if (masks >= 2u) { coverage *= (mask1[address] >> 24) / 255.0f; }
  if (masks >= 3u) { coverage *= (mask2[address] >> 24) / 255.0f; }
  if (masks >= 4u) { coverage *= (mask3[address] >> 24) / 255.0f; }
  if (coverage == 0) {
    return;
  }
  float4 color = shade(draw, p);
  if (draw.flags & 64u) {
    color = saturate(duneEffect(color, center, p));
  }
  bool associated = (draw.flags & 16u) != 0;
  if (draw.blend == DestinationIn || draw.blend == DestinationOut) {
    float erase = draw.blend == DestinationIn ? 1 - color.a : color.a;
    if (erase <= 0) {
      return;
    }
    color = unpackColor(target[address]);
    if (associated) {
      color = toStraight(color);
    }
    color.a *= 1 - coverage * erase;
    if (color.a * 255.0f < 0.5f) {
      color = float4(0,0,0,0);
    }
  } else {
    color.a *= coverage;
    if (draw.blend != Replace && (draw.blend != SourceOver || color.a < 1)) {
      if (color.a <= 0) {
        return;
      }
      float4 backdrop = unpackColor(target[address]);
      color = composite(color, associated ? toStraight(backdrop) : backdrop, draw.blend);
    }
  }
  if (associated) {
    color = premultiply(color);
  }
  target[address] = packColor(color);
}
#endif

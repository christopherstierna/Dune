#pragma once

#include "Internal.hpp"

#include <string>

namespace dune::detail {
// Shared push constants / D3D11 constant buffer. Match Raster.hlsl.
struct alignas(16) ComputeParameters {
  Size2u outputSize{};
  Size2u sourceSize{};
  Size2u nextSize{};
  unsigned format{};
  unsigned blueFirst{};
  ShaderParameters uniforms{};
};
static_assert(sizeof(ComputeParameters) == 96);
static_assert(offsetof(ComputeParameters, uniforms) == 32);
static_assert(offsetof(DrawCommand, clipEnds) == 128 && offsetof(DrawCommand, sampling) == 160);

#if defined(_WIN32) || defined(DUNE_RENDERER_SHADERC)
inline constexpr std::string_view RasterSource =
#include "Raster.inc"
    ;

inline std::string CustomHlsl(std::string_view body) {
  constexpr std::string_view marker = "/*DUNE_EFFECT*/ return color;";
  std::string code{ RasterSource };
  code.replace(code.find(marker), marker.size(), body);
  return code;
}
#endif
} // namespace dune::detail

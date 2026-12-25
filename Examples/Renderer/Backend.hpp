#pragma once

#include <optional>
#include <string_view>

#include <Dune/Renderer.hpp>

namespace examples {
inline std::optional<dune::RendererBackend> Backend(std::string_view flag) {
  if (flag == "--metal") {
    return dune::RendererBackend::Metal;
  }
  if (flag == "--vulkan") {
    return dune::RendererBackend::Vulkan;
  }
  if (flag == "--direct2d") {
    return dune::RendererBackend::Direct2D;
  }
  if (flag == "--software") {
    return dune::RendererBackend::Software;
  }
  return {};
}
inline const char *BackendName(dune::RendererBackend backend) {
  switch (backend) {
  case dune::RendererBackend::Metal:
    return "Metal";
  case dune::RendererBackend::Direct2D:
    return "Direct2D";
  case dune::RendererBackend::Vulkan:
    return "Vulkan";
  case dune::RendererBackend::Software:
    return "Software";
  }
  return "Unknown";
}
} // namespace examples

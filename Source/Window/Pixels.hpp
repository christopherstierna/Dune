#pragma once

#include <cstdint>

#include <Dune/Core/Color.hpp>

namespace dune::detail {
// Numeric ARGB, independent of the destination buffer's byte order.
[[nodiscard]] constexpr std::uint32_t PremultipliedArgb(Color color) noexcept {
  const auto premultiply = [alpha = std::uint32_t{ color.a }](std::uint8_t channel) {
    return (alpha * channel + 127) / 255;
  };
  return (std::uint32_t{ color.a } << 24) | (premultiply(color.r) << 16) | (premultiply(color.g) << 8) |
         premultiply(color.b);
}
} // namespace dune::detail

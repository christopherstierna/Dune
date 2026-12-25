#pragma once

#include <algorithm>
#include <cstdint>

namespace dune::detail {
// joydev normalizes axes to [-32767, 32767]. Also accept the full signed range.
[[nodiscard]] constexpr float LinuxStick(std::int16_t value) noexcept {
  return std::max(-1.f, value / 32767.f);
}

[[nodiscard]] constexpr float LinuxTrigger(std::int16_t value) noexcept {
  return (LinuxStick(value) + 1.f) * .5f;
}
} // namespace dune::detail

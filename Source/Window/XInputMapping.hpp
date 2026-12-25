#pragma once

#include <array>
#include <cstdint>

#include <Dune/Window/Gamepad.hpp>

namespace dune::detail {
// XINPUT_GAMEPAD::wButtons. Ignore the reserved 0x0400 and 0x0800 bits.
constexpr Flags<GamepadButton> XInputButtons(std::uint16_t bits) noexcept {
  Flags<GamepadButton> result;
  result.Set(GamepadButton::Up, (bits & 0x0001) != 0);
  result.Set(GamepadButton::Down, (bits & 0x0002) != 0);
  result.Set(GamepadButton::Left, (bits & 0x0004) != 0);
  result.Set(GamepadButton::Right, (bits & 0x0008) != 0);
  result.Set(GamepadButton::Menu, (bits & 0x0010) != 0);
  result.Set(GamepadButton::Options, (bits & 0x0020) != 0);
  result.Set(GamepadButton::LeftStick, (bits & 0x0040) != 0);
  result.Set(GamepadButton::RightStick, (bits & 0x0080) != 0);
  result.Set(GamepadButton::LeftShoulder, (bits & 0x0100) != 0);
  result.Set(GamepadButton::RightShoulder, (bits & 0x0200) != 0);
  result.Set(GamepadButton::South, (bits & 0x1000) != 0);
  result.Set(GamepadButton::East, (bits & 0x2000) != 0);
  result.Set(GamepadButton::West, (bits & 0x4000) != 0);
  result.Set(GamepadButton::North, (bits & 0x8000) != 0);
  return result;
}

constexpr std::array<float, 6> XInputAxes(std::int16_t lx, std::int16_t ly, std::int16_t rx, std::int16_t ry,
                                          std::uint8_t lt, std::uint8_t rt) noexcept {
  // Preserve the full asymmetric stick range. Invert Y after widening because
  // the opposite of -32768 does not fit in a signed 16-bit value.
  const auto stick = [](std::int16_t value) { return value / (value < 0 ? 32768.f : 32767.f); };
  return { stick(lx), -stick(ly), stick(rx), -stick(ry), lt / 255.f, rt / 255.f };
}
} // namespace dune::detail

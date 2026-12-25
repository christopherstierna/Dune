#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dune {
/// @addtogroup Core
/// @{

/// Straight-alpha color with sRGB-encoded byte channels. Default is opaque black.
struct Color {
  std::uint8_t r{};      ///< Encoded red.
  std::uint8_t g{};      ///< Encoded green.
  std::uint8_t b{};      ///< Encoded blue.
  std::uint8_t a{ 255 }; ///< Linear opacity.

  static const Color Black;       ///< Opaque black.
  static const Color White;       ///< Opaque white.
  static const Color Transparent; ///< Transparent black.
  static const Color Red;         ///< Opaque red.
  static const Color Green;       ///< Opaque green.
  static const Color Blue;        ///< Opaque blue.

  /// Numeric 0xRRGGBBAA, independent of host byte order.
  [[nodiscard]] constexpr std::uint32_t ToRGBA() const noexcept {
    return (std::uint32_t{ r } << 24) | (std::uint32_t{ g } << 16) | (std::uint32_t{ b } << 8) | a;
  }

  /// Extract bytes from numeric 0xRRGGBBAA.
  [[nodiscard]] static constexpr Color FromRGBA(std::uint32_t value) noexcept {
    return { static_cast<std::uint8_t>(value >> 24), static_cast<std::uint8_t>(value >> 16),
             static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value) };
  }

  /// Exact channel comparison.
  constexpr bool operator==(const Color &) const = default;
};

inline constexpr Color Color::Black{ 0, 0, 0 };
inline constexpr Color Color::White{ 255, 255, 255 };
inline constexpr Color Color::Transparent{ 0, 0, 0, 0 };
inline constexpr Color Color::Red{ 255, 0, 0 };
inline constexpr Color Color::Green{ 0, 255, 0 };
inline constexpr Color Color::Blue{ 0, 0, 255 };

/// Straight-alpha color in linear sRGB primaries, nominally [0,1] per component.
struct LinearColor {
  float r{};    ///< Linear red.
  float g{};    ///< Linear green.
  float b{};    ///< Linear blue.
  float a{ 1 }; ///< Linear opacity.
};

namespace detail {
[[nodiscard]] inline std::uint8_t ToByte(float normalized) noexcept {
  if (!(normalized > 0)) {
    return 0;
  }
  return static_cast<std::uint8_t>(std::min(normalized, 1.0f) * 255.0f + 0.5f);
}
} // namespace detail

/// Decode the sRGB transfer curve. Alpha is scaled without gamma correction.
[[nodiscard]] inline LinearColor ToLinear(Color color) noexcept {
  const auto decode = [](std::uint8_t value) {
    const float channel = value / 255.0f;
    return channel <= 0.04045f ? channel / 12.92f : std::pow((channel + 0.055f) / 1.055f, 2.4f);
  };
  return { decode(color.r), decode(color.g), decode(color.b), color.a / 255.0f };
}

/// Encode linear RGB as sRGB. Saturate to the byte range, map NaN to zero and round to nearest.
[[nodiscard]] inline Color ToSRGB(LinearColor color) noexcept {
  const auto encode = [](float channel) {
    const float value =
        channel <= 0.0031308f ? 12.92f * channel : 1.055f * std::pow(channel, 1.0f / 2.4f) - 0.055f;
    return detail::ToByte(value);
  };
  return { encode(color.r), encode(color.g), encode(color.b), detail::ToByte(color.a) };
}
/// @}
} // namespace dune

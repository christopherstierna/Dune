#pragma once

#include <algorithm>

#include <Dune/Renderer/Image.hpp>

namespace dune::detail {
constexpr bool ValidFormat(PixelFormat format) {
  return format >= PixelFormat::Rgba8Srgb && format <= PixelFormat::Rgba8LinearPremultiplied;
}

constexpr bool Linear(PixelFormat format) {
  return format == PixelFormat::Rgba8Linear || format == PixelFormat::Rgba8LinearPremultiplied;
}

constexpr bool Associated(PixelFormat format) {
  return format == PixelFormat::Rgba8SrgbPremultiplied || format == PixelFormat::Rgba8LinearPremultiplied;
}

inline Color EncodePixel(Color color, PixelFormat format) {
  if (format == PixelFormat::Rgba8Srgb) {
    return color;
  }
  const auto channels =
      Linear(format) ? ToLinear(color)
                     : LinearColor{ color.r / 255.f, color.g / 255.f, color.b / 255.f, color.a / 255.f };
  const float scale = Associated(format) ? channels.a : 1.f;
  return { ToByte(channels.r * scale), ToByte(channels.g * scale), ToByte(channels.b * scale), color.a };
}

inline Color DecodePixel(Color pixel, PixelFormat format) {
  if (format == PixelFormat::Rgba8Srgb) {
    return pixel;
  }
  if (Associated(format) && !pixel.a) {
    return Color::Transparent;
  }
  const float divisor = Associated(format) ? static_cast<float>(pixel.a) : 255.f;
  if (Linear(format)) {
    return ToSRGB({ pixel.r / divisor, pixel.g / divisor, pixel.b / divisor, pixel.a / 255.f });
  }
  return { ToByte(pixel.r / divisor), ToByte(pixel.g / divisor), ToByte(pixel.b / divisor), pixel.a };
}

inline Image EncodePixels(const Image &source, PixelFormat format) {
  Image result{ source.Size() };
  std::ranges::transform(source.Pixels(), result.Pixels().begin(),
                         [=](Color pixel) { return EncodePixel(pixel, format); });
  return result;
}

inline void DecodePixels(Image &image, PixelFormat format) {
  if (format != PixelFormat::Rgba8Srgb) {
    for (auto &pixel : image.Pixels()) {
      pixel = DecodePixel(pixel, format);
    }
  }
}
} // namespace dune::detail

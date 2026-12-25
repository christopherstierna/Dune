#include "ColorStorage.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace dune {
namespace {
// Check the last addressed byte without computing a potentially overflowing
// product. Padding after the final row is never required or accessed.
bool ValidBuffer(Size2u size, std::size_t &stride, std::size_t available, PixelFormat format,
                 PixelOrder order) {
  if (!size.x || !size.y || size.x > available / 4 || !detail::ValidFormat(format) ||
      (order != PixelOrder::Rgba && order != PixelOrder::Bgra)) {
    return false;
  }
  const auto row = static_cast<std::size_t>(size.x) * 4;
  if (!stride) {
    stride = row;
  }
  return stride >= row && size.y - 1 <= (available - row) / stride;
}
} // namespace

std::expected<Image, Error> Image::FromPixels(Size2u size, std::span<const std::byte> bytes,
                                              PixelFormat format, PixelOrder order, std::size_t stride) {
  if (!ValidBuffer(size, stride, bytes.size(), format, order)) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Invalid source image format, stride or size" });
  }
  Image result{ size };
  for (unsigned y = 0; y < size.y; ++y) {
    const auto *row = bytes.data() + y * stride;
    for (std::size_t x = 0; x < size.x; ++x) {
      Color pixel;
      static_assert(sizeof(pixel) == 4);
      std::memcpy(&pixel, row + x * 4, 4);
      if (order == PixelOrder::Bgra) {
        std::swap(pixel.r, pixel.b);
      }
      result.pixels[y * static_cast<std::size_t>(size.x) + x] = detail::DecodePixel(pixel, format);
    }
  }
  return result;
}

std::expected<void, Error> Image::CopyPixels(std::span<std::byte> output, PixelFormat format,
                                             PixelOrder order, std::size_t stride) const {
  if (!ValidBuffer(Size(), stride, output.size(), format, order)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid output format, stride or size" });
  }
  for (unsigned y = 0; y < size.y; ++y) {
    auto *row = output.data() + y * stride;
    for (std::size_t x = 0; x < size.x; ++x) {
      auto pixel = detail::EncodePixel(pixels[y * static_cast<std::size_t>(size.x) + x], format);
      if (order == PixelOrder::Bgra) {
        std::swap(pixel.r, pixel.b);
      }
      std::memcpy(row + x * 4, &pixel, 4);
    }
  }
  return {};
}

void Image::ApplyColorMatrix(const ColorMatrix &matrix) {
  for (const auto &row : matrix) {
    for (const auto coefficient : row) {
      if (!std::isfinite(coefficient)) {
        throw std::invalid_argument("Color matrix must be finite");
      }
    }
  }
  for (auto &pixel : pixels) {
    const auto channel = [&](unsigned i) {
      const auto &m = matrix[i];
      const double sum = double(m[0]) * pixel.r + double(m[1]) * pixel.g + double(m[2]) * pixel.b +
                         double(m[3]) * pixel.a + double(m[4]) * 255;
      return static_cast<std::uint8_t>(std::clamp(sum + .5, 0., 255.));
    };
    pixel = { channel(0), channel(1), channel(2), channel(3) };
  }
}

Image Image::Blurred(float sigma) const {
  if (!(sigma > 0 && sigma <= 32) || pixels.empty()) {
    throw std::invalid_argument("Expected nonempty image and sigma in (0,32]");
  }
  const int radius = static_cast<int>(std::ceil(3 * sigma));
  std::array<float, 97> weights{};
  double norm{};
  for (int i = 0; i <= radius; ++i) {
    const double d = i / static_cast<double>(sigma);
    weights[i] = static_cast<float>(std::exp(-.5 * d * d));
    norm += weights[i] * (i ? 2 : 1);
  }
  for (auto &weight : weights) {
    weight /= static_cast<float>(norm);
  }

  Image result{ size };
  const std::size_t width = size.x;
  // Retain just the rows addressed by the vertical kernel. Each source
  // pixel is linearized once even when many neighbors share a footprint.
  const unsigned rows = std::min(size.y, static_cast<unsigned>(2 * radius + 1));
  std::vector<Vector4f> horizontal(width * rows);
  std::vector<Vector4f> row(width);
  const auto filter = [&](unsigned coordinate, unsigned extent, auto fetch) {
    Vector4f sum{};
    for (int i = -radius; i <= radius; ++i) {
      const auto index = std::clamp<std::int64_t>(std::int64_t{ coordinate } + i, 0, extent - 1);
      sum += fetch(static_cast<std::size_t>(index)) * weights[std::abs(i)];
    }
    return sum;
  };
  unsigned nextRow{};
  for (unsigned y = 0; y < size.y; ++y) {
    while (nextRow < size.y && nextRow <= y + static_cast<unsigned>(radius)) {
      for (unsigned x = 0; x < size.x; ++x) {
        const auto color = ToLinear(pixels[nextRow * width + x]);
        row[x] = { color.r * color.a, color.g * color.a, color.b * color.a, color.a };
      }
      for (unsigned x = 0; x < size.x; ++x) {
        horizontal[(nextRow % rows) * width + x] =
            filter(x, size.x, [&](std::size_t column) { return row[column]; });
      }
      ++nextRow;
    }
    for (unsigned x = 0; x < size.x; ++x) {
      const auto sum =
          filter(y, size.y, [&](std::size_t index) { return horizontal[(index % rows) * width + x]; });
      if (detail::ToByte(sum.w)) {
        result.pixels[y * width + x] = ToSRGB({ sum.x / sum.w, sum.y / sum.w, sum.z / sum.w, sum.w });
      }
    }
  }
  return result;
}
} // namespace dune

#include "Internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace dune {
namespace {
using Edit = std::expected<Image, Error>;

std::unexpected<Error> Invalid(const char *message) {
  return std::unexpected(Error{ ErrorCode::InvalidArgument, message });
}

std::unexpected<Error> Oversized() {
  return std::unexpected(Error{ ErrorCode::LimitExceeded, "Edited image would exceed pixel or axis limits" });
}

template <class Function> Edit MapPixels(const Image &source, Size2u target, Function sample) {
  if (source.Pixels().empty() || !target.x || !target.y) {
    return Invalid("Image edits require nonempty input and output");
  }
  if (!detail::FitsImageLimits(target, {})) {
    return Oversized();
  }
  Image result{ target };
  auto pixel = result.Pixels().begin();
  for (unsigned y = 0; y < target.y; ++y) {
    for (unsigned x = 0; x < target.x; ++x) {
      *pixel++ = sample(x, y);
    }
  }
  return result;
}

// Decode each possible byte once. Neighborhood filters can visit one pixel many times.
Vector3d Rgb(Color color) {
  static const auto channels = [] {
    std::array<double, 256> table{};
    for (unsigned i = 0; i < table.size(); ++i) {
      table[i] = ToLinear({ static_cast<std::uint8_t>(i), 0, 0 }).r;
    }
    return table;
  }();
  return { channels[color.r], channels[color.g], channels[color.b] };
}

Color Encode(Vector3d rgb, std::uint8_t alpha) {
  // A finite float kernel can produce sums beyond float range. Saturate before narrowing.
  const auto unit = [](double value) { return static_cast<float>(std::clamp(value, 0., 1.)); };
  auto color = ToSRGB({ unit(rgb.x), unit(rgb.y), unit(rgb.z) });
  color.a = alpha;
  return color;
}

bool Valid(ImageFilter filter) {
  return filter == ImageFilter::Nearest || filter == ImageFilter::Linear;
}

// Coordinates are relative to the center of the top-left pixel. Resize clamps them first.
// Rotation uses the transparent exterior to soften edges without introducing a black fringe.
Color Sample(const Image &source, double x, double y, ImageFilter filter) {
  const auto size = source.Size();
  const auto fetch = [&](std::int64_t column, std::int64_t row) {
    if (column < 0 || column >= size.x || row < 0 || row >= size.y) {
      return Color::Transparent;
    }
    return source.Pixels()[static_cast<std::size_t>(row) * size.x + static_cast<std::size_t>(column)];
  };
  if (filter == ImageFilter::Nearest) {
    return fetch(static_cast<std::int64_t>(std::floor(x + .5)),
                 static_cast<std::int64_t>(std::floor(y + .5)));
  }
  const auto left = static_cast<std::int64_t>(std::floor(x));
  const auto top = static_cast<std::int64_t>(std::floor(y));
  const auto u = x - left, v = y - top;
  if (u == 0 && v == 0) {
    return fetch(left, top);
  }
  Vector3d rgb{};
  double alpha{};
  const auto add = [&](Color color, double weight) {
    const auto opacity = color.a * weight;
    alpha += opacity;
    rgb += Rgb(color) * opacity;
  };
  add(fetch(left, top), (1 - u) * (1 - v));
  add(fetch(left + 1, top), u * (1 - v));
  add(fetch(left, top + 1), (1 - u) * v);
  add(fetch(left + 1, top + 1), u * v);
  if (alpha < .5) {
    return Color::Transparent;
  }
  return Encode(rgb / alpha, static_cast<std::uint8_t>(alpha + .5));
}
} // namespace

std::expected<Image, Error> Image::Resized(Size2u target, ImageFilter filter) const {
  if (!Valid(filter)) {
    return Invalid("Unknown image filter");
  }
  const auto coordinate = [](unsigned index, unsigned input, unsigned output) {
    return std::clamp((index + .5) * input / output - .5, 0., input - 1.);
  };
  return MapPixels(*this, target, [&](unsigned x, unsigned y) {
    return Sample(*this, coordinate(x, size.x, target.x), coordinate(y, size.y, target.y), filter);
  });
}

std::expected<Image, Error> Image::Cropped(Rectu region) const {
  if (region.Empty() || region.x >= size.x || region.y >= size.y || region.width > size.x - region.x ||
      region.height > size.y - region.y) {
    return Invalid("Crop must be nonempty and inside the image");
  }
  return MapPixels(*this, { region.width, region.height }, [&](unsigned x, unsigned y) {
    return pixels[static_cast<std::size_t>(region.y + y) * size.x + region.x + x];
  });
}

std::expected<Image, Error> Image::Rotated(double radians, ImageFilter filter) const {
  if (!Valid(filter) || !std::isfinite(radians) || pixels.empty()) {
    return Invalid("Rotation requires a nonempty image, a finite angle and a known filter");
  }
  auto c = std::cos(radians), s = std::sin(radians);
  if (std::min(std::abs(s), std::abs(c)) <= 1e-6) {
    // Includes quarter turns supplied as float. Avoid a one-pixel transparent border.
    s = std::round(s);
    c = std::round(c);
  }
  const auto width = std::ceil(std::abs(c) * size.x + std::abs(s) * size.y);
  const auto height = std::ceil(std::abs(s) * size.x + std::abs(c) * size.y);
  if (width > ImageLimits{}.dimension || height > ImageLimits{}.dimension) {
    return Oversized();
  }
  const Size2u target{ static_cast<unsigned>(width), static_cast<unsigned>(height) };
  return MapPixels(*this, target, [&](unsigned x, unsigned y) {
    const auto dx = x + .5 - width / 2, dy = y + .5 - height / 2;
    return Sample(*this, dx * c + dy * s + (size.x - 1) * .5, dy * c - dx * s + (size.y - 1) * .5, filter);
  });
}

std::expected<Image, Error> Image::Flipped(FlipAxis axis) const {
  if (axis != FlipAxis::Horizontal && axis != FlipAxis::Vertical) {
    return Invalid("Unknown flip axis");
  }
  return MapPixels(*this, size, [&](unsigned x, unsigned y) {
    if (axis == FlipAxis::Horizontal) {
      x = size.x - 1 - x;
    } else {
      y = size.y - 1 - y;
    }
    return pixels[y * size.x + x];
  });
}

std::expected<Image, Error> Image::Grayscale() const {
  return MapPixels(*this, size, [&](unsigned x, unsigned y) {
    const auto pixel = pixels[y * size.x + x];
    const auto intensity = Dot(Rgb(pixel), Vector3d{ .2126, .7152, .0722 });
    const auto gray = ToSRGB({ static_cast<float>(intensity), 0, 0 }).r;
    return Color{ gray, gray, gray, pixel.a };
  });
}

std::expected<Image, Error> Image::Sharpened(float amount) const {
  if (!(amount >= 0 && amount <= 8)) {
    return Invalid("Sharpen amount must be in [0,8]");
  }
  const std::array kernel{ 0.f, -amount, 0.f, -amount, 1 + 4 * amount, -amount, 0.f, -amount, 0.f };
  return Convolved(kernel, { 3, 3 });
}

std::expected<Image, Error> Image::Convolved(std::span<const float> kernel, Size2u extent) const {
  const auto validSide = [](unsigned side) { return side <= 15 && side % 2 == 1; };
  if (!validSide(extent.x) || !validSide(extent.y) || kernel.size() != extent.x * extent.y ||
      !std::ranges::all_of(kernel, [](float value) { return std::isfinite(value); })) {
    return Invalid("Expected finite kernel matching odd dimensions in [1,15]");
  }
  // MapPixels bounds both axes before these signed offset calculations run.
  const auto index = [](unsigned center, unsigned extent, unsigned tap, unsigned limit) {
    const int position = static_cast<int>(center + extent / 2) - static_cast<int>(tap);
    return static_cast<unsigned>(std::clamp(position, 0, static_cast<int>(limit) - 1));
  };
  return MapPixels(*this, size, [&](unsigned x, unsigned y) {
    const auto pixel = pixels[y * size.x + x];
    const auto center = Rgb(pixel);
    Vector3d sum{};
    for (unsigned row = 0; row < extent.y; ++row) {
      const auto offset = index(y, extent.y, row, size.y) * size.x;
      for (unsigned column = 0; column < extent.x; ++column) {
        const auto weight = kernel[row * extent.x + column];
        if (weight == 0) {
          continue;
        }
        const auto neighbor = pixels[offset + index(x, extent.x, column, size.x)];
        const auto color = center + (Rgb(neighbor) - center) * (neighbor.a / 255.);
        sum += color * weight;
      }
    }
    return Encode(sum, pixel.a);
  });
}

std::expected<Image, Error> Image::Adjusted(ImageAdjustments adjustments) const {
  const auto [brightness, contrast, gamma] = adjustments;
  if (!(brightness >= -1 && brightness <= 1 && contrast >= 0 && std::isfinite(contrast) && gamma > 0 &&
        std::isfinite(gamma))) {
    return Invalid("Expected finite brightness in [-1,1], nonnegative contrast and positive gamma");
  }
  std::array<std::uint8_t, 256> table{};
  for (unsigned i = 0; i < table.size(); ++i) {
    const auto value = std::clamp((i / 255. - .5) * contrast + .5 + brightness, 0., 1.);
    table[i] = detail::ToByte(static_cast<float>(std::pow(value, 1. / gamma)));
  }
  return MapPixels(*this, size, [&](unsigned x, unsigned y) {
    const auto pixel = pixels[y * size.x + x];
    return Color{ table[pixel.r], table[pixel.g], table[pixel.b], pixel.a };
  });
}

ImageHistogram Image::Histogram() const noexcept {
  ImageHistogram counts;
  for (const auto pixel : pixels) {
    ++counts.red[pixel.r];
    ++counts.green[pixel.g];
    ++counts.blue[pixel.b];
    ++counts.alpha[pixel.a];
  }
  return counts;
}
} // namespace dune

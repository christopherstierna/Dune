#include "Internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <utility>

#ifdef DUNE_RENDERER_STB_WRITE
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>
#endif

namespace dune {
namespace {
bool ValidPath(const std::filesystem::path &path) {
  // Native file APIs stop at NUL. Never read or replace a different file by truncation.
  return !path.empty() &&
         path.native().find(std::filesystem::path::value_type{}) == std::filesystem::path::string_type::npos;
}
} // namespace

bool detail::FitsImageLimits(Size2u size, ImageLimits limits) {
  return size.x && size.y && size.x <= limits.dimension && size.y <= limits.dimension &&
         size.y <= std::min(limits.pixels, std::vector<Color>{}.max_size()) / size.x;
}

Image::Image(Size2u size, Color fill) : size(size) {
  if (!size.x || !size.y || size.y > pixels.max_size() / size.x) {
    throw std::invalid_argument("Invalid image dimensions");
  }

  pixels.assign(static_cast<std::size_t>(size.x) * size.y, fill);
}
Size2u Image::Size() const noexcept {
  return pixels.empty() ? Size2u{} : size;
}
std::span<Color> Image::Pixels() noexcept {
  return pixels;
}
std::span<const Color> Image::Pixels() const noexcept {
  return pixels;
}
std::expected<void, Error> Image::ApplyAlphaMask(const Image &mask) {
  if (pixels.empty() || Size() != mask.Size()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "An alpha mask must match the image dimensions" });
  }

  for (std::size_t i = 0; i < pixels.size(); ++i) {
    pixels[i].a = static_cast<std::uint8_t>((pixels[i].a * mask.pixels[i].a + 127) / 255);
  }
  return {};
}

const Color &Image::At(Vector2u pixel) const {
  if (pixel.x >= Size().x || pixel.y >= Size().y) {
    throw std::out_of_range("Pixel outside image");
  }
  return pixels[static_cast<std::size_t>(pixel.y) * size.x + pixel.x];
}
Color &Image::At(Vector2u pixel) {
  return const_cast<Color &>(std::as_const(*this).At(pixel));
}

std::expected<Image, Error> ImportImage(std::span<const std::byte> bytes, ImageLimits limits) {
  if (bytes.empty()) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Empty image input" });
  }
  if (bytes.size() > limits.encodedBytes) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Encoded image exceeds byte limit" });
  }
  if (bytes.size() >= 4 && std::memcmp(bytes.data(), "qoif", 4) == 0) {
    return detail::DecodeQoi({ reinterpret_cast<const unsigned char *>(bytes.data()), bytes.size() }, limits);
  }

  if (bytes.size() >= 12 && std::memcmp(bytes.data(), "RIFF", 4) == 0 &&
      std::memcmp(bytes.data() + 8, "WEBP", 4) == 0) {
#ifdef DUNE_RENDERER_WEBP
    return detail::DecodeWebP(bytes, limits);
#elif !defined(__APPLE__) || defined(DUNE_RENDERER_STB)
    return std::unexpected(Error{ ErrorCode::Unsupported, "WebP requires libwebp and libwebpdemux" });
#endif
  }

#if defined(__APPLE__) && !defined(DUNE_RENDERER_STB)
  return detail::DecodeImageIO(bytes, limits);
#elif defined(DUNE_RENDERER_STB)
  return detail::DecodeStb(bytes, limits);
#else
  return std::unexpected(Error{ ErrorCode::Unsupported, "Image decoding requires ImageIO or stb_image" });
#endif
}

std::expected<Image, Error> ImportImage(std::istream &input, ImageLimits limits) {
  std::vector<std::byte> bytes;
  std::array<char, 16384> chunk;
  for (;;) {
    // At the byte budget, one additional byte distinguishes EOF from oversized input.
    const auto remaining = std::min(bytes.max_size(), limits.encodedBytes) - bytes.size();
    const auto request = std::min(remaining, chunk.size() - 1) + 1;
    try {
      input.read(chunk.data(), static_cast<std::streamsize>(request));
    } catch (const std::ios_base::failure &) {
      if (!input.eof() || input.bad()) {
        return std::unexpected(Error{ ErrorCode::Io, "Image stream read failed" });
      }
    }

    const auto count = static_cast<std::size_t>(input.gcount());
    if (count > remaining) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Image stream exceeds byte limit" });
    }
    const auto *start = reinterpret_cast<const std::byte *>(chunk.data());
    bytes.insert(bytes.end(), start, start + count);

    if (input.bad() || (input.fail() && !input.eof())) {
      return std::unexpected(Error{ ErrorCode::Io, "Image stream read failed" });
    }
    if (input.eof()) {
      return ImportImage(bytes, limits);
    }
  }
}

std::expected<Image, Error> ImportImage(const std::filesystem::path &path, ImageLimits limits) {
  if (!ValidPath(path)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid image path" });
  }
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return std::unexpected(Error{ ErrorCode::Io, "Cannot open image for reading" });
  }
  return ImportImage(input, limits);
}

std::expected<void, Error> SavePng(const Image &image, const std::filesystem::path &path) {
  if (image.Pixels().empty() || !ValidPath(path)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected an image and a filename" });
  }
#if defined(__APPLE__) && !defined(DUNE_RENDERER_STB)
  return detail::EncodeImageIO(image, path);
#elif defined(DUNE_RENDERER_STB_WRITE)
  // Each byte can contribute 128 to the signed filter score. Bound that
  // separately from the space for filtered data, zlib overhead and growth.
  constexpr auto maxWidth = std::numeric_limits<int>::max() / (128 * sizeof(Color));
  const auto size = image.Size();
  if (!size.x || !size.y || size.x > maxWidth || image.Pixels().size_bytes() > 256u * 1024 * 1024) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "PNG input exceeds the stb encoder limit" });
  }
  int length = 0;
  auto release = [](unsigned char *memory) { STBIW_FREE(memory); };
  std::unique_ptr<unsigned char, decltype(release)> encoded{
    stbi_write_png_to_mem(reinterpret_cast<const unsigned char *>(image.Pixels().data()),
                          static_cast<int>(size.x * sizeof(Color)), static_cast<int>(size.x),
                          static_cast<int>(size.y), 4, &length),
    release
  };
  if (!encoded || length <= 0) {
    return std::unexpected(Error{ ErrorCode::Platform, "PNG encoding failed" });
  }
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char *>(encoded.get()), length);
  output.close();
  if (!output) {
    return std::unexpected(Error{ ErrorCode::Io, "Cannot write PNG file" });
  }
  return {};
#else
  return std::unexpected(Error{ ErrorCode::Unsupported, "PNG encoding requires ImageIO or stb_image_write" });
#endif
}

std::expected<void, Error> SaveWebP(const Image &image, const std::filesystem::path &path) {
  if (image.Pixels().empty() || !ValidPath(path)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected an image and a filename" });
  }
#ifdef DUNE_RENDERER_WEBP
  return detail::EncodeWebP(image, path);
#else
  return std::unexpected(Error{ ErrorCode::Unsupported, "WebP encoding requires libwebp" });
#endif
}

std::expected<void, Error> SaveQoi(const Image &image, const std::filesystem::path &path) {
  if (image.Pixels().empty() || !ValidPath(path)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected an image and a filename" });
  }
  return detail::EncodeQoi(image, path);
}
} // namespace dune

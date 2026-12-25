#include "Internal.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>

namespace dune::detail {
namespace {
// QOI 1.0, https://qoiformat.org/qoi-specification.pdf
constexpr std::size_t headerSize = 14;
constexpr std::array<unsigned char, 8> marker{ 0, 0, 0, 0, 0, 0, 0, 1 };

unsigned char ColorSlot(Color pixel) {
  return static_cast<unsigned char>((pixel.r * 3 + pixel.g * 5 + pixel.b * 7 + pixel.a * 11) % 64);
}

// Walk the complete stream before allocating pixels. A single valid run can
// expand to 62 pixels, so checking the overall byte length alone is insufficient.
bool ValidQoiChunks(std::span<const unsigned char> chunks, std::size_t remaining) {
  int previousTag = -1;
  while (!chunks.empty()) {
    const int tag = chunks.front();
    std::size_t length = 1;
    std::size_t count = 1;
    if (tag == 0xfe || tag == 0xff) {
      length = tag == 0xfe ? 4 : 5;
    } else if (tag >= 0xc0) {
      count = (tag & 63) + 1;
    } else if (tag >= 0x80) {
      length = 2;
    } else if (tag < 0x40 && tag == previousTag) {
      // Repeating the same INDEX consecutively is forbidden by the format.
      return false;
    }
    if (length > chunks.size() || count > remaining) {
      return false;
    }
    chunks = chunks.subspan(length);
    remaining -= count;
    previousTag = tag;
  }
  return remaining == 0;
}

// Choose the shortest representation for a pixel absent from the index.
// Five bytes suffice even for a literal RGBA chunk.
std::size_t EncodeColor(Color pixel, Color previous, std::span<unsigned char, 5> chunk) {
  if (pixel.a == previous.a) {
    // Signed byte conversion folds differences across the 255-to-0 boundary.
    const int red = static_cast<std::int8_t>(pixel.r - previous.r);
    const int green = static_cast<std::int8_t>(pixel.g - previous.g);
    const int blue = static_cast<std::int8_t>(pixel.b - previous.b);
    if (red >= -2 && red <= 1 && green >= -2 && green <= 1 && blue >= -2 && blue <= 1) {
      chunk[0] = static_cast<unsigned char>(0x40 | ((red + 2) << 4) | ((green + 2) << 2) | (blue + 2));
      return 1;
    }

    const int redGreen = red - green;
    const int blueGreen = blue - green;
    if (green >= -32 && green <= 31 && redGreen >= -8 && redGreen <= 7 && blueGreen >= -8 && blueGreen <= 7) {
      chunk[0] = static_cast<unsigned char>(0x80 | (green + 32));
      chunk[1] = static_cast<unsigned char>(((redGreen + 8) << 4) | (blueGreen + 8));
      return 2;
    }
  }

  chunk[0] = pixel.a == previous.a ? 0xfe : 0xff;
  chunk[1] = pixel.r;
  chunk[2] = pixel.g;
  chunk[3] = pixel.b;
  chunk[4] = pixel.a;
  return pixel.a == previous.a ? 4 : 5;
}

bool WriteBytes(std::ostream &output, std::span<const unsigned char> bytes) {
  output.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return static_cast<bool>(output);
}

bool WritePixels(std::ostream &output, std::span<const Color> pixels) {
  std::array<unsigned char, 16384> buffer;
  std::size_t used{};
  std::array<Color, 64> index;
  index.fill(Color::Transparent);
  auto previous = Color::Black;

  while (!pixels.empty()) {
    if (buffer.size() - used < 5) {
      if (!WriteBytes(output, std::span{ buffer }.first(used))) {
        return false;
      }
      used = 0;
    }

    const auto pixel = pixels.front();
    const auto slot = ColorSlot(pixel);
    std::size_t count = 1;
    if (pixel == previous) {
      while (count < 62 && count < pixels.size() && pixels[count] == pixel) {
        ++count;
      }
      buffer[used++] = static_cast<unsigned char>(0xc0 | (count - 1));
    } else if (index[slot] == pixel) {
      buffer[used++] = slot;
    } else {
      used += EncodeColor(pixel, previous, std::span{ buffer }.subspan(used).first<5>());
    }
    index[slot] = pixel;
    previous = pixel;
    pixels = pixels.subspan(count);
  }
  return WriteBytes(output, std::span{ buffer }.first(used));
}
} // namespace

std::expected<Image, Error> DecodeQoi(std::span<const unsigned char> bytes, ImageLimits limits) {
  if (bytes.size() < headerSize + marker.size() || (bytes[12] != 3 && bytes[12] != 4) || bytes[13] > 1) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid or incomplete QOI header" });
  }

  const auto dimension = [&](std::size_t offset) {
    return (unsigned{ bytes[offset] } << 24) | (unsigned{ bytes[offset + 1] } << 16) |
           (unsigned{ bytes[offset + 2] } << 8) | bytes[offset + 3];
  };
  const Size2u size{ dimension(4), dimension(8) };
  if (!size.x || !size.y) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Zero QOI dimension" });
  }
  if (!FitsImageLimits(size, limits)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Decoded QOI image exceeds pixel limits" });
  }

  const auto chunks = bytes.subspan(headerSize, bytes.size() - headerSize - marker.size());
  if (!std::ranges::equal(bytes.last(marker.size()), marker) ||
      !ValidQoiChunks(chunks, static_cast<std::size_t>(size.x) * size.y)) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid QOI chunks or end marker" });
  }

  Image image{ size };
  auto output = image.Pixels();
  std::array<Color, 64> index;
  index.fill(Color::Transparent);
  auto pixel = Color::Black;
  const auto adjust = [&](int red, int green, int blue) {
    // Both DIFF and LUMA wrap channels modulo 256.
    pixel.r = static_cast<std::uint8_t>(pixel.r + red);
    pixel.g = static_cast<std::uint8_t>(pixel.g + green);
    pixel.b = static_cast<std::uint8_t>(pixel.b + blue);
  };

  std::size_t offset = 0;
  while (offset < chunks.size()) {
    const int tag = chunks[offset++];
    std::size_t count = 1;
    if (tag == 0xfe || tag == 0xff) {
      pixel.r = chunks[offset++];
      pixel.g = chunks[offset++];
      pixel.b = chunks[offset++];
      if (tag == 0xff) {
        pixel.a = chunks[offset++];
      }
    } else if (tag < 0x40) {
      pixel = index[tag];
    } else if (tag < 0x80) {
      adjust(((tag >> 4) & 3) - 2, ((tag >> 2) & 3) - 2, (tag & 3) - 2);
    } else if (tag < 0xc0) {
      const int green = (tag & 63) - 32;
      const int differences = chunks[offset++];
      adjust(green + (differences >> 4) - 8, green, green + (differences & 15) - 8);
    } else {
      count = (tag & 63) + 1;
    }

    // Hash and accumulate differences in the file's color space. Dune stores sRGB.
    index[ColorSlot(pixel)] = pixel;
    const auto color = bytes[13] == 0
                           ? pixel
                           : ToSRGB({ pixel.r / 255.f, pixel.g / 255.f, pixel.b / 255.f, pixel.a / 255.f });
    std::ranges::fill(output.first(count), color);
    output = output.subspan(count);
  }
  return image;
}

std::expected<void, Error> EncodeQoi(const Image &image, const std::filesystem::path &path) {
  std::array<unsigned char, headerSize> header{ 'q', 'o', 'i', 'f' };
  const auto dimension = [&](std::size_t offset, unsigned value) {
    for (unsigned i = 0; i < 4; ++i) {
      header[offset + i] = static_cast<unsigned char>(value >> (24 - 8 * i));
    }
  };
  dimension(4, image.Size().x);
  dimension(8, image.Size().y);
  header[12] = 4; // RGBA
  header[13] = 0; // sRGB with linear alpha

  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output) {
    return std::unexpected(Error{ ErrorCode::Io, "Cannot open QOI file for writing" });
  }
  if (!WriteBytes(output, header) || !WritePixels(output, image.Pixels()) || !WriteBytes(output, marker) ||
      !output.flush()) {
    return std::unexpected(Error{ ErrorCode::Io, "Cannot write QOI file" });
  }
  output.close();
  if (!output) {
    return std::unexpected(Error{ ErrorCode::Io, "Cannot close QOI file" });
  }
  return {};
}
} // namespace dune::detail

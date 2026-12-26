#pragma once

#include "ClipboardTransfer.hpp"

namespace dune::detail::clipboard {
// DIBV5 on Win32, with a BITMAPFILEHEADER for image/bmp. Read little-endian fields
// explicitly, including on unaligned input. Never trust a declared allocation size.
inline std::uint32_t Word(std::string_view bytes, std::size_t offset, unsigned count = 4) {
  std::uint32_t value{};
  for (unsigned i = 0; i < count; ++i) {
    value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + i])) << (8 * i);
  }
  return value;
}

inline void PutWord(std::string &bytes, std::size_t offset, std::uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) {
    bytes[offset + i] = static_cast<char>(value >> (8 * i));
  }
}

inline std::string Bitmap(const ClipboardImage &image, bool file) {
  const unsigned base = file ? 14 : 0;
  const auto count = static_cast<unsigned>(image.pixels.size() * 4);
  std::string bytes(base + 124 + count, '\0');
  if (file) {
    bytes[0] = 'B';
    bytes[1] = 'M';
    PutWord(bytes, 2, static_cast<unsigned>(bytes.size()));
    PutWord(bytes, 10, base + 124);
  }
  PutWord(bytes, base, 124);
  PutWord(bytes, base + 4, image.size.x);
  PutWord(bytes, base + 8, 0u - image.size.y);
  PutWord(bytes, base + 12, 1 + (32u << 16));
  PutWord(bytes, base + 16, 3); // BI_BITFIELDS
  PutWord(bytes, base + 20, count);
  PutWord(bytes, base + 40, 0xff0000);
  PutWord(bytes, base + 44, 0xff00);
  PutWord(bytes, base + 48, 0xff);
  PutWord(bytes, base + 52, 0xff000000);
  PutWord(bytes, base + 56, 0x73524742); // LCS_sRGB
  PutWord(bytes, base + 108, 4);         // LCS_GM_IMAGES
  auto offset = base + 124;
  for (auto color : image.pixels) {
    PutWord(bytes, offset, (color.ToRGBA() >> 8) | (std::uint32_t{ color.a } << 24));
    offset += 4;
  }
  return bytes;
}

inline Result ParseBitmap(std::string_view bytes, bool file) {
  if (bytes.size() > MaxTransferBytes) {
    return Limit();
  }
  std::size_t offset{};
  if (file) {
    if (bytes.size() < 14 || !bytes.starts_with("BM") || Word(bytes, 2) != bytes.size() ||
        Word(bytes, 10) < 14) {
      return InvalidData();
    }
    offset = Word(bytes, 10) - 14;
    bytes.remove_prefix(14);
  }
  if (bytes.size() < 40) {
    return InvalidData();
  }
  const auto header = Word(bytes, 0);
  const auto width = Word(bytes, 4);
  const auto heightField = Word(bytes, 8);
  const bool reverse = heightField < 0x80000000u;
  const auto height = reverse ? heightField : 0u - heightField;
  const auto bits = Word(bytes, 14, 2);
  const auto codec = Word(bytes, 16);
  if ((header != 40 && header != 108 && header != 124) || header > bytes.size() ||
      !ValidDimensions(width, height) || Word(bytes, 12, 2) != 1 || (bits != 24 && bits != 32) ||
      Word(bytes, 32) != 0 || (header == 124 && Word(bytes, 116))) {
    return InvalidData();
  }
  bool alpha = false;
  if (codec == 3 && header >= 108 && bits == 32 && Word(bytes, 40) == 0xff0000 && Word(bytes, 44) == 0xff00 &&
      Word(bytes, 48) == 0xff && (Word(bytes, 52) == 0 || Word(bytes, 52) == 0xff000000)) {
    alpha = Word(bytes, 52) != 0;
  } else if (codec != 0) {
    return Unsupported("Clipboard bitmap encoding");
  }
  if (!file) {
    offset = header;
  }
  const auto stride = ((width * bits + 31) / 32) * 4;
  if (offset < header || offset > bytes.size() || stride * height > bytes.size() - offset) {
    return InvalidData();
  }
  ClipboardImage image{ { width, height }, {} };
  image.pixels.reserve(width * height);
  for (unsigned y = 0; y < height; ++y) {
    const auto row = offset + stride * (reverse ? height - 1 - y : y);
    for (unsigned x = 0; x < width; ++x) {
      const auto pixel = Word(bytes, row + x * (bits / 8), bits / 8);
      image.pixels.push_back(Color::FromRGBA((pixel << 8) | (alpha ? pixel >> 24 : 255)));
    }
  }
  return image;
}
} // namespace dune::detail::clipboard

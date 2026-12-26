#pragma once

#include "Pixels.hpp"

#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>
#include <windows.h>

#include <Dune/Core/Geometry.hpp>

namespace dune::detail {
// The caller validates dimensions and pixel count before reaching the peer.
// A hotspot selects a cursor. Icons and cursors both copy the two bitmaps.
inline HICON CreateWindowImage(std::span<const Color> pixels, Size2u size,
                               std::optional<Point2u> hotspot = {}) {
  using Bitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)>;
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = static_cast<LONG>(size.x);
  info.bmiHeader.biHeight = -static_cast<LONG>(size.y);
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  void *bits{};
  Bitmap color{ CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0), DeleteObject };
  if (!color || !bits) {
    return nullptr;
  }

  // The DIB is top-down premultiplied BGRA. CreateBitmap expects WORD-aligned
  // monochrome rows. Preserve transparency even when all alpha bytes are zero.
  const unsigned stride = ((size.x + 15) / 16) * 2;
  std::vector<std::uint8_t> maskBits(stride * size.y);
  auto *output = static_cast<std::uint32_t *>(bits);
  for (unsigned y = 0; y < size.y; ++y) {
    for (unsigned x = 0; x < size.x; ++x) {
      const auto pixel = pixels[y * size.x + x];
      output[y * size.x + x] = detail::PremultipliedArgb(pixel);
      if (!pixel.a) {
        maskBits[y * stride + x / 8] |= static_cast<std::uint8_t>(0x80u >> (x % 8));
      }
    }
  }
  Bitmap mask{ CreateBitmap(static_cast<int>(size.x), static_cast<int>(size.y), 1, 1, maskBits.data()),
               DeleteObject };
  if (!mask) {
    return nullptr;
  }

  ICONINFO image{};
  image.fIcon = hotspot ? FALSE : TRUE;
  if (hotspot) {
    image.xHotspot = hotspot->x;
    image.yHotspot = hotspot->y;
  }
  image.hbmMask = mask.get();
  image.hbmColor = color.get();
  return CreateIconIndirect(&image);
}

} // namespace dune::detail

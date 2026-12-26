#pragma once

#import <AppKit/AppKit.h>
#include <cstring>
#include <span>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Geometry.hpp>

namespace dune::detail {
// The caller validates dimensions and pixel count before making a native copy.
inline NSImage *MacImage(std::span<const Color> pixels, Size2u size) {
  static_assert(sizeof(Color) == 4);
  NSBitmapImageRep *bitmap =
      [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                              pixelsWide:size.x
                                              pixelsHigh:size.y
                                           bitsPerSample:8
                                         samplesPerPixel:4
                                                hasAlpha:YES
                                                isPlanar:NO
                                          colorSpaceName:NSDeviceRGBColorSpace
                                            bitmapFormat:NSBitmapFormatAlphaNonpremultiplied
                                             bytesPerRow:size.x * 4
                                            bitsPerPixel:32];
  if (!bitmap.bitmapData) {
    return nil;
  }
  std::memcpy(bitmap.bitmapData, pixels.data(), pixels.size_bytes());
  NSImage *image = [[NSImage alloc] initWithSize:NSMakeSize(size.x, size.y)];
  [image addRepresentation:bitmap];
  return image;
}
} // namespace dune::detail

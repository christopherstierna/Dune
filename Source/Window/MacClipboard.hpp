#pragma once

#include "ClipboardBitmap.hpp"

#import <AppKit/AppKit.h>
#import <ImageIO/ImageIO.h>
#include <cstring>

namespace dune::detail::clipboard {
inline NSString *const BitmapType = @"com.microsoft.bmp";
inline NSString *const Prefix = @"org.dune.clipboard.";

inline NSString *Type(const ClipboardFormat &format) {
  switch (format.kind) {
  case Kind::Image:
    return BitmapType;
  case Kind::Files:
    return NSPasteboardTypeFileURL;
  case Kind::Text:
    return NSPasteboardTypeString;
  case Kind::Html:
    return NSPasteboardTypeHTML;
  case Kind::Rtf:
    return NSPasteboardTypeRTF;
  case Kind::Custom: {
    auto name = [NSString stringWithUTF8String:format.name.c_str()];
    return name ? [Prefix stringByAppendingString:name] : nil;
  }
  }
  return nil;
}

inline std::expected<Formats, Error> Offered(NSPasteboard *board) {
  Formats result;
  auto *types = board.types;
  if (types.count > 256) {
    return Limit();
  }
  for (NSString *type in types) {
    for (Kind kind : { Kind::Text, Kind::Image, Kind::Files, Kind::Html, Kind::Rtf }) {
      if ([type isEqualToString:Type({ kind })]) {
        Add(result, { kind });
      }
    }
    if ([type isEqualToString:NSPasteboardTypePNG] || [type isEqualToString:NSPasteboardTypeTIFF]) {
      Add(result, { Kind::Image });
    } else if (type.length <= Prefix.length + 64 && [type hasPrefix:Prefix]) {
      NSString *name = [type substringFromIndex:Prefix.length];
      if (name.UTF8String && name.length == std::strlen(name.UTF8String) && ValidName(name.UTF8String)) {
        Add(result, { Kind::Custom, name.UTF8String });
      }
    }
  }
  return result;
}

inline Result DecodeImage(NSData *data) {
  auto source = CGImageSourceCreateWithData((__bridge CFDataRef)data, nullptr);
  if (!source) {
    return InvalidData();
  }
  NSDictionary *properties = CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr));
  const auto width = [properties[(__bridge NSString *)kCGImagePropertyPixelWidth] unsignedLongLongValue];
  const auto height = [properties[(__bridge NSString *)kCGImagePropertyPixelHeight] unsignedLongLongValue];
  if (!ValidDimensions(width, height)) {
    CFRelease(source);
    return InvalidData();
  }
  auto image = CGImageSourceCreateImageAtIndex(source, 0, nullptr);
  CFRelease(source);
  if (!image || CGImageGetWidth(image) != width || CGImageGetHeight(image) != height) {
    CGImageRelease(image);
    return InvalidData();
  }
  ClipboardImage output{ { static_cast<unsigned>(width), static_cast<unsigned>(height) }, {} };
  static_assert(sizeof(Color) == 4);
  try {
    output.pixels.resize(width * height);
  } catch (...) {
    CGImageRelease(image);
    throw;
  }
  auto space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
  auto context = CGBitmapContextCreate(output.pixels.data(), width, height, 8, 4 * width, space,
                                       kCGImageAlphaPremultipliedLast);
  CGColorSpaceRelease(space);
  if (!context) {
    CGImageRelease(image);
    return PlatformError("Cannot convert clipboard image");
  }
  CGContextSetBlendMode(context, kCGBlendModeCopy);
  CGContextDrawImage(context, CGRectMake(0, 0, width, height), image);
  CGContextRelease(context);
  CGImageRelease(image);
  for (auto &pixel : output.pixels) {
    if (pixel.a && pixel.a < 255) {
      auto straight = [&](unsigned channel) {
        return static_cast<std::uint8_t>(std::min(255u, (255 * channel + pixel.a / 2) / pixel.a));
      };
      pixel = { straight(pixel.r), straight(pixel.g), straight(pixel.b), pixel.a };
    }
  }
  return output;
}

inline Result Paste(NSPasteboard *board, const ClipboardFormat &format) {
  if (format.kind == Kind::Files) {
    auto items = board.pasteboardItems;
    if (items.count > MaxDroppedFiles) {
      return Limit();
    }
    Files files;
    std::size_t total{};
    for (NSPasteboardItem *item in items) {
      auto value = [item stringForType:NSPasteboardTypeFileURL];
      if (!value) {
        continue;
      }
      const auto length = [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
      if (length > 3 * 4096 + 32 || length > MaxTransferBytes - total) {
        return Limit();
      }
      total += length;
      if (!value.UTF8String) {
        return InvalidData();
      }
      auto path = uri::LocalPath({ value.UTF8String, length });
      if (path.empty()) {
        return InvalidData();
      }
      files.emplace_back(std::move(path));
    }
    if (files.empty()) {
      return Unsupported("Clipboard files");
    }
    return files;
  }
  if (format.kind == Kind::Text) {
    NSString *text = [board stringForType:NSPasteboardTypeString];
    if (!text) {
      return Unsupported("Clipboard text");
    }
    const auto length = [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
    if (length > MaxTransferBytes) {
      return Limit();
    }
    if (!text.UTF8String) {
      return InvalidData();
    }
    return std::string(text.UTF8String, length);
  }
  auto type = Type(format);
  if (format.kind == Kind::Image) {
    type = [board availableTypeFromArray:@[ BitmapType, NSPasteboardTypePNG, NSPasteboardTypeTIFF ]];
  }
  auto data = type ? [board dataForType:type] : nil;
  if (!data) {
    return Unsupported("Requested clipboard type");
  }
  if (data.length > MaxTransferBytes) {
    return Limit();
  }
  const std::string_view bytes =
      data.length ? std::string_view(static_cast<const char *>(data.bytes), data.length) : std::string_view{};
  if (format.kind == Kind::Image) {
    return [type isEqualToString:BitmapType] ? ParseBitmap(bytes, true) : DecodeImage(data);
  }
  return std::string(bytes);
}

inline Status Copy(NSPasteboard *board, const ClipboardFormat &format, const ClipboardData &data) {
  NSMutableArray<NSPasteboardItem *> *items = [NSMutableArray array];
  if (format.kind == Kind::Files) {
    std::size_t total{};
    for (const auto &path : std::get<Files>(data)) {
      auto *native = [NSString stringWithUTF8String:path.c_str()];
      if (!native) {
        return InvalidData();
      }
      auto *value = [NSURL fileURLWithPath:native isDirectory:NO].absoluteString;
      const auto length = [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
      if (length > MaxTransferBytes - total) {
        return Limit();
      }
      total += length;
      NSPasteboardItem *item = [NSPasteboardItem new];
      if (!value || ![item setString:value forType:NSPasteboardTypeFileURL]) {
        return PlatformError("Cannot encode clipboard file");
      }
      [items addObject:item];
    }
  } else {
    NSPasteboardItem *item = [NSPasteboardItem new];
    std::string bitmap;
    if (format.kind == Kind::Image) {
      const auto &image = std::get<ClipboardImage>(data);
      bitmap = Bitmap(image, true);
      // Offer a widely supported PNG in addition to the lossless straight-alpha bitmap.
      auto png = [NSMutableData data];
      auto destination =
          CGImageDestinationCreateWithData((__bridge CFMutableDataRef)png, CFSTR("public.png"), 1, nullptr);
      if (!destination) {
        return PlatformError("Cannot prepare clipboard PNG");
      }
      auto space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      auto provider = CGDataProviderCreateWithData(nullptr, image.pixels.data(),
                                                   image.pixels.size() * sizeof(Color), nullptr);
      auto source = CGImageCreate(image.size.x, image.size.y, 8, 32, image.size.x * 4, space,
                                  kCGImageAlphaLast, provider, nullptr, false, kCGRenderingIntentDefault);
      CGDataProviderRelease(provider);
      CGColorSpaceRelease(space);
      if (source) {
        CGImageDestinationAddImage(destination, source, nullptr);
      }
      const bool encoded = source && CGImageDestinationFinalize(destination);
      CGImageRelease(source);
      CFRelease(destination);
      if (png.length > MaxTransferBytes) {
        return Limit();
      }
      if (!encoded || ![item setData:png forType:NSPasteboardTypePNG]) {
        return PlatformError("Cannot encode clipboard PNG");
      }
    }
    const auto &bytes = format.kind == Kind::Image ? bitmap : std::get<std::string>(data);
    auto type = Type(format);
    if (!type || ![item setData:[NSData dataWithBytes:bytes.data() length:bytes.size()] forType:type]) {
      return PlatformError("Cannot prepare pasteboard item");
    }
    [items addObject:item];
  }
  [board clearContents];
  if (![board writeObjects:items]) {
    return PlatformError("Pasteboard write failed");
  }
  return {};
}
} // namespace dune::detail::clipboard

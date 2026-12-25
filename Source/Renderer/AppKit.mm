#include "Internal.hpp"
#include "SystemFonts.hpp"

#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <ImageIO/ImageIO.h>
#import <QuartzCore/QuartzCore.h>
#include <algorithm>
#include <limits>
#include <type_traits>

#include <Dune/Window.hpp>

namespace dune::detail {
namespace {
template <class T> auto Adopt(T resource) {
  return std::unique_ptr<std::remove_pointer_t<T>, decltype(&CFRelease)>{ resource, CFRelease };
}

// CGImage and CALayer may retain the provider beyond the caller's lifetime.
// Copying the snapshot here lets the next frame immediately reuse the buffer.
auto Snapshot(const Image &image) {
  auto pixels = image.Pixels();
  auto bytes = Adopt(CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(pixels.data()),
                                  static_cast<CFIndex>(pixels.size_bytes())));
  auto provider = Adopt(bytes ? CGDataProviderCreateWithCFData(bytes.get()) : nullptr);
  auto colorSpace = Adopt(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
  auto size = image.Size();
  return Adopt(provider && colorSpace ? CGImageCreate(size.x, size.y, 8, 32, size.x * sizeof(Color),
                                                      colorSpace.get(), kCGImageAlphaLast, provider.get(),
                                                      nullptr, false, kCGRenderingIntentDefault)
                                      : nullptr);
}

auto Bitmap(Image &image) {
  auto size = image.Size();
  auto colorSpace = Adopt(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
  return Adopt(colorSpace
                   ? CGBitmapContextCreate(image.Pixels().data(), size.x, size.y, 8, size.x * sizeof(Color),
                                           colorSpace.get(), kCGImageAlphaPremultipliedLast)
                   : nullptr);
}

void Unpremultiply(Image &image) {
  for (auto &pixel : image.Pixels()) {
    if (pixel.a == 255 || pixel.a == 0) {
      continue;
    }
    const auto channel = [alpha = pixel.a](unsigned value) {
      return static_cast<std::uint8_t>(std::min(255u, (value * 255u + alpha / 2u) / alpha));
    };
    pixel = { channel(pixel.r), channel(pixel.g), channel(pixel.b), pixel.a };
  }
}
} // namespace

std::expected<Image, Error> DecodeImageIO(std::span<const std::byte> bytes, ImageLimits limits) {
  @autoreleasepool {
    if (bytes.size() > std::numeric_limits<CFIndex>::max()) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Input exceeds ImageIO limit" });
    }
    auto data = Adopt(CFDataCreateWithBytesNoCopy(nullptr, reinterpret_cast<const UInt8 *>(bytes.data()),
                                                  static_cast<CFIndex>(bytes.size()), kCFAllocatorNull));
    auto source = Adopt(data ? CGImageSourceCreateWithData(data.get(), nullptr) : nullptr);
    if (!source || CGImageSourceGetCount(source.get()) == 0 ||
        CGImageSourceGetStatus(source.get()) != kCGImageStatusComplete) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Unrecognized or incomplete image" });
    }

    auto options = (__bridge CFDictionaryRef) @{(__bridge NSString *)kCGImageSourceShouldCache : @NO};
    auto properties = Adopt(CGImageSourceCopyPropertiesAtIndex(source.get(), 0, options));
    NSDictionary *metadata = (__bridge NSDictionary *)properties.get();
    const auto width = [metadata[(__bridge NSString *)kCGImagePropertyPixelWidth] unsignedLongLongValue];
    const auto height = [metadata[(__bridge NSString *)kCGImagePropertyPixelHeight] unsignedLongLongValue];
    if (!width || !height) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Missing image dimensions" });
    }
    const Size2u size{ static_cast<unsigned>(width), static_cast<unsigned>(height) };
    if (width > limits.dimension || height > limits.dimension || !FitsImageLimits(size, limits)) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Decoded image exceeds pixel limits" });
    }

    auto decoded = Adopt(CGImageSourceCreateImageAtIndex(source.get(), 0, options));
    if (!decoded || CGImageGetWidth(decoded.get()) != width || CGImageGetHeight(decoded.get()) != height ||
        CGImageSourceGetStatusAtIndex(source.get(), 0) != kCGImageStatusComplete) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "ImageIO could not decode a complete frame" });
    }

    Image image{ size };
    {
      auto context = Bitmap(image);
      if (!context) {
        return std::unexpected(Error{ ErrorCode::Platform, "Cannot allocate bitmap context" });
      }
      CGContextDrawImage(context.get(), CGRectMake(0, 0, size.x, size.y), decoded.get());
    }
    Unpremultiply(image);
    return image;
  }
}

std::expected<void, Error> EncodeImageIO(const Image &image, const std::filesystem::path &path) {
  @autoreleasepool {
    auto snapshot = Snapshot(image);
    if (!snapshot) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot snapshot image" });
    }

    auto output = [NSMutableData data];
    auto destination = Adopt(
        CGImageDestinationCreateWithData((__bridge CFMutableDataRef)output, CFSTR("public.png"), 1, nullptr));
    if (!destination) {
      return std::unexpected(Error{ ErrorCode::Platform, "PNG encoder unavailable" });
    }

    CGImageDestinationAddImage(destination.get(), snapshot.get(), nullptr);
    if (!CGImageDestinationFinalize(destination.get())) {
      return std::unexpected(Error{ ErrorCode::Platform, "PNG encoding failed" });
    }
    auto url = [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:NO relativeToURL:nil];
    NSError *error = nil;
    if (![output writeToURL:url options:NSDataWritingAtomic error:&error]) {
      const char *description = error.localizedDescription.UTF8String;
      return std::unexpected(Error{ ErrorCode::Io, description ? description : "PNG write failed" });
    }
    return {};
  }
}

struct Layer::State {
  CALayer *layer;
  ~State() {
    [layer removeFromSuperlayer];
  }
};

Layer::Layer(void *view) : state(std::make_unique<State>()) {
  @autoreleasepool {
    NSView *host = (__bridge NSView *)view;
    host.wantsLayer = YES;
    state->layer = [CALayer layer];
    state->layer.frame = host.bounds;
    state->layer.autoresizingMask = kCALayerWidthSizable | kCALayerHeightSizable;
    state->layer.magnificationFilter = kCAFilterNearest;
    [host.layer addSublayer:state->layer];
  }
}

Layer::~Layer() = default;

std::expected<void, Error> Layer::Present(const Image &image) {
  @autoreleasepool {
    auto snapshot = Snapshot(image);
    if (!snapshot) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot snapshot window contents" });
    }
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    state->layer.contents = (__bridge id)snapshot.get();
    [CATransaction commit];
    return {};
  }
}
} // namespace dune::detail

#ifndef DUNE_RENDERER_PANGO
namespace dune::detail {
namespace {
NSString *Name(std::string_view text) {
  return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
}

std::string_view Utf8Name(CFTypeRef value) {
  if (!value || CFGetTypeID(value) != CFStringGetTypeID()) {
    return {};
  }
  auto *string = (__bridge NSString *)value;
  const auto length = [string lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
  if (!length || length > 4096) {
    return {};
  }
  const char *bytes = string.UTF8String;
  return bytes ? std::string_view{ bytes, length } : std::string_view{};
}

auto MakeFont(TextStyle style) {
  CTFontRef result = nullptr;
  if (!style.fontData.empty()) {
    auto bytes = Adopt(CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(style.fontData.data()),
                                    static_cast<CFIndex>(style.fontData.size())));
    auto faces = Adopt(bytes ? CTFontManagerCreateFontDescriptorsFromData(bytes.get()) : nullptr);
    if (faces && style.faceIndex < CFArrayGetCount(faces.get())) {
      const auto descriptor =
          static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(faces.get(), style.faceIndex));
      result = CTFontCreateWithFontDescriptor(descriptor, style.pixelSize, nullptr);
    }
  } else if (!style.fontFace.empty()) {
    // CoreText can silently pick a neighbor for a style name. Match within
    // the whole family instead, including distinct faces such as Avenir Oblique.
    NSDictionary *attributes = @{ (__bridge NSString *)kCTFontFamilyNameAttribute : Name(style.fontName) };
    auto query = Adopt(CTFontDescriptorCreateWithAttributes((__bridge CFDictionaryRef)attributes));
    auto keys = [NSSet setWithArray:attributes.allKeys];
    auto matches =
        Adopt(query ? CTFontDescriptorCreateMatchingFontDescriptors(query.get(), (__bridge CFSetRef)keys)
                    : nullptr);
    for (CFIndex i = 0; matches && i < CFArrayGetCount(matches.get()); ++i) {
      auto descriptor = static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(matches.get(), i));
      auto family = Adopt(CTFontDescriptorCopyAttribute(descriptor, kCTFontFamilyNameAttribute));
      auto face = Adopt(CTFontDescriptorCopyAttribute(descriptor, kCTFontStyleNameAttribute));
      if (Utf8Name(family.get()) == style.fontName && Utf8Name(face.get()) == style.fontFace) {
        result = CTFontCreateWithFontDescriptor(descriptor, style.pixelSize, nullptr);
        break;
      }
    }
  } else if (!style.fontName.empty()) {
    auto name = Adopt(CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(style.fontName.data()),
                                              static_cast<CFIndex>(style.fontName.size()),
                                              kCFStringEncodingUTF8, false));
    if (name) {
      result = CTFontCreateWithName(name.get(), style.pixelSize, nullptr);
    }
  }
  return Adopt(result);
}

struct CoreTextLayout final : TextEngine {
  CFIndex count;
  decltype(Adopt(CTFrameRef{})) frame;
  std::vector<CGPoint> origins;

  CoreTextLayout(TextFrame bounds, FontMetrics metrics, CFIndex count, decltype(frame) frame)
      : TextEngine(bounds, metrics), count(count), frame(std::move(frame)) {
    auto lines = CTFrameGetLines(this->frame.get());
    origins.resize(static_cast<std::size_t>(CFArrayGetCount(lines)));
    if (!origins.empty()) {
      CTFrameGetLineOrigins(this->frame.get(), CFRangeMake(0, 0), origins.data());
    }
  }

  // Borrowed from the immutable run attributes retained by frame.
  std::vector<CTFontRef> fonts;

  bool Collect() {
    constexpr std::size_t chunk = 128;
    std::array<CGGlyph, chunk> codes;
    std::array<CGPoint, chunk> positions;
    std::array<CGSize, chunk> advances;
    std::array<CFIndex, chunk> indices;
    std::array<CGRect, chunk> boxes;
    for (std::size_t row = 0; row < origins.size(); ++row) {
      auto runs = CTLineGetGlyphRuns(Line(row));
      for (CFIndex i = 0; i < CFArrayGetCount(runs); ++i) {
        auto run = static_cast<CTRunRef>(CFArrayGetValueAtIndex(runs, i));
        auto font =
            static_cast<CTFontRef>(CFDictionaryGetValue(CTRunGetAttributes(run), kCTFontAttributeName));
        const auto length = CTRunGetGlyphCount(run);
        if (!font || static_cast<std::size_t>(length) > MaxGlyphs - glyphs.size()) {
          return false;
        }
        auto it = std::ranges::find(fonts, font);
        const auto face = static_cast<unsigned>(it - fonts.begin());
        if (it == fonts.end()) {
          fonts.push_back(font);
        }
        for (CFIndex start = 0; start < length; start += chunk) {
          const auto range = CFRangeMake(start, std::min<CFIndex>(length - start, chunk));
          CTRunGetGlyphs(run, range, codes.data());
          CTRunGetPositions(run, range, positions.data());
          CTRunGetAdvances(run, range, advances.data());
          CTRunGetStringIndices(run, range, indices.data());
          CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, codes.data(), boxes.data(),
                                          range.length);
          for (CFIndex j = 0; j < range.length; ++j) {
            if (indices[j] >= count) {
              continue; // Private empty-line marker.
            }
            const auto &box = boxes[j];
            Rectf ink{};
            if (!CGRectIsEmpty(box) && !CGRectIsNull(box)) {
              ink = { static_cast<float>(box.origin.x), static_cast<float>(-CGRectGetMaxY(box)),
                      static_cast<float>(box.size.width), static_cast<float>(box.size.height) };
            }
            const auto x = origins[row].x + positions[j].x;
            const auto y = bounds.top + bounds.contentHeight - origins[row].y - positions[j].y;
            glyphs.push_back(
                { codes[j],
                  face,
                  static_cast<std::size_t>(std::max<CFIndex>(0, indices[j])),
                  static_cast<unsigned>(row),
                  { static_cast<float>(x), static_cast<float>(y) },
                  { static_cast<float>(advances[j].width), static_cast<float>(-advances[j].height) },
                  ink });
          }
        }
      }
    }
    return true;
  }

  std::expected<Image, Error> Mask(const GlyphMetrics &glyph, Size2u size, Vector2f origin) const override {
    Image image{ size };
    auto context = Bitmap(image);
    if (!context) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot allocate CoreText glyph mask" });
    }
    CGContextSetTextMatrix(context.get(), CGAffineTransformIdentity);
    CGContextSetRGBFillColor(context.get(), 1, 1, 1, 1);
    const auto code = static_cast<CGGlyph>(glyph.id);
    const auto point = CGPointMake(origin.x, size.y - origin.y);
    CTFontDrawGlyphs(fonts[glyph.face], &code, &point, 1, context.get());
    return image;
  }

  std::size_t LineCount() const override {
    return origins.size();
  }

  CTLineRef Line(std::size_t index) const {
    auto lines = CTFrameGetLines(frame.get());
    return static_cast<CTLineRef>(CFArrayGetValueAtIndex(lines, static_cast<CFIndex>(index)));
  }

  void CollectGeometry(TextGeometry &map) const override {
    const auto &bytes = Indices().bytes;
    for (std::size_t row = 0; row < origins.size(); ++row) {
      auto line = Line(row);
      const auto range = CTLineGetStringRange(line);
      const auto start = bytes[std::min(range.location, count)];
      const auto origin = origins[row];
      const auto baseline = static_cast<float>(bounds.top + bounds.contentHeight - origin.y);
      CGFloat ascent{}, descent{};
      CTLineGetTypographicBounds(line, &ascent, &descent, nullptr);
      map.Line(start, static_cast<float>(origin.x), baseline - static_cast<float>(ascent),
               static_cast<float>(ascent + descent), baseline);
      // The trailing index names the final UTF-16 unit of a native cluster.
      CTLineEnumerateCaretOffsets(line, ^(double x, CFIndex index, bool leading, bool *) {
        if (index >= 0 && index < count) {
          map.Edge(bytes[index + (leading ? 0 : 1)], !leading, static_cast<float>(origin.x + x));
        }
      });
    }
  }

  std::optional<std::size_t> HitTest(Vector2f point) const override {
    if (origins.empty()) {
      return {};
    }

    // CoreText positions are in bottom-left coordinates. Split visual lines
    // halfway between their baselines, adjusted by the font ascent.
    const double y = bounds.contentHeight - point.y;
    std::size_t index = 0;
    for (; index + 1 < origins.size(); ++index) {
      CGFloat ascent = 0, descent = 0;
      CTLineGetTypographicBounds(Line(index), &ascent, &descent, nullptr);
      if (y >= (origins[index].y + origins[index + 1].y + ascent - descent) * .5) {
        break;
      }
    }

    auto position = CGPointMake(point.x - origins[index].x, 0);
    const auto offset = CTLineGetStringIndexForPosition(Line(index), position);
    if (offset == kCFNotFound) {
      return {};
    }
    return static_cast<std::size_t>(std::min(offset, count));
  }

  std::optional<Vector2f> CharacterPosition(std::size_t index) const override {
    if (index > static_cast<std::size_t>(count)) {
      return {};
    }
    const auto position = static_cast<CFIndex>(index);
    for (std::size_t i = 0; i < origins.size(); ++i) {
      auto line = Line(i);
      auto range = CTLineGetStringRange(line);
      if (position < range.location + range.length || i + 1 == origins.size()) {
        const auto x = origins[i].x + CTLineGetOffsetForStringIndex(line, position, nullptr);
        return Vector2f{ static_cast<float>(x), static_cast<float>(bounds.contentHeight - origins[i].y) };
      }
    }
    return {};
  }

  std::expected<Image, Error> Rasterize() const override {
    Image image{ bounds.size };
    {
      auto context = Bitmap(image);
      if (!context) {
        return std::unexpected(Error{ ErrorCode::Platform, "Cannot allocate text bitmap" });
      }
      CGContextSetTextMatrix(context.get(), CGAffineTransformIdentity);
      // The frame stays at its natural height in CoreText's bottom-up coordinates.
      CGContextTranslateCTM(context.get(), 0, bounds.size.y - bounds.contentHeight - bounds.top);
      CGContextClipToRect(context.get(), CGRectMake(0, 0, bounds.size.x, bounds.contentHeight));
      CTFrameDraw(frame.get(), context.get());
    }
    Unpremultiply(image);
    return image;
  }
};
} // namespace

std::expected<void, Error> EnumerateFonts(FontCatalog &catalog) {
  @autoreleasepool {
    auto collection = Adopt(CTFontCollectionCreateFromAvailableFonts(nullptr));
    auto faces =
        Adopt(collection ? CTFontCollectionCreateMatchingFontDescriptors(collection.get()) : nullptr);
    if (!faces) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot enumerate CoreText fonts" });
    }
    for (CFIndex index = 0; index < CFArrayGetCount(faces.get()); ++index) {
      @autoreleasepool {
        auto descriptor = static_cast<CTFontDescriptorRef>(CFArrayGetValueAtIndex(faces.get(), index));
        auto family = Adopt(CTFontDescriptorCopyAttribute(descriptor, kCTFontFamilyNameAttribute));
        auto style = Adopt(CTFontDescriptorCopyAttribute(descriptor, kCTFontStyleNameAttribute));
        if (auto added = catalog.Add(Utf8Name(family.get()), Utf8Name(style.get())); !added) {
          return added;
        }
      }
    }
    return {};
  }
}

std::expected<std::shared_ptr<TextEngine>, Error> ShapeText(std::string_view text, TextStyle style) {
  @autoreleasepool {
    NSString *string = [[NSString alloc] initWithBytes:text.empty() ? "" : text.data()
                                                length:text.size()
                                              encoding:NSUTF8StringEncoding];
    if (!string) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Text is not valid UTF-8" });
    }
    const auto count = static_cast<CFIndex>(string.length);
    // CoreText omits the last empty paragraph. Shape a zero-width space on
    // that line only, keeping it outside every public offset and glyph range.
    if (text.empty() || text.ends_with('\n') || text.ends_with('\r') || text.ends_with("\u2028") ||
        text.ends_with("\u2029")) {
      string = [string stringByAppendingString:@"\u200b"];
    }
    auto font = MakeFont(style);
    if (!font) {
      if (!style.fontFace.empty()) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Requested system font face is unavailable" });
      }
      return std::unexpected(Error{ ErrorCode::InvalidData, "Cannot create font" });
    }

    std::vector<FontAxis> axes;
    auto supported = Adopt(CTFontCopyVariationAxes(font.get()));
    for (NSDictionary *entry in (__bridge NSArray *)supported.get()) {
      const unsigned tag = [entry[(__bridge NSString *)kCTFontVariationAxisIdentifierKey] unsignedIntValue];
      axes.push_back({ { static_cast<char>(tag >> 24), static_cast<char>(tag >> 16),
                         static_cast<char>(tag >> 8), static_cast<char>(tag) },
                       [entry[(__bridge NSString *)kCTFontVariationAxisMinimumValueKey] floatValue],
                       [entry[(__bridge NSString *)kCTFontVariationAxisDefaultValueKey] floatValue],
                       [entry[(__bridge NSString *)kCTFontVariationAxisMaximumValueKey] floatValue] });
    }
    if (auto valid = CheckAxes(axes, style.variations); !valid) {
      return std::unexpected(valid.error());
    }
    if (!style.variations.empty()) {
      auto descriptor = Adopt(CTFontCopyFontDescriptor(font.get()));
      for (const auto &[tag, value] : style.variations) {
        const auto code =
            (unsigned(tag[0]) << 24) | (unsigned(tag[1]) << 16) | (unsigned(tag[2]) << 8) | unsigned(tag[3]);
        auto identifier = Adopt(CFNumberCreate(nullptr, kCFNumberSInt32Type, &code));
        if (!descriptor || !identifier) {
          return std::unexpected(Error{ ErrorCode::Platform, "Cannot describe font variation" });
        }
        descriptor =
            Adopt(CTFontDescriptorCreateCopyWithVariation(descriptor.get(), identifier.get(), value));
      }
      font = Adopt(descriptor ? CTFontCreateWithFontDescriptor(descriptor.get(), style.pixelSize, nullptr)
                              : nullptr);
      if (!font) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Cannot create a variable font instance" });
      }
    }

    CTTextAlignment alignment = kCTTextAlignmentLeft;
    if (style.alignment == TextAlignment::Center) {
      alignment = kCTTextAlignmentCenter;
    } else if (style.alignment == TextAlignment::Right) {
      alignment = kCTTextAlignmentRight;
    }
    CGFloat spacing = style.lineSpacing;
    CTParagraphStyleSetting settings[]{
      { kCTParagraphStyleSpecifierAlignment, sizeof(alignment), &alignment },
      { kCTParagraphStyleSpecifierLineSpacingAdjustment, sizeof(spacing), &spacing }
    };
    auto paragraph = Adopt(CTParagraphStyleCreate(settings, std::size(settings)));
    const auto color = style.color;
    auto ink = Adopt(CGColorCreateSRGB(color.r / 255., color.g / 255., color.b / 255., color.a / 255.));
    if (!paragraph || !ink) {
      return std::unexpected(Error{ ErrorCode::Platform, "Invalid CoreText attributes" });
    }
    NSMutableDictionary *attributes = [@{
      (__bridge NSString *)kCTFontAttributeName : (__bridge id)font.get(),
      (__bridge NSString *)kCTParagraphStyleAttributeName : (__bridge id)paragraph.get(),
      (__bridge NSString *)kCTForegroundColorAttributeName : (__bridge id)ink.get()
    } mutableCopy];
    if (style.letterSpacing || !style.kerning) {
      attributes[(__bridge NSString *)kCTKernAttributeName] = @(style.letterSpacing.value_or(0));
    }
    attributes[(__bridge NSString *)kCTLigatureAttributeName] = @(style.ligatures ? 1 : 0);

    auto attributed = [[NSAttributedString alloc] initWithString:string attributes:attributes];
    auto setter = Adopt(CTFramesetterCreateWithAttributedString((__bridge CFAttributedStringRef)attributed));
    if (!setter) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot initialize CoreText layout" });
    }

    auto constraint = CGSizeMake(style.width ? style.width : CGFLOAT_MAX, CGFLOAT_MAX);
    const auto all = CFRangeMake(0, 0);
    auto measured =
        CTFramesetterSuggestFrameSizeWithConstraints(setter.get(), all, nullptr, constraint, nullptr);
    const auto bounds = FitText(measured.width, measured.height, style);
    if (!bounds) {
      return std::unexpected(bounds.error());
    }

    auto path = Adopt(CGPathCreateWithRect(CGRectMake(0, 0, bounds->size.x, bounds->contentHeight), nullptr));
    auto frame = Adopt(path ? CTFramesetterCreateFrame(setter.get(), all, path.get(), nullptr) : nullptr);
    if (!frame || CTFrameGetVisibleStringRange(frame.get()).length != static_cast<CFIndex>(string.length)) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Text does not fit the requested layout" });
    }
    const FontMetrics metrics{ static_cast<float>(CTFontGetAscent(font.get())),
                               static_cast<float>(CTFontGetDescent(font.get())),
                               static_cast<float>(CTFontGetLeading(font.get())),
                               static_cast<float>(CTFontGetCapHeight(font.get())),
                               static_cast<float>(CTFontGetXHeight(font.get())) };
    auto shaped = std::make_shared<CoreTextLayout>(*bounds, metrics, count, std::move(frame));
    shaped->axes = std::move(axes);
    if (!shaped->Collect()) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "CoreText glyph budget exceeded" });
    }
    return shaped;
  }
}
} // namespace dune::detail

// Keep the application's shared NSFontManager, target and font panel intact.
// The accessory owns its snapshot even if AppKit defers view teardown.
@interface DuneFontPicker : NSView {
  std::vector<dune::SystemFont> fonts;
  NSPopUpButton *family;
  NSPopUpButton *style;
  NSTextField *preview;
}
- (instancetype)initWithFonts:(std::vector<dune::SystemFont>)choices;
- (const dune::SystemFont &)selection;
@end

@implementation DuneFontPicker
- (instancetype)initWithFonts:(std::vector<dune::SystemFont>)choices {
  self = [super initWithFrame:NSMakeRect(0, 0, 400, 96)];
  if (self) {
    fonts = std::move(choices);
    family = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 64, 230, 28) pullsDown:NO];
    style = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(234, 64, 166, 28) pullsDown:NO];
    preview = [NSTextField labelWithString:@""];
    preview.frame = NSMakeRect(0, 0, 400, 54);
    preview.alignment = NSTextAlignmentCenter;
    [self addSubview:family];
    [self addSubview:style];
    [self addSubview:preview];
    family.accessibilityLabel = NSLocalizedStringFromTable(@"Family", @"Dune", @"Font family");
    style.accessibilityLabel = NSLocalizedStringFromTable(@"Style", @"Dune", @"Font style");
    family.target = self;
    family.action = @selector(changeFamily:);
    style.target = self;
    style.action = @selector(changeStyle:);
    for (std::size_t i = 0; i < fonts.size(); ++i) {
      if (!i || fonts[i].family != fonts[i - 1].family) {
        [family addItemWithTitle:dune::detail::Name(fonts[i].family)];
        family.lastItem.tag = static_cast<NSInteger>(i);
      }
    }
    [self changeFamily:family];
  }
  return self;
}

- (const dune::SystemFont &)selection {
  return fonts[static_cast<std::size_t>(style.selectedItem.tag)];
}

- (void)changeFamily:(id)sender {
  [style removeAllItems];
  const auto start = static_cast<std::size_t>(family.selectedItem.tag);
  auto end = start;
  for (; end < fonts.size() && fonts[end].family == fonts[start].family; ++end) {
    [style addItemWithTitle:dune::detail::Name(fonts[end].style)];
    style.lastItem.tag = static_cast<NSInteger>(end);
  }
  const auto choices = std::span{ fonts }.subspan(start, end - start);
  if (auto preferred = dune::FindSystemFont(choices, fonts[start].family)) {
    [style selectItemWithTitle:dune::detail::Name(preferred->style)];
  }
  [self changeStyle:style];
}

- (void)changeStyle:(id)sender {
  const auto &selected = self.selection;
  const auto font =
      dune::detail::MakeFont({ .fontName = selected.family, .pixelSize = 32, .fontFace = selected.style });
  preview.font = (__bridge NSFont *)font.get();
  preview.stringValue = font ? NSLocalizedStringFromTable(@"Aa Bb Cc 0123", @"Dune", @"Font preview")
                             : NSLocalizedStringFromTable(@"Preview unavailable", @"Dune", @"Missing font");
}
@end

namespace dune {
std::expected<std::optional<SystemFont>, Error> PickFont(const Window &owner) {
  @autoreleasepool {
    if (![NSThread isMainThread] || !owner.IsOpen()) {
      return std::unexpected(
          Error{ ErrorCode::InvalidState, "PickFont requires a live window on the main thread" });
    }
    auto choices = SystemFonts();
    if (!choices) {
      return std::unexpected(choices.error());
    }
    if (choices->empty()) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "No installed fonts to choose from" });
    }
    auto *dialog = [[NSAlert alloc] init];
    dialog.messageText = NSLocalizedStringFromTable(@"Choose a font", @"Dune", @"Font picker title");
    auto *picker = [[DuneFontPicker alloc] initWithFonts:std::move(*choices)];
    dialog.accessoryView = picker;
    [dialog addButtonWithTitle:NSLocalizedStringFromTable(@"Choose", @"Dune", @"Confirm font selection")];
    [dialog addButtonWithTitle:NSLocalizedStringFromTable(@"Cancel", @"Dune", @"Cancel font selection")];
    if ([dialog runModal] != NSAlertFirstButtonReturn) {
      return std::nullopt;
    }
    return picker.selection;
  }
}
} // namespace dune
#endif

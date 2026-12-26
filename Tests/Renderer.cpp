#include "../Examples/Renderer/Backend.hpp"
#include "Check.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;

template <class Exception, class Function> void Throws(Function function) {
  try {
    function();
  } catch (const Exception &) {
    return;
  }
  CHECK(false);
}

Image TestImageImport(const char *filename) {
  const auto path = std::filesystem::path{ DUNE_TEST_IMAGES } / filename;
  std::ifstream input(path, std::ios::binary);
  CHECK(input);
  const std::string bytes{ std::istreambuf_iterator<char>{ input }, {} };
  const auto data = std::as_bytes(std::span{ bytes });
  CHECK(data.size() > 8);

  const ImageLimits exact{ .encodedBytes = data.size(), .dimension = 2, .pixels = 4 };
  auto image = ImportImage(path, exact);
  if (!image) {
    std::cerr << filename << " failed to decode. " << image.error().Message() << '\n';
  }
  CHECK(image && image->Size() == Size2u{ 2, 2 });
  const auto memory = ImportImage(data, exact);
  CHECK(memory && memory->Size() == image->Size() && std::ranges::equal(memory->Pixels(), image->Pixels()));

  std::istringstream stream(bytes);
  stream.exceptions(std::ios::failbit | std::ios::badbit);
  const auto streamed = ImportImage(stream, exact);
  CHECK(streamed && streamed->Size() == image->Size() &&
        std::ranges::equal(streamed->Pixels(), image->Pixels()));

  // Keep the signature but cut off the header before both dimensions are available.
  CHECK(!ImportImage(data.first(8)));
  for (const auto limits : { ImageLimits{ .encodedBytes = data.size() - 1 }, ImageLimits{ .dimension = 1 },
                             ImageLimits{ .pixels = 3 } }) {
    const auto rejected = ImportImage(data, limits);
    CHECK(!rejected && rejected.error().Code() == ErrorCode::LimitExceeded);
  }
  return std::move(*image);
}

void TestQoi() {
  const auto path = std::filesystem::path{ DUNE_TEST_IMAGES } / "Chunks.qoi";
  std::ifstream input(path, std::ios::binary);
  CHECK(input);
  const std::string bytes{ std::istreambuf_iterator<char>{ input }, {} };
  CHECK(bytes.size() == 37);
  const auto decode = [](const std::string &encoded) {
    return ImportImage(std::as_bytes(std::span{ encoded }));
  };
  const auto image = decode(bytes);
  const Color indexed{ 10, 20, 30, 128 }, repeated{ 254, 255, 0, 128 };
  const std::array expected{ Color::Transparent, indexed,  Color{ 0, 0, 255, 128 }, repeated,
                             repeated,           repeated, Color{ 254, 0, 2, 128 }, indexed };
  CHECK(image && image->Size() == Size2u{ 4, 2 } && std::ranges::equal(image->Pixels(), expected));
  auto linear = bytes;
  linear[13] = 1;
  const auto converted = decode(linear);
  CHECK(converted && converted->At({ 1, 0 }) == Color{ 56, 79, 96, 128 });
  CHECK(converted->At({ 1, 0 }) == converted->At({ 3, 1 }));

  const auto invalid = [&](const std::string &encoded) {
    const auto result = decode(encoded);
    CHECK(!result && result.error().Code() == ErrorCode::InvalidData);
  };
  for (std::size_t n = 4; n < bytes.size(); ++n) {
    invalid(bytes.substr(0, n));
  }
  for (auto [offset, value] :
       std::array{ std::pair{ 7, 0 }, std::pair{ 12, 2 }, std::pair{ 13, 2 }, std::pair{ 25, 0xfd },
                   std::pair{ 28, 0xff }, std::pair{ 36, 0 } }) {
    auto corrupt = bytes;
    corrupt[offset] = static_cast<char>(value);
    invalid(corrupt);
  }
  auto oversized = bytes;
  oversized[4] = 0x7f;
  CHECK(decode(oversized).error().Code() == ErrorCode::LimitExceeded);
  // A run can encode at most 62 pixels. First-pixel runs start with opaque black.
  auto run = bytes.substr(0, 14);
  run[7] = 62;
  run[11] = 1;
  run[12] = 3;
  run += static_cast<char>(0xfd);
  run += bytes.substr(29);
  const auto black = decode(run);
  CHECK(black && black->Pixels().size() == 62 &&
        std::ranges::all_of(black->Pixels(), [](Color c) { return c == Color::Black; }));
  invalid(run + 'x');
  run[7] = 63;
  invalid(run);
  run[7] = 2;
  run.replace(14, 1, 2, '\0');
  invalid(run);
}

void TestQoiExport() {
  const auto path = std::filesystem::temp_directory_path() /
                    ("DuneRenderer-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".qoi");
  const auto check = [&](const Image &image) {
    CHECK(SaveQoi(image, path));
    const auto loaded = ImportImage(path);
    CHECK(loaded && loaded->Size() == image.Size());
    CHECK(std::ranges::equal(loaded->Pixels(), image.Pixels()));
  };

  // Cross multiple encoder buffer and scanline boundaries with varying alpha.
  Image noise{ { 257, 65 } };
  unsigned state = 1234567;
  for (auto &pixel : noise.Pixels()) {
    state = state * 1664525u + 1013904223u;
    pixel = Color::FromRGBA(state);
  }
  noise.At({ 0, 0 }) = { 201, 130, 77, 0 };
  check(noise);
  CHECK(SaveQoi(noise, {}).error().Code() == ErrorCode::InvalidArgument);
  CHECK(SaveQoi(noise, path / "child.qoi").error().Code() == ErrorCode::Io);

  // Truncate a longer file, split a run of 125, then encode a one-pixel image.
  check(Image{ { 5, 25 }, Color::Black });
  check(Image{ { 1, 1 }, Color::Transparent });
  check(TestImageImport("Alpha.qoi"));
  CHECK(std::filesystem::remove(path));
}

void TestImages() {
  Throws<std::invalid_argument>([] { Image invalid{ { 0, 3 } }; });
  Image pixels{ { 2, 2 }, Color::White };
  pixels.At({ 1, 0 }) = Color::Red;
  pixels.At({ 0, 1 }) = Color::Green;
  pixels.At({ 1, 1 }) = Color{ 0, 0, 255, 128 };
  Throws<std::out_of_range>([&] { (void)pixels.At({ 2, 0 }); });
  auto snapshot = pixels;
  snapshot.At({ 0, 0 }) = Color::Black;
  CHECK(pixels.At({ 0, 0 }) == Color::White);
  CHECK(snapshot.ApplyAlphaMask(pixels));
  CHECK(snapshot.At({ 1, 1 }).a == 64);
  CHECK(!snapshot.ApplyAlphaMask(Image{ { 1, 1 } }));

  CHECK(!ImportImage(std::span<const std::byte>{}));
  std::istringstream malformed("not an image");
  CHECK(!ImportImage(malformed));
  std::istringstream oversized("123456");
  CHECK(ImportImage(oversized, { .encodedBytes = 2 }).error().Code() == ErrorCode::LimitExceeded);
  CHECK(oversized.tellg() == 3);
  const std::filesystem::path invalidPath{ std::string{ "x\0.png", 6 } };
  CHECK(ImportImage(invalidPath).error().Code() == ErrorCode::InvalidArgument);
  CHECK(SavePng(pixels, invalidPath).error().Code() == ErrorCode::InvalidArgument);
  CHECK(SaveWebP(pixels, invalidPath).error().Code() == ErrorCode::InvalidArgument);
  CHECK(SaveQoi(pixels, invalidPath).error().Code() == ErrorCode::InvalidArgument);

  CHECK(std::ranges::equal(TestImageImport("Alpha.png").Pixels(), pixels.Pixels()));
  CHECK(std::ranges::equal(TestImageImport("Alpha.qoi").Pixels(), pixels.Pixels()));
  TestQoi();
  TestQoiExport();
  const std::array corners{ Color::White, Color::Red, Color::Green, Color::Blue };
  CHECK(std::ranges::equal(TestImageImport("Corners.bmp").Pixels(), corners));
  // The second GIF frame reverses all four pixels. Only the first should be decoded.
  CHECK(std::ranges::equal(TestImageImport("Frames.gif").Pixels(), corners));
  CHECK(std::ranges::equal(TestImageImport("Corners.tga").Pixels(), corners));
  const auto hdr = TestImageImport("Corners.hdr");
  for (std::size_t i = 0; i < corners.size(); ++i) {
    const auto pixel = hdr.Pixels()[i];
    CHECK(std::abs(pixel.r - corners[i].r) <= 3 && std::abs(pixel.g - corners[i].g) <= 3 &&
          std::abs(pixel.b - corners[i].b) <= 3 && pixel.a == 255);
  }
  for (const char *name : { "Solid.jpg", "Progressive.jpg" }) {
    const auto jpeg = TestImageImport(name);
    for (auto pixel : jpeg.Pixels()) {
      CHECK(std::abs(pixel.r - 48) <= 3 && std::abs(pixel.g - 112) <= 3 && std::abs(pixel.b - 208) <= 3);
      CHECK(pixel.a == 255);
    }
  }
#ifdef DUNE_TEST_WEBP
  for (const char *name : { "Alpha.webp", "Frames.webp" }) {
    CHECK(std::ranges::equal(TestImageImport(name).Pixels(), pixels.Pixels()));
  }
  const auto webpPath =
      std::filesystem::temp_directory_path() /
      ("DuneRenderer-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
       ".webp");
  auto hidden = pixels;
  hidden.At({ 1, 1 }) = { 12, 32, 28, 0 };
  CHECK(SaveWebP(hidden, webpPath));
  CHECK(SaveWebP(Image{ { 16384, 1 } }, webpPath).error().Code() == ErrorCode::LimitExceeded);
  const auto webp = ImportImage(webpPath);
  CHECK(webp && std::ranges::equal(webp->Pixels(), hidden.Pixels()));
  {
    std::ifstream input(webpPath, std::ios::binary);
    std::string bytes{ std::istreambuf_iterator<char>{ input }, {} };
    bytes.pop_back();
    CHECK(ImportImage(std::as_bytes(std::span{ bytes })).error().Code() == ErrorCode::InvalidData);
  }
  CHECK(std::filesystem::remove(webpPath));
  CHECK(SaveWebP(pixels, webpPath / "unwritable").error().Code() == ErrorCode::Io);
#else
  CHECK(SaveWebP(pixels, "unused.webp").error().Code() == ErrorCode::Unsupported);
#endif
#if defined(__APPLE__) || defined(DUNE_TEST_PNG_WRITE)
  auto path = std::filesystem::temp_directory_path() /
              ("DuneRenderer-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
               ".png");
#if defined(DUNE_TEST_PNG_WRITE)
  const auto tooWide = SavePng(Image{ { 1u << 22, 1 } }, path);
  CHECK(!tooWide && tooWide.error().Code() == ErrorCode::LimitExceeded);
  CHECK(!std::filesystem::exists(path));
#endif
  CHECK(SavePng(pixels, path));
  auto loaded = ImportImage(path);
  CHECK(loaded);
  CHECK(loaded->Size() == pixels.Size());
  CHECK(std::ranges::equal(loaded->Pixels(), pixels.Pixels()));
  CHECK(std::filesystem::remove(path));
#endif
}

#if defined(__APPLE__) || defined(_WIN32) || defined(DUNE_TEST_PANGO)
void TestFontFile(const std::filesystem::path &path, bool collection, bool variable) {
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    return; // Local fonts are never installed or distributed by Dune.
  }
  std::string bytes{ std::istreambuf_iterator<char>{ input }, {} };
  const auto data = std::as_bytes(std::span{ bytes });
  TextStyle style{ .fontData = data, .pixelSize = 24 };
  const auto label = LayoutText("Hello AV 0123", style);
  CHECK(label && !label->Glyphs().empty());
  CHECK((label->FaceCount() > 1) == collection);
  if (collection) {
    style.faceIndex = 1;
    auto second = LayoutText("Hello AV 0123", style);
    CHECK(second && second->FaceCount() == label->FaceCount() && second->Rasterize());
  }
  style.faceIndex = label->FaceCount();
  CHECK(!LayoutText("Dune", style));
  style.faceIndex = 0;
  if (variable) {
    const auto weight =
        std::ranges::find_if(label->Axes(), [](const auto &axis) { return axis.Tag() == "wght"; });
    CHECK(weight != label->Axes().end() && weight->minimum < weight->maximum);
    std::array settings{ FontVariation{ "wght", weight->minimum } };
    style.variations = settings;
    const auto thin = LayoutText("Dune", style);
    settings[0].value = weight->maximum;
    const auto heavy = LayoutText("Dune", style);
    CHECK(thin && heavy);
    const auto alpha = [](const TextLayout &layout) {
      auto image = layout.Rasterize().value();
      std::uint64_t total{};
      for (auto pixel : image.Pixels()) {
        total += pixel.a;
      }
      return total;
    };
    CHECK(alpha(*thin) < alpha(*heavy));
    settings[0].value = weight->maximum + 1;
    CHECK(!LayoutText("Dune", style));
  }
  std::ranges::fill(bytes, '\0');
  auto image = label->Rasterize();
  CHECK(image && std::ranges::any_of(image->Pixels(), [](Color c) { return c.a != 0; }));
}

void TestGlyphs(RendererBackend backend) {
  auto label = LayoutText("ABBA", { .pixelSize = 28,
                                    .width = 192,
                                    .alignment = TextAlignment::Center,
                                    .height = 80,
                                    .verticalAlignment = VerticalTextAlignment::Center });
  CHECK(label && label->FaceCount() == 1 && label->Glyphs().size() == 4);
  const auto &first = label->Glyphs().front();
  CHECK(first.cluster == 0 && first.position.x > 0 && first.position.y > 20 && first.advance.x > 0 &&
        !first.ink.Empty());
  CHECK(first.line == 0 && label->Glyphs()[2].cluster == 2);
  auto natural = LayoutText("AV office", { .pixelSize = 24 });
  auto separated = LayoutText("AV office", { .pixelSize = 24, .kerning = false, .ligatures = false });
  CHECK(natural && separated && separated->Glyphs().size() >= natural->Glyphs().size());
  const auto plain = label->Rasterize().value();
  auto decorated = label->Rasterize({ .outlineWidth = 2,
                                      .outlineColor = Color::Red,
                                      .shadowOffset = { 6, 6 },
                                      .shadowBlur = 2,
                                      .shadowColor = Color::Blue });
  CHECK(decorated && decorated->Size() == plain.Size());
  CHECK(std::ranges::any_of(decorated->Pixels(), [](Color c) { return c.r > c.g && c.r > c.b && c.a > 80; }));
  CHECK(std::ranges::any_of(decorated->Pixels(), [](Color c) { return c.b > c.r && c.a > 20; }));
  CHECK(!label->Rasterize({ .outlineWidth = 33 }));
  CHECK(!label->Rasterize({ .shadowBlur = std::numeric_limits<float>::quiet_NaN() }));
  auto unchanged = label->Rasterize(
      { .shadowOffset = { std::numeric_limits<int>::min(), 4 }, .shadowColor = Color::Black });
  CHECK(unchanged && std::ranges::equal(plain.Pixels(), unchanged->Pixels()));

  GlyphAtlas page{ { 128, 64 }, 2 };
  auto run = page.Add(*label);
  CHECK(run && run->size() == 4 && page.GlyphCount() == 2);
  CHECK((*run)[0].region == (*run)[3].region);
  CHECK(page.Add(*label) && page.GlyphCount() == 2);
  auto other = LayoutText("Q");
  CHECK(other && !page.Add(*other));
  Renderer renderer{ label->Size(), backend };
  const auto atlas = renderer.CreateTexture(page.Page());
  CHECK(atlas);
  renderer.BeginFrame();
  renderer.DrawGlyphs(*atlas, *run, {}, Color::Green);
  CHECK(renderer.EndFrame());
  const auto image = renderer.ReadPixels().value();
  CHECK(std::ranges::any_of(image.Pixels(), [](Color color) { return color == Color::Green; }));
  CHECK(std::ranges::all_of(image.Pixels(), [](Color color) { return color.a == 0 || color.g == 255; }));
  page.Clear();
  CHECK(page.GlyphCount() == 0 && page.Add(*other));
  GlyphAtlas tiny{ { 2, 2 } };
  CHECK(!tiny.Add(*other));
  Throws<std::invalid_argument>([] { GlyphAtlas invalid{ { 0, 1 } }; });
  const auto mixed = LayoutText("A😀B\nالعربية", { .width = 240 });
  CHECK(mixed && mixed->LineCount() == 2);
  CHECK(std::ranges::any_of(mixed->Glyphs(), [](const auto &g) { return g.line == 0 && g.cluster == 3; }));
  CHECK(std::ranges::any_of(mixed->Glyphs(), [](const auto &g) { return g.line == 1 && g.cluster >= 5; }));
  const std::array invalid{ FontVariation{ "wght", 100 }, FontVariation{ "wght", 200 } };
  CHECK(!LayoutText("x", { .variations = invalid }));
  const std::array unknown{ FontVariation{ "qZ99", 1 } };
  CHECK(!LayoutText("x", { .variations = unknown }));
  const std::array invalidFont{ std::byte{} };
  CHECK(!LayoutText("x", { .fontData = invalidFont }));
  CHECK(!LayoutText("x", { .faceIndex = 1 }));
#ifdef __APPLE__
  TestFontFile("/System/Library/Fonts/Monaco.ttf", false, false);
  TestFontFile("/System/Library/Fonts/Helvetica.ttc", true, false);
  TestFontFile("/System/Library/Fonts/Supplemental/STIXGeneral.otf", false, false);
  TestFontFile("/System/Library/Fonts/NewYork.ttf", false, true);
#elif defined(_WIN32)
  TestFontFile("C:/Windows/Fonts/arial.ttf", false, false);
  TestFontFile("C:/Windows/Fonts/bahnschrift.ttf", false, true);
  TestFontFile("C:/Windows/Fonts/cambria.ttc", true, false);
#else
  TestFontFile("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", false, false);
  TestFontFile("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", true, false);
#endif
}
#endif

void TestText() {
  const auto reject = [](std::string_view text, TextStyle style, ErrorCode error) {
    const auto result = LayoutText(text, style);
    CHECK(!result && result.error().Code() == error);
  };
#if defined(__APPLE__) || defined(_WIN32) || defined(DUNE_TEST_PANGO)
  CHECK(LayoutText(""));
#else
  reject("", {}, ErrorCode::Unsupported);
#endif
  CHECK(!LayoutText("x", { .pixelSize = 0 }));
  reject("x", { .height = 16385 }, ErrorCode::LimitExceeded);
  reject("x", { .width = 16384, .height = 2049 }, ErrorCode::LimitExceeded);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  reject("x", { .alignment = static_cast<TextAlignment>(99) }, ErrorCode::InvalidArgument);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  reject("x", { .verticalAlignment = static_cast<VerticalTextAlignment>(99) }, ErrorCode::InvalidArgument);
#if defined(__APPLE__) || defined(_WIN32) || defined(DUNE_TEST_PANGO)
  reject("\xff", {}, ErrorCode::InvalidData);
  const auto text = LayoutText("Dune • café\nالعربية",
                               { .pixelSize = 20, .width = 240, .alignment = TextAlignment::Center });
  CHECK(text);
  CHECK(text->LineCount() == 2);
  CHECK(text->Size().x == 240);
  auto start = text->CharacterPosition(0);
  CHECK(start && start->x > 0 && start->y > 0);
  CHECK(text->HitTest(*start) == 0);
  CHECK(!text->HitTest({ -1, -1 }));
  CHECK(!text->HitTest({ 1, std::numeric_limits<float>::quiet_NaN() }));
  CHECK(!text->CharacterPosition(256));
  auto bitmap = text->Rasterize();
  CHECK(bitmap && bitmap->Size() == text->Size());
  CHECK(std::ranges::any_of(bitmap->Pixels(), [](Color c) { return c.a > 0; }));
  auto wrapped = LayoutText("Dune Dune Dune Dune", { .width = 56 });
  CHECK(wrapped && wrapped->LineCount() > 1);
  auto measured = LayoutText("Dune");
  CHECK(measured && measured->Size().x > 0 && measured->LineCount() == 1);
  const auto metrics = measured->Metrics();
  CHECK(metrics.ascent > 0 && metrics.descent > 0 && std::isfinite(metrics.leading));
  CHECK(metrics.capHeight > 0 && metrics.xHeight > 0);
  const auto larger = LayoutText("Dune", { .pixelSize = 32 });
  CHECK(larger && std::abs(larger->Metrics().ascent - metrics.ascent * 2) < .01f);
  const auto spaced = LayoutText("Dune", { .letterSpacing = 3, .color = { 255, 0, 0, 128 } });
  CHECK(spaced && spaced->Size().x > measured->Size().x);
  const auto tinted = spaced->Rasterize();
  CHECK(tinted && std::ranges::any_of(tinted->Pixels(), [](Color c) { return c.a > 0; }));
  CHECK(std::ranges::all_of(tinted->Pixels(), [](Color c) {
    return c.a == 0 || (c.a <= 128 && c.r == 255 && c.g == 0 && c.b == 0);
  }));
  const auto supplementary = LayoutText("A😀B");
  CHECK(supplementary && supplementary->CharacterPosition(4) && !supplementary->CharacterPosition(5));

  // The natural paragraph should move as one unit, including its second baseline.
  constexpr std::string_view paragraph = "Dune\nText";
  const auto natural = LayoutText(paragraph, { .width = 128 });
  CHECK(natural && natural->LineCount() == 2);
  const auto reference = natural->Rasterize();
  const auto baseline = natural->CharacterPosition(5);
  CHECK(reference && baseline);
  reject(paragraph, { .width = 128, .height = natural->Size().y - 1 }, ErrorCode::InvalidArgument);
  const auto spacedLines = LayoutText(paragraph, { .width = 128, .lineSpacing = 8 });
  CHECK(spacedLines && spacedLines->Size().y > natural->Size().y);
  for (auto [alignment, offset] : std::array{ std::pair{ VerticalTextAlignment::Top, 0u },
                                              std::pair{ VerticalTextAlignment::Center, 5u },
                                              std::pair{ VerticalTextAlignment::Bottom, 11u } }) {
    const auto height = natural->Size().y + 11;
    const auto aligned =
        LayoutText(paragraph, { .width = 128, .height = height, .verticalAlignment = alignment });
    CHECK(aligned && aligned->Size() == Size2u{ 128, height });
    const auto caret = aligned->CharacterPosition(5);
    CHECK(caret && caret->y == baseline->y + offset && caret->x == baseline->x);
    CHECK(aligned->HitTest(*caret) == 5);
    CHECK(!aligned->HitTest({ 1, static_cast<float>(height) }));
    const auto pixels = aligned->Rasterize();
    CHECK(pixels);
    const auto data = pixels->Pixels();
    const auto transparent = [](Color pixel) { return pixel.a == 0; };
    CHECK(std::ranges::all_of(data.first(offset * 128), transparent));
    CHECK(std::ranges::equal(data.subspan(offset * 128, reference->Pixels().size()), reference->Pixels()));
    CHECK(std::ranges::all_of(data.last((11 - offset) * 128), transparent));
  }
#ifdef _WIN32
  const std::array unsupported{ std::byte{} };
  reject("Dune", { .fontData = unsupported }, ErrorCode::InvalidData);
  reject("Dune", { .fontName = std::string_view{ "Arial\0Ignored", 13 } }, ErrorCode::InvalidData);
#endif
#else
  reject("Dune", {}, ErrorCode::Unsupported);
#endif
}

void TestImageProcessing() {
  Image image{ { 2, 2 }, Color{ 255, 0, 0, 128 } };
  image.At({ 0, 1 }) = Color::Blue;
  std::array<std::byte, 20> bytes{};
  bytes.fill(std::byte{ 7 });
  const auto format = PixelFormat::Rgba8SrgbPremultiplied;
  CHECK(image.CopyPixels(bytes, format, PixelOrder::Bgra, 12));
  CHECK(bytes[0] == std::byte{} && bytes[2] == std::byte{ 128 } && bytes[3] == std::byte{ 128 });
  CHECK(bytes[8] == std::byte{ 7 } && bytes[12] == std::byte{ 255 });
  auto copy = Image::FromPixels({ 2, 2 }, bytes, format, PixelOrder::Bgra, 12);
  CHECK(copy && std::ranges::equal(copy->Pixels(), image.Pixels()));
  CHECK(!image.CopyPixels(bytes, format, PixelOrder::Rgba, 7));
  CHECK(!image.CopyPixels(bytes, format, PixelOrder::Rgba, ~std::size_t{}));
  CHECK(!Image::FromPixels({ ~0u, ~0u }, bytes));
  CHECK(!Image::FromPixels({ 2, 2 }, std::span{ bytes }.first(15)));
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  CHECK(!Image::FromPixels({ 2, 2 }, bytes, static_cast<PixelFormat>(99)));

  ColorMatrix swap{ { { 0, 0, 1, 0, 0 }, { 0, 1, 0, 0, 0 }, { 1, 0, 0, 0, 0 }, { 0, 0, 0, 1, 0 } } };
  image.ApplyColorMatrix(swap);
  CHECK(image.At({ 0, 1 }) == Color::Red && image.At({ 1, 1 }) == Color{ 0, 0, 255, 128 });
  swap[0][2] = std::numeric_limits<float>::quiet_NaN();
  Throws<std::invalid_argument>([&] { image.ApplyColorMatrix(swap); });
  CHECK(image.At({ 0, 1 }) == Color::Red);
  Image impulse{ { 7, 1 }, Color{ 0, 0, 255, 0 } };
  impulse.At({ 3, 0 }) = Color::Red;
  auto blurred = impulse.Blurred(1.f);
  CHECK(blurred.At({ 3, 0 }) == Color{ 255, 0, 0, 102 });
  CHECK(blurred.At({ 2, 0 }) == blurred.At({ 4, 0 }) && blurred.At({ 2, 0 }).a == 62);
  Throws<std::invalid_argument>([&] { (void)image.Blurred(0); });
}

void TestFormats(RendererBackend backend) {
  Throws<std::invalid_argument>(
      // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
      [&] { Renderer invalid{ Size2u{ 2, 2 }, backend, static_cast<PixelFormat>(42) }; });
  for (auto format : { PixelFormat::Rgba8Srgb, PixelFormat::Rgba8Linear, PixelFormat::Rgba8SrgbPremultiplied,
                       PixelFormat::Rgba8LinearPremultiplied }) {
    Renderer renderer{ Size2u{ 8, 8 }, backend, format };
    CHECK(renderer.GetCapabilities().format == format);
    const bool linear = format == PixelFormat::Rgba8Linear || format == PixelFormat::Rgba8LinearPremultiplied;
    auto tile = renderer.CreateTexture(Image{ { 4, 4 }, Color{ 255, 255, 255, 128 } });
    CHECK(tile);
    CHECK(renderer.UpdateTexture(*tile, Image{ { 1, 1 }, Color{ 255, 255, 255, 128 } }));
    CHECK(renderer.GenerateMipmaps(*tile));
    CHECK(renderer.ReadPixels(*tile)->At({ 0, 0 }) == Color{ 255, 255, 255, 128 });
    renderer.BeginFrame();
    renderer.Clear(Color::Black);
    renderer.DrawPoint({ 0, 0 }, Color{ 255, 255, 255, 128 });
    renderer.Draw(Sprite{ .texture = *tile, .position = { 2, 0 }, .filter = TextureFilter::Linear });
    renderer.Draw(Sprite{ .texture = *tile,
                          .position = { 7, 0 },
                          .scale = { .25f, .25f },
                          .filter = TextureFilter::Trilinear });
    renderer.SetBlendMode(BlendMode::Replace);
    renderer.FillRect({ 0, 6, 8, 2 }, Color{ 0, 255, 0, 128 });
    renderer.SetBlendMode(BlendMode::DestinationOut);
    renderer.DrawPoint({ 0, 6 }, Color{ 255, 0, 0, 128 });
    CHECK(renderer.EndFrame());
    const auto pixels = renderer.ReadPixels();
    const auto expected = static_cast<std::uint8_t>(linear ? 188 : 128);
    for (unsigned x : { 0u, 2u, 7u }) {
      CHECK(pixels->At({ x, 0 }) == Color{ expected, expected, expected });
    }
    CHECK(pixels->At({ 0, 6 }) == Color{ 0, 255, 0, 64 });
    CHECK(pixels->At({ 1, 6 }) == Color{ 0, 255, 0, 128 });
  }
}

void TestContoursAndSampling(RendererBackend backend) {
  Renderer renderer{ Size2u{ 32, 16 }, backend };
  const auto box = [](float a, float b) {
    Path path{ { a, a } };
    path.LineTo({ b, a }).LineTo({ b, b }).LineTo({ a, b });
    return path;
  };
  const std::array contours{ box(0, 16), box(2, 14), box(5, 11) };
  renderer.BeginFrame();
  renderer.Clear(Color::White);
  Throws<std::invalid_argument>([&] { renderer.FillPath({}, Color::Black); });
  Throws<std::invalid_argument>([&] { renderer.PushClipPaths(std::array{ box(0, 1), Path{ { 0, 0 } } }); });
  renderer.FillPath(contours, Color::Red);
  renderer.PushTransform(Transform2D::Translation({ 16, 0 }));
  renderer.PushClipPaths(contours);
  renderer.PopTransform();
  renderer.FillRect({ 0, 0, 32, 16 }, Color::Blue);
  renderer.PopClip();
  CHECK(renderer.EndFrame());
  const auto result = renderer.ReadPixels();
  CHECK(result);
  for (unsigned x = 0; x < 16; ++x) {
    for (unsigned y = 0; y < 16; ++y) {
      const auto edge = std::min({ x, y, 15 - x, 15 - y });
      const bool filled = edge < 2 || edge >= 5;
      CHECK(result->At({ x, y }) == (filled ? Color::Red : Color::White));
      CHECK(result->At({ 16 + x, y }) == (filled ? Color::Blue : Color::White));
    }
  }

  Image pattern{ { 16, 8 }, Color::Black };
  for (unsigned y = 0; y < 8; y += 2) {
    for (unsigned x = 0; x < 16; ++x) {
      pattern.At({ x, y }) = Color::White;
    }
  }
  auto texture = renderer.CreateTexture(pattern);
  CHECK(texture && renderer.GenerateMipmaps(*texture));
  renderer.BeginFrame();
  renderer.Clear(Color::Red);
  Sprite sprite{ .texture = *texture, .scale = { .125f, 1 }, .filter = TextureFilter::Anisotropic };
  renderer.Draw(sprite);
  sprite.position.x = 2;
  sprite.filter = TextureFilter::Trilinear;
  renderer.Draw(sprite);
  CHECK(renderer.EndFrame());
  const auto samples = renderer.ReadPixels();
  CHECK(samples && samples->At({ 0, 0 }) == Color::White && samples->At({ 1, 1 }) == Color::Black);
  CHECK(samples->At({ 2, 0 }) == Color{ 128, 128, 128 });
}

void TestEffects(RendererBackend backend) {
  Renderer renderer{ Size2u{ 16, 8 }, backend };
  auto mask = renderer.CreateTexture(Image{ { 16, 8 }, Color{ 255, 0, 0, 128 } });
  auto wrong = renderer.CreateTexture(Image{ { 8, 8 } });
  CHECK(mask && wrong);
  const auto caps = renderer.GetCapabilities();
  CHECK(caps.maxAlphaMasks == 4);
  const auto effect = renderer.CreateShader("return float4(color.bgr * uniforms[0].rgb, color.a);");
  CHECK(effect.has_value() == caps.customShaders);
  CHECK(!renderer.CreateShader("bad syntax") && !renderer.CreateShader(""));
  CHECK(!renderer.SetMultisampling(true));
  renderer.BeginFrame();
  Throws<std::logic_error>([&] { renderer.PopAlphaMask(); });
  Throws<std::invalid_argument>([&] { renderer.PushAlphaMask(*wrong); });
  if (effect) {
    ShaderParameters parameters{};
    parameters[0] = { .25f, .5f, 1, 0 };
    renderer.SetShader(*effect, parameters);
    parameters[0].x = std::numeric_limits<float>::infinity();
    Throws<std::invalid_argument>([&] { renderer.SetShader(*effect, parameters); });
    CHECK(!renderer.CreateShader("return color;"));
  }
  renderer.PushAlphaMask(*mask);
  renderer.Clear(Color::Transparent);
  renderer.FillRect({ 0, 0, 2, 2 }, Color::Red);
  renderer.PushAlphaMask(*mask);
  renderer.FillRect({ 2, 0, 2, 2 }, Color::White);
  renderer.ResetShader();
  renderer.PushAlphaMask(*mask);
  renderer.PushAlphaMask(*mask);
  Throws<std::invalid_argument>([&] { renderer.PushAlphaMask(*mask); });
  renderer.DrawPoint({ 4, 0 }, Color::Red);
  for (int i = 0; i < 4; ++i) {
    renderer.PopAlphaMask();
  }
  renderer.DrawPoint({ 5, 0 }, Color::Red);
  const auto samples = renderer.SetMultisampling(true);
  CHECK(samples.has_value() == caps.multisampling);
  if (backend == RendererBackend::Metal) {
    CHECK(caps.multisampling);
  }
  if (samples) {
    renderer.FillRect({ 6.5f, 0, 2, 3 }, Color::Blue);
    renderer.FillCircle({ 12, 4 }, 2, Color::White);
    CHECK(renderer.SetMultisampling(false));
  }
  CHECK(renderer.EndFrame());
  const auto pixels = renderer.ReadPixels();
  CHECK(pixels);
  CHECK(pixels->At({ 0, 0 }) == (effect ? Color{ 0, 0, 255, 128 } : Color{ 255, 0, 0, 128 }));
  CHECK(pixels->At({ 2, 0 }) == (effect ? Color{ 64, 128, 255, 64 } : Color{ 255, 255, 255, 64 }));
  CHECK(pixels->At({ 4, 0 }) == Color{ 255, 0, 0, 16 });
  CHECK(pixels->At({ 5, 0 }) == Color::Red);
  if (samples) {
    CHECK(pixels->At({ 6, 1 }).b == 255 && std::abs(pixels->At({ 6, 1 }).a - 128) <= 1);
    CHECK(pixels->At({ 7, 1 }) == Color::Blue && pixels->At({ 12, 4 }) == Color::White);
  }
  auto target = renderer.CreateRenderTexture({ 16, 8 });
  CHECK(target);
  renderer.BeginFrame(*target);
  Throws<std::invalid_argument>([&] { renderer.PushAlphaMask(target->AsTexture()); });
  CHECK(renderer.EndFrame());

  // An overlay can use its own clip and transform stacks without changing the scene.
  Throws<std::logic_error>([&] { renderer.PushOverlay(); });
  renderer.BeginFrame();
  renderer.Clear(Color::Transparent);
  CHECK(renderer.SetPixelPerfect({ 8, 4 }) == Rectu{ 0, 0, 16, 8 });
  renderer.PushClipPath(std::array{ Vector2f{ 0, 0 }, Vector2f{ 4, 0 }, Vector2f{ 0, 4 } });
  renderer.PushAlphaMask(*mask);
  if (effect) {
    ShaderParameters parameters{};
    parameters[0] = { .25f, .5f, 1, 0 };
    renderer.SetShader(*effect, parameters);
  }
  renderer.PushOverlay();
  CHECK(renderer.WorldToScreen({ 2, 1 }) == Vector2f{ 2, 1 });
  renderer.PushTransform(Transform2D::Translation({ 10, 2 }));
  renderer.PushClip({ 10, 2, 2, 2 });
  renderer.FillRect({ 0, 0, 4, 4 }, Color::Red);
  renderer.PopOverlay();
  CHECK(renderer.WorldToScreen({ 2, 1 }) == Vector2f{ 4, 2 });
  renderer.FillRect({ 0, 0, 8, 4 }, Color::White);
  renderer.PopAlphaMask();
  renderer.PopClip();
  renderer.PushOverlay();
  CHECK(renderer.EndFrame());
  const auto composed = renderer.ReadPixels();
  CHECK(composed && composed->At({ 10, 2 }) == Color::Red);
  CHECK(composed->At({ 12, 2 }) == Color::Transparent && composed->At({ 6, 6 }) == Color::Transparent);
  CHECK(composed->At({ 1, 1 }) == (effect ? Color{ 64, 128, 255, 128 } : Color{ 255, 255, 255, 128 }));
  renderer.BeginFrame();
  Throws<std::logic_error>([&] { renderer.PopOverlay(); });
  CHECK(renderer.EndFrame());
  if (effect) {
    Renderer other{ Size2u{ 16, 8 }, backend };
    other.BeginFrame();
    Throws<std::invalid_argument>([&] { other.SetShader(*effect); });
    CHECK(other.EndFrame());
  }
}

#ifdef __APPLE__
constexpr auto preferredBackend = RendererBackend::Metal;
#elif defined(_WIN32)
constexpr auto preferredBackend = RendererBackend::Direct2D;
#else
constexpr auto preferredBackend = RendererBackend::Vulkan;
#endif

void TestBackendRequests() {
  static_assert(noexcept(Renderer::IsBackendSupported(RendererBackend::Software)));
  const Renderer defaults{ Size2u{ 2, 2 } };
  CHECK(defaults.GetCapabilities().backend == RendererBackend::Software);
  CHECK(Renderer::IsBackendSupported(RendererBackend::Software));
  CHECK(Renderer::IsBackendSupported(RendererBackend::Auto));

  // These checks must work on a headless host without probing a real GPU.
  constexpr auto unavailable =
      preferredBackend == RendererBackend::Metal ? RendererBackend::Direct2D : RendererBackend::Metal;
  CHECK(!Renderer::IsBackendSupported(unavailable));
  Throws<std::runtime_error>([] { Renderer rejected{ Size2u{ 2, 2 }, unavailable }; });
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  constexpr auto unknown = static_cast<RendererBackend>(42);
  CHECK(!Renderer::IsBackendSupported(unknown));
  Throws<std::invalid_argument>([] { Renderer rejected{ Size2u{ 2, 2 }, unknown }; });
  Throws<std::invalid_argument>([] { Renderer rejected{ Size2u{ 0, 2 }, RendererBackend::Auto }; });
  Throws<std::invalid_argument>([] {
    // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
    Renderer rejected{ Size2u{ 2, 2 }, RendererBackend::Auto, static_cast<PixelFormat>(42) };
  });
}

void TestBackendDiscovery() {
  std::vector expected{ RendererBackend::Software };
  for (auto gpu : { RendererBackend::Metal, RendererBackend::Direct2D, RendererBackend::Vulkan }) {
    if (Renderer::IsBackendSupported(gpu)) {
      expected.push_back(gpu);
    }
  }
  CHECK(Renderer::AvailableBackends() == expected);
  const bool accelerated = std::ranges::find(expected, preferredBackend) != expected.end();
  Renderer renderer{ Size2u{ 3, 2 }, RendererBackend::Auto, PixelFormat::Rgba8Linear };
  const auto caps = renderer.GetCapabilities();
  CHECK(caps.backend == (accelerated ? preferredBackend : RendererBackend::Software));
  CHECK(caps.hardwareAccelerated == accelerated && !caps.presentation);
  CHECK(caps.format == PixelFormat::Rgba8Linear);
  renderer.BeginFrame();
  renderer.Clear(Color::Blue);
  CHECK(renderer.EndFrame());
  const auto pixels = renderer.ReadPixels();
  CHECK(pixels && pixels->At({ 2, 1 }) == Color::Blue);
}

void TestFrame(RendererBackend backend) {
  CHECK(Renderer::IsBackendSupported(backend));
  Renderer renderer{ Size2u{ 8, 8 }, backend };
  const auto caps = renderer.GetCapabilities();
  CHECK(caps.backend == backend);
  CHECK(caps.hardwareAccelerated == (backend != RendererBackend::Software));
  CHECK(!caps.presentation);
  if (backend != RendererBackend::Vulkan) {
    CHECK(caps.customShaders == caps.hardwareAccelerated);
  }
  CHECK(!caps.programmableVsync && !renderer.SetVsync(true));
  CHECK(caps.textureAddressing && caps.mipmaps);
  CHECK(!renderer.CreateRenderTexture({ caps.maxTextureDimension + 1, 1 }));
  Throws<std::logic_error>([&] { renderer.Clear(Color::White); });

  renderer.BeginFrame();
  Throws<std::logic_error>([&] { renderer.BeginFrame(); });
  Throws<std::logic_error>([&] { renderer.PopClip(); });
  Throws<std::invalid_argument>([&] { renderer.PushTransform(Transform2D::Scaling({ 0, 1 })); });
  Throws<std::invalid_argument>(
      [&] { renderer.FillCircle({ 0, 0 }, std::numeric_limits<float>::quiet_NaN(), Color::White); });
  CHECK(!renderer.ReadPixels());

  renderer.PushClip({ 2, 1, 5, 4 });
  renderer.Clear(Color::Blue);
  renderer.PushClip({ 1, 0, 4, 8 });
  renderer.PushTransform(Transform2D::Translation({ 1, 1 }));
  CHECK(renderer.WorldToScreen({ 2, 2 }) == Vector2f{ 3, 3 });
  CHECK(renderer.ScreenToWorld({ 3, 3 }) == Vector2f{ 2, 2 });
  renderer.FillRect({ 0, 0, 8, 8 }, Color{ 255, 0, 0, 128 });
  renderer.PopTransform();
  renderer.PopClip();
  renderer.PopClip();

  renderer.SetBlendMode(BlendMode::Replace);
  renderer.DrawPoint({ 0, 0 }, Color::Transparent);
  CHECK(renderer.EndFrame());
  CHECK(renderer.Statistics().draws == 3);
  CHECK(renderer.Statistics().candidatePixels == 64 + 12 + 1);

  const auto result = renderer.ReadPixels();
  CHECK(result);
  for (unsigned y = 0; y < 8; ++y) {
    for (unsigned x = 0; x < 8; ++x) {
      Color expected = Color::Blue;
      if (x == 0 && y == 0) {
        expected = Color::Transparent;
      }
      if (x >= 2 && x < 5 && y >= 1 && y < 5) {
        expected = { 128, 0, 127 };
      }
      CHECK(result->At({ x, y }) == expected);
    }
  }
}

void TestBlending(RendererBackend backend) {
  // Independent reference bytes for source and destination alpha of .6 and .4,
  // then the same colors with both alphas set to one.
  constexpr Color source{ 216, 72, 151, 153 }, backdrop{ 44, 190, 115, 102 };
  constexpr Color solidSource{ 216, 72, 151 }, solidBackdrop{ 44, 190, 115 };
  constexpr Color hidden{ 17, 81, 5, 0 };
  struct Sample {
    BlendMode mode;
    Color translucent;
    Color opaque;
  };
  constexpr std::array samples{ Sample{ BlendMode::SourceOver, { 180, 97, 143, 194 }, solidSource },
                                Sample{ BlendMode::Replace, source, solidSource },
                                Sample{ BlendMode::Add, { 147, 119, 137, 255 }, Color::White },
                                Sample{ BlendMode::Multiply, { 123, 91, 117, 194 }, { 37, 54, 68 } },
                                Sample{ BlendMode::Screen, { 182, 140, 158, 194 }, { 223, 208, 198 } },
                                Sample{ BlendMode::Overlay, { 135, 125, 139, 194 }, { 75, 162, 136 } },
                                Sample{ BlendMode::Darken, { 125, 97, 132, 194 }, { 44, 72, 115 } },
                                Sample{ BlendMode::Lighten, { 180, 134, 143, 194 }, { 216, 190, 151 } },
                                Sample{ BlendMode::Difference, { 166, 111, 107, 194 }, { 172, 118, 36 } },
                                Sample{ BlendMode::Exclusion, { 170, 123, 137, 194 }, { 185, 155, 130 } },
                                Sample{ BlendMode::DestinationOver, { 125, 134, 132, 194 }, solidBackdrop },
                                Sample{ BlendMode::DestinationOut, { 44, 190, 115, 41 }, Color::Transparent },
                                Sample{ BlendMode::DestinationIn, { 44, 190, 115, 61 }, solidBackdrop } };
  Renderer renderer{ Size2u{ samples.size(), 4 }, backend };
  const auto caps = renderer.GetCapabilities();
  Throws<std::logic_error>([&] { renderer.SetBlendMode(BlendMode::Add); });
  renderer.BeginFrame();
  renderer.SetBlendMode(BlendMode::DestinationOut);
  renderer.Clear(backdrop);
  renderer.SetBlendMode(BlendMode::Replace);
  renderer.FillRect({ 0, 1, samples.size(), 1 }, solidBackdrop);
  renderer.FillRect({ 0, 3, samples.size(), 1 }, hidden);
  for (unsigned i = 0; i < samples.size(); ++i) {
    CHECK(caps.SupportsBlendMode(samples[i].mode));
    renderer.SetBlendMode(samples[i].mode);
    const auto x = static_cast<float>(i);
    renderer.DrawPoint({ x, 0 }, source);
    renderer.DrawPoint({ x, 1 }, solidSource);
    renderer.DrawPoint({ x, 2 }, hidden);
    renderer.DrawPoint({ x, 3 }, source);
  }
  CHECK(renderer.EndFrame());
  const auto pixels = renderer.ReadPixels();
  CHECK(pixels);
  for (unsigned i = 0; i < samples.size(); ++i) {
    const auto &sample = samples[i];
    CHECK(pixels->At({ i, 0 }) == sample.translucent);
    CHECK(pixels->At({ i, 1 }) == sample.opaque);
    const bool inward = sample.mode == BlendMode::DestinationIn;
    const bool outward = sample.mode == BlendMode::DestinationOut;
    const auto transparentSource = sample.mode == BlendMode::Replace ? hidden
                                   : inward                          ? Color::Transparent
                                                                     : backdrop;
    CHECK(pixels->At({ i, 2 }) == transparentSource);
    CHECK(pixels->At({ i, 3 }) == (inward || outward ? Color::Transparent : source));
  }

  Image mask{ { 4, 1 }, Color::Transparent };
  mask.At({ 2, 0 }) = { 0, 255, 0, 128 };
  const auto texture = renderer.CreateTexture(mask);
  CHECK(texture);
  renderer.BeginFrame();
  renderer.Clear(Color::Red);
  renderer.DrawPoint({ 0, 0 }, Color{ 0, 0, 255, 128 }); // Source-over reset.
  renderer.SetBlendMode(BlendMode::DestinationIn);
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  constexpr auto invalid = static_cast<BlendMode>(-1);
  CHECK(!caps.SupportsBlendMode(invalid));
  Throws<std::invalid_argument>([&] { renderer.SetBlendMode(invalid); });
  renderer.PushClip({ 1, 0, 2, 1 });
  renderer.Draw(Sprite{ *texture });
  renderer.PopClip();
  renderer.SetAntialiasing(true);
  renderer.FillRect({ 1.5f, 1, 2, 1 }, Color::Transparent);
  renderer.SetBlendMode(BlendMode::DestinationOut);
  renderer.FillRect({ 1.5f, 2, 2, 1 }, Color::White);
  renderer.SetBlendMode(BlendMode::Replace);
  renderer.DrawPoint({ 0, 3 }, Color{ 0, 0, 255, 51 });
  renderer.DrawPoint({ 1, 3 }, Color{ 255, 0, 255, 153 });
  renderer.FillRect({ 2, 3, 2, 1 }, Color{ 255, 0, 0, 1 });
  renderer.SetBlendMode(BlendMode::Add);
  renderer.DrawPoint({ 0, 3 }, Color{ 255, 0, 0, 51 });
  renderer.DrawPoint({ 1, 3 }, Color{ 255, 0, 0, 204 });
  renderer.SetBlendMode(BlendMode::DestinationIn);
  renderer.DrawPoint({ 2, 3 }, Color{ 0, 0, 0, 127 });
  renderer.DrawPoint({ 3, 3 }, Color{ 0, 0, 0, 128 });
  CHECK(renderer.EndFrame());
  const auto masked = renderer.ReadPixels();
  CHECK(masked);
  CHECK(masked->At({ 0, 0 }) == Color{ 127, 0, 128 });
  for (unsigned y : { 1u, 2u }) {
    CHECK(masked->At({ 0, y }) == Color::Red);
    CHECK(masked->At({ 1, y }) == Color{ 255, 0, 0, 128 });
    CHECK(masked->At({ 2, y }) == Color::Transparent);
    CHECK(masked->At({ 3, y }) == Color{ 255, 0, 0, 128 });
  }
  CHECK(masked->At({ 1, 0 }) == Color::Transparent);
  CHECK(masked->At({ 2, 0 }) == Color{ 255, 0, 0, 128 });
  CHECK(masked->At({ 3, 0 }) == Color::Red);
  CHECK(masked->At({ 0, 3 }) == Color{ 128, 0, 128, 102 });
  CHECK(masked->At({ 1, 3 }) == Color{ 255, 0, 153 });
  CHECK(masked->At({ 2, 3 }) == Color::Transparent);
  CHECK(masked->At({ 3, 3 }) == Color{ 255, 0, 0, 1 });
}

void TestTextures(RendererBackend backend) {
  Renderer original{ Size2u{ 4, 4 }, backend };
  Renderer other{ Size2u{ 2, 2 } };
  auto target = original.CreateRenderTexture({ 2, 1 });
  auto otherTarget = other.CreateRenderTexture({ 1, 1 });
  CHECK(target && otherTarget);

  Renderer renderer = std::move(original);
  Throws<std::invalid_argument>([&] { renderer.BeginFrame(*otherTarget); });
  renderer.BeginFrame(*target);
  CHECK(renderer.Size() == Size2u{ 2, 1 });
  renderer.Clear(Color::Green);
  Throws<std::invalid_argument>([&] { renderer.Draw(Sprite{ target->AsTexture() }); });
  CHECK(renderer.EndFrame());

  Image red{ { 1, 1 }, Color::Red };
  auto texture = renderer.CreateTexture(red);
  CHECK(texture);
  red.At({ 0, 0 }) = Color::Black;
  CHECK(renderer.ReadPixels(*texture)->At({ 0, 0 }) == Color::Red);
  CHECK(!other.ReadPixels(*texture));
  CHECK(!renderer.UpdateTexture(*texture, red, { 1, 0 }));
  CHECK(renderer.UpdateTexture(target->AsTexture(), red, { 1, 0 }));

  renderer.BeginFrame();
  CHECK(!renderer.UpdateTexture(*texture, red));
  renderer.Draw(Sprite{ .texture = target->AsTexture(), .scale = { 2, 2 } });
  renderer.Draw(Sprite{ .texture = target->AsTexture(),
                        .source = Rectu{ 0, 0, 1, 1 },
                        .position = { 4, 2 },
                        .scale = { -4, 2 },
                        .filter = TextureFilter::Linear });
  CHECK(renderer.EndFrame());
  const auto result = renderer.ReadPixels();
  CHECK(result);
  for (unsigned y = 0; y < 4; ++y) {
    for (unsigned x = 0; x < 4; ++x) {
      CHECK(result->At({ x, y }) == ((y < 2 && x >= 2) ? Color::Black : Color::Green));
    }
  }
}

void TestAddressing(RendererBackend backend) {
  Renderer renderer{ Size2u{ 8, 6 }, backend };
  Image atlas{ { 4, 3 }, Color::Green };
  atlas.At({ 1, 1 }) = Color::Red;
  atlas.At({ 2, 1 }) = Color::Blue;
  auto texture = renderer.CreateTexture(atlas);
  CHECK(texture);
  Sprite sprite{ .texture = *texture,
                 .source = Rectu{ 1, 1, 2, 1 },
                 .scale = { 4, 1 },
                 .addressY = TextureAddress::Repeat,
                 .sampleRect = Rectf{ -3, -2, 8, 1 } };
  renderer.BeginFrame();
  renderer.SetBlendMode(BlendMode::Replace);
  for (auto mode : { TextureAddress::Clamp, TextureAddress::Repeat, TextureAddress::MirroredRepeat }) {
    sprite.addressX = mode;
    renderer.Draw(sprite);
    sprite.position.y++;
  }
  // Sample exactly on the seam between the last and first texels.
  sprite.filter = TextureFilter::Linear;
  sprite.sampleRect = Rectf{ -0.5f, 0, 8, 1 };
  sprite.addressX = TextureAddress::Repeat;
  renderer.Draw(sprite);
  sprite.position.y++;
  sprite.addressX = TextureAddress::MirroredRepeat;
  renderer.Draw(sprite);
  sprite.position.y++;
  sprite.addressX = TextureAddress::Clamp;
  sprite.addressY = TextureAddress::MirroredRepeat;
  sprite.sampleRect = Rectf{ -4194304, -1.5f, 8388608, 2 };
  renderer.Draw(sprite);

  for (auto rect : { Rectf{ 0, 0, 0, 1 }, Rectf{ 0, 0, 1, -1 }, Rectf{ 0, 4194304, 1, 1 },
                     Rectf{ 4194304, 0, 1.e-10f, 1 }, Rectf{ 1.e-10f, 0, 4194304, 1 },
                     Rectf{ -4194305, 0, 1, 1 }, Rectf{ 0, 0, std::numeric_limits<float>::infinity(), 1 },
                     Rectf{ 0, std::numeric_limits<float>::quiet_NaN(), 1, 1 } }) {
    sprite.sampleRect = rect;
    Throws<std::invalid_argument>([&] { renderer.Draw(sprite); });
  }
  sprite.sampleRect.reset();
  // Deliberately pass unknown enum values to exercise public input validation.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  sprite.addressY = static_cast<TextureAddress>(99);
  Throws<std::invalid_argument>([&] { renderer.Draw(sprite); });
  sprite.addressY = TextureAddress::Clamp;
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  sprite.filter = static_cast<TextureFilter>(99);
  Throws<std::invalid_argument>([&] { renderer.Draw(sprite); });
  CHECK(renderer.Statistics().draws == 6);
  CHECK(renderer.EndFrame());
  const auto image = renderer.ReadPixels();
  CHECK(image);
  for (unsigned x = 0; x < 8; ++x) {
    CHECK(image->At({ x, 0 }) == (x < 4 ? Color::Red : Color::Blue));
    CHECK(image->At({ x, 1 }) == (x % 2 == 0 ? Color::Blue : Color::Red));
    CHECK(image->At({ x, 2 }) == (x % 4 >= 2 ? Color::Red : Color::Blue));
    CHECK(image->At({ x, 3 }) == Color{ 128, 0, 128 });
    if (x % 2 == 0) {
      CHECK(image->At({ x, 4 }) == (x % 4 == 0 ? Color::Red : Color::Blue));
    }
    CHECK(image->At({ x, 5 }) == (x < 4 ? Color::Red : Color::Blue));
  }

  // The rounded step 10/3 times 1.5 minus 6 lies just below -1 when
  // evaluated with one rounding. Separate operations would choose column 2.
  renderer.BeginFrame();
  renderer.Draw(Sprite{ .texture = *texture,
                        .source = Rectu{ 0, 0, 3, 3 },
                        .addressX = TextureAddress::Repeat,
                        .addressY = TextureAddress::MirroredRepeat,
                        .sampleRect = Rectf{ -6, -2, 10, 3 } });
  CHECK(renderer.EndFrame());
  const auto seam = renderer.ReadPixels();
  CHECK(seam && seam->At({ 1, 0 }) == Color::Red);
  CHECK(seam->At({ 1, 1 }) == Color::Green);
}

void TestMipmaps(RendererBackend backend) {
  Renderer renderer{ Size2u{ 5, 4 }, backend };
  Renderer foreign{ Size2u{ 1, 1 } };
  Image row{ { 5, 1 }, Color{ 0, 255, 0, 0 } };
  row.At({ 0, 0 }) = Color::Red;
  row.At({ 2, 0 }) = Color::Blue;
  auto texture = renderer.CreateTexture(row);
  CHECK(texture && texture->MipLevelCount() == 1);
  Sprite sprite{ .texture = *texture, .filter = TextureFilter::Trilinear };
  CHECK(foreign.GenerateMipmaps(*texture).error().Code() == ErrorCode::InvalidArgument);
  renderer.BeginFrame();
  CHECK(renderer.GenerateMipmaps(*texture).error().Code() == ErrorCode::InvalidState);
  Throws<std::invalid_argument>([&] { renderer.Draw(sprite); });
  CHECK(renderer.EndFrame());
  CHECK(renderer.GenerateMipmaps(*texture));
  CHECK(renderer.GenerateMipmaps(*texture));
  CHECK(sprite.texture.MipLevelCount() == 3);
  CHECK(!renderer.UpdateTexture(*texture, row, { 1, 0 }));
  CHECK(texture->MipLevelCount() == 3);
  auto target = renderer.CreateRenderTexture({ 1, 3 });
  CHECK(target);
  renderer.BeginFrame(*target);
  renderer.Clear(Color::White);
  renderer.FillRect({ 0, 2, 1, 1 }, Color::Blue);
  CHECK(renderer.EndFrame());
  const auto view = target->AsTexture();
  CHECK(renderer.GenerateMipmaps(view) && view.MipLevelCount() == 2);

  renderer.BeginFrame();
  renderer.SetBlendMode(BlendMode::Replace);
  sprite.source = Rectu{ 0, 0, 2, 1 };
  Throws<std::invalid_argument>([&] { renderer.Draw(sprite); });
  for (auto insets : { SliceInsets{}, SliceInsets{ .left = 1 } }) {
    Throws<std::invalid_argument>([&] {
      renderer.DrawNineSlice(*texture, { 0, 0, 5, 1 }, insets, { 0, 0, 5, 1 }, Color::White,
                             TextureFilter::Trilinear);
    });
  }
  CHECK(renderer.Statistics().draws == 0);
  sprite.source.reset();
  // A footprint of two selects the 2x1 level. Map the first output sample to
  // its left texel center. The middle input pixel contributes to both boxes.
  sprite.sampleRect = Rectf{ .25f, 0, 10, 1 };
  renderer.Draw(sprite);
  sprite.position.y = 1;
  sprite.sampleRect = Rectf{ 0, 0, 25, 1 };
  renderer.Draw(sprite);
  sprite.position.y = 2;
  sprite.sampleRect = Rectf{ 0, 0, 5, 1 };
  renderer.PushTransform(Transform2D::Scaling({ .2f, 1 }));
  renderer.Draw(sprite);
  renderer.PopTransform();
  renderer.Draw(Sprite{
      .texture = view, .position = { 0, 3 }, .scale = { 1, 1.f / 3 }, .filter = TextureFilter::Trilinear });
  CHECK(renderer.EndFrame());
  auto image = renderer.ReadPixels();
  CHECK(image);
  CHECK(image->At({ 0, 0 }) == Color{ 170, 0, 85, 153 });
  CHECK(image->At({ 4, 0 }) == Color{ 0, 0, 255, 51 });
  CHECK(image->At({ 0, 1 }) == Color{ 128, 0, 128, 102 });
  CHECK(image->At({ 0, 2 }) == image->At({ 0, 1 }));
  CHECK(image->At({ 0, 3 }) == Color{ 170, 170, 255 });

  CHECK(renderer.UpdateTexture(*texture, Image{ { 5, 1 }, Color::Black }));
  CHECK(sprite.texture.MipLevelCount() == 1);
  renderer.BeginFrame(*target);
  CHECK(view.MipLevelCount() == 1);
  Throws<std::invalid_argument>([&] { renderer.Draw(sprite); });
  Throws<std::invalid_argument>([&] { renderer.Draw(Sprite{ view }); });
  CHECK(renderer.EndFrame());
  CHECK(renderer.GenerateMipmaps(sprite.texture));
  CHECK(texture->MipLevelCount() == 3);

  // Blend a fully opaque texel with its half-transparent mip at LOD 0.5.
  Image pair{ { 2, 1 }, Color{ 0, 255, 0, 0 } };
  pair.At({ 0, 0 }) = Color::Red;
  auto gradient = renderer.CreateTexture(pair);
  auto single = renderer.CreateTexture(Image{ { 1, 1 }, Color::Blue });
  CHECK(single && gradient && renderer.GenerateMipmaps(*gradient));
  CHECK(renderer.GenerateMipmaps(*single) && single->MipLevelCount() == 1);
  renderer.BeginFrame();
  renderer.SetBlendMode(BlendMode::Replace);
  const float step = std::sqrt(2.f);
  renderer.Draw(Sprite{ .texture = *gradient,
                        .filter = TextureFilter::Trilinear,
                        .sampleRect = Rectf{ .5f - step / 2, 0, 2 * step, 1 } });
  // Transparent green must contribute neither green nor a dark fringe.
  renderer.Draw(Sprite{ .texture = *gradient,
                        .position = { 0, 1 },
                        .filter = TextureFilter::Trilinear,
                        .sampleRect = Rectf{ 1.5f - step / 2, 0, 2 * step, 1 } });
  renderer.Draw(Sprite{ .texture = *single, .position = { 2, 0 }, .filter = TextureFilter::Trilinear });
  renderer.Draw(sprite);
  CHECK(renderer.EndFrame());
  image = renderer.ReadPixels();
  CHECK(image);
  const auto mixed = image->At({ 0, 0 });
  CHECK(mixed.r == 255 && !mixed.g && !mixed.b && std::abs(mixed.a - 192) <= 1);
  const auto edge = image->At({ 0, 1 });
  CHECK(edge.r == 255 && !edge.g && !edge.b && std::abs(edge.a - 64) <= 1);
  CHECK(image->At({ 2, 0 }) == Color::Blue);
  CHECK(image->At({ 0, 2 }) == Color::Black);

  // Release all client handles to both sampled levels before GPU submission.
  {
    auto temporary = renderer.CreateTexture(Image{ { 8, 8 }, Color::Green });
    CHECK(temporary && renderer.GenerateMipmaps(*temporary));
    Texture moved = std::move(*temporary);
    CHECK(temporary->MipLevelCount() == 0 && moved.MipLevelCount() == 4);
    CHECK(renderer.GenerateMipmaps(*temporary).error().Code() == ErrorCode::InvalidArgument);
    renderer.BeginFrame();
    renderer.Draw(Sprite{ .texture = moved, .scale = { .375f, .375f }, .filter = TextureFilter::Trilinear });
  }
  CHECK(renderer.EndFrame());
  image = renderer.ReadPixels();
  CHECK(image && image->At({ 1, 1 }) == Color::Green);
}

void TestCamera(RendererBackend backend) {
  const Rectu viewport{ 2, 4, 8, 6 };
  Camera2D camera{ .center = { 3, 4 }, .zoom = 2 };
  CHECK(camera.WorldToScreen({ 3, 4 }, viewport) == Vector2f{ 6, 7 });
  CHECK(camera.ScreenToWorld({ 8, 9 }, viewport) == Vector2f{ 4, 5 });
  camera.rotation = std::numbers::pi_v<float> * .5f;
  CHECK(Distance(camera.WorldToScreen({ 4, 4 }, viewport), Vector2f{ 6, 5 }) < .001f);
  CHECK(Distance(camera.ScreenToWorld({ 6, 5 }, viewport), Vector2f{ 4, 4 }) < .001f);
  Throws<std::invalid_argument>([&] { (void)Camera2D{ .zoom = 0 }.View(viewport); });

  Renderer renderer{ Size2u{ 12, 12 }, backend };
  renderer.BeginFrame();
  renderer.Clear(Color::White);
  Throws<std::invalid_argument>([&] { renderer.SetCamera(camera, Rectu{ 11, 11, 2, 2 }); });
  renderer.SetCamera(camera, viewport);
  renderer.FillRect({ -10, -10, 20, 20 }, Color::Blue);
  renderer.PushTransform(Transform2D::Translation({ 4, 4 }));
  CHECK(Distance(renderer.WorldToScreen({ 0, 0 }), Vector2f{ 6, 5 }) < .001f);
  Throws<std::logic_error>([&] { renderer.ResetCamera(); });
  renderer.PopTransform();
  renderer.ResetCamera();
  renderer.DrawPoint({ 0, 0 }, Color::Red);
  CHECK(renderer.EndFrame());

  auto pixels = renderer.ReadPixels();
  CHECK(pixels);
  CHECK(pixels->At({ 0, 0 }) == Color::Red);
  CHECK(pixels->At({ 1, 4 }) == Color::White);
  CHECK(pixels->At({ 2, 4 }) == Color::Blue);
  CHECK(pixels->At({ 9, 9 }) == Color::Blue);
  CHECK(pixels->At({ 10, 9 }) == Color::White);
  renderer.BeginFrame();
  renderer.Clear(Color::White);
  CHECK(renderer.SetPixelPerfect({ 5, 3 }) == Rectu{ 1, 3, 10, 6 });
  Throws<std::invalid_argument>([&] { renderer.SetPixelPerfect({ 13, 1 }); });
  Throws<std::invalid_argument>([&] { renderer.SetPixelPerfect({ 1, 0 }); });
  CHECK(renderer.ScreenToWorld({ 1, 3 }) == Vector2f{});
  CHECK(renderer.WorldToScreen({ 2, 1 }) == Vector2f{ 5, 5 });
  renderer.DrawPoint({ -1, 0 }, Color::Red);
  renderer.DrawPoint({ 0, 0 }, Color::Blue);
  CHECK(renderer.EndFrame());
  pixels = renderer.ReadPixels();
  CHECK(pixels->At({ 0, 3 }) == Color::White);
  CHECK(pixels->At({ 1, 3 }) == Color::Blue);
  CHECK(pixels->At({ 2, 4 }) == Color::Blue);
  CHECK(pixels->At({ 3, 4 }) == Color::White);
}

void TestDrawing(RendererBackend backend) {
  using namespace std::chrono_literals;
  Rectu first{ 0, 0, 1, 1 }, second{ 1, 0, 1, 1 };
  SpriteAnimation animation{ { { first, 10ms }, { second, 15ms } } };
  CHECK(animation.Duration() == 25ms);
  CHECK(animation.RegionAt(9ms) == first);
  CHECK(animation.RegionAt(10ms) == second);
  CHECK(animation.RegionAt(25ms) == first);
  CHECK(animation.RegionAt(25ms, false) == second);
  CHECK(animation.RegionAt(-1ms) == second);
  Throws<std::invalid_argument>([&] { SpriteAnimation invalid{ { { first, 0ms } } }; });

  Path path{ { 2, 2 } };
  path.Arc({ 2, 2 }, 1, 0, std::numbers::pi_v<float>, 8).CubicTo({ 1, 1 }, { 2, 2 }, { 3, 3 }, 4);
  CHECK(path.Points().size() == 14);
  CHECK(path.Points().back() == Vector2f{ 3, 3 });

  Renderer renderer{ Size2u{ 8, 8 }, backend };
  Image image{ { 3, 3 }, Color::White };
  image.At({ 0, 0 }) = Color::Red;
  image.At({ 2, 2 }) = Color::Blue;
  image.At({ 1, 1 }) = Color::Black;
  auto texture = renderer.CreateTexture(image);
  CHECK(texture);
  renderer.BeginFrame();
  const std::array vertices{ Vector2f{ 0, 0 }, Vector2f{ 8, 0 }, Vector2f{ 8, 8 }, Vector2f{ 0, 8 } };
  Throws<std::invalid_argument>(
      [&] { renderer.FillTriangles(vertices, std::array{ 1u, 2u, 8u }, Color::White); });
  renderer.FillTriangles(vertices, std::array{ 0u, 1u, 2u, 2u, 3u, 0u }, Color::Green);
  renderer.DrawNineSlice(*texture, { 0, 0, 3, 3 }, { 1, 1, 1, 1 }, { 1, 1, 6, 6 });
  CHECK(renderer.EndFrame());
  auto result = renderer.ReadPixels();
  CHECK(result);
  CHECK(result->At({ 0, 0 }) == Color::Green);
  CHECK(result->At({ 1, 1 }) == Color::Red);
  CHECK(result->At({ 6, 6 }) == Color::Blue);
  CHECK(result->At({ 3, 6 }) == Color::White);
  CHECK(result->At({ 4, 4 }) == Color::Black);
}

void TestDistantGeometry(RendererBackend backend) {
  Renderer renderer{ Size2u{ 16, 16 }, backend };
  constexpr float farEdge = -1.e9f;
  renderer.BeginFrame();
  renderer.Clear(Color::Transparent);

  // The right edge is closer to the origin than one float ULP at the left.
  renderer.DrawLine({ farEdge, 1 }, { 4, 1 }, 2, Color::Red);
  renderer.DrawLine({ 4, 3 }, { farEdge, 3 }, 2, Color::Red);
  renderer.FillPolygon(
      std::array{ Vector2f{ farEdge, 4 }, Vector2f{ 6, 4 }, Vector2f{ 6, 6 }, Vector2f{ farEdge, 6 } },
      Color::Green);
  std::array paths{ Path{ { farEdge, 6 } }, Path{ { 2, 6 } } };
  paths[0].LineTo({ 6, 6 }).LineTo({ 6, 8 }).LineTo({ farEdge, 8 });
  paths[1].LineTo({ 3, 6 }).LineTo({ 3, 8 }).LineTo({ 2, 8 });
  renderer.FillPath(paths, Color::Blue);

  // Reversing the diagonal edge must not change its half-open fill rule.
  std::array triangle{ Vector2f{ farEdge, farEdge }, Vector2f{ 16, 16 }, Vector2f{ farEdge, 16 } };
  renderer.PushClip({ 0, 8, 16, 4 });
  renderer.FillPolygon(triangle, Color::White);
  renderer.PopClip();
  std::ranges::reverse(triangle);
  renderer.PushClip({ 0, 12, 16, 4 });
  renderer.PushClipPath(triangle);
  renderer.FillRect({ 0, 0, 16, 16 }, Color::White);
  renderer.PopClip();
  renderer.PopClip();
  CHECK(renderer.EndFrame());

  const auto image = renderer.ReadPixels();
  CHECK(image);
  for (unsigned x = 0; x < 16; ++x) {
    for (unsigned y = 0; y < 4; ++y) {
      CHECK(image->At({ x, y }) == (x < 5 ? Color::Red : Color::Transparent));
    }
    CHECK(image->At({ x, 5 }) == (x < 6 ? Color::Green : Color::Transparent));
    CHECK(image->At({ x, 7 }) == (x < 6 && x != 2 ? Color::Blue : Color::Transparent));
    for (unsigned y = 8; y < 16; ++y) {
      CHECK(image->At({ x, y }) == (x < y ? Color::White : Color::Transparent));
    }
  }

  renderer.BeginFrame();
  renderer.Clear(Color::Transparent);
  renderer.DrawLine({ farEdge, farEdge }, { -farEdge, -farEdge }, 1, Color::Blue);
  renderer.DrawLine({ 3, 10 }, { 3, 10 }, 2, Color::Green);
  CHECK(renderer.EndFrame());
  const auto diagonal = renderer.ReadPixels();
  CHECK(diagonal && diagonal->At({ 8, 8 }) == Color::Blue && diagonal->At({ 8, 9 }) == Color::Transparent);
  CHECK(diagonal->At({ 3, 10 }) == Color::Green && diagonal->At({ 4, 10 }) == Color::Transparent);
}

void TestPathClips(RendererBackend backend) {
  Renderer renderer{ Size2u{ 16, 16 }, backend };
  const auto limits = renderer.GetCapabilities();
  CHECK(limits.maxClipPaths == 8 && limits.maxClipVertices == 512);
  const std::array triangle{ Vector2f{ 0, 0 }, Vector2f{ 12, 0 }, Vector2f{ 0, 12 } };
  Throws<std::logic_error>([&] { renderer.PushClipPath(triangle); });
  const auto blue = renderer.CreateTexture(Image{ { 16, 16 }, Color::Blue });
  CHECK(blue);

  renderer.BeginFrame();
  Throws<std::invalid_argument>([&] { renderer.PushClipPath({}); });
  for (unsigned i = 0; i < limits.maxClipPaths; ++i) {
    renderer.PushClipPath(triangle);
  }
  Throws<std::invalid_argument>([&] { renderer.PushClipPath(triangle); });
  renderer.DrawPoint({ 1, 1 }, Color::White);
  for (unsigned i = 0; i < limits.maxClipPaths; ++i) {
    renderer.PopClip();
  }
  std::array<Vector2f, 512> many{};
  std::ranges::copy(triangle, many.begin());
  renderer.PushClipPath(many);
  Throws<std::invalid_argument>([&] { renderer.PushClipPath(triangle); });
  renderer.DrawPoint({ 1, 1 }, Color::Green);
  renderer.PopClip();
  CHECK(renderer.EndFrame());
  CHECK(renderer.ReadPixels()->At({ 1, 1 }) == Color::Green);

  renderer.BeginFrame();
  renderer.PushTransform(Transform2D::Translation({ 2, 2 }));
  Path corner{ { 0, 0 } };
  corner.LineTo({ 12, 0 }).LineTo({ 12, 4 }).LineTo({ 4, 4 }).LineTo({ 4, 12 }).LineTo({ 0, 12 });
  renderer.PushClipPath(corner.Points());
  renderer.PopTransform();
  renderer.Clear(Color::Transparent);
  renderer.Draw(Sprite{ *blue });
  renderer.PushClip({ 4, 0, 12, 16 });
  renderer.PushClipPath(triangle);
  Throws<std::logic_error>([&] { renderer.ResetCamera(); });
  renderer.SetAntialiasing(true);
  renderer.FillRect({ 0, 0, 16, 16 }, Color::Red);
  renderer.PopClip();
  renderer.DrawPoint({ 10, 4 }, Color::Green);
  renderer.PopClip();
  renderer.DrawPoint({ 3, 10 }, Color::Green);
  renderer.DrawPoint({ 8, 8 }, Color::Green);
  CHECK(renderer.EndFrame());
  auto image = renderer.ReadPixels();
  CHECK(image && image->At({ 1, 1 }) == Color::Transparent);
  CHECK(image->At({ 8, 8 }) == Color::Transparent);
  CHECK(image->At({ 3, 3 }) == Color::Blue && image->At({ 4, 3 }) == Color::Red);
  CHECK(image->At({ 10, 4 }) == Color::Green && image->At({ 3, 10 }) == Color::Green);
  CHECK(image->At({ 7, 4 }) == Color{ 64, 0, 191 });

  // BeginFrame drops unpopped clips.
  renderer.BeginFrame();
  renderer.DrawPoint({ 8, 8 }, Color::Red);
  CHECK(renderer.EndFrame());
  CHECK(renderer.ReadPixels()->At({ 8, 8 }) == Color::Red);
}

void TestStrokes(RendererBackend backend) {
  Renderer renderer{ Size2u{ 64, 60 }, backend };
  const std::array line{ Vector2f{ 6, 5 }, Vector2f{ 14, 5 } };
  Throws<std::logic_error>([&] { renderer.Stroke(line, {}, Color::White); });
  renderer.BeginFrame();

  const auto reject = [&](std::span<const Vector2f> points, const StrokeStyle &style) {
    Throws<std::invalid_argument>([&] { renderer.Stroke(points, style, Color::White); });
  };
  const auto nan = std::numeric_limits<float>::quiet_NaN();
  reject(line, { .width = 0 });
  reject(line, { .miterLimit = .5f });
  reject(line, { .cap = static_cast<StrokeCap>(42) });
  reject(line, { .join = static_cast<StrokeJoin>(42) });
  reject(line, { .dashes = std::array{ 1.f, nan } });
  std::array<float, 258> tooManyDashes{};
  tooManyDashes.fill(1);
  reject(line, { .dashes = tooManyDashes });
  reject(line, { .dashes = std::array{ 1.f, 2.f, 3.f } });
  reject(line, { .dashes = std::array{ 1.f, 0.f } });
  reject(line, { .dashes = std::array{ .0001f, .0001f } });
  reject(line, { .dashes = std::array{ 2.f, 1.f }, .dashOffset = nan });
  reject(line, { .closed = true });
  reject(std::array{ line[0], line[0] }, {});
  reject(std::array{ line[0], line[1], Vector2f{ nan, 2 } }, {});
  std::array<Vector2f, 4097> oversized{};
  for (std::size_t i = 0; i < oversized.size(); ++i) {
    oversized[i] = line[i % 2];
  }
  reject(oversized, {});
  renderer.Stroke(line, { .dashes = std::array{ 1.f, 12.f }, .dashOffset = 2 }, Color::Red);
  CHECK(renderer.Statistics().draws == 0);

  renderer.Clear(Color::Transparent);
  const auto cap = [&](float x, StrokeCap shape) {
    renderer.PushTransform(Transform2D::Translation({ x, 0 }));
    renderer.Stroke(line, { .width = 8, .cap = shape }, Color::Red);
    renderer.PopTransform();
  };
  cap(0, StrokeCap::Butt);
  cap(20, StrokeCap::Square);
  cap(40, StrokeCap::Round);

  const auto corner = [&](float x, StrokeJoin join, float limit = 4) {
    const std::array points{ Vector2f{ x + 2, 18 }, Vector2f{ x + 10, 18 }, Vector2f{ x + 10, 26 } };
    renderer.Stroke(points, { .width = 8, .join = join, .miterLimit = limit }, Color::Green);
  };
  corner(0, StrokeJoin::Miter);
  corner(16, StrokeJoin::Bevel);
  corner(32, StrokeJoin::Round);
  corner(48, StrokeJoin::Miter, 1);

  // Continue the dash phase through a repeated vertex. Both offsets are equivalent.
  const std::array dash{ 5.f, 3.f };
  for (const float y : { 31.f, 35.f }) {
    const Vector2f middle{ 12, y };
    renderer.Stroke(std::array{ Vector2f{ 4, y }, middle, middle, Vector2f{ 24, y } },
                    { .width = 2, .dashes = dash, .dashOffset = y == 31 ? 2.f : -6.f }, Color::Blue);
  }

  // A dash straddles the closing vertex. The outer corner needs a join there.
  Path box{ { 6, 44 } };
  box.LineTo({ 18, 44 }).LineTo({ 18, 56 }).LineTo({ 6, 56 });
  renderer.Stroke(box.Points(),
                  { .width = 6, .dashes = std::array{ 12.f, 4.f }, .dashOffset = 6, .closed = true },
                  Color::White);
  const Color translucent{ 255, 0, 0, 128 };
  renderer.Stroke(
      std::array{ Vector2f{ 26, 40 }, Vector2f{ 39, 54 }, Vector2f{ 26, 54 }, Vector2f{ 39, 40 } },
      { .width = 4, .join = StrokeJoin::Round }, translucent);

  // The expanded geometry exceeds Metal's inline buffer size. Check its far end.
  renderer.PushTransform(Transform2D::Scaling({ 1.f / 32, 1 }));
  renderer.Stroke(std::array{ Vector2f{ 0, .5f }, Vector2f{ 2048, .5f } },
                  { .dashes = std::array{ 2.f, 4.f }, .dashOffset = 1 }, Color::White);
  renderer.PopTransform();
  CHECK(renderer.EndFrame());
  const auto image = renderer.ReadPixels();
  CHECK(image);
  CHECK(image->At({ 5, 5 }) == Color::Transparent && image->At({ 6, 5 }) == Color::Red);
  CHECK(image->At({ 22, 1 }) == Color::Red && image->At({ 37, 1 }) == Color::Red);
  CHECK(image->At({ 42, 1 }) == Color::Transparent && image->At({ 42, 4 }) == Color::Red);
  CHECK(image->At({ 13, 14 }) == Color::Green);
  CHECK(image->At({ 27, 16 }) == Color::Green && image->At({ 28, 15 }) == Color::Transparent);
  CHECK(image->At({ 44, 15 }) == Color::Green && image->At({ 45, 14 }) == Color::Transparent);
  CHECK(image->At({ 59, 16 }) == Color::Green && image->At({ 60, 15 }) == Color::Transparent);
  for (unsigned x = 4; x < 24; ++x) {
    const auto expected = (x - 4 + 2) % 8 < 5 ? Color::Blue : Color::Transparent;
    CHECK(image->At({ x, 31 }) == expected && image->At({ x, 35 }) == expected);
  }
  CHECK(image->At({ 3, 41 }) == Color::White && image->At({ 13, 44 }) == Color::Transparent);
  CHECK(image->At({ 32, 47 }) == translucent && image->At({ 38, 53 }) == translucent);
  CHECK(image->At({ 61, 0 }) == Color::White && image->At({ 62, 0 }) == Color::Transparent);

  renderer.BeginFrame();
  renderer.Clear(Color::Transparent);
  // A round join may not reach back through the adjacent butt cap.
  renderer.Stroke(std::array{ Vector2f{ 5, 8 }, Vector2f{ 6, 8 }, Vector2f{ 6, 9 } },
                  { .width = 8, .join = StrokeJoin::Round }, Color::Red);
  // The leading gap returns to the start. The last dash ends there too, but
  // the two exposed ends are separated in path distance and must not join.
  const Vector2f a{ 20, 10 }, b{ 20, 14 };
  renderer.Stroke(std::array{ a, b, a, Vector2f{ 24, 10 }, Vector2f{ 24, 14 }, b },
                  { .width = 4, .dashes = std::array{ 16.f, 8.f }, .dashOffset = 16, .closed = true },
                  Color::Green);
  renderer.Stroke(std::array{ Vector2f{ -1.e9f, 20 }, Vector2f{ 4, 20 } }, { .width = 2 }, Color::Blue);
  CHECK(renderer.EndFrame());
  const auto ends = renderer.ReadPixels();
  CHECK(ends && ends->At({ 3, 7 }) == Color::Transparent && ends->At({ 8, 6 }) == Color::Red);
  CHECK(ends->At({ 19, 9 }) == Color::Transparent && ends->At({ 21, 9 }) == Color::Green);
  CHECK(ends->At({ 3, 20 }) == Color::Blue && ends->At({ 4, 20 }) == Color::Transparent);
}

Image DrawScene(RendererBackend backend) {
  Renderer renderer{ Size2u{ 48, 48 }, backend };
  Image tile{ { 5, 7 }, Color{ 233, 133, 16, 161 } };
  for (unsigned i = 0; i < tile.Pixels().size(); i += 3) {
    tile.Pixels()[i] = Color::Blue;
  }
  const auto texture = renderer.CreateTexture(tile);
  CHECK(texture && renderer.GenerateMipmaps(*texture));
  renderer.BeginFrame();
  renderer.Clear(Color::Transparent);
  renderer.Draw(Sprite{ .texture = *texture,
                        .position = { 16, 0 },
                        .scale = { 2, 1.5f },
                        .filter = TextureFilter::Trilinear,
                        .addressX = TextureAddress::MirroredRepeat,
                        .addressY = TextureAddress::Repeat,
                        .sampleRect = Rectf{ -1.75f, -8, 12, 17 } });
  renderer.FillRect({ 0, 0, 10, 10 }, LinearGradient{ { 0, 0 }, { 10, 0 }, Color::Black, Color::White }, 2);
  renderer.FillEllipse({ 20, 20 }, { 8, 6 }, RadialGradient{ { 20, 20 }, 8, Color::White, Color::Blue });
  renderer.FillPolygon(std::array{ Vector2f{ 32, 32 }, Vector2f{ 40, 32 }, Vector2f{ 36, 34 },
                                   Vector2f{ 40, 40 }, Vector2f{ 32, 40 } },
                       Color::Red);
  renderer.FillTriangle({ 0, 30 }, { 8, 30 }, { 8, 40 }, Color::Green);
  renderer.DrawLine({ 13, 4 }, { 13, 4 }, 4, Color::White);
  renderer.SetAntialiasing(true);
  renderer.DrawBezier({ 1, 45 }, { 12, 32 }, { 17, 31 }, { 29, 45 }, 2, Color::Blue, 8);
  renderer.PushClip({ 31, 0, 17, 30 });
  renderer.PushClipPath(std::array{ Vector2f{ 30, 0 }, Vector2f{ 48, 0 }, Vector2f{ 42, 27 } });
  renderer.PushTransform(Transform2D::Translation({ 30, 0 }) * Transform2D::Scaling({ 2, 2 }));
  renderer.Stroke(
      std::array{ Vector2f{ 1, 3 }, Vector2f{ 7, 3 }, Vector2f{ 7, 13 } },
      { .width = 1.5f, .cap = StrokeCap::Round, .join = StrokeJoin::Round, .dashes = std::array{ 8.f, 3.f } },
      LinearGradient{ { 1, 3 }, { 7, 3 }, Color::Black, Color::White });
  renderer.PopTransform();
  renderer.PopClip();
  renderer.PopClip();
  CHECK(renderer.EndFrame());
  auto image = renderer.ReadPixels();
  CHECK(image);
  CHECK(image->At({ 0, 0 }) == Color::Transparent);
  CHECK(image->At({ 8, 5 }).r > image->At({ 1, 5 }).r);
  CHECK(image->At({ 20, 20 }).b == 255);
  CHECK(image->At({ 33, 34 }) == Color::Red);
  CHECK(image->At({ 39, 34 }) == Color::Transparent);
  CHECK(image->At({ 13, 4 }) == Color::White);
  CHECK(image->At({ 6, 31 }) == Color::Green);
  CHECK(image->At({ 1, 45 }).b == 255);
  CHECK(image->At({ 30, 5 }) == Color::Transparent && image->At({ 33, 4 }).a == 128);
  CHECK(image->At({ 33, 6 }).r < image->At({ 43, 6 }).r);
  CHECK(image->At({ 43, 12 }) == Color::Transparent && image->At({ 43, 18 }).a == 255);
  return std::move(*image);
}

Texture TestPresentation(Window &window, RendererBackend backend) {
  Renderer renderer = backend == RendererBackend::Software ? Renderer{ window } : Renderer{ window, backend };
  const auto caps = renderer.GetCapabilities();
  CHECK(caps.presentation);
  const auto info = renderer.Diagnostics();
  CHECK(info.requested == backend && info.backend == caps.backend && info.windowAttached);
  if (backend == RendererBackend::Auto) {
    // Offscreen availability does not guarantee presentation on this particular surface.
    CHECK(caps.backend == preferredBackend || caps.backend == RendererBackend::Software);
  } else {
    CHECK(caps.backend == backend);
  }
  const bool adjustable = caps.programmableVsync;
  CHECK(renderer.SetVsync(false).has_value() == adjustable);
  for (unsigned frame = 0; frame < 10; ++frame) {
    if (frame == 3 && adjustable) {
      CHECK(renderer.SetVsync(true));
    }
    if (frame == 6) {
      CHECK(window.SetSize({ 96, 80 }));
    }
    (void)PollEvent();
    renderer.BeginFrame();
    renderer.Clear(Color::Black);
    renderer.FillRect({ 0, 0, 10, 10 }, Color::White);
    if (auto result = renderer.EndFrame(); !result) {
      std::cerr << result.error().Message() << '\n';
      CHECK(false);
    }
  }
  const auto pixels = renderer.ReadPixels();
  CHECK(pixels && pixels->At({ 0, 0 }) == Color::White && pixels->At({ 11, 11 }) == Color::Black);
  CHECK(pixels->Size() == window.FramebufferSize());
  return renderer.CreateTexture(Image{ { 1, 1 }, Color::Red }).value();
}
} // namespace

int main(int argc, char **argv) {
  bool windowed = false;
  auto backend = RendererBackend::Software;
  for (int i = 1; i < argc; ++i) {
    const std::string_view argument = argv[i];
    if (auto selected = examples::Backend(argument)) {
      backend = *selected;
    } else if (argument == "--window") {
      windowed = true;
    } else {
      return 2;
    }
  }
  if (windowed) {
    Window window{ "Dune presentation test", 64, 64 };
    // An outstanding texture may retain its device. It must not keep the
    // old swapchain attached to the window after its renderer is destroyed.
    auto previous = TestPresentation(window, backend);
    auto created = Renderer::TryCreate(window, backend);
    CHECK(created && created->Diagnostics().windowAttached);
    Renderer replacement = std::move(*created);
    CHECK(!replacement.ReadPixels(previous));
    replacement.BeginFrame();
    replacement.Clear(Color::Blue);
    CHECK(replacement.EndFrame());
    const auto pixels = replacement.ReadPixels();
    CHECK(pixels && pixels->Size() == window.FramebufferSize() && pixels->At({ 0, 0 }) == Color::Blue);
    return 0;
  }

  if (backend == RendererBackend::Auto) {
    TestBackendDiscovery();
    return 0;
  }
  TestBackendRequests();
  TestImages();
  TestText();
#if defined(__APPLE__) || defined(_WIN32) || defined(DUNE_TEST_PANGO)
  TestGlyphs(backend);
#endif
  TestImageProcessing();
  TestContoursAndSampling(backend);
  TestFormats(backend);
  TestEffects(backend);
  TestFrame(backend);
  TestBlending(backend);
  TestTextures(backend);
  TestAddressing(backend);
  TestMipmaps(backend);
  TestDrawing(backend);
  TestDistantGeometry(backend);
  TestStrokes(backend);
  TestPathClips(backend);
  TestCamera(backend);
  const auto scene = DrawScene(backend);
  if (backend != RendererBackend::Software) {
    const auto reference = DrawScene(RendererBackend::Software);
    for (std::size_t i = 0; i < reference.Pixels().size(); ++i) {
      auto a = scene.Pixels()[i], b = reference.Pixels()[i];
      CHECK(std::abs(a.r - b.r) <= 1 && std::abs(a.g - b.g) <= 1 && std::abs(a.b - b.b) <= 1 &&
            std::abs(a.a - b.a) <= 1);
    }
  }
}

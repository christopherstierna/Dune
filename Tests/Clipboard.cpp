#include "../Source/Window/ClipboardHtml.hpp"
#include "../Source/Window/LinuxClipboard.hpp"
#include "Check.hpp"

#include <limits>

int main() {
  using namespace dune;
  using namespace dune::detail::clipboard;
  // Validate requests before contacting a desktop, even for headless callers.
  CHECK(!ClipboardFormats() && ClipboardFormats().error().Code() == ErrorCode::InvalidState);
  CHECK(ReadClipboard({ Kind::Image }).error().Code() == ErrorCode::InvalidState);
  CHECK(ReadClipboard({ Kind::Custom, "dune-test" }).error().Code() == ErrorCode::InvalidState);
  CHECK(ReadClipboard({ Kind::Custom, "DUNE" }).error().Code() == ErrorCode::InvalidArgument);
  CHECK(ReadClipboard({ Kind::Custom, "a/b" }).error().Code() == ErrorCode::InvalidArgument);
  CHECK(ReadClipboard({ Kind::Custom, std::string(65, 'a') }).error().Code() == ErrorCode::InvalidArgument);
  CHECK(ReadClipboard({ Kind::Custom, {} }).error().Code() == ErrorCode::InvalidArgument);
  CHECK(ReadClipboard({ Kind::Files, "extra" }).error().Code() == ErrorCode::InvalidArgument);
  CHECK(WriteClipboard({ Kind::Files }, Files{ "relative" }).error().Code() == ErrorCode::InvalidArgument);
  CHECK(WriteClipboard({ Kind::Files }, Files(1025)).error().Code() == ErrorCode::InvalidArgument);
  CHECK(WriteClipboard({ Kind::Html }, std::string("x\0", 2)).error().Code() == ErrorCode::InvalidArgument);
  CHECK(WriteClipboard({ Kind::Html }, std::string("\xc0\x80")).error().Code() == ErrorCode::InvalidArgument);
  CHECK(WriteClipboard({ Kind::Rtf }, std::string("x\0", 2)).error().Code() == ErrorCode::InvalidArgument);
  CHECK(WriteClipboard({ Kind::Custom, "test" }, std::string("x\0", 2)).error().Code() ==
        ErrorCode::InvalidState);
  CHECK(
      WriteClipboard({ Kind::Custom, "test" }, std::string(detail::MaxTransferBytes + 1, 0)).error().Code() ==
      ErrorCode::LimitExceeded);
  CHECK(WriteClipboard({ Kind::Image }, std::string{}).error().Code() == ErrorCode::InvalidArgument);
  for (auto size : { Size2u{ 0, 1 }, Size2u{ 1001, 1000 }, Size2u{ 8193, 1 }, Size2u{ 1, 1 },
                     Size2u{ std::numeric_limits<unsigned>::max(), 2 } }) {
    CHECK(WriteClipboard({ Kind::Image }, ClipboardImage{ size, {} }).error().Code() ==
          ErrorCode::InvalidArgument);
  }
  CHECK(!ValidDimensions(1001, 1000));
  CHECK(ValidDimensions(1000, 1000));
  const ClipboardImage image{ { 2, 2 },
                              { Color::Red, { 14, 99, 114, 0 }, Color::Blue, { 10, 20, 30, 128 } } };
  for (bool file : { false, true }) {
    auto bytes = Bitmap(image, file);
    auto result = ParseBitmap(bytes, file);
    CHECK(result && std::get<ClipboardImage>(*result).size == image.size);
    CHECK(std::get<ClipboardImage>(*result).pixels == image.pixels);
    for (std::size_t count = 0; count < bytes.size(); ++count) {
      CHECK(!ParseBitmap(std::string_view(bytes).substr(0, count), file));
    }
    const unsigned base = file ? 14 : 0;
    for (auto field : { 0, 4, 8, 12, 16, 32, 40, 52, 116 }) {
      auto invalid = bytes;
      PutWord(invalid, base + field, 0x80000000u);
      CHECK(!ParseBitmap(invalid, file));
    }
    PutWord(bytes, base + 8, 2);
    auto bottomUp = ParseBitmap(bytes, file);
    CHECK(bottomUp && std::get<ClipboardImage>(*bottomUp).pixels[0] == Color::Blue);
  }
  auto html = HtmlDocument("<b>東京</b>");
  CHECK(html);
  auto fragment = HtmlFragment(*html);
  CHECK(fragment && std::get<std::string>(*fragment) == "<b>東京</b>");
  CHECK(!HtmlFragment("StartFragment:5\nEndFragment:3\n"));
  CHECK(!HtmlFragment("StartFragment:1\nEndFragment:312321\n"));
  CHECK(!HtmlFragment("StartFragment:9999999999999999999999999\nEndFragment:2\n"));
  CHECK(!HtmlDocument(std::string(detail::MaxTransferBytes, 'z')));
  Formats types;
  for (auto kind : { Kind::Text, Kind::Image, Kind::Files, Kind::Html, Kind::Rtf }) {
    AddMime(types, Mime({ kind }));
    AddMime(types, Mime({ kind }));
    CHECK(types.back().kind == kind);
  }
  AddMime(types, "UTF8_STRING");
  AddMime(types, "application/x-dune-");
  AddMime(types, "application/x-dune-example");
  CHECK(types.size() == 6 && types.back() == ClipboardFormat{ Kind::Custom, "example" });
#ifndef _WIN32
  const Files paths{ "/tmp/# a?%", "/tmp/東京" };
  auto uris = Encode(paths);
  CHECK(uris);
  auto decoded = Decode(Kind::Files, *uris);
  CHECK(decoded && std::get<Files>(*decoded) == paths);
  CHECK(!Decode(Kind::Files, *uris + "file://remote/invalid\n"));
  CHECK(!Decode(Kind::Files, "file:///tmp/%00"));
  CHECK(!Encode(Files{ "//remote" }));
#endif
}

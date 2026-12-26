#include "../Source/Window/MacClipboard.hpp"

#include "Check.hpp"

int main() {
  using namespace dune;
  using namespace dune::detail::clipboard;
  @autoreleasepool {
    NSPasteboard *board = [NSPasteboard pasteboardWithUniqueName];
    CHECK(board);
    [board clearContents];
    CHECK([board setString:@"こんにちは" forType:NSPasteboardTypeString]);
    auto text = Paste(board, { Kind::Text });
    CHECK(text && std::get<std::string>(*text) == "こんにちは");
    for (const auto &format : { ClipboardFormat{ Kind::Html }, ClipboardFormat{ Kind::Rtf },
                                ClipboardFormat{ Kind::Custom, "dune-test" } }) {
      const auto bytes = format.kind == Kind::Custom ? std::string("a\0b", 3)
                         : format.kind == Kind::Rtf  ? std::string("{\\rtf1 Dune}")
                                                     : std::string("<b>東京</b>");
      CHECK(Copy(board, format, bytes));
      auto formats = Offered(board);
      CHECK(formats && std::ranges::find(*formats, format) != formats->end());
      auto pasted = Paste(board, format);
      CHECK(pasted && std::get<std::string>(*pasted) == bytes);
    }
    const Files files{ "/tmp/One #1", "/tmp/二.txt" };
    CHECK(Copy(board, { Kind::Files }, files));
    auto paths = Paste(board, { Kind::Files });
    CHECK(paths && std::get<Files>(*paths) == files);
    const ClipboardImage image{ { 2, 2 },
                                { Color::Red, { 14, 99, 114, 0 }, Color::Blue, { 10, 20, 30, 128 } } };
    CHECK(Copy(board, { Kind::Image }, image));
    auto result = Paste(board, { Kind::Image });
    CHECK(result && std::get<ClipboardImage>(*result).pixels == image.pixels);
    auto png = [board dataForType:NSPasteboardTypePNG];
    CHECK(png);
    [board clearContents];
    CHECK([board setData:png forType:NSPasteboardTypePNG]);
    auto decoded = Paste(board, { Kind::Image });
    CHECK(decoded);
    const auto &native = std::get<ClipboardImage>(*decoded);
    CHECK(native.size == image.size && native.pixels[0] == Color::Red && native.pixels[2] == Color::Blue);
    CHECK(native.pixels[3].a == 128);
    [board clearContents];
    CHECK([board setData:[NSData dataWithBytes:"x" length:1] forType:NSPasteboardTypePNG]);
    CHECK(!Paste(board, { Kind::Image }));
    [board releaseGlobally];
  }
}

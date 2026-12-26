#include <exception>
#include <iostream>

#include <Dune/Window.hpp>

namespace {
void Inspect() {
  using namespace dune;
  const auto formats = ClipboardFormats();
  if (!formats) {
    std::cerr << formats.error().Message() << '\n';
    return;
  }
  std::cout << formats->size() << " recognized formats\n";
  for (const auto &format : *formats) {
    switch (format.kind) {
    case ClipboardKind::Text:
      std::cout << "Text\n";
      break;
    case ClipboardKind::Files:
      std::cout << "Files\n";
      break;
    case ClipboardKind::Html:
      std::cout << "HTML\n";
      break;
    case ClipboardKind::Rtf:
      std::cout << "RTF\n";
      break;
    case ClipboardKind::Custom:
      std::cout << "Custom " << format.name << '\n';
      break;
    case ClipboardKind::Image: {
      if (auto result = ReadClipboard(format)) {
        const auto &image = std::get<ClipboardImage>(*result);
        std::cout << "Image " << image.size.x << " by " << image.size.y << " pixels\n";
      } else {
        std::cerr << result.error().Message() << '\n';
      }
      break;
    }
    }
  }
}
} // namespace

int main() try {
  using namespace dune;
  Window window{ "C copies a sample image • V inspects and pastes • Escape closes", 600, 160 };
  std::cout << "C replaces the clipboard with a sample image. V lists formats and reads image dimensions.\n";
  while (auto event = WaitEvent()) {
    if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
      break;
    }
    if (event.IsType<EventClipboardChanged>()) {
      std::cout << "Clipboard changed\n";
    }
    if (const auto *key = event.GetIf<EventKey>(); key && key->pressed && !key->repeated) {
      if (key->key == Key::Escape) {
        break;
      }
      if (key->key == Key::C) {
        ClipboardImage sample{ { 2, 2 }, { Color::Red, Color::Green, Color::Blue, Color::Transparent } };
        if (auto copied = WriteClipboard({ ClipboardKind::Image }, sample); !copied) {
          std::cerr << copied.error().Message() << '\n';
        }
      } else if (key->key == Key::V) {
        Inspect();
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

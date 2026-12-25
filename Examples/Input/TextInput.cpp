#include <exception>
#include <iostream>
#include <string_view>

#include <Dune/Window.hpp>

namespace {
void Clipboard(const dune::EventKey &key) {
  using namespace dune;
  if (!key.pressed || key.repeated ||
      !(key.modifiers.Contains(Modifier::Control) || key.modifiers.Contains(Modifier::Super))) {
    return;
  }
  constexpr std::string_view sample = "Dune • 砂丘";
  if (key.keyCode == 'C' || key.keyCode == 'c') {
    if (auto result = SetClipboardText(sample); !result) {
      std::cerr << result.error().Message() << '\n';
    } else {
      std::cout << "Sent sample text to the clipboard.\n";
    }
  } else if (key.keyCode == 'V' || key.keyCode == 'v') {
    // Don't print potentially private or untrusted clipboard contents.
    if (auto result = ClipboardText()) {
      std::cout << result->size() << " UTF-8 bytes" << (*result == sample ? " (sample matches)" : "") << '\n';
    } else {
      std::cerr << result.error().Message() << '\n';
    }
  }
}
} // namespace

int main() try {
  dune::Window window{ "Type or drop files here", 400, 200 };
  if (!window.Capabilities().composition) {
    std::cout << "This backend only reports committed text.\n";
  }
  if (window.Capabilities().clipboard) {
    std::cout << "Use Ctrl or Command with C to replace the clipboard with sample text, V to check it.\n";
  }
  while (auto event = dune::WaitEvent()) {
    if (event.IsType<dune::EventWindowCloseRequest>() || event.IsType<dune::EventQuit>()) {
      break;
    }
    if (auto key = event.GetIf<dune::EventKey>()) {
      Clipboard(*key);
    }
    if (auto text = event.GetIf<dune::EventText>()) {
      std::cout << "Committed " << text->text << '\n';
    }
    if (auto composition = event.GetIf<dune::EventComposition>()) {
      std::cout << (composition->text.empty() ? "Composition cleared" : "Composing ") << composition->text
                << '\n';
    }
    if (auto files = event.GetIf<dune::EventFilesDropped>()) {
      for (const auto &path : files->paths) {
        std::cout << path << '\n';
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

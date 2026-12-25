#include <exception>
#include <filesystem>
#include <iostream>

#include <Dune/Window.hpp>

namespace {
void PrintPath(const std::filesystem::path &path) {
  const auto utf8 = path.u8string();
  std::cout.write(reinterpret_cast<const char *>(utf8.data()), static_cast<std::streamsize>(utf8.size()));
  std::cout << '\n';
}

void Display(const dune::FileDialogResult &result) {
  if (!result) {
    std::cerr << result.error().Message() << '\n';
  } else if (*result) {
    PrintPath(**result);
  } else {
    std::cout << "Cancelled\n";
  }
}
} // namespace

int main() try {
  using namespace dune;
  Window window{ "O Open | M Multiple | S Save | D Directory", 560, 240 };
  FileDialogOptions options;
  options.initialDirectory = std::filesystem::current_path();
  options.filters = { { "Documents", { "txt", "md" } }, { "Settings", { "json", "toml", "yaml" } } };
  while (auto event = WaitEvent()) {
    if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
      break;
    }
    const auto *key = event.GetIf<EventKey>();
    if (!key || !key->pressed || key->repeated) {
      continue;
    }
    if (key->key == Key::O) {
      options.title = "Open a document";
      Display(OpenFileDialog(window, options));
    } else if (key->key == Key::M) {
      options.title = "Open documents";
      const auto paths = OpenFilesDialog(window, options);
      if (!paths) {
        std::cerr << paths.error().Message() << '\n';
      } else if (*paths) {
        for (const auto &path : **paths) {
          PrintPath(path);
        }
      } else {
        std::cout << "Cancelled\n";
      }
    } else if (key->key == Key::S) {
      auto save = options;
      save.title = "Choose output (preview only)";
      save.suggestedName = "Résumé.txt";
      Display(SaveFileDialog(window, save));
    } else if (key->key == Key::D) {
      FileDialogOptions folder;
      folder.title = "Choose a directory";
      const auto result = SelectDirectoryDialog(window, folder);
      Display(result);
      if (result && *result) {
        options.initialDirectory = **result;
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

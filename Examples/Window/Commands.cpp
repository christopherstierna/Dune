#include <array>
#include <exception>
#include <iostream>
#include <stdexcept>

#include <Dune/Core/File.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;
constexpr CommandId Save = 1, Edit = 2, Guide = 3, Quit = 4;
const Menu documentMenu{ { Edit }, { Save } };

void Check(std::expected<void, Error> result) {
  if (!result) {
    throw std::runtime_error(result.error().Message());
  }
}

struct Document {
  std::string name;
  Window window;
  std::string text;
  bool dirty{};

  explicit Document(std::string title) : name(std::move(title)), window(name, 520, 200) {
    Update();
  }

  void InstallMenu() {
    if (window.Capabilities().menuBar) {
      Check(window.SetMenuBar(
          { { 0, "File", { { Edit }, { Save }, {}, { Quit } } }, { 0, "Help", { { Guide } } } }));
    }
  }

  void Update() {
    const std::array commands{ Command{ Save, "Save " + name, Shortcut{ Key::S, Modifier::Primary }, dirty },
                               Command{ Edit, "Edit…", Shortcut{ Key::E, Modifier::Primary } } };
    Check(window.SetCommands(commands));
    Check(window.SetTitle(name + (dirty ? " *" : "") + " — Primary+E to edit · Primary+S to save"));
  }

  void Run(CommandId id) {
    if (id == Edit) {
      auto value = TextInputDialog(window, { name, "Edit the note" }, text);
      if (!value) {
        std::cerr << value.error().Message() << '\n';
      } else if (*value && **value != text) {
        text = std::move(**value);
        dirty = true;
        Update();
      }
    } else if (id == Save) {
      auto path = SaveFileDialog(window);
      if (!path) {
        std::cerr << path.error().Message() << '\n';
      } else if (*path) {
        if (auto result = WriteText(**path, text, WriteMode::Atomic); result) {
          dirty = false;
          Update();
        } else {
          std::cerr << result.error().Message() << '\n';
        }
      }
    }
  }
};
} // namespace

int main() try {
  using namespace dune;
  Document first{ "First" };
  const std::array application{ Command{ Guide, "CMake documentation", Shortcut{ Key::F1 } },
                                Command{ .id = Quit,
                                         .label = "Quit",
                                         .shortcut = Shortcut{ Key::Q, Modifier::Primary },
                                         .role = CommandRole::Quit } };
  Check(SetApplicationCommands(application));
  first.InstallMenu();
  Document second{ "Second" };
  second.InstallMenu();
  if (second.window.Capabilities().position) {
    Check(second.window.SetPosition({ 100, 110 }));
  }
  while (auto event = WaitEvent()) {
    if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
      break;
    }
    const auto *command = event.GetIf<EventCommand>();
    if (command && command->id == Guide) {
      if (auto result = OpenInBrowser("https://cmake.org/cmake/help/latest/?from=dune#manuals"); !result) {
        std::cerr << result.error().Message() << '\n';
      }
      continue;
    }
    for (auto *doc : { &first, &second }) {
      if (event.Window() == doc->window.Id()) {
        if (command) {
          doc->Run(command->id);
        } else if (auto *mouse = event.GetIf<EventMouseButton>(); mouse && !mouse->pressed &&
                                                                  mouse->button == MouseButton::Right &&
                                                                  doc->window.Capabilities().contextMenu) {
          if (auto result = doc->window.ShowContextMenu(documentMenu, mouse->position); !result) {
            std::cerr << result.error().Message() << '\n';
          }
        }
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

#include "Document.hpp"

#include <algorithm>
#include <exception>
#include <iostream>
#include <string>

#include <Dune/Core/Time.hpp>
#include <Dune/Core/Version.hpp>
#include <Dune/Window.hpp>

namespace {
using namespace dune;

constexpr auto Help = "Close or press Escape to save, discard or cancel. T edits the note.\n"
                      "I help • W warning • E example error • Y yes/no • B buttons\n"
                      "C color • K password • G progress • A about • P print settings";

template <class T> bool Selected(const DialogSelection<T> &result) {
  if (!result) {
    std::cerr << result.error().Message() << '\n';
    return false;
  }
  if (!*result) {
    std::cout << "Cancelled\n";
    return false;
  }
  return true;
}

void SimulateExport(const Window &window) {
  Stopwatch timer;
  const auto completed = ProgressDialog(window, { "Simulated export", "Preparing a preview…" }, [&] {
    const double seconds = timer.Elapsed().count();
    if (seconds < 1) {
      return ProgressState{}; // Indeterminate until the size is known.
    }
    return ProgressState{ std::min((seconds - 1) / 3, 1.0), seconds >= 4 };
  });
  if (!completed) {
    std::cerr << completed.error().Message() << '\n';
  } else {
    std::cout << (*completed ? "Preview complete\n" : "Preview stopped by request\n");
  }
}
} // namespace

int main() try {
  using namespace dune;
  constexpr auto title = "Unsaved note • T edit • Escape close • I help";
  Window window{ title, 560, 200 };
  std::string note = "Café by the sea";
  Color color{ 32, 117, 153 };
  bool promptFailed = false;
  std::cout << Help << '\n';
  while (auto event = WaitEvent()) {
    const auto *key = event.GetIf<EventKey>();
    if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>() ||
        (key && Shortcut{ Key::Escape }.Matches(*key))) {
      const auto decision =
          SaveDiscardCancelDialog(window, { "Unsaved note", "Save changes before closing?" });
      if (promptFailed || !decision) {
        promptFailed = !decision;
        const auto caption = promptFailed ? "Close prompt failed • Shift+D discard • Escape retry" : title;
        if (auto result = window.SetTitle(caption); !result) {
          std::cerr << result.error().Message() << '\n';
        }
      }
      const auto close = example::CanClose(note, decision, [&] {
        FileDialogOptions options;
        options.title = "Save note as";
        options.suggestedName = "Note.txt";
        return SaveFileDialog(window, options);
      });
      if (close && *close) {
        break;
      }
      if (!close) {
        std::cerr << close.error().Message() << '\n';
        if (promptFailed) {
          std::cerr << "Press Shift+D to discard the note and exit without a dialog.\n";
        } else {
          Selected(
              ErrorDialog(window, { "Could not save", "Your note is still open. Try another location." }));
        }
      }
      continue;
    }
    if (!key || !key->pressed || key->repeated) {
      continue;
    }
    if (promptFailed && Shortcut{ Key::D, Modifier::Shift }.Matches(*key)) {
      break;
    }
    if (key->key == Key::T) {
      const auto edited = TextInputDialog(window, { "Edit note", "Enter a line of text." }, note);
      if (Selected(edited)) {
        note = **edited;
        std::cout << "Note updated (" << note.size() << " bytes)\n";
      }
    } else if (key->key == Key::I) {
      Selected(InformationDialog(window, { "Note controls", Help }));
    } else if (key->key == Key::W) {
      Selected(WarningDialog(window, { "Unsaved changes", "Discarding this note will erase your edits." }));
    } else if (key->key == Key::E) {
      Selected(ErrorDialog(window, { "Example write failure", "Choose a writable folder and try again." }));
    } else if (key->key == Key::Y) {
      const auto answer = YesNoDialog(window, { "Reset color", "Use blue for the next color preview?" });
      if (Selected(answer)) {
        if (**answer) {
          color = Color::Blue;
        }
        std::cout << (**answer ? "Yes\n" : "No\n");
      }
    } else if (key->key == Key::B) {
      const auto button = CustomButtonDialog(window, { { "Preview", "Choose an action." },
                                                       { { 42, "Retry" }, { 7, "Skip" }, { 99, "Cancel" } },
                                                       42,
                                                       99 });
      if (Selected(button)) {
        std::cout << "Button ID " << **button << '\n';
      }
    } else if (key->key == Key::C) {
      const auto picked = ColorDialog(window, color);
      if (Selected(picked)) {
        color = **picked;
        std::cout << "Preview RGBA " << color.ToRGBA() << '\n';
      }
    } else if (key->key == Key::K) {
      if (Selected(PasswordInputDialog(window, { "Masking demo", "Enter a dummy password." }))) {
        std::cout << "Input accepted\n";
      }
    } else if (key->key == Key::G) {
      SimulateExport(window);
    } else if (key->key == Key::A) {
      Selected(AboutDialog(window, { "Note", std::string{ Version }, "A Dune Window example" }));
    } else if (key->key == Key::P) {
      const auto settings = PrintDialog(window);
      if (Selected(settings)) {
        const auto &print = **settings;
        std::cout << print.printer << ", " << print.copies << " copies, "
                  << (print.landscape ? "landscape" : "portrait") << ". No job sent.\n";
      }
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

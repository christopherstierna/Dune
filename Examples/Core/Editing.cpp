#include <iostream>

#include <Dune/Core/TextBuffer.hpp>

int main() {
  dune::TextBuffer note{ "Hello,\nDune! 👩🏽‍💻" };
  if (auto result = note.Select(11, 7); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  std::cout << "Selected " << note.SelectedText() << '\n';
  if (auto result = note.Insert("世界"); !result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
  std::cout << note.Text() << '\n';
  if (note.Undo()) {
    std::cout << "Restored " << note.SelectedText() << '\n';
  }
  if (!note.Redo() || !note.Select(note.Text().size(), note.Text().size())) {
    return 1;
  }
  note.MoveLeft(true);
  std::cout << "Last grapheme " << note.SelectedText() << '\n';
}

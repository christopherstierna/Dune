#include "Check.hpp"

#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <utility>

#include <Dune/Core/TextBuffer.hpp>

namespace {
using namespace dune;
using namespace std::literals;

void CheckClusters(std::initializer_list<std::string_view> clusters) {
  std::string source;
  for (auto cluster : clusters) {
    source += cluster;
  }
  TextBuffer buffer{ source };
  std::size_t offset = 0;
  CHECK(PreviousGrapheme(source, 0) == 0);
  CHECK(NextGrapheme(source, source.size()) == source.size());
  for (auto cluster : clusters) {
    const auto next = offset + cluster.size();
    CHECK(NextGrapheme(source, offset) == next);
    CHECK(PreviousGrapheme(source, next) == offset);
    CHECK(buffer.IsBoundary(offset) && buffer.IsBoundary(next));
    for (auto middle = offset + 1; middle < next; ++middle) {
      CHECK(!buffer.IsBoundary(middle));
      CHECK(!buffer.Select(middle, offset));
      CHECK(!buffer.Erase(offset, middle));
    }
    buffer.MoveRight(true);
    CHECK(buffer.SelectedText() == cluster);
    buffer.MoveRight();
    CHECK(buffer.Selection() == TextSelection{ next, next });
    buffer.MoveLeft(true);
    CHECK(buffer.Selection() == TextSelection{ next, offset });
    buffer.MoveLeft();
    CHECK(buffer.Selection() == TextSelection{ offset, offset });
    buffer.MoveRight();
    offset = next;
  }
  CHECK(buffer.Text() == source && !buffer.CanUndo());
  while (buffer.Selection().caret) {
    CHECK(buffer.Backspace());
  }
  CHECK(buffer.Text().empty());
  while (buffer.Undo()) {
  }
  CHECK(buffer.Text() == source);
}

void TestClusters() {
  CheckClusters(
      { "e\u0301", "å", "שׁ", "中", "🪐", "👩🏽‍💻", "👨‍👩‍👧‍👦", "1️⃣", "☺️" });
  CheckClusters({ "🇸🇪", "🇮🇹", "🇦", "\r\n", "\r", "\0"sv, "\n", "\u0301", "\u0600A" });
  CheckClusters({ "\u1100\u1161\u11a8", "가\u11a8", "각\u11a8", "क्ष", "\n", "\u094d\u200dक" });
  CheckClusters({ "x\u200d", "🪐\u200c", "\u0001", "🪐\u200d", "x" });
  const std::string family = "👩‍💻";
  TextBuffer buffer{ "👩💻" };
  CHECK(buffer.Select(4, 4));
  CHECK(buffer.Insert("\u200d"));
  CHECK(buffer.Text() == family && buffer.Selection().caret == family.size());
  CHECK(buffer.Undo() && buffer.Text() == "👩💻" && buffer.Selection().caret == 4);
  CHECK(buffer.Redo() && buffer.Text() == family && buffer.Selection().caret == family.size());
  CHECK(buffer.SetText("a\n\u0301"));
  CHECK(buffer.Erase(1, 2));
  CHECK(buffer.Text() == "a\u0301" && buffer.Selection().caret == 3);
  CHECK(buffer.Undo() && buffer.Text() == "a\n\u0301");
}

void TestEdits() {
  TextBuffer buffer;
  CHECK(buffer.Text().empty() && buffer.Selection().Empty());
  CHECK(!buffer.Undo() && !buffer.Redo());
  CHECK(buffer.Backspace() && buffer.DeleteForward() && !buffer.CanUndo());
  CHECK(buffer.Insert("ab\n你好\ncd"));
  CHECK(buffer.Select(10, 1));
  CHECK(buffer.SelectedText() == "b\n你好\n");
  CHECK(buffer.Insert("PASTE"));
  CHECK(buffer.Text() == "aPASTEcd" && buffer.Selection() == TextSelection{ 6, 6 });
  CHECK(buffer.Undo() && buffer.Selection() == TextSelection{ 10, 1 });
  CHECK(buffer.Text() == "ab\n你好\ncd");
  CHECK(buffer.Redo() && buffer.Text() == "aPASTEcd");
  CHECK(buffer.Select(1, 6) && buffer.DeleteForward() && buffer.Text() == "acd");
  CHECK(buffer.Undo() && buffer.SelectedText() == "PASTE");
  CHECK(buffer.Insert(buffer.Text()) && buffer.Text() == "aaPASTEcdcd");
  CHECK(!buffer.CanRedo());
  CHECK(buffer.Select(2, 7) && buffer.SetText(buffer.SelectedText()));
  CHECK(buffer.Text() == "PASTE" && !buffer.CanUndo() && buffer.Selection() == TextSelection{});
  CHECK(buffer.Insert("paste"));
  TextBuffer copy = buffer;
  CHECK(copy.Undo() && !buffer.CanRedo());
  TextBuffer moved = std::move(copy);
  CHECK(moved.Redo() && moved.Text() == buffer.Text());
  // Moving explicitly guarantees a usable empty source.
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  CHECK(copy.Text().empty() && !copy.CanUndo() && !copy.CanRedo());
  CHECK(copy.Insert("reusable"));
  moved = copy;
  CHECK(moved.Undo() && moved.Text().empty() && copy.Text() == "reusable");
}

void TestValidation() {
  bool caught = false;
  try {
    TextBuffer bad{ "\xff" };
  } catch (const std::invalid_argument &) {
    caught = true;
  }
  CHECK(caught);
  caught = false;
  try {
    TextBuffer large{ "x", { .bytes = 0 } };
  } catch (const std::length_error &) {
    caught = true;
  }
  CHECK(caught);
  TextBuffer buffer{ "", { .bytes = 4 } };
  CHECK(buffer.Insert("a中") && buffer.Select(4, 1));
  CHECK(buffer.Insert("1234").error().Code() == ErrorCode::LimitExceeded);
  CHECK(buffer.Insert("\xed\xa0\x80").error().Code() == ErrorCode::InvalidData);
  CHECK(buffer.SetText("\xc0\x80").error().Code() == ErrorCode::InvalidData);
  CHECK(buffer.Replace(4, 0, "").error().Code() == ErrorCode::InvalidArgument);
  CHECK(buffer.Erase(0, std::numeric_limits<std::size_t>::max()).error().Code() ==
        ErrorCode::InvalidArgument);
  CHECK(!buffer.Select(4, 2));
  CHECK(buffer.Text() == "a中" && buffer.Selection() == TextSelection{ 4, 1 });
  CHECK(buffer.Undo() && buffer.Text().empty() && buffer.CanRedo());
  CHECK(!buffer.Insert("\xc2") && buffer.CanRedo());
  CHECK(buffer.Redo() && buffer.Text() == "a中");
}

void TestHistory() {
  TextBuffer first{ "", { .historyEntries = 2 } };
  CHECK(first.Insert("1") && first.Insert("2") && first.Insert("3"));
  CHECK(first.Undo() && first.Undo() && !first.Undo() && first.Text() == "1");
  CHECK(first.Redo() && first.Text() == "12");
  CHECK(first.Insert("X") && !first.Redo() && first.Text() == "12X");
  TextBuffer second{ "a", { .historyBytes = 4 } };
  CHECK(second.Insert("ab") && second.Insert("cd"));
  CHECK(second.Erase(1, 4));
  CHECK(second.Undo() && !second.CanUndo() && second.Text() == "abcda");
  CHECK(second.Replace(0, 5, "!") && !second.CanUndo() && !second.CanRedo());
  CHECK(second.Insert("x") && second.Undo() && second.Text() == "!");
  TextBuffer disabled{ "hello", { .historyEntries = 0 } };
  CHECK(disabled.Insert("x") && !disabled.CanUndo());
  TextBuffer none{ "hello", { .historyBytes = 0 } };
  CHECK(none.Insert("x") && !none.CanUndo());
}

void TestWords() {
  TextBuffer buffer{ "Don't\tΔύο\u2003hello_2! 👋🏿" };
  buffer.MoveRight(true, true);
  CHECK(buffer.SelectedText() == "Don't");
  buffer.MoveRight();
  buffer.MoveRight(true, true);
  CHECK(buffer.SelectedText() == "\tΔύο");
  buffer.MoveRight();
  buffer.MoveRight(true, true);
  CHECK(buffer.SelectedText() == "\u2003hello_2");
  buffer.MoveRight();
  CHECK(buffer.DeleteForward(true) && buffer.DeleteForward(true));
  CHECK(buffer.Text() == "Don't\tΔύο\u2003hello_2");
  CHECK(buffer.Backspace(true) && buffer.Text() == "Don't\tΔύο\u2003");
  buffer.MoveLeft(true, true);
  CHECK(buffer.SelectedText() == "Δύο\u2003");
}
} // namespace

int main() {
  TestClusters();
  TestEdits();
  TestValidation();
  TestHistory();
  TestWords();
}

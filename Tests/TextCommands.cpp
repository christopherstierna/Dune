#include "Check.hpp"

#include <Dune/Window.hpp>

namespace {
// Deliberately isolated from the desktop clipboard, including in live presets.
struct Clipboard {
  std::string text;
  bool unavailable{};
  unsigned reads{};
  unsigned writes{};
};
Clipboard clipboard;
} // namespace

namespace dune {
std::expected<std::string, Error> ClipboardText() {
  ++clipboard.reads;
  if (clipboard.unavailable) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No clipboard" });
  }
  return clipboard.text;
}

std::expected<void, Error> SetClipboardText(std::string_view text) {
  ++clipboard.writes;
  if (clipboard.unavailable) {
    return std::unexpected(Error{ ErrorCode::Platform, "Clipboard busy" });
  }
  clipboard.text = text;
  return {};
}
} // namespace dune

int main() {
  using namespace dune;
  constexpr std::string_view original = "left\nCafé\n右";
  TextBuffer buffer{ original, { .bytes = 32 } };
  TextInput input;
  const auto command = [&](Key key, bool repeated = false, bool pressed = true) {
    return input.Handle(buffer, Event{ 1, EventKey{ 0, 0, Modifier::Primary, pressed, repeated, key } });
  };
  CHECK(command(Key::X).value() && command(Key::C).value() && !clipboard.writes);
  const TextSelection range{ original.size(), 5 };
  CHECK(buffer.Select(range.anchor, range.caret));
  CHECK(command(Key::C).value());
  CHECK(clipboard.text == "Café\n右" && clipboard.writes == 1);
  CHECK(buffer.Text() == original && buffer.Selection() == range && !buffer.CanUndo());

  CHECK(!command(Key::X, true).value() && !command(Key::V, false, false).value());
  CHECK(input.Handle(buffer, Event{ 1, EventComposition{ "に" } }).value());
  CHECK(!command(Key::X).value() && !command(Key::V).value());
  CHECK(clipboard.writes == 1 && !clipboard.reads && buffer.Selection() == range);
  input.Cancel();

  clipboard.text = "other";
  CHECK(command(Key::X).value() && clipboard.writes == 2);
  CHECK(clipboard.text == "Café\n右" && buffer.Text() == "left\n");
  CHECK(buffer.Selection() == TextSelection{ 5, 5 });
  CHECK(command(Key::V).value() && clipboard.reads == 1 && buffer.Text() == original);
  CHECK(buffer.Selection() == TextSelection{ original.size(), original.size() });
  clipboard.text = "changed";
  CHECK(command(Key::Z).value() && buffer.Text() == "left\n");
  CHECK(command(Key::Z).value() && buffer.Text() == original && buffer.Selection() == range);
  CHECK(!buffer.CanUndo() && buffer.CanRedo());

  // Neither a failed cut nor a failed paste may lose the selection or redo chain.
  clipboard.unavailable = true;
  auto cut = command(Key::X);
  CHECK(!cut && cut.error().Code() == ErrorCode::Platform && cut.error().Message() == "Clipboard busy");
  CHECK(command(Key::C).error().Code() == ErrorCode::Platform);
  CHECK(command(Key::V).error().Code() == ErrorCode::Unsupported);
  CHECK(clipboard.text == "changed" && buffer.Text() == original && buffer.Selection() == range);
  clipboard.unavailable = false;
  clipboard.text.clear();
  CHECK(command(Key::V).value() && buffer.Text() == original && buffer.Selection() == range);
  clipboard.text = "\xff";
  CHECK(command(Key::V).error().Code() == ErrorCode::InvalidData);
  clipboard.text.assign(28, 'x');
  CHECK(command(Key::V).error().Code() == ErrorCode::LimitExceeded);
  CHECK(buffer.Text() == original && buffer.Selection() == range && !buffer.CanUndo());

  const auto reads = clipboard.reads;
  CHECK(command(Key::Y).value() && buffer.Text() == "left\n");
  CHECK(command(Key::Y).value() && buffer.Text() == original && clipboard.reads == reads);
  CHECK(buffer.Select(0, 4));
  clipboard.text = "👍🏽\n👩‍💻";
  CHECK(command(Key::V).value() && buffer.Text() == "👍🏽\n👩‍💻\nCafé\n右");
  CHECK(command(Key::Z).value() && buffer.Text() == original && buffer.SelectedText() == "left");
}

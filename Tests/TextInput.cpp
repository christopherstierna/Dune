#include "Check.hpp"

#include <Dune/Window.hpp>

int main() {
  using namespace dune;
  TextBuffer buffer{ "one\ntwo" };
  TextInput input;
  const auto apply = [&](Event::Payload payload) {
    return input.Handle(buffer, Event{ 1, std::move(payload) });
  };
  const auto press = [&](Key key, Flags<Modifier> mods = {}) {
    return apply(EventKey{ 0, 0, mods, true, false, key });
  };
  CHECK(press(Key::A, Modifier::Primary).value());
  CHECK(buffer.SelectedText() == "one\ntwo");
  CHECK(apply(EventComposition{ "に" }).value());
  CHECK(!press(Key::Enter).value() && !press(Key::Backspace).value());
  CHECK(buffer.Text() == "one\ntwo" && input.Preedit() == "に");
  CHECK(apply(EventComposition{}).value());
  CHECK(!buffer.CanUndo() && input.Preedit().empty());
  CHECK(apply(EventComposition{ "に" }).value());
  CHECK(apply(EventText{ "日本🌊" }).value() && input.Preedit().empty());
  CHECK(buffer.Text() == "日本🌊");
  CHECK(press(Key::Z, Modifier::Primary).value() && buffer.SelectedText() == "one\ntwo");
  CHECK(press(Key::Z, Flags{ Modifier::Primary } | Modifier::Shift).value());
  CHECK(press(Key::Left, Modifier::Shift).value() && buffer.SelectedText() == "🌊");
  CHECK(press(Key::Enter).value() && apply(EventText{ "\r" }).value());
  CHECK(buffer.Text() == "日本\n");
  CHECK(press(Key::Tab).value() && apply(EventText{ "\t" }).value());
  CHECK(press(Key::Backspace).value() && apply(EventText{ "\b" }).value());
  CHECK(buffer.Text() == "日本\n");
  CHECK(apply(EventComposition{ "A" }).value());
  CHECK(!apply(EventFocus{ false }).value() && input.Preedit().empty());
  CHECK(!apply(EventComposition{ "\xff" }));
  CHECK(!apply(EventComposition{ std::string(65536, 'a') }));
  CHECK(!apply(EventText{ "\xff" }));
  CHECK(press(Key::A, Modifier::Primary).value());
  CHECK(press(Key::Delete).value() && buffer.Text().empty());
  CHECK(!press(Key::A).value());
  CHECK(!apply(EventKey{ 0, 0, {}, false, false, Key::Enter }).value());
  CHECK(apply(EventText{ "A" }).value() && buffer.Text() == "A");
}

#include "Utf8.hpp"

#include <Dune/Window.hpp>

namespace dune {
namespace {
using Handled = std::expected<bool, Error>;

Handled Edited(std::expected<void, Error> status) {
  if (!status) {
    return std::unexpected(status.error());
  }
  return true;
}

Handled EditCommand(TextBuffer &buffer, const EventKey &key) {
  if (Shortcut{ Key::A, Modifier::Primary }.Matches(key)) {
    return Edited(buffer.Select(0, buffer.Text().size()));
  }
  if (Shortcut{ Key::Z, Modifier::Primary }.Matches(key)) {
    buffer.Undo();
    return true;
  }
  if (Shortcut{ Key::Z, Flags{ Modifier::Primary } | Modifier::Shift }.Matches(key) ||
      Shortcut{ Key::Y, Modifier::Primary }.Matches(key)) {
    buffer.Redo();
    return true;
  }
  if (Shortcut{ Key::V, Modifier::Primary }.Matches(key)) {
    auto text = ClipboardText();
    if (!text) {
      return std::unexpected(text.error());
    }
    if (text->empty()) {
      return true;
    }
    return Edited(buffer.Insert(*text));
  }
  if (Shortcut{ Key::C, Modifier::Primary }.Matches(key) ||
      Shortcut{ Key::X, Modifier::Primary }.Matches(key)) {
    if (!buffer.Selection().Empty()) {
      if (auto result = SetClipboardText(buffer.SelectedText()); !result) {
        return std::unexpected(result.error());
      }
      if (key.key == Key::X) {
        return Edited(buffer.Insert({}));
      }
    }
    return true;
  }
  return false;
}
} // namespace

std::expected<bool, Error> TextInput::Handle(TextBuffer &buffer, const Event &event) {
  if (const auto *focus = event.GetIf<EventFocus>(); focus && !focus->focused) {
    Cancel();
    return false;
  }
  if (const auto *preview = event.GetIf<EventComposition>()) {
    if (preview->text.size() > 65535) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Pre-edit exceeds 65535 UTF-8 bytes" });
    }
    if (!detail::ValidText(preview->text)) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Malformed pre-edit text" });
    }
    preedit = preview->text;
    return true;
  }
  if (const auto *text = event.GetIf<EventText>()) {
    if (text->text.empty() ||
        (text->text.size() == 1 &&
         (static_cast<unsigned char>(text->text.front()) < 32 || text->text.front() == 127))) {
      return true;
    }
    Cancel();
    return Edited(buffer.Insert(text->text));
  }
  const auto *key = event.GetIf<EventKey>();
  if (!key || !key->pressed || !preedit.empty()) {
    return false;
  }
  auto mods = key->modifiers;
  const bool extend = mods.Contains(Modifier::Shift);
  mods.Set(Modifier::CapsLock, false).Set(Modifier::Shift, false);
#ifdef __APPLE__
  constexpr auto word = Modifier::Alt;
#else
  constexpr auto word = Modifier::Control;
#endif
  const bool byWord = mods == Flags{ word };
  if (!mods || byWord) {
    switch (key->key) {
    case Key::Left:
      buffer.MoveLeft(extend, byWord);
      return true;
    case Key::Right:
      buffer.MoveRight(extend, byWord);
      return true;
    case Key::Backspace:
      return Edited(buffer.Backspace(byWord));
    case Key::Delete:
      return Edited(buffer.DeleteForward(byWord));
    case Key::Enter:
    case Key::KeypadEnter:
      if (!byWord) {
        return Edited(buffer.Insert("\n"));
      }
      break;
    case Key::Tab:
      if (!byWord && !extend) {
        return Edited(buffer.Insert("\t"));
      }
      break;
    default:
      break;
    }
  }
  return EditCommand(buffer, *key);
}
} // namespace dune

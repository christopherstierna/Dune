#pragma once

#include <array>
#include <string_view>
#include <utility>

#include <Dune/Window/Keyboard.hpp>

namespace dune::detail {
constexpr Key CharacterKey(unsigned code) {
  if (code >= 'a' && code <= 'z') {
    code -= 'a' - 'A';
  }
  if (code >= 'A' && code <= 'Z') {
    return static_cast<Key>(std::to_underlying(Key::A) + code - 'A');
  }
  if (code >= '0' && code <= '9') {
    return static_cast<Key>(std::to_underlying(Key::Digit0) + code - '0');
  }
  using enum Key;
  switch (code) {
  case 27:
    return Escape;
  case 8:
    return Backspace;
  case 9:
    return Tab;
  case 13:
    return Enter;
  case ' ':
    return Space;
  case '-':
    return Minus;
  case '=':
    return Equal;
  case '[':
    return LeftBracket;
  case ']':
    return RightBracket;
  case '\\':
    return Backslash;
  case ';':
    return Semicolon;
  case '\'':
    return Apostrophe;
  case '`':
    return Grave;
  case ',':
    return Comma;
  case '.':
    return Period;
  case '/':
    return Slash;
  default:
    return Unknown;
  }
}

// AppKit virtual key numbers identify hardware positions. Only printable
// keys take their logical identity from the (possibly non-US) input source.
constexpr PhysicalKey ApplePosition(unsigned code) {
  using enum PhysicalKey;
  constexpr PhysicalKey positions[][8]{
    { A, S, D, F, H, G, Z, X },
    { C, V, Unknown, B, Q, W, E, R },
    { Y, T, Digit1, Digit2, Digit3, Digit4, Digit6, Digit5 },
    { Equal, Digit9, Digit7, Minus, Digit8, Digit0, RightBracket, O },
    { U, LeftBracket, I, P, Enter, L, J, Apostrophe },
    { K, Semicolon, Backslash, Comma, Slash, N, M, Period },
    { Tab, Space, Grave, Backspace, Unknown, Escape, RightSuper, LeftSuper },
    { LeftShift, CapsLock, LeftAlt, LeftControl, RightShift, RightAlt, RightControl, Unknown },
    { F17, KeypadDecimal, Unknown, KeypadMultiply, Unknown, KeypadAdd, Unknown, NumLock },
    { Unknown, Unknown, Unknown, KeypadDivide, KeypadEnter, Unknown, KeypadSubtract, F18 },
    { F19, KeypadEqual, Keypad0, Keypad1, Keypad2, Keypad3, Keypad4, Keypad5 },
    { Keypad6, Keypad7, F20, Keypad8, Keypad9, Unknown, Unknown, Unknown },
    { F5, F6, F7, F3, F8, F9, Unknown, F11 },
    { Unknown, F13, F16, F14, Unknown, F10, Menu, F12 },
    { Unknown, F15, Insert, Home, PageUp, Delete, F4, End },
    { F2, PageDown, F1, Left, Right, Down, Up, Unknown },
  };
  return code / 8 < std::size(positions) ? positions[code / 8][code % 8] : Unknown;
}

constexpr Key AppleKey(PhysicalKey position, unsigned symbol) {
  if ((position >= PhysicalKey::Enter && position <= PhysicalKey::Tab) || position >= PhysicalKey::CapsLock) {
    return static_cast<Key>(position);
  }
  return CharacterKey(symbol);
}

// Win32's extended flag occupies bit 8 of Dune's scan code.
constexpr PhysicalKey WindowsPosition(unsigned code) {
  using enum PhysicalKey;
  constexpr PhysicalKey positions[][8]{
    { Unknown, Escape, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6 },
    { Digit7, Digit8, Digit9, Digit0, Minus, Equal, Backspace, Tab },
    { Q, W, E, R, T, Y, U, I },
    { O, P, LeftBracket, RightBracket, Enter, LeftControl, A, S },
    { D, F, G, H, J, K, L, Semicolon },
    { Apostrophe, Grave, LeftShift, Backslash, Z, X, C, V },
    { B, N, M, Comma, Period, Slash, RightShift, KeypadMultiply },
    { LeftAlt, Space, CapsLock, F1, F2, F3, F4, F5 },
    { F6, F7, F8, F9, F10, NumLock, ScrollLock, Keypad7 },
    { Keypad8, Keypad9, KeypadSubtract, Keypad4, Keypad5, Keypad6, KeypadAdd, Keypad1 },
    { Keypad2, Keypad3, Keypad0, KeypadDecimal, Unknown, Unknown, Unknown, F11 },
    { F12 },
  };
  if (code / 8 < std::size(positions)) {
    return positions[code / 8][code % 8];
  }
  if (code >= 0x64 && code <= 0x6e) {
    return static_cast<PhysicalKey>(std::to_underlying(F13) + code - 0x64);
  }
  switch (code) {
  case 0x76:
    return F24;
  case 0x11c:
    return KeypadEnter;
  case 0x11d:
    return RightControl;
  case 0x135:
    return KeypadDivide;
  case 0x137:
    return PrintScreen;
  case 0x138:
    return RightAlt;
  case 0x145:
    return NumLock;
  case 0x147:
    return Home;
  case 0x148:
    return Up;
  case 0x149:
    return PageUp;
  case 0x14b:
    return Left;
  case 0x14d:
    return Right;
  case 0x14f:
    return End;
  case 0x150:
    return Down;
  case 0x151:
    return PageDown;
  case 0x152:
    return Insert;
  case 0x153:
    return Delete;
  case 0x15b:
    return LeftSuper;
  case 0x15c:
    return RightSuper;
  case 0x15d:
    return Menu;
  default:
    return Unknown;
  }
}

// X11 and Wayland share XKB physical names. The names remain useful on
// servers whose numeric keycodes do not use the usual evdev offset.
constexpr PhysicalKey XkbPosition(std::string_view name) {
  using enum PhysicalKey;
  if (name.size() == 4 && name[2] >= '0' && name[2] <= '9' && name[3] >= '0' && name[3] <= '9') {
    const auto index = static_cast<unsigned>((name[2] - '0') * 10 + name[3] - '0');
    const auto row = name.substr(0, 2);
    if (row == "FK" && index >= 1 && index <= 24) {
      return static_cast<PhysicalKey>(std::to_underlying(F1) + index - 1);
    }
    constexpr PhysicalKey rows[4][13]{ { Unknown, Z, X, C, V, B, N, M, Comma, Period, Slash },
                                       { Unknown, A, S, D, F, G, H, J, K, L, Semicolon, Apostrophe },
                                       { Unknown, Q, W, E, R, T, Y, U, I, O, P, LeftBracket, RightBracket },
                                       { Unknown, Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7,
                                         Digit8, Digit9, Digit0, Minus, Equal } };
    if (name[0] == 'A' && name[1] >= 'B' && name[1] <= 'E' && index < 13) {
      return rows[name[1] - 'B'][index];
    }
  }
  if (name.size() == 3 && name.starts_with("KP") && name[2] >= '0' && name[2] <= '9') {
    return static_cast<PhysicalKey>(std::to_underlying(Keypad0) + name[2] - '0');
  }
  constexpr std::pair<std::string_view, PhysicalKey> positions[]{
    { "ESC", Escape },
    { "TAB", Tab },
    { "BKSP", Backspace },
    { "RTRN", Enter },
    { "SPCE", Space },
    { "TLDE", Grave },
    { "BKSL", Backslash },
    { "CAPS", CapsLock },
    { "LFSH", LeftShift },
    { "RTSH", RightShift },
    { "LCTL", LeftControl },
    { "RCTL", RightControl },
    { "LALT", LeftAlt },
    { "RALT", RightAlt },
    { "LWIN", LeftSuper },
    { "RWIN", RightSuper },
    { "MENU", Menu },
    { "COMP", Menu },
    { "PRSC", PrintScreen },
    { "SCLK", ScrollLock },
    { "PAUS", Pause },
    { "INS", Insert },
    { "DELE", Delete },
    { "HOME", Home },
    { "END", End },
    { "PGUP", PageUp },
    { "PGDN", PageDown },
    { "UP", Up },
    { "DOWN", Down },
    { "LEFT", Left },
    { "RGHT", Right },
    { "NMLK", NumLock },
    { "KPDV", KeypadDivide },
    { "KPMU", KeypadMultiply },
    { "KPSU", KeypadSubtract },
    { "KPAD", KeypadAdd },
    { "KPEN", KeypadEnter },
    { "KPDL", KeypadDecimal },
    { "KPEQ", KeypadEqual },
  };
  for (const auto &[label, key] : positions) {
    if (name == label) {
      return key;
    }
  }
  return Unknown;
}

// Standard X11 keysyms, also used by xkbcommon. Keep the table independent
// of native includes so replay and mapping tests can run without an X server.
constexpr Key XkbKey(unsigned symbol) {
  using enum Key;
  if (symbol >= 0xffbe && symbol <= 0xffd5) {
    return static_cast<Key>(std::to_underlying(F1) + symbol - 0xffbe);
  }
  if (symbol >= 0xffb0 && symbol <= 0xffb9) {
    return static_cast<Key>(std::to_underlying(Keypad0) + symbol - 0xffb0);
  }
  switch (symbol) {
  case 0xff08:
    return Backspace;
  case 0xff09:
    return Tab;
  case 0xff0d:
    return Enter;
  case 0xff13:
    return Pause;
  case 0xff14:
    return ScrollLock;
  case 0xff1b:
    return Escape;
  case 0xff50:
  case 0xff95:
    return Home;
  case 0xff51:
  case 0xff96:
    return Left;
  case 0xff52:
  case 0xff97:
    return Up;
  case 0xff53:
  case 0xff98:
    return Right;
  case 0xff54:
  case 0xff99:
    return Down;
  case 0xff55:
  case 0xff9a:
    return PageUp;
  case 0xff56:
  case 0xff9b:
    return PageDown;
  case 0xff57:
  case 0xff9c:
    return End;
  case 0xff61:
    return PrintScreen;
  case 0xff63:
  case 0xff9e:
    return Insert;
  case 0xff67:
    return Menu;
  case 0xff7f:
    return NumLock;
  case 0xff8d:
    return KeypadEnter;
  case 0xffaa:
    return KeypadMultiply;
  case 0xffab:
    return KeypadAdd;
  case 0xffad:
    return KeypadSubtract;
  case 0xffae:
    return KeypadDecimal;
  case 0xffaf:
    return KeypadDivide;
  case 0xffbd:
    return KeypadEqual;
  case 0xffe1:
    return LeftShift;
  case 0xffe2:
    return RightShift;
  case 0xffe3:
    return LeftControl;
  case 0xffe4:
    return RightControl;
  case 0xffe5:
    return CapsLock;
  case 0xffe9:
    return LeftAlt;
  case 0xffea:
  case 0xfe03:
    return RightAlt;
  case 0xffeb:
    return LeftSuper;
  case 0xffec:
    return RightSuper;
  case 0xffff:
  case 0xff9f:
    return Delete;
  default:
    return CharacterKey(symbol);
  }
}
} // namespace dune::detail

# Keyboard · Dune Window

[API index](../README.md) · [Window guide](../../Modules/Window.md) · [Input/Shortcuts example](../../../Examples/Input/Shortcuts.cpp)

Link `Dune::Window` and include [`<Dune/Window/Keyboard.hpp>`](../../../Include/Dune/Window/Keyboard.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## Key

```cpp
enum class Key : std::uint16_t
```

Logical keys follow the active layout, ignoring case. Unmapped symbols use Unknown. Always use EventText for entering text.

`Unknown` · `A` · `B` · `C` · `D` · `E` · `F` · `G` · `H` · `I` · `J` · `K` · `L` · `M` · `N` · `O` · `P` · `Q` · `R` · `S` · `T` · `U` · `V` · `W` · `X` · `Y` · `Z` · `Digit0` · `Digit1` · `Digit2` · `Digit3` · `Digit4` · `Digit5` · `Digit6` · `Digit7` · `Digit8` · `Digit9` · `Enter` · `Escape` · `Backspace` · `Tab` · `Space` · `Minus` · `Equal` · `LeftBracket` · `RightBracket` · `Backslash` · `Semicolon` · `Apostrophe` · `Grave` · `Comma` · `Period` · `Slash` · `CapsLock` · `F1` · `F2` · `F3` · `F4` · `F5` · `F6` · `F7` · `F8` · `F9` · `F10` · `F11` · `F12` · `F13` · `F14` · `F15` · `F16` · `F17` · `F18` · `F19` · `F20` · `F21` · `F22` · `F23` · `F24` · `PrintScreen` · `ScrollLock` · `Pause` · `Insert` · `Home` · `PageUp` · `Delete` · `End` · `PageDown` · `Right` · `Left` · `Down` · `Up` · `NumLock` · `KeypadDivide` · `KeypadMultiply` · `KeypadSubtract` · `KeypadAdd` · `KeypadEnter` · `Keypad0` · `Keypad1` · `Keypad2` · `Keypad3` · `Keypad4` · `Keypad5` · `Keypad6` · `Keypad7` · `Keypad8` · `Keypad9` · `KeypadDecimal` · `KeypadEqual` · `Menu` · `LeftControl` · `LeftShift` · `LeftAlt` · `LeftSuper` · `RightControl` · `RightShift` · `RightAlt` · `RightSuper`

## PhysicalKey

```cpp
enum class PhysicalKey : std::uint16_t
```

Layout-independent positions labelled by the corresponding US keyboard key. Unknown means the backend could not identify a supported position.

`Unknown` · `A` · `B` · `C` · `D` · `E` · `F` · `G` · `H` · `I` · `J` · `K` · `L` · `M` · `N` · `O` · `P` · `Q` · `R` · `S` · `T` · `U` · `V` · `W` · `X` · `Y` · `Z` · `Digit0` · `Digit1` · `Digit2` · `Digit3` · `Digit4` · `Digit5` · `Digit6` · `Digit7` · `Digit8` · `Digit9` · `Enter` · `Escape` · `Backspace` · `Tab` · `Space` · `Minus` · `Equal` · `LeftBracket` · `RightBracket` · `Backslash` · `Semicolon` · `Apostrophe` · `Grave` · `Comma` · `Period` · `Slash` · `CapsLock` · `F1` · `F2` · `F3` · `F4` · `F5` · `F6` · `F7` · `F8` · `F9` · `F10` · `F11` · `F12` · `F13` · `F14` · `F15` · `F16` · `F17` · `F18` · `F19` · `F20` · `F21` · `F22` · `F23` · `F24` · `PrintScreen` · `ScrollLock` · `Pause` · `Insert` · `Home` · `PageUp` · `Delete` · `End` · `PageDown` · `Right` · `Left` · `Down` · `Up` · `NumLock` · `KeypadDivide` · `KeypadMultiply` · `KeypadSubtract` · `KeypadAdd` · `KeypadEnter` · `Keypad0` · `Keypad1` · `Keypad2` · `Keypad3` · `Keypad4` · `Keypad5` · `Keypad6` · `Keypad7` · `Keypad8` · `Keypad9` · `KeypadDecimal` · `KeypadEqual` · `Menu` · `LeftControl` · `LeftShift` · `LeftAlt` · `LeftSuper` · `RightControl` · `RightShift` · `RightAlt` · `RightSuper`

## KeyName

```cpp
std::string_view KeyName(Key key) noexcept
```

English label with static lifetime. Returns "Unknown" for an unmapped key.

```cpp
std::string_view KeyName(PhysicalKey key) noexcept
```

English US-position label with static lifetime, or "Unknown".

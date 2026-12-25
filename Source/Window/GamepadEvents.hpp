#pragma once

#include <Dune/Window/Gamepad.hpp>

namespace dune::detail {
// Compare the standard profile in one place. Keep physical button order stable
// across native backends and deliver changed buttons before changed axes.
template <class Emit>
void ApplyGamepadSample(GamepadState &state, Flags<GamepadButton> buttons, const std::array<float, 6> &axes,
                        Emit &&emit) {
  if (state.buttons != buttons) {
    constexpr std::array order{ GamepadButton::South,        GamepadButton::East,
                                GamepadButton::West,         GamepadButton::North,
                                GamepadButton::Left,         GamepadButton::Right,
                                GamepadButton::Up,           GamepadButton::Down,
                                GamepadButton::LeftShoulder, GamepadButton::RightShoulder,
                                GamepadButton::LeftStick,    GamepadButton::RightStick,
                                GamepadButton::Menu,         GamepadButton::Options };
    for (auto button : order) {
      const bool pressed = buttons.Contains(button);
      if (pressed != state.buttons.Contains(button)) {
        emit(EventGamepadButton{ state.id, button, pressed });
        state.buttons.Set(button, pressed);
      }
    }
  }
  for (std::size_t i = 0; i < axes.size(); ++i) {
    if (axes[i] != state.axes[i]) {
      emit(EventGamepadAxis{ state.id, static_cast<GamepadAxis>(i), axes[i] });
      state.axes[i] = axes[i];
    }
  }
}
} // namespace dune::detail

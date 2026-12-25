#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include <Dune/Core/Error.hpp>
#include <Dune/Core/Flags.hpp>
#include <Dune/Core/Time.hpp>
#include <Dune/Window/Export.hpp>

namespace dune {
/// @addtogroup Window
/// @{

/// Controller identity, valid from connection until removal or final window destruction.
using GamepadId = std::uint64_t;
/// Physical button positions on the standard extended profile.
enum class GamepadButton : unsigned {
  South = 1,           ///< Lower face button.
  East = 2,            ///< Right face button.
  West = 4,            ///< Left face button.
  North = 8,           ///< Upper face button.
  Up = 16,             ///< D-pad up.
  Down = 32,           ///< D-pad down.
  Left = 64,           ///< D-pad left.
  Right = 128,         ///< D-pad right.
  LeftShoulder = 256,  ///< Upper left bumper.
  RightShoulder = 512, ///< Upper right bumper.
  LeftStick = 1024,    ///< Left stick click.
  RightStick = 2048,   ///< Right stick click.
  Menu = 4096,         ///< Primary menu button.
  Options = 8192       ///< Secondary menu button.
};
/// Sticks use [-1,1], pointing right and down for positive values. Triggers use [0,1].
enum class GamepadAxis { LeftX, LeftY, RightX, RightY, LeftTrigger, RightTrigger };

/// Asymmetric raw range and normalized dead zone for a centered axis.
struct AxisCalibration {
  float minimum = -1;    ///< Value at negative travel.
  float center = 0;      ///< Measured rest position.
  float maximum = 1;     ///< Value at positive travel.
  float deadZone = 0.1f; ///< Ignore this fraction of each half of the travel.
  bool inverted = false; ///< Reverse after calibration.
};

/// Piecewise-linear normalization. Saturate outside the calibrated range.
/// Invalid ranges, dead zones outside [0,1) and nonfinite inputs have no result.
[[nodiscard]] inline std::optional<float> NormalizeAxis(float sample,
                                                        AxisCalibration calibration = {}) noexcept {
  auto [minimum, center, maximum, deadZone, inverted] = calibration;
  if (!(minimum < center && center < maximum && deadZone >= 0 && deadZone < 1) || !std::isfinite(minimum) ||
      !std::isfinite(maximum) || !std::isfinite(sample)) {
    return std::nullopt;
  }

  double delta = static_cast<double>(sample) - center;
  double extent = delta < 0 ? static_cast<double>(center) - minimum : static_cast<double>(maximum) - center;
  double scaled = std::clamp(delta / extent, -1.0, 1.0);
  if (std::abs(scaled) <= deadZone) {
    return 0.f;
  }
  double magnitude = (std::abs(scaled) - deadZone) / (1.0 - deadZone);
  return static_cast<float>(std::copysign(magnitude, inverted ? -scaled : scaled));
}

/// Latest normalized OS readings with the standard button mapping, before user calibration.
struct GamepadState {
  GamepadId id{};
  std::string name; ///< Device label. May be shared by multiple devices.
  Flags<GamepadButton> buttons;
  std::array<float, 6> axes{}; ///< Indexed by GamepadAxis.
  bool vibration{};            ///< A haptic output is advertised by the controller.
  /// Current value of a valid axis.
  [[nodiscard]] float Axis(GamepadAxis axis) const {
    return axes.at(static_cast<std::size_t>(axis));
  }
};

/// Main thread only, with a live window. Refresh controller state and queue changes.
/// New devices can take a polling interval to appear. An empty snapshot means no
/// mapped devices were found. Backends without controller support return Unsupported.
[[nodiscard]] DUNE_WINDOW_API std::expected<std::vector<GamepadState>, Error> Gamepads();
/// Main thread only. Request a pulse of (0,5] seconds at intensity [0,1].
/// Requires a connected device with haptic output. On Linux, vibration requires a writable evdev sibling.
[[nodiscard]] DUNE_WINDOW_API std::expected<void, Error> Vibrate(GamepadId id, float intensity,
                                                                 Seconds duration);

/// One controller appeared or disappeared.
struct EventGamepadConnection {
  GamepadId id;
  bool connected;
};
/// A mapped button changed state.
struct EventGamepadButton {
  GamepadId id;
  GamepadButton button;
  bool pressed;
};
/// An analog input changed its normalized value.
struct EventGamepadAxis {
  GamepadId id;
  GamepadAxis axis;
  float value;
};
/// @}
} // namespace dune

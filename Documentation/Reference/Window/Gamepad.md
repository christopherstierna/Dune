# Gamepad · Dune Window

[API index](../README.md) · [Window guide](../../Modules/Window.md) · [Input/Gamepad example](../../../Examples/Input/Gamepad.cpp)

Link `Dune::Window` and include [`<Dune/Window/Gamepad.hpp>`](../../../Include/Dune/Window/Gamepad.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## GamepadId

```cpp
using GamepadId = std::uint64_t
```

Controller identity, valid from connection until removal or final window destruction.

## GamepadButton

```cpp
enum class GamepadButton : unsigned
```

Physical button positions on the standard extended profile.

| Enumerator | Contract |
| --- | --- |
| `South = 1` | Lower face button. |
| `East = 2` | Right face button. |
| `West = 4` | Left face button. |
| `North = 8` | Upper face button. |
| `Up = 16` | D-pad up. |
| `Down = 32` | D-pad down. |
| `Left = 64` | D-pad left. |
| `Right = 128` | D-pad right. |
| `LeftShoulder = 256` | Upper left bumper. |
| `RightShoulder = 512` | Upper right bumper. |
| `LeftStick = 1024` | Left stick click. |
| `RightStick = 2048` | Right stick click. |
| `Menu = 4096` | Primary menu button. |
| `Options = 8192` | Secondary menu button. |

## GamepadAxis

```cpp
enum class GamepadAxis
```

Sticks use [-1,1], pointing right and down for positive values. Triggers use [0,1].

`LeftX` · `LeftY` · `RightX` · `RightY` · `LeftTrigger` · `RightTrigger`

## AxisCalibration

```cpp
struct AxisCalibration
```

Asymmetric raw range and normalized dead zone for a centered axis.

| Member | Contract |
| --- | --- |
| `float minimum = -1` | Value at negative travel. |
| `float center = 0` | Measured rest position. |
| `float maximum = 1` | Value at positive travel. |
| `float deadZone = 0.1f` | Ignore this fraction of each half of the travel. |
| `bool inverted = false` | Reverse after calibration. |

## NormalizeAxis

```cpp
inline std::optional<float> NormalizeAxis(float sample, AxisCalibration calibration = {}) noexcept
```

Piecewise-linear normalization. Saturate outside the calibrated range. Invalid ranges, dead zones outside [0,1) and nonfinite inputs have no result.

## GamepadState

```cpp
struct GamepadState
```

Latest normalized OS readings with the standard button mapping, before user calibration.

| Member | Contract |
| --- | --- |
| `GamepadId id{}` | Stable until disconnection. |
| `std::string name` | Device label. May be shared by multiple devices. |
| `Flags<GamepadButton> buttons` | Buttons held in this snapshot. |
| `std::array<float, 6> axes{}` | Indexed by GamepadAxis. |
| `bool vibration{}` | A haptic output is advertised by the controller. |
| `float Axis(GamepadAxis axis) const` | Current value of a valid axis. |

## Gamepads

```cpp
std::expected<std::vector<GamepadState>, Error> Gamepads()
```

Main thread only, with a live window. Refresh controller state and queue changes. New devices can take a polling interval to appear. An empty snapshot means no mapped devices were found. Backends without controller support return Unsupported.

## Vibrate

```cpp
std::expected<void, Error> Vibrate(GamepadId id, float intensity, Seconds duration)
```

Main thread only. Request a pulse of (0,5] seconds at intensity [0,1]. Requires a connected device with haptic output. On Linux, vibration requires a writable evdev sibling.

## EventGamepadConnection

```cpp
struct EventGamepadConnection
```

One controller appeared or disappeared.

| Member | Contract |
| --- | --- |
| `GamepadId id` | Source controller. |
| `bool connected` | True for arrival and false for removal. |

## EventGamepadButton

```cpp
struct EventGamepadButton
```

A mapped button changed state.

| Member | Contract |
| --- | --- |
| `GamepadId id` | Source controller. |
| `GamepadButton button` | Button whose state changed. |
| `bool pressed` | True for press, false for release. |

## EventGamepadAxis

```cpp
struct EventGamepadAxis
```

An analog input changed its normalized value.

| Member | Contract |
| --- | --- |
| `GamepadId id` | Source controller. |
| `GamepadAxis axis` | Analog control that moved. |
| `float value` | Stick in [-1,1] or trigger in [0,1]. |

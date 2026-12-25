#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <Dune/Core/Flags.hpp>
#include <Dune/Core/Geometry.hpp>
#include <Dune/Core/Time.hpp>
#include <Dune/Window/Export.hpp>
#include <Dune/Window/Gamepad.hpp>

namespace dune {
namespace detail {
class WindowPeer;
}

/// @addtogroup Window
/// @{

/// Stable within a process. Zero denotes an application-wide event.
using WindowId = std::uint64_t;
/// Physical keyboard position in the active backend's native numbering.
using ScanCode = std::uint32_t;

/// Depressed modifier categories.
enum class Modifier : unsigned {
  Shift = 1,    ///< Either shift key.
  Control = 2,  ///< Either control key.
  Alt = 4,      ///< Alt or Option.
  Super = 8,    ///< Command or system key.
  CapsLock = 16 ///< Caps Lock active.
};

/// Mouse buttons in portable order.
enum class MouseButton { Left, Right, Middle, Back, Forward, Other };

/// The window acquired its native resources.
struct EventWindowCreated {};
/// The user requested a close. The application still owns the window.
struct EventWindowCloseRequest {};
/// The application was asked to exit.
struct EventQuit {};
/// Content dimensions changed.
struct EventWindowResized {
  Size2u size;        ///< Logical units.
  Size2u framebuffer; ///< Physical pixels.
};
/// New top-left position in desktop coordinates.
struct EventWindowMoved {
  Point2i position;
};
/// Keyboard focus was gained or lost.
struct EventFocus {
  bool focused;
};
/// Changed number of physical pixels per logical unit.
struct EventScaleChanged {
  float scale;
};
/// Refresh the monitor list after changes to connections, modes or arrangement.
struct EventMonitorsChanged {};
/// Application foreground or background transition.
struct EventActivation {
  bool active;
};
/// Keyboard transition. Use EventText for entering text, including composed characters.
struct EventKey {
  ScanCode scanCode;         ///< Native physical key.
  std::uint32_t keyCode;     ///< Native logical key or unmodified Unicode scalar. See the backend guide.
  Flags<Modifier> modifiers; ///< State at the transition.
  bool pressed;              ///< False on release.
  bool repeated;             ///< Key repeat when identified by the OS.
};
/// Committed UTF-8 input.
struct EventText {
  std::string text;
};
/// UTF-8 pre-edit text. Empty clears the composition.
struct EventComposition {
  std::string text;
};
/// Pointer location relative to the upper left of the content.
struct EventMouseMoved {
  Point2f position; ///< Logical units.
  Vector2f delta;   ///< Movement since the last sample.
};
/// A physical button changed state.
struct EventMouseButton {
  MouseButton button;
  bool pressed;
  Point2f position;
};
/// Wheel motion. Positive y scrolls up.
struct EventScroll {
  Vector2f delta; ///< Wheel steps or precise logical units.
  bool precise;   ///< High resolution trackpad or equivalent.
};
/// Local file paths accepted by the window. Linux accepts copy drops of
/// absolute local file URIs. The paths are untrusted and may no longer exist.
struct EventFilesDropped {
  std::vector<std::filesystem::path> paths;
};

/// State of one touch contact.
enum class TouchPhase { Began, Moved, Ended, Cancelled };
/// Position normalized to [0,1] with the top-left at zero. AppKit reports the touch
/// device, Windows the mapped display and Linux the client area at contact begin.
struct EventTouch {
  std::uintptr_t contact; ///< Stable within the current sequence.
  TouchPhase phase;
  Point2f position;
};
/// Tablet sample in logical window coordinates. On Windows hover and release
/// have zero pressure. Unsupported pressure or tilt axes also report zero.
struct EventPen {
  Point2f position;
  float pressure; ///< Fraction of maximum pressure.
  Vector2f tilt;  ///< Native normalized stylus tilt.
};

/// Self-contained event. Test for a payload before visiting the result of PollEvent().
class Event {
public:
  /// One alternative per supported notification. Empty events hold std::monostate.
  using Payload =
      std::variant<std::monostate, EventWindowCreated, EventWindowCloseRequest, EventQuit, EventWindowResized,
                   EventWindowMoved, EventFocus, EventScaleChanged, EventMonitorsChanged, EventActivation,
                   EventKey, EventText, EventComposition, EventMouseMoved, EventMouseButton, EventScroll,
                   EventFilesDropped, EventGamepadConnection, EventGamepadButton, EventGamepadAxis,
                   EventTouch, EventPen>;

  /// Empty event, as returned when no event is available.
  Event() = default;
  /// Record a payload and its originating window using a monotonic timestamp.
  Event(WindowId id, Payload payload) : id(id), timestamp(Clock::now()), payload(std::move(payload)) {}
  /// Source window or zero for process-wide notifications.
  [[nodiscard]] WindowId Window() const noexcept {
    return id;
  }
  /// Time the notification entered Dune.
  [[nodiscard]] Clock::time_point Timestamp() const noexcept {
    return timestamp;
  }
  /// Whether this event has a payload.
  [[nodiscard]] explicit operator bool() const noexcept {
    return payload.index() != 0;
  }
  /// Whether T is the active alternative.
  template <class T> [[nodiscard]] bool IsType() const noexcept {
    return std::holds_alternative<T>(payload);
  }
  /// Pointer to the contained value, or null on mismatch. Lifetime follows this event.
  template <class T> [[nodiscard]] const T *GetIf() const & noexcept {
    return std::get_if<T>(&payload);
  }
  template <class T> const T *GetIf() const && = delete;
  /// Dispatch an exhaustive visitor, including the empty alternative.
  template <class Visitor> decltype(auto) Visit(Visitor &&visitor) const & {
    return std::visit(std::forward<Visitor>(visitor), payload);
  }

private:
  WindowId id{};
  Clock::time_point timestamp{};
  Payload payload;
};

/// Pump the native application on the main thread, returning an empty event if idle.
/// Both pumps throw std::runtime_error if their native connection fails.
[[nodiscard]] DUNE_WINDOW_API Event PollEvent();
/// Block until an event arrives. Returns empty when no Dune window exists.
[[nodiscard]] DUNE_WINDOW_API Event WaitEvent();

/// Per-window input snapshot updated during dispatch. Focus loss clears all pressed states.
class DUNE_WINDOW_API InputState {
public:
  /// Apply a notification, also useful for replaying a recorded sequence.
  void Apply(const Event &event);
  /// Check a native physical key.
  [[nodiscard]] bool Pressed(ScanCode key) const noexcept;
  /// Check a mouse button.
  [[nodiscard]] bool Pressed(MouseButton button) const noexcept;
  /// Last reported modifier mask, including standalone Wayland mask updates.
  [[nodiscard]] Flags<Modifier> Modifiers() const noexcept {
    return modifiers;
  }
  /// Last known position in window coordinates.
  [[nodiscard]] Point2f MousePosition() const noexcept {
    return position;
  }

private:
  friend class detail::WindowPeer;
  std::vector<ScanCode> keys;
  std::array<bool, 6> buttons{};
  Flags<Modifier> modifiers;
  Point2f position{};
};
/// @}
} // namespace dune

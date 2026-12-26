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
#include <Dune/Window/Keyboard.hpp>
#include <Dune/Window/Services.hpp>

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
  Shift = 1,     ///< Either shift key.
  Control = 2,   ///< Either control key.
  Alt = 4,       ///< Alt or Option.
  Super = 8,     ///< Command or system key.
  CapsLock = 16, ///< Caps Lock active.
#ifdef __APPLE__
  Primary = Super ///< Conventional shortcut modifier, Command on macOS.
#else
  Primary = Control ///< Conventional shortcut modifier, Control on Windows and Linux.
#endif
};

/// Mouse buttons in portable order.
enum class MouseButton { Left, Right, Middle, Back, Forward, Other };

/// Stable application-defined action identifier. Zero is reserved for menu structure.
using CommandId = std::uint64_t;
/// A command selected by shortcut, menu or explicit invocation. Window zero denotes application scope.
struct EventCommand {
  CommandId id; ///< Selected action.
};
/// A system tray or status item click, delivered at application scope.
struct EventTrayClick {
  std::uint64_t id;   ///< Source TrayIcon::Id().
  MouseButton button; ///< Reported mouse button or Left for primary activation.
};
/// The system clipboard changed. Query formats again, content may have changed more than once.
struct EventClipboardChanged {};

/// The window acquired its native resources.
struct EventWindowCreated {};
/// The user requested a close. The application still owns the window.
struct EventWindowCloseRequest {};
/// A pending Window::RequestRedraw() is ready to draw.
struct EventWindowRedraw {};
/// Native content needs repainting. Wayland reports a new backing surface.
struct EventWindowExposed {};
/// Native minimization observed. Unavailable on Wayland.
struct EventWindowMinimized {};
/// Returned from minimized state. Unavailable on Wayland.
struct EventWindowRestored {};
/// The application was asked to exit.
struct EventQuit {};
/// Content dimensions changed.
struct EventWindowResized {
  Size2u size;        ///< Logical units.
  Size2u framebuffer; ///< Physical pixels.
};
/// New top-left position in desktop coordinates.
struct EventWindowMoved {
  Point2i position; ///< Desktop origin in screen coordinates.
};
/// Keyboard focus was gained or lost.
struct EventFocus {
  bool focused; ///< True on focus gain.
};
/// Changed number of physical pixels per logical unit.
struct EventScaleChanged {
  float scale; ///< Backing pixels per logical unit.
};
/// Refresh the monitor list after changes to connections, modes or arrangement.
struct EventMonitorsChanged {};
/// Application foreground or background transition.
struct EventActivation {
  bool active; ///< True on activation.
};
/// Keyboard transition. Use EventText for entering text, including composed characters.
struct EventKey {
  ScanCode scanCode;         ///< Native physical key.
  std::uint32_t keyCode;     ///< Native logical key or unmodified Unicode scalar. See the backend guide.
  Flags<Modifier> modifiers; ///< State at the transition.
  bool pressed;              ///< False on release.
  bool repeated;             ///< Key repeat when identified by the OS.
  Key key = Key::Unknown;    ///< Portable logical key in the current layout.
  PhysicalKey physical = PhysicalKey::Unknown; ///< Portable position independent of layout.
};
/// A configurable logical or physical press with exact modifiers. Caps Lock is
/// ignored unless requested. Unknown keys, releases and (by default) repeats never match.
struct Shortcut {
  std::variant<Key, PhysicalKey> key{}; ///< Choose a logical key or a position.
  Flags<Modifier> modifiers{};          ///< Required combination, e.g. Modifier::Primary.
  bool allowRepeat{};                   ///< Accept repeated presses in addition to the first.

  /// Test a single transition without consulting live keyboard state.
  [[nodiscard]] constexpr bool Matches(const EventKey &event) const noexcept {
    auto active = event.modifiers;
    if (!modifiers.Contains(Modifier::CapsLock)) {
      active.Set(Modifier::CapsLock, false);
    }
    if (!event.pressed || (event.repeated && !allowRepeat) || active != modifiers) {
      return false;
    }
    if (const auto *logical = std::get_if<Key>(&key)) {
      return event.key != Key::Unknown && event.key == *logical;
    }
    return event.physical != PhysicalKey::Unknown && event.physical == std::get<PhysicalKey>(key);
  }
};
/// Committed UTF-8 input.
struct EventText {
  std::string text; ///< Append these bytes to the document.
};
/// UTF-8 pre-edit text. Empty clears the composition.
struct EventComposition {
  std::string text; ///< Replace the transient preview with this text.
};
/// Pointer location relative to the upper left of the content.
struct EventMouseMoved {
  Point2f position; ///< Logical units.
  Vector2f delta;   ///< Movement since the last sample.
};
/// A physical button changed state.
struct EventMouseButton {
  MouseButton button; ///< Button that changed.
  bool pressed;       ///< True for press, false for release.
  Point2f position;   ///< Logical client coordinates at the transition.
};
/// Wheel motion. Positive y scrolls up.
struct EventScroll {
  Vector2f delta; ///< Wheel steps or precise logical units.
  bool precise;   ///< High resolution trackpad or equivalent.
};
/// Local file paths accepted by the window. Linux accepts copy drops of
/// absolute local file URIs. The paths are untrusted and may no longer exist.
struct EventFilesDropped {
  std::vector<std::filesystem::path> paths; ///< Owned local names, in drop order.
};

/// State of one touch contact.
enum class TouchPhase { Began, Moved, Ended, Cancelled };
/// Position normalized to [0,1] with the top-left at zero. AppKit reports the touch
/// device, Windows the mapped display and Linux the client area at contact begin.
struct EventTouch {
  std::uintptr_t contact; ///< Stable within the current sequence.
  TouchPhase phase;       ///< Current step in this contact.
  Point2f position;       ///< Normalized coordinates relative to the contact surface.
  bool indirect{};        ///< True for an indirect surface such as an AppKit trackpad.
};
/// Tablet sample in logical window coordinates. On Windows hover and release
/// have zero pressure. Unsupported pressure or tilt axes also report zero.
struct EventPen {
  Point2f position; ///< Tip location in logical client units.
  float pressure;   ///< Fraction of maximum pressure.
  Vector2f tilt;    ///< Native normalized stylus tilt.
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
                   EventTouch, EventPen, EventWindowRedraw, EventWindowExposed, EventWindowMinimized,
                   EventWindowRestored, EventCommand, EventTrayClick, EventClipboardChanged,
                   EventAppearanceChanged, EventNotification>;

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

/// Outcome of a timed event wait.
enum class WaitStatus {
  Event,   ///< A queued event was delivered.
  Timeout, ///< The deadline expired.
  Wake,    ///< A worker or the application signalled WakeEventLoop().
  Closed   ///< No live window remains.
};
/// A timed wait owns the delivered event. Other outcomes leave it empty.
struct EventWaitResult {
  WaitStatus status; ///< Reason for returning.
  Event event;       ///< Nonempty only for WaitStatus::Event.
};
/// Wait on the main thread until the steady deadline. Queued events take
/// precedence over a pending wake and an expired deadline, in that order.
/// Like WaitEvent(), throws std::runtime_error for a failed native connection.
[[nodiscard]] DUNE_WINDOW_API EventWaitResult WaitEventUntil(Clock::time_point deadline);
/// Relative equivalent of WaitEventUntil(). Nonpositive durations and NaN
/// expire immediately. Positive durations beyond the clock range saturate.
[[nodiscard]] DUNE_WINDOW_API EventWaitResult WaitEventFor(Seconds duration);
/// Signal a timed wait from any thread. Signals coalesce until consumed.
/// Has no effect without a live window. PollEvent and WaitEvent deliver only
/// events and do not consume the signal. Never dispatches events on the caller.
DUNE_WINDOW_API void WakeEventLoop() noexcept;

/// Per-window input snapshot updated during dispatch. Focus loss clears all pressed states.
class DUNE_WINDOW_API InputState {
public:
  /// Apply a notification, also useful for replaying a recorded sequence.
  void Apply(const Event &event);
  /// Check a native physical key.
  [[nodiscard]] bool Pressed(ScanCode key) const noexcept;
  /// Whether any held key was pressed with this logical value. Unknown returns false.
  [[nodiscard]] bool Pressed(Key key) const noexcept;
  /// Whether this physical position is held. Unknown returns false.
  [[nodiscard]] bool Pressed(PhysicalKey key) const noexcept;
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
  std::vector<EventKey> keys;
  std::array<bool, 6> buttons{};
  Flags<Modifier> modifiers;
  Point2f position{};
};
/// @}
} // namespace dune

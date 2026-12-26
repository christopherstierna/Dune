# Event · Dune Window

[API index](../README.md) · [Window guide](../../Modules/Window.md) · [Window/BasicWindow example](../../../Examples/Window/BasicWindow.cpp)

Link `Dune::Window` and include [`<Dune/Window/Event.hpp>`](../../../Include/Dune/Window/Event.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## WindowId

```cpp
using WindowId = std::uint64_t
```

Stable within a process. Zero denotes an application-wide event.

## ScanCode

```cpp
using ScanCode = std::uint32_t
```

Physical keyboard position in the active backend's native numbering.

## Modifier

```cpp
enum class Modifier : unsigned
```

Depressed modifier categories.

| Enumerator | Contract |
| --- | --- |
| `Shift = 1` | Either shift key. |
| `Control = 2` | Either control key. |
| `Alt = 4` | Alt or Option. |
| `Super = 8` | Command or system key. |
| `CapsLock = 16` | Caps Lock active. |
| `Primary` | Alias for Super on macOS and Control on Windows and Linux. |

## MouseButton

```cpp
enum class MouseButton
```

Mouse buttons in portable order.

`Left` · `Right` · `Middle` · `Back` · `Forward` · `Other`

## CommandId

```cpp
using CommandId = std::uint64_t
```

Stable application-defined action identifier. Zero is reserved for menu structure.

## EventCommand

```cpp
struct EventCommand
```

A command selected by shortcut, menu or explicit invocation. Window zero denotes application scope.

| Member | Contract |
| --- | --- |
| `CommandId id` | Selected action. |

## EventTrayClick

```cpp
struct EventTrayClick
```

A system tray or status item click, delivered at application scope.

| Member | Contract |
| --- | --- |
| `std::uint64_t id` | Source TrayIcon::Id(). |
| `MouseButton button` | Reported mouse button or Left for primary activation. |

## EventClipboardChanged

```cpp
struct EventClipboardChanged
```

The system clipboard changed. Query formats again, content may have changed more than once.

## EventWindowCreated

```cpp
struct EventWindowCreated
```

The window acquired its native resources.

## EventWindowCloseRequest

```cpp
struct EventWindowCloseRequest
```

The user requested a close. The application still owns the window.

## EventWindowRedraw

```cpp
struct EventWindowRedraw
```

A pending Window::RequestRedraw() is ready to draw.

## EventWindowExposed

```cpp
struct EventWindowExposed
```

Native content needs repainting. Wayland reports a new backing surface.

## EventWindowMinimized

```cpp
struct EventWindowMinimized
```

Native minimization observed. Unavailable on Wayland.

## EventWindowRestored

```cpp
struct EventWindowRestored
```

Returned from minimized state. Unavailable on Wayland.

## EventQuit

```cpp
struct EventQuit
```

The application was asked to exit.

## EventWindowResized

```cpp
struct EventWindowResized
```

Content dimensions changed.

| Member | Contract |
| --- | --- |
| `Size2u size` | Logical units. |
| `Size2u framebuffer` | Physical pixels. |

## EventWindowMoved

```cpp
struct EventWindowMoved
```

New top-left position in desktop coordinates.

| Member | Contract |
| --- | --- |
| `Point2i position` | Desktop origin in screen coordinates. |

## EventFocus

```cpp
struct EventFocus
```

Keyboard focus was gained or lost.

| Member | Contract |
| --- | --- |
| `bool focused` | True on focus gain. |

## EventScaleChanged

```cpp
struct EventScaleChanged
```

Changed number of physical pixels per logical unit.

| Member | Contract |
| --- | --- |
| `float scale` | Backing pixels per logical unit. |

## EventMonitorsChanged

```cpp
struct EventMonitorsChanged
```

Refresh the monitor list after changes to connections, modes or arrangement.

## EventActivation

```cpp
struct EventActivation
```

Application foreground or background transition.

| Member | Contract |
| --- | --- |
| `bool active` | True on activation. |

## EventKey

See [Shortcuts](../../../Examples/Input/Shortcuts.cpp) for physical and logical bindings. Consume committed [text input](../../../Examples/Input/TextInput.cpp) separately.

```cpp
struct EventKey
```

Keyboard transition. Use EventText for entering text, including composed characters.

| Member | Contract |
| --- | --- |
| `ScanCode scanCode` | Native physical key. |
| `std::uint32_t keyCode` | Native logical key or unmodified Unicode scalar. See the backend guide. |
| `Flags<Modifier> modifiers` | State at the transition. |
| `bool pressed` | False on release. |
| `bool repeated` | Key repeat when identified by the OS. |
| `Key key = Key::Unknown` | Portable logical key in the current layout. |
| `PhysicalKey physical = PhysicalKey::Unknown` | Portable position independent of layout. |

## Shortcut

```cpp
struct Shortcut
```

A configurable logical or physical press with exact modifiers. Caps Lock is ignored unless requested. Unknown keys, releases and (by default) repeats never match.

| Member | Contract |
| --- | --- |
| `std::variant<Key, PhysicalKey> key{}` | Choose a logical key or a position. |
| `Flags<Modifier> modifiers{}` | Required combination, e.g. Modifier::Primary. |
| `bool allowRepeat{}` | Accept repeated presses in addition to the first. |
| `constexpr bool Matches(const EventKey &event) const noexcept` | Test a single transition without consulting live keyboard state. |

## EventText

```cpp
struct EventText
```

Committed UTF-8 input.

| Member | Contract |
| --- | --- |
| `std::string text` | Append these bytes to the document. |

## EventComposition

```cpp
struct EventComposition
```

UTF-8 pre-edit text. Empty clears the composition.

| Member | Contract |
| --- | --- |
| `std::string text` | Replace the transient preview with this text. |

## EventMouseMoved

```cpp
struct EventMouseMoved
```

Pointer location relative to the upper left of the content.

| Member | Contract |
| --- | --- |
| `Point2f position` | Logical units. |
| `Vector2f delta` | Movement since the last sample. |

## EventMouseButton

```cpp
struct EventMouseButton
```

A physical button changed state.

| Member | Contract |
| --- | --- |
| `MouseButton button` | Button that changed. |
| `bool pressed` | True for press, false for release. |
| `Point2f position` | Logical client coordinates at the transition. |

## EventScroll

```cpp
struct EventScroll
```

Wheel motion. Positive y scrolls up.

| Member | Contract |
| --- | --- |
| `Vector2f delta` | Wheel steps or precise logical units. |
| `bool precise` | High resolution trackpad or equivalent. |

## EventFilesDropped

```cpp
struct EventFilesDropped
```

Local file paths accepted by the window. Linux accepts copy drops of absolute local file URIs. The paths are untrusted and may no longer exist.

| Member | Contract |
| --- | --- |
| `std::vector<std::filesystem::path> paths` | Owned local names, in drop order. |

## TouchPhase

```cpp
enum class TouchPhase
```

State of one touch contact.

`Began` · `Moved` · `Ended` · `Cancelled`

## EventTouch

```cpp
struct EventTouch
```

Position normalized to [0,1] with the top-left at zero. AppKit reports the touch device, Windows the mapped display and Linux the client area at contact begin.

| Member | Contract |
| --- | --- |
| `std::uintptr_t contact` | Stable within the current sequence. |
| `TouchPhase phase` | Current step in this contact. |
| `Point2f position` | Normalized coordinates relative to the contact surface. |
| `bool indirect{}` | True for an indirect surface such as an AppKit trackpad. |

## EventPen

```cpp
struct EventPen
```

Tablet sample in logical window coordinates. On Windows hover and release have zero pressure. Unsupported pressure or tilt axes also report zero.

| Member | Contract |
| --- | --- |
| `Point2f position` | Tip location in logical client units. |
| `float pressure` | Fraction of maximum pressure. |
| `Vector2f tilt` | Native normalized stylus tilt. |

## Event

```cpp
class Event
```

Self-contained event. Test for a payload before visiting the result of PollEvent().

| Member | Contract |
| --- | --- |
| `using Payload = std::variant<std::monostate, EventWindowCreated, EventWindowCloseRequest, EventQuit, EventWindowResized, EventWindowMoved, EventFocus, EventScaleChanged, EventMonitorsChanged, EventActivation, EventKey, EventText, EventComposition, EventMouseMoved, EventMouseButton, EventScroll, EventFilesDropped, EventGamepadConnection, EventGamepadButton, EventGamepadAxis, EventTouch, EventPen, EventWindowRedraw, EventWindowExposed, EventWindowMinimized, EventWindowRestored, EventCommand, EventTrayClick, EventClipboardChanged, EventAppearanceChanged, EventNotification>` | One alternative per supported notification. Empty events hold std::monostate. |
| `Event() = default` | Empty event, as returned when no event is available. |
| `Event(WindowId id, Payload payload)` | Record a payload and its originating window using a monotonic timestamp. |
| `WindowId Window() const noexcept` | Source window or zero for process-wide notifications. |
| `Clock::time_point Timestamp() const noexcept` | Time the notification entered Dune. |
| `explicit operator bool() const noexcept` | Whether this event has a payload. |
| `template <class T> bool IsType() const noexcept` | Whether T is the active alternative. |
| `template <class T> const T *GetIf() const & noexcept` | Pointer to the contained value, or null on mismatch. Lifetime follows this event. |
| `template <class T> const T *GetIf() const && = delete` | Deleted overload. |
| `template <class Visitor> decltype(auto) Visit(Visitor &&visitor) const &` | Dispatch an exhaustive visitor, including the empty alternative. |

## PollEvent

Use this on the main thread to drain input before drawing each frame, as in [The Crossing](../../../Examples/Renderer/Showcase.cpp). An empty event ends the drain, so the render loop can continue. For an idle application use [WaitEvent](#waitevent) to avoid spinning.

```cpp
Event PollEvent()
```

Pump the native application on the main thread, returning an empty event if idle. Both pumps throw std::runtime_error if their native connection fails.

## WaitEvent

Use this for an idle app like [BasicWindow](../../../Examples/Window/BasicWindow.cpp). The main thread sleeps until it can deliver a queued event. A close request leaves the owner alive. Route by `event.Window()` and leave the loop to destroy the owner. Native connection errors throw `std::runtime_error`. For worker signals and deadlines use [WaitEventUntil](#waiteventuntil).

```cpp
Event WaitEvent()
```

Block until an event arrives. Returns empty when no Dune window exists.

## WaitStatus

```cpp
enum class WaitStatus
```

Outcome of a timed event wait.

| Enumerator | Contract |
| --- | --- |
| `Event` | A queued event was delivered. |
| `Timeout` | The deadline expired. |
| `Wake` | A worker or the application signalled WakeEventLoop(). |
| `Closed` | No live window remains. |

## EventWaitResult

```cpp
struct EventWaitResult
```

A timed wait owns the delivered event. Other outcomes leave it empty.

| Member | Contract |
| --- | --- |
| `WaitStatus status` | Reason for returning. |
| `Event event` | Nonempty only for WaitStatus::Event. |

## WaitEventUntil

See [scheduled animation](../../../Examples/Window/Animation.cpp). Recheck the clock while processing input, since a busy queue can delay the timeout.

```cpp
EventWaitResult WaitEventUntil(Clock::time_point deadline)
```

Wait on the main thread until the steady deadline. Queued events take precedence over a pending wake and an expired deadline, in that order. Like WaitEvent(), throws std::runtime_error for a failed native connection.

## WaitEventFor

```cpp
EventWaitResult WaitEventFor(Seconds duration)
```

Relative equivalent of WaitEventUntil(). Nonpositive durations and NaN expire immediately. Positive durations beyond the clock range saturate.

## WakeEventLoop

```cpp
void WakeEventLoop() noexcept
```

Signal a timed wait from any thread. Signals coalesce until consumed. Has no effect without a live window. PollEvent and WaitEvent deliver only events and do not consume the signal. Never dispatches events on the caller.

## InputState

```cpp
class InputState
```

Per-window input snapshot updated during dispatch. Focus loss clears all pressed states.

| Member | Contract |
| --- | --- |
| `void Apply(const Event &event)` | Apply a notification, also useful for replaying a recorded sequence. |
| `bool Pressed(ScanCode key) const noexcept` | Check a native physical key. |
| `bool Pressed(Key key) const noexcept` | Whether any held key was pressed with this logical value. Unknown returns false. |
| `bool Pressed(PhysicalKey key) const noexcept` | Whether this physical position is held. Unknown returns false. |
| `bool Pressed(MouseButton button) const noexcept` | Check a mouse button. |
| `Flags<Modifier> Modifiers() const noexcept` | Last reported modifier mask, including standalone Wayland mask updates. |
| `Point2f MousePosition() const noexcept` | Last known position in window coordinates. |

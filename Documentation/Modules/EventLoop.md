# Portable keys and timed event loops

Include [`<Dune/Window.hpp>`](../../Include/Dune/Window.hpp) and link `Dune::Window`. Run these examples from a desktop session. They need no optional modules.

```sh
cmake --preset core
cmake --build --preset core --target DuneInputShortcuts DuneInputTextInput DuneWindowAnimation
Build/Presets/core/Examples/DuneInputShortcuts
Build/Presets/core/Examples/DuneInputTextInput
Build/Presets/core/Examples/DuneWindowAnimation
```

## Bind an action

For a menu or an action shared across documents, [register commands](Commands.md) and handle `EventCommand`. The native pump consumes matching presses before ordinary key and text translation. The examples below match unregistered shortcuts directly against events.

Choose a [logical key or a physical position](../../Include/Dune/Window/Keyboard.hpp). A logical binding follows the layout. A physical binding uses the US label of a position, so a movement control stays under the same finger. On a French AZERTY keyboard, the US W position normally produces Z.

```cpp
using namespace dune;
Shortcut save{ Key::S, Modifier::Primary };
Shortcut saveAs{ Key::S, Flags{ Modifier::Primary } | Modifier::Shift };
Shortcut step{ PhysicalKey::W, {}, true };
if (const auto *key = event.GetIf<EventKey>()) {
  if (save.Matches(*key)) {
    Save();
  } else if (saveAs.Matches(*key)) {
    SaveAs();
  } else if (step.Matches(*key)) {
    MoveForward();
  }
}
```

[Shortcuts](../../Examples/Input/Shortcuts.cpp) prints both labels. Press F2 and a new key to replace the movement binding, then switch layouts and press the same position again. [TextInput](../../Examples/Input/TextInput.cpp) uses the primary modifier with C and V. Copy replaces the clipboard with sample text. Paste reports the byte count without printing clipboard contents. Command is primary on macOS, Control on Windows and Linux.

* `Shortcut::Matches` checks the press and modifier mask at the event. An extra Shift, Alt, Control or Super prevents a match. Caps Lock matters only when explicitly required. Repeat is off by default. Set `allowRepeat` for repeated actions. The desktop can reserve a key combination before dispatch.
* `KeyName` returns an English label with static lifetime. The portable set covers Latin A–Z, digits, common punctuation, navigation, modifiers, function and keypad keys. Unmapped symbols, including many non-Latin letters, return `Key::Unknown`. An unsupported physical position returns `PhysicalKey::Unknown`. Unknown bindings never match. Use committed UTF-8 [`EventText`](Window.md#mapping-inputs) for typed characters.
* AppKit uses virtual key positions and layout characters, Win32 uses extended scan codes and virtual keys, X11 and Wayland use XKB names, layouts and symbols. A missing XKB name can leave a position unknown. The native fields `scanCode` and `keyCode` retain their original meaning. Five-field aggregate construction still works and leaves both new fields unknown.
* To replay one window, feed its events in order to `InputState::Apply`. Keep the native scan code and both portable fields. `Pressed(Key)` remembers the logical value at initial press. A release uses the native scan code even if the layout changed. Focus loss clears all held input.

## Wait for input or a deadline

The main thread owns the shared queue. Use [`WaitEvent()`](../../Examples/Window/BasicWindow.cpp) for idle tools and [`PollEvent()`](../../Examples/Renderer/Webcam.hpp) to drain input between frames. Use [timed waits](../../Include/Dune/Window/Event.hpp) for a deadline or a worker signal. Do not mix in a separate native event consumer.

```cpp
using namespace std::chrono_literals;
auto [status, event] = dune::WaitEventFor(16ms);
if (status == dune::WaitStatus::Event) {
  Handle(event);
} else if (status == dune::WaitStatus::Timeout) {
  window.RequestRedraw();
}
```

`WaitEventUntil(deadline)` uses `dune::Clock`, a steady clock. Reuse an absolute deadline across unrelated input to avoid restarting a timer. `WaitEventFor(duration)` sets a new deadline on each call. Negative durations, zero and NaN expire immediately. Larger durations saturate at the latest representable deadline. The native dispatch time and scheduler can delay return. The pump also services earlier controller, key repeat and transfer deadlines.

| `WaitStatus` | Action |
| --- | --- |
| `Event` | Dispatch the owned `event` by window ID. Already queued events win over a pending signal or expired deadline. |
| `Wake` | Check the worker's synchronized result queue. A signal can arrive before or during a wait. Several signals may coalesce. |
| `Timeout` | The deadline has passed. An already expired deadline checks Dune's queue and signals without waiting for native traffic. Use `PollEvent()` to pump the OS without sleeping. |
| `Closed` | No windows remain. Creating a new window starts with no pending signals from the previous group. |

Only `Event` carries a nonempty payload. The [event-driven animation](../../Examples/Window/Animation.cpp) moves a marker in the title bar. Press Space to pause or resume. It checks the clock even after input, schedules a redraw, and waits indefinitely while paused. A loop that receives constant input should also check its work queue after handling events.

## Signal from a worker

Call `WakeEventLoop()` after publishing work through a mutex-protected queue or another synchronization mechanism. For a minimal runnable example, link `Dune::Window` and CMake's `Threads::Threads`.

```cpp
#include <chrono>
#include <iostream>
#include <thread>
#include <Dune/Window.hpp>

int main() {
  using namespace std::chrono_literals;
  dune::Window window{ "Waiting for a worker", 420, 200 };
  std::jthread worker([] {
    std::this_thread::sleep_for(100ms);
    dune::WakeEventLoop();
  });
  const auto deadline = dune::Clock::now() + 2s;
  for (;;) {
    auto [status, event] = dune::WaitEventUntil(deadline);
    if (status == dune::WaitStatus::Wake) {
      std::cout << "Worker finished\n";
      break;
    }
    if (status != dune::WaitStatus::Event || event.IsType<dune::EventQuit>() ||
        event.IsType<dune::EventWindowCloseRequest>()) {
      break;
    }
  }
  worker.join();
}
```

Expect `Worker finished` and automatic window closure. Keep all window and event dispatch calls on the main thread. A signal with no live windows is ignored. The ordinary `WaitEvent()` continues waiting for actual events, and neither it nor `PollEvent()` consumes a pending signal. The [live regression test](../../Tests/EventLoop.cpp) covers timing, two windows, worker wake and teardown.

## Redraw and exposure

Call `Window::RequestRedraw()` on the main thread. It queues one `EventWindowRedraw` per window until delivery. Destroying a window discards its pending notifications. Also repaint on `EventWindowExposed` and after size or scale changes. Check for zero framebuffer dimensions before drawing.

AppKit reports exposure and return from occlusion, Win32 reports paint requests and X11 reports the end of an exposure batch. Wayland retains the submitted content and signals exposure when a new blank backing buffer is attached. `EventWindowMinimized` and `EventWindowRestored` report entry into and return from minimization on AppKit, Win32 and X11 window managers exposing `WM_STATE`. Wayland has no reliable minimize observation. See the [backend capabilities](../Backends/Window.md) before relying on native state.

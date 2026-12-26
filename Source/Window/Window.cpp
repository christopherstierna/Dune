#include "Commands.hpp"
#include "Services.hpp"
#include "Tray.hpp"
#ifdef DUNE_WINDOW_GAMEPADS
#include "GamepadEvents.hpp"
#endif

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <deque>
#include <stdexcept>

namespace dune {
namespace {
thread_local bool windowThread = false;
// Workers never touch the FIFO, window counter or native peers. Arm the
// native wait atomically with the last check for an earlier signal.
enum class WakeState { Inactive, Ready, Waiting, Signalled };
std::atomic<WakeState> wake{ WakeState::Inactive };

struct Application {
  WindowId next = 1;
  std::size_t windows{};
  std::deque<Event> queue;
};

Application &App() {
  static Application app;
  return app;
}

void PumpDesktop(bool block, Clock::time_point deadline) {
  if (detail::PumpTray()) {
    deadline = std::min(deadline, Clock::now() + std::chrono::milliseconds{ 40 });
  }
  detail::Pump(block, detail::PumpServices(deadline));
}

enum class Mode { Poll, Block, Timed };

EventWaitResult Next(Mode mode, Clock::time_point deadline = Clock::time_point::max()) {
  if (!windowThread && wake.load() != WakeState::Inactive) {
    throw std::logic_error("Dispatch events on the window thread");
  }
  auto &app = App();
  for (;;) {
    if (!app.windows) {
      return { WaitStatus::Closed, {} };
    }
    if (!app.queue.empty()) {
      auto event = std::move(app.queue.front());
      app.queue.pop_front();
      if (event.IsType<EventWindowRedraw>()) {
        // A handler may schedule another redraw on every frame. Keep
        // advancing native input even when the FIFO never runs dry.
        PumpDesktop(false, deadline);
      }
      return { WaitStatus::Event, std::move(event) };
    }
    if (mode == Mode::Poll) {
      PumpDesktop(false, deadline);
      if (app.queue.empty()) {
        return { WaitStatus::Timeout, {} };
      }
    } else if (mode == Mode::Block) {
      PumpDesktop(true, deadline);
    } else {
      auto ready = WakeState::Ready;
      if (!wake.compare_exchange_strong(ready, WakeState::Waiting)) {
        wake.store(WakeState::Ready);
        return { WaitStatus::Wake, {} };
      }
      struct Disarm {
        ~Disarm() {
          auto waiting = WakeState::Waiting;
          wake.compare_exchange_strong(waiting, WakeState::Ready);
        }
      } disarm;
      if (Clock::now() >= deadline) {
        return { WaitStatus::Timeout, {} };
      }
      PumpDesktop(true, deadline);
    }
  }
}

bool ValidSize(Size2u size) {
  return size.x && size.y && size.x <= 32767 && size.y <= 32767;
}

auto Invalid(std::string message) {
  return std::unexpected(Error{ ErrorCode::InvalidArgument, std::move(message) });
}
} // namespace

namespace detail {
int WaitMilliseconds(Clock::time_point deadline, int timeout) {
  if (deadline == Clock::time_point::max()) {
    return timeout;
  }
  const auto now = Clock::now();
  if (deadline <= now) {
    return 0;
  }
  const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - now);
  const auto limit = std::chrono::milliseconds{ timeout < 0 ? INT_MAX : timeout };
  return static_cast<int>(std::min(remaining, limit).count());
}

std::weak_ptr<GUITextEngine> &WindowPeer::TextEngineFor(Window &window) {
  return window.peer->guiText;
}

WindowPeer::WindowPeer() : id(App().next++) {
  PrepareWake();
  Emit(EventWindowCreated{});
  if (++App().windows == 1) {
    windowThread = true;
    wake.store(WakeState::Ready);
  }
}

WindowPeer::~WindowPeer() {
  if (exclusiveOwner == this) {
    exclusiveOwner = nullptr;
  }
  auto &app = App();
  if (--app.windows == 0) {
    wake.store(WakeState::Inactive);
    ReleaseTrayIcons();
    ReleaseServices();
    ReleaseCommands();
    windowThread = false;
    app.queue.clear();
#ifdef DUNE_WINDOW_GAMEPADS
    ReleaseGamepads();
#endif
  } else {
    std::erase_if(app.queue, [this](const Event &event) { return event.Window() == id; });
  }
}

void WindowPeer::Emit(Event::Payload payload) {
  if (const auto *composition = std::get_if<EventComposition>(&payload)) {
    preediting = !composition->text.empty();
  } else if (const auto *focus = std::get_if<EventFocus>(&payload); focus && !focus->focused) {
    preediting = false;
  }
  Event event{ id, std::move(payload) };
  input.Apply(event);
  App().queue.push_back(std::move(event));
}

void EmitGlobal(Event::Payload payload) {
  if (App().windows) {
    App().queue.emplace_back(0, std::move(payload));
  }
}

void DiscardTrayClicks(std::uint64_t id) {
  std::erase_if(App().queue, [id](const Event &event) {
    const auto *click = event.GetIf<EventTrayClick>();
    return click && click->id == id;
  });
}

bool HasWindows() {
  return App().windows > 0;
}

bool IsWindowThread() noexcept {
  return windowThread;
}

#ifdef DUNE_WINDOW_GAMEPADS
void UpdateGamepad(GamepadState &state, Flags<GamepadButton> buttons, const std::array<float, 6> &axes) {
  ApplyGamepadSample(state, buttons, axes, EmitGlobal);
}
#endif

bool Pending() {
  return !App().queue.empty();
}
} // namespace detail

#ifndef DUNE_WINDOW_GAMEPADS
std::expected<std::vector<GamepadState>, Error> Gamepads() {
  return detail::Unsupported("Controller discovery");
}
detail::Status Vibrate(GamepadId, float, Seconds) {
  return detail::Unsupported("Vibration");
}
#endif

Event PollEvent() {
  return Next(Mode::Poll).event;
}
Event WaitEvent() {
  return Next(Mode::Block).event;
}

EventWaitResult WaitEventUntil(Clock::time_point deadline) {
  return Next(Mode::Timed, deadline);
}

EventWaitResult WaitEventFor(Seconds duration) {
  const auto now = Clock::now();
  if (!(duration.count() > 0)) {
    return WaitEventUntil(now);
  }
  const auto maximum = Clock::time_point::max();
  if (duration >= maximum - now) {
    return WaitEventUntil(maximum);
  }
  return WaitEventUntil(now + std::chrono::ceil<Clock::duration>(duration));
}

void WakeEventLoop() noexcept {
  auto state = wake.load();
  while (state == WakeState::Ready || state == WakeState::Waiting) {
    if (wake.compare_exchange_weak(state, WakeState::Signalled)) {
      if (state == WakeState::Waiting) {
        detail::SignalWake();
      }
      return;
    }
  }
}

bool InputState::Pressed(ScanCode key) const noexcept {
  return std::ranges::find(keys, key, &EventKey::scanCode) != keys.end();
}

bool InputState::Pressed(Key key) const noexcept {
  return key != Key::Unknown && std::ranges::find(keys, key, &EventKey::key) != keys.end();
}

bool InputState::Pressed(PhysicalKey key) const noexcept {
  return key != PhysicalKey::Unknown && std::ranges::find(keys, key, &EventKey::physical) != keys.end();
}

bool InputState::Pressed(MouseButton button) const noexcept {
  const auto index = static_cast<std::size_t>(button);
  return index < buttons.size() && buttons[index];
}

void InputState::Apply(const Event &event) {
  if (auto key = event.GetIf<EventKey>()) {
    modifiers = key->modifiers;
    if (!key->pressed) {
      std::erase_if(keys, [key](const auto &held) { return held.scanCode == key->scanCode; });
    } else if (!Pressed(key->scanCode)) {
      keys.push_back(*key);
    }
  } else if (auto mouse = event.GetIf<EventMouseButton>()) {
    position = mouse->position;
    const auto index = static_cast<std::size_t>(mouse->button);
    if (index < buttons.size()) {
      buttons[index] = mouse->pressed;
    }
  } else if (auto motion = event.GetIf<EventMouseMoved>()) {
    position = motion->position;
  } else if (auto focus = event.GetIf<EventFocus>(); focus && !focus->focused) {
    keys.clear();
    buttons.fill(false);
    modifiers = {};
  }
}

Window::Window(const WindowConfig &config) {
  if (config.opacity && !(*config.opacity >= 0 && *config.opacity <= 1)) {
    throw std::invalid_argument("Window opacity must be finite and in [0,1]");
  }
  if (!ValidSize(config.size) || !detail::ValidText(config.title)) {
    throw std::invalid_argument("Window requires valid dimensions and a UTF-8 title");
  }
  peer = detail::CreatePeer(config);
  peer->allowResize = config.resizable;
}

Window::Window(std::string_view title, unsigned width, unsigned height)
    : Window(WindowConfig{ std::string(title), { width, height } }) {}
Window::~Window() = default;
Window::Window(Window &&) noexcept = default;
Window &Window::operator=(Window &&) noexcept = default;

bool Window::IsOpen() const noexcept {
  return !!peer;
}
WindowId Window::Id() const {
  return peer->id;
}
NativeHandle Window::Handle() const {
  return peer->Handle();
}
WindowCapabilities Window::Capabilities() const {
  return peer->Capabilities();
}
Size2u Window::Size() const {
  return peer->Size();
}
Size2u Window::FramebufferSize() const {
  return peer->FramebufferSize();
}
float Window::ContentScale() const {
  return peer->ContentScale();
}
const InputState &Window::Input() const {
  return peer->input;
}

void Window::RequestRedraw() {
  const auto pending = [this](const Event &event) {
    return event.Window() == Id() && event.IsType<EventWindowRedraw>();
  };
  if (std::ranges::none_of(App().queue, pending)) {
    peer->Emit(EventWindowRedraw{});
  }
}

detail::Status Window::SetTitle(std::string_view title) {
  if (!detail::ValidText(title)) {
    return Invalid("Window title must be valid UTF-8 without NUL");
  }
  return peer->SetTitle(title);
}

detail::Status Window::SetIcon(std::span<const Color> pixels, Size2u size) {
  if (!size.x || !size.y || size.x > 256 || size.y > 256 || pixels.size() != size.x * size.y) {
    return Invalid("Icon dimensions or pixel count are invalid");
  }
  return peer->SetIcon(pixels, size);
}

detail::Status Window::ResetIcon() {
  return peer->SetIcon({}, {});
}

detail::Status Window::SetSize(Size2u size) {
  if (!ValidSize(size)) {
    return Invalid("Window size must be in [1,32767]");
  }
  return peer->SetSize(size);
}

detail::Status Window::SetPosition(Point2i position) {
  return peer->SetPosition(position);
}

detail::Status Window::SetVisible(bool visible) {
  return peer->SetVisible(visible);
}

detail::Status Window::SetSizeLimits(Size2u minimum, std::optional<Size2u> maximum) {
  if (!ValidSize(minimum) ||
      (maximum && (!ValidSize(*maximum) || maximum->x < minimum.x || maximum->y < minimum.y))) {
    return Invalid("Invalid window size limits");
  }
  return peer->SetSizeLimits(minimum, maximum);
}

detail::Status Window::SetOpacity(float opacity) {
  if (!(opacity >= 0 && opacity <= 1)) {
    return Invalid("Opacity must be finite and in [0,1]");
  }
  return peer->SetOpacity(opacity);
}

detail::Status Window::SetAlwaysOnTop(bool enabled) {
  return peer->SetAlwaysOnTop(enabled);
}
detail::Status Window::SetFullscreen(bool enabled) {
  if (peer->IsExclusiveFullscreen()) {
    if (enabled) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Leave exclusive fullscreen first" });
    }
    return peer->SetExclusiveFullscreen({});
  }
  return peer->SetFullscreen(enabled);
}
detail::Status Window::SetExclusiveFullscreen(std::optional<DisplayMode> mode) {
  if (mode && (!ValidSize(mode->pixels) || !std::isfinite(mode->refreshRate) || mode->refreshRate < 0)) {
    return Invalid("Invalid display dimensions or refresh rate");
  }
  return peer->SetExclusiveFullscreen(mode);
}
bool Window::IsExclusiveFullscreen() const {
  return peer->IsExclusiveFullscreen();
}
detail::Status Window::SetHitTest(std::function<HitTest(Point2f)> callback) {
  if (peer->classifying) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Cannot replace an active hit test" });
  }
  if (callback && !Capabilities().hitTest) {
    return detail::Unsupported("Window hit testing");
  }
  peer->hitTest = std::move(callback);
  return {};
}

HitTest Window::HitTestAt(Point2f point) const {
  const auto size = Size();
  const Rectf bounds{ 0, 0, static_cast<float>(size.x), static_cast<float>(size.y) };
  return bounds.Contains(point) ? peer->Classify(point) : HitTest::Client;
}

detail::Status Window::SetTextInputRect(Rectf caret) {
  if (caret.Empty() || !(caret.x >= -32767 && caret.y >= -32767 && caret.x + caret.width <= 32767 &&
                         caret.y + caret.height <= 32767)) {
    return Invalid("Text input requires a finite caret with positive size and valid client coordinates");
  }
  return peer->SetTextInputRect(caret);
}

detail::Status Window::SetCursor(Cursor cursor) {
  if (cursor < Cursor::Arrow || cursor > Cursor::Help) {
    return Invalid("Unknown cursor shape");
  }
  return peer->SetCursor(cursor);
}
detail::Status Window::SetCursor(std::span<const Color> pixels, Size2u size, Point2u hotspot) {
  if (size.x > 256 || size.y > 256 || hotspot.x >= size.x || hotspot.y >= size.y ||
      pixels.size() != size.x * size.y) {
    return Invalid("Cursor dimensions, pixel count or hotspot are invalid");
  }
  return peer->SetCustomCursor(pixels, size, hotspot);
}
detail::Status Window::SetRelativeMouse(bool enabled) {
  return peer->SetRelativeMouse(enabled);
}

detail::Status Window::SetCursorConfined(bool enabled) {
  return peer->SetCursorConfined(enabled);
}

detail::Status Window::SetDecorated(bool enabled) {
  return peer->SetDecorated(enabled);
}

detail::Status Window::Request(WindowAction action) {
  return peer->Request(action);
}
} // namespace dune

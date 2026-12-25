#include "Peer.hpp"
#ifdef DUNE_WINDOW_GAMEPADS
#include "GamepadEvents.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <deque>
#include <stdexcept>

namespace dune {
namespace {
thread_local bool windowThread = false;

struct Application {
  WindowId next = 1;
  std::size_t windows{};
  std::deque<Event> queue;
};

Application &App() {
  static Application app;
  return app;
}

Event Next(bool block) {
  auto &app = App();
  while (app.queue.empty() && app.windows > 0) {
    detail::Pump(block);
    if (!block) {
      break;
    }
  }

  if (app.queue.empty()) {
    return {};
  }

  auto event = std::move(app.queue.front());
  app.queue.pop_front();
  return event;
}

bool ValidSize(Size2u size) {
  return size.x && size.y && size.x <= 32767 && size.y <= 32767;
}

auto Invalid(std::string message) {
  return std::unexpected(Error{ ErrorCode::InvalidArgument, std::move(message) });
}
} // namespace

namespace detail {
WindowPeer::WindowPeer() : id(App().next++) {
  Emit(EventWindowCreated{});
  if (++App().windows == 1) {
    windowThread = true;
  }
}

WindowPeer::~WindowPeer() {
  if (exclusiveOwner == this) {
    exclusiveOwner = nullptr;
  }
  auto &app = App();
  if (--app.windows == 0) {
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
  Event event{ id, std::move(payload) };
  input.Apply(event);
  App().queue.push_back(std::move(event));
}

void EmitGlobal(Event::Payload payload) {
  if (App().windows) {
    App().queue.emplace_back(0, std::move(payload));
  }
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
  return Next(false);
}
Event WaitEvent() {
  return Next(true);
}

bool InputState::Pressed(ScanCode key) const noexcept {
  return std::find(keys.begin(), keys.end(), key) != keys.end();
}

bool InputState::Pressed(MouseButton button) const noexcept {
  const auto index = static_cast<std::size_t>(button);
  return index < buttons.size() && buttons[index];
}

void InputState::Apply(const Event &event) {
  if (auto key = event.GetIf<EventKey>()) {
    modifiers = key->modifiers;
    if (!key->pressed) {
      std::erase(keys, key->scanCode);
    } else if (!Pressed(key->scanCode)) {
      keys.push_back(key->scanCode);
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
detail::Status Window::SetCursor(Cursor cursor) {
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

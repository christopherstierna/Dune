#pragma once

#include "Utf8.hpp"

#include <Dune/Window.hpp>

namespace dune::detail {
using Status = std::expected<void, Error>;

inline std::unexpected<Error> Unsupported(std::string operation) {
  return std::unexpected(
      Error{ ErrorCode::Unsupported, std::move(operation) + " is unavailable on this backend" });
}

inline std::unexpected<Error> PlatformError(std::string message) {
  return std::unexpected(Error{ ErrorCode::Platform, std::move(message) });
}

/// The peer's address stays stable across moves. Only the application thread accesses it.
class WindowPeer {
public:
  WindowPeer();
  virtual ~WindowPeer();
  WindowPeer(const WindowPeer &) = delete;
  WindowPeer &operator=(const WindowPeer &) = delete;

  const WindowId id;
  InputState input;
  void Emit(Event::Payload payload);
  // Some native keyboards update the modifier mask independently of key events.
  static void UpdateModifiers(InputState &state, Flags<Modifier> modifiers) noexcept {
    state.modifiers = modifiers;
  }

  virtual NativeHandle Handle() const = 0;
  virtual WindowCapabilities Capabilities() const = 0;
  virtual Size2u Size() const = 0;
  virtual Size2u FramebufferSize() const {
    return Size();
  }
  virtual float ContentScale() const {
    return 1;
  }
  virtual Status SetTitle(std::string_view title) = 0;
  // Empty pixels and zero size are reserved for ResetIcon.
  virtual Status SetIcon(std::span<const Color>, Size2u) {
    return Unsupported("Per-window icons");
  }
  virtual Status SetSize(Size2u size) = 0;
  virtual Status SetPosition(Point2i) {
    return Unsupported("Desktop positioning");
  }
  virtual Status SetVisible(bool) {
    return Unsupported("Visibility control");
  }
  virtual Status SetSizeLimits(Size2u, std::optional<Size2u>) {
    return Unsupported("Size limits");
  }
  virtual Status SetOpacity(float) {
    return Unsupported("Opacity");
  }
  virtual Status SetAlwaysOnTop(bool) {
    return Unsupported("Floating windows");
  }
  virtual Status SetFullscreen(bool) {
    return Unsupported("Fullscreen");
  }
  virtual Status SetExclusiveFullscreen(std::optional<DisplayMode>) {
    return Unsupported("Exclusive display modes");
  }
  bool IsExclusiveFullscreen() const noexcept {
    return exclusiveOwner == this;
  }
  virtual Status SetCursor(Cursor) {
    return Unsupported("Cursor changes");
  }
  virtual Status SetCustomCursor(std::span<const Color>, Size2u, Point2u) {
    return Unsupported("Custom cursors");
  }
  virtual Status SetRelativeMouse(bool) {
    return Unsupported("Relative mouse mode");
  }
  virtual Status SetCursorConfined(bool) {
    return Unsupported("Cursor confinement");
  }
  virtual Status SetDecorated(bool) {
    return Unsupported("Window decorations");
  }
  virtual Status Request(WindowAction) = 0;

protected:
  // All native peers are confined to the same application thread.
  inline static WindowPeer *exclusiveOwner{};
  static auto ModeConflict() {
    return std::unexpected(
        Error{ ErrorCode::InvalidState,
               "Exclusive fullscreen requires a focused, visible window and no other fullscreen mode" });
  }
  static auto ModeUnavailable() {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Mode unavailable on this display" });
  }
};

std::unique_ptr<WindowPeer> CreatePeer(const WindowConfig &config);
void Pump(bool block);
void EmitGlobal(Event::Payload payload);
bool Pending();
bool HasWindows();
bool IsWindowThread() noexcept;
#ifdef DUNE_WINDOW_GAMEPADS
bool SampleGamepads();
void ReleaseGamepads();
void UpdateGamepad(GamepadState &state, Flags<GamepadButton> buttons, const std::array<float, 6> &axes);
#endif
} // namespace dune::detail

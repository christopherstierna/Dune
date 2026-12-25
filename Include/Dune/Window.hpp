#pragma once

#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Error.hpp>
#include <Dune/Window/Event.hpp>
#include <Dune/Window/Native.hpp>

namespace dune {
/// @defgroup Window Window and input
/// @{

namespace detail {
class WindowPeer;
}

/// Window creation parameters. Dimensions use logical client units.
struct WindowConfig {
  std::string title = "Dune"; ///< Valid UTF-8 without embedded NUL.
  Size2u size{ 800, 600 };    ///< Each dimension must be in [1,32767].
  bool resizable = true;      ///< Allow interactive resize.
  bool borderless = false;    ///< Request undecorated content.
  bool visible = true;        ///< Show after creation.
  /// Optional whole-window alpha in [0,1], applied before showing. Unsupported requests fail construction.
  /// On Win32 any explicit value selects a layered window without a private OpenGL device context.
  std::optional<float> opacity{};
};

/// Optional controls supported by a backend. The window manager may reject a request.
struct WindowCapabilities {
  bool position = false;            ///< Absolute desktop coordinates.
  bool visibility = false;          ///< Hide and show.
  bool sizeLimits = false;          ///< Minimum and maximum dimensions.
  bool opacity = false;             ///< Whole-window alpha.
  bool alwaysOnTop = false;         ///< Floating z-order.
  bool fullscreen = false;          ///< Window manager fullscreen.
  bool cursor = false;              ///< Standard cursor selection.
  bool attention = false;           ///< Notify without forcing activation.
  bool clipboard = false;           ///< Text clipboard.
  bool monitors = false;            ///< Enumerate attached displays.
  bool fileDrop = false;            ///< File URL drops.
  bool customCursor = false;        ///< User-supplied RGBA cursor.
  bool relativeMouse = false;       ///< Locked pointer motion while focused.
  bool touch = false;               ///< Touch contacts.
  bool pen = false;                 ///< Tablet samples.
  bool composition = false;         ///< Pre-edit events.
  bool icon = false;                ///< Per-window icon requests and resets.
  bool cursorConfinement = false;   ///< Restrict the pointer to the visible client area.
  bool decorations = false;         ///< Request runtime changes to the window frame.
  bool exclusiveFullscreen = false; ///< Can request temporary display mode changes.
};

/// Physical resolution and refresh rate reported for a display mode.
struct DisplayMode {
  Size2u pixels;      ///< Backing pixels, which can differ from the logical desktop extent.
  double refreshRate; ///< Nominal Hz, or zero when unspecified or variable.
  /// Compare exactly as reported by the host.
  bool operator==(const DisplayMode &) const = default;
};

/// Snapshot of an active display. Multiple mirrored outputs may share bounds.
struct Monitor {
  std::string name;               ///< Display name, connector or fallback label.
  Recti bounds;                   ///< Logical desktop frame. Approximate on Wayland.
  float scale;                    ///< Backing pixels per logical unit.
  double refreshRate;             ///< Current Hz, or zero when unknown or variable.
  bool primary;                   ///< True for the primary display if the platform identifies one.
  std::vector<DisplayMode> modes; ///< Unique advertised resolution/rate pairs. Empty if unavailable.
};

/// Window manager actions. Requests may be asynchronous.
enum class WindowAction {
  Focus,    ///< Request keyboard focus.
  Minimize, ///< Minimize to the task switcher.
  Maximize, ///< Use the available work area.
  Restore,  ///< Return to normal size.
  Attention ///< Signal the user without taking focus.
};
/// System cursor shapes for the window's content area.
enum class Cursor { Arrow, Text, Hand, Crosshair, Hidden };

/// Unique native window owner. Construct, access, move and destroy on the application
/// main thread. After a move only destruction, assignment and IsOpen() are valid.
class DUNE_WINDOW_API Window {
public:
  /// Throws invalid_argument for invalid dimensions, title or opacity and runtime_error on backend failure.
  explicit Window(const WindowConfig &config);
  /// Create a visible, decorated, resizable window.
  Window(std::string_view title, unsigned width, unsigned height);
  /// Release the window and discard pending events for its ID.
  ~Window();
  /// Transfer ownership, preserving the ID and native handles.
  Window(Window &&) noexcept;
  /// Destroy any previously owned window before taking ownership.
  Window &operator=(Window &&) noexcept;
  Window(const Window &) = delete;
  Window &operator=(const Window &) = delete;

  /// Whether the instance owns a native resource. A close request leaves this true.
  [[nodiscard]] bool IsOpen() const noexcept;
  /// Stable routing ID for Event::Window().
  [[nodiscard]] WindowId Id() const;
  /// Borrowed native objects, see NativeHandle.
  [[nodiscard]] NativeHandle Handle() const;
  /// Backend support for optional operations.
  [[nodiscard]] WindowCapabilities Capabilities() const;
  /// Current client area in logical units.
  [[nodiscard]] Size2u Size() const;
  /// Current drawable area in physical pixels.
  [[nodiscard]] Size2u FramebufferSize() const;
  /// Backing scale factor.
  [[nodiscard]] float ContentScale() const;
  /// Last dispatched input snapshot, borrowed until destruction.
  [[nodiscard]] const InputState &Input() const;
  /// Update the title using UTF-8 without embedded NUL.
  [[nodiscard]] std::expected<void, Error> SetTitle(std::string_view title);
  /// Copy a top-down, tightly packed straight RGBA icon. Each axis is 1–256 pixels.
  /// The desktop decides where to display it. Returns ErrorCode::Unsupported
  /// when per-window icons are unavailable. Does not change the application icon.
  [[nodiscard]] std::expected<void, Error> SetIcon(std::span<const Color> pixels, Size2u size);
  /// Remove the custom icon and restore the desktop's default behavior.
  [[nodiscard]] std::expected<void, Error> ResetIcon();
  /// Request a new client size. See WindowConfig for limits.
  [[nodiscard]] std::expected<void, Error> SetSize(Size2u size);
  /// Move the top-left corner in desktop coordinates where supported.
  [[nodiscard]] std::expected<void, Error> SetPosition(Point2i position);
  /// Show or hide the window.
  [[nodiscard]] std::expected<void, Error> SetVisible(bool visible);
  /// Restrict logical size. Pass nullopt for no maximum.
  [[nodiscard]] std::expected<void, Error> SetSizeLimits(Size2u minimum, std::optional<Size2u> maximum = {});
  /// Set whole-window opacity in [0,1]. Win32 requires WindowConfig::opacity at creation.
  [[nodiscard]] std::expected<void, Error> SetOpacity(float opacity);
  /// Request floating z-order.
  [[nodiscard]] std::expected<void, Error> SetAlwaysOnTop(bool enabled);
  /// Request desktop fullscreen without changing the display mode.
  [[nodiscard]] std::expected<void, Error> SetFullscreen(bool enabled);
  /// Temporarily change the focused window's display to an advertised physical
  /// mode and request fullscreen. A zero rate chooses a matching resolution.
  /// Only one Dune window may own a mode at a time. Leave desktop fullscreen
  /// before entering. Pass nullopt to restore the previous mode. Focus loss
  /// and destruction also attempt restoration. Window managers can refuse.
  [[nodiscard]] std::expected<void, Error> SetExclusiveFullscreen(std::optional<DisplayMode> mode);
  /// Whether this window still owns a temporary display mode, including pending restoration.
  [[nodiscard]] bool IsExclusiveFullscreen() const;
  /// Request a title bar and borders, or a borderless window. Window managers may ignore the request.
  [[nodiscard]] std::expected<void, Error> SetDecorated(bool enabled);
  /// Change the cursor over this window's content.
  [[nodiscard]] std::expected<void, Error> SetCursor(Cursor cursor);
  /// Copy a row-major straight RGBA cursor, at most 256 by 256 pixels. Hotspot is top-left relative.
  [[nodiscard]] std::expected<void, Error> SetCursor(std::span<const Color> pixels, Size2u size,
                                                     Point2u hotspot);
  /// Lock pointer movement while focused. Use EventMouseMoved::delta for motion.
  /// Requires focus and no competing mode. Focus loss releases it. Cursor visibility is independent.
  /// Win32 and X11 recenter OS-scaled motion. Wayland activation is asynchronous.
  [[nodiscard]] std::expected<void, Error> SetRelativeMouse(bool enabled);
  /// Request confinement to the focused window without changing absolute input or visibility.
  /// Mutually exclusive with relative mode. Focus loss releases confinement.
  [[nodiscard]] std::expected<void, Error> SetCursorConfined(bool enabled);
  /// Ask the window manager to change state.
  [[nodiscard]] std::expected<void, Error> Request(WindowAction action);

private:
  std::unique_ptr<detail::WindowPeer> peer;
};

/// List active displays on the main thread, with or without a live window.
/// An empty list means no active output was reported. A live Wayland connection
/// returns the last completed output updates received by the event pump.
[[nodiscard]] DUNE_WINDOW_API std::expected<std::vector<Monitor>, Error> Monitors();
/// Read UTF-8 clipboard text on the main thread. Linux requires a live window,
/// at most 4 MiB and, on Wayland, keyboard focus. A foreign owner can delay
/// the read. Wayland may enqueue additional events while receiving the text.
[[nodiscard]] DUNE_WINDOW_API std::expected<std::string, Error> ClipboardText();
/// Request clipboard ownership with UTF-8 text (no embedded NUL) on the main thread.
/// On Linux keep a window open and pump events to serve requests. Limit 4 MiB.
/// On Wayland call from a focused key or button interaction. Acceptance is asynchronous.
[[nodiscard]] DUNE_WINDOW_API std::expected<void, Error> SetClipboardText(std::string_view text);
/// @}
} // namespace dune

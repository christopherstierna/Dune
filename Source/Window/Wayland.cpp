#ifdef DUNE_WAYLAND_TABLET_UNSTABLE
#include "tablet-unstable-v2-client-protocol.h"
#define DUNE_WAYLAND_TABLET 1
#elif defined(DUNE_WAYLAND_TABLET)
#include "tablet-v2-client-protocol.h"
#endif
#include "Commands.hpp"
#include "KeyMapping.hpp"
#include "LinuxContacts.hpp"
#include "LinuxInput.hpp"
#include "LinuxWake.hpp"
#ifdef DUNE_WAYLAND_ACTIVATION
#include "xdg-activation-v1-client-protocol.h"
#endif
#ifdef DUNE_WAYLAND_ICON
#include "xdg-toplevel-icon-v1-client-protocol.h"
#endif
#ifdef DUNE_WAYLAND_TEXT_INPUT
#include "text-input-unstable-v3-client-protocol.h"
#endif
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
#include "fractional-scale-v1-client-protocol.h"
#include "viewporter-client-protocol.h"
#endif
#ifdef DUNE_WAYLAND_SHELL
#include "xdg-shell-client-protocol.h"
#endif
#include "Peer.hpp"
#include "WaylandBuffer.hpp"
#include "WaylandOutput.hpp"
#include "WaylandTransfer.hpp"
#if defined(DUNE_WAYLAND_PRESENTATION)
#include "WaylandSurface.hpp"
#endif
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
#include "pointer-constraints-unstable-v1-client-protocol.h"
#include "relative-pointer-unstable-v1-client-protocol.h"
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <exception>
#include <libdecor.h>
#include <limits>
#include <linux/input-event-codes.h>
#include <memory>
#include <poll.h>
#include <stdexcept>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <wayland-client.h>
#include <wayland-cursor.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon-names.h>
#include <xkbcommon/xkbcommon.h>

namespace dune {
namespace {
using namespace std::chrono_literals;

template <auto Destroy> struct Deleter {
  template <class T> void operator()(T *value) const noexcept {
    Destroy(value);
  }
};

template <class T, auto Destroy> using Resource = std::unique_ptr<T, Deleter<Destroy>>;

void ReleasePointer(wl_pointer *pointer) {
  if (wl_pointer_get_version(pointer) >= WL_POINTER_RELEASE_SINCE_VERSION) {
    wl_pointer_release(pointer);
  } else {
    wl_pointer_destroy(pointer);
  }
}

void ReleaseKeyboard(wl_keyboard *keyboard) {
  if (wl_keyboard_get_version(keyboard) >= WL_KEYBOARD_RELEASE_SINCE_VERSION) {
    wl_keyboard_release(keyboard);
  } else {
    wl_keyboard_destroy(keyboard);
  }
}

void ReleaseTouch(wl_touch *touch) {
  if (wl_touch_get_version(touch) >= WL_TOUCH_RELEASE_SINCE_VERSION) {
    wl_touch_release(touch);
  } else {
    wl_touch_destroy(touch);
  }
}

void ReleaseOutput(wl_output *output) {
#ifdef WL_OUTPUT_RELEASE_SINCE_VERSION
  if (wl_output_get_version(output) >= WL_OUTPUT_RELEASE_SINCE_VERSION) {
    wl_output_release(output);
    return;
  }
#endif
  wl_output_destroy(output);
}

class WaylandPeer;
struct TabletSeat;

#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
enum class PointerMode { Relative, Confined };
#endif

struct Output {
  std::uint32_t name;
  Resource<wl_output, ReleaseOutput> proxy;
  detail::WaylandOutput properties;

  Output(std::uint32_t name, wl_output *output)
      : name(name), proxy(output), properties("Wayland-" + std::to_string(name)) {}
};

// Windows share a display connection. Input focus is per seat, so route by
// the surface received in each enter event instead of using a current window.
struct Connection {
  Resource<wl_display, wl_display_disconnect> display{ wl_display_connect(nullptr) };
  Resource<wl_registry, wl_registry_destroy> registry;
  Resource<wl_compositor, wl_compositor_destroy> compositor;
  Resource<wl_shm, wl_shm_destroy> sharedMemory;
  Resource<libdecor, libdecor_unref> decor;
  std::unordered_map<wl_output *, Output> outputs;
  std::unordered_map<wl_surface *, WaylandPeer *> windows;

  std::uint32_t seatName{};
  Resource<wl_seat, wl_seat_destroy> seat;
  std::uint32_t dataManagerName{};
  Resource<wl_data_device_manager, wl_data_device_manager_destroy> dataManager;
  detail::WaylandTransfer transfers;
  Resource<wl_pointer, ReleasePointer> pointer;
  Resource<wl_keyboard, ReleaseKeyboard> keyboard;
  Resource<wl_touch, ReleaseTouch> touch;
  detail::LinuxContacts<WaylandPeer> contacts;
  Resource<wl_cursor_theme, wl_cursor_theme_destroy> theme;
  Resource<wl_surface, wl_surface_destroy> cursorSurface;
  Resource<xkb_context, xkb_context_unref> xkb;
  Resource<xkb_state, xkb_state_unref> keyState;

  WaylandPeer *pointerFocus{};
  WaylandPeer *keyboardFocus{};
  detail::Activation activation;
#ifdef DUNE_WAYLAND_ICON
  std::uint32_t iconManagerName{};
  Resource<xdg_toplevel_icon_manager_v1, xdg_toplevel_icon_manager_v1_destroy> iconManager;
#endif
#ifdef DUNE_WAYLAND_ACTIVATION
  std::uint32_t activationManagerName{};
  Resource<xdg_activation_v1, xdg_activation_v1_destroy> activationManager;
  Resource<xdg_activation_token_v1, xdg_activation_token_v1_destroy> pendingFocus;
  std::optional<std::uint32_t> activationSerial;
  wl_surface *focusTarget{};

  void CancelFocusRequest() noexcept {
    pendingFocus.reset();
    focusTarget = nullptr;
    activationSerial.reset();
  }
#endif

  void Input(std::uint32_t serial) noexcept {
    if (keyboardFocus) {
      transfers.Input(serial);
#ifdef DUNE_WAYLAND_ACTIVATION
      if (activationManager) {
        activationSerial = serial;
      }
#endif
    }
  }
#ifdef DUNE_WAYLAND_TABLET
  std::uint32_t tabletManagerName{};
  Resource<zwp_tablet_manager_v2, zwp_tablet_manager_v2_destroy> tabletManager;
  std::unique_ptr<TabletSeat> tabletSeat;
  void ForgetTools(WaylandPeer *peer) noexcept;
#endif
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
  std::uint32_t viewporterName{}, scaleManagerName{};
  Resource<wp_viewporter, wp_viewporter_destroy> viewporter;
  Resource<wp_fractional_scale_manager_v1, wp_fractional_scale_manager_v1_destroy> scaleManager;
#endif
#ifdef DUNE_WAYLAND_TEXT_INPUT
  std::uint32_t textManagerName{};
  Resource<zwp_text_input_manager_v3, zwp_text_input_manager_v3_destroy> textManager;
  Resource<zwp_text_input_v3, zwp_text_input_v3_destroy> textInput;
  WaylandPeer *textFocus{};
  detail::TextTransaction textBatch;
  void AttachText();
  void LeaveText();
#endif
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
  std::uint32_t constraintsName{}, relativeManagerName{};
  Resource<zwp_pointer_constraints_v1, zwp_pointer_constraints_v1_destroy> constraints;
  Resource<zwp_relative_pointer_manager_v1, zwp_relative_pointer_manager_v1_destroy> relativeManager;
  // The focused peer owns the seat's one constraint, including while activation
  // is pending. Release it before changing either focus or destroying the surface.
  Resource<zwp_locked_pointer_v1, zwp_locked_pointer_v1_destroy> lock;
  Resource<zwp_relative_pointer_v1, zwp_relative_pointer_v1_destroy> relative;
  Resource<zwp_confined_pointer_v1, zwp_confined_pointer_v1_destroy> confinement;
  std::optional<Point2f> lockPosition;

  bool Supports(PointerMode mode) const {
    return pointer && keyboard && constraints && (mode == PointerMode::Confined || relativeManager);
  }
  bool RequestConstraint(wl_surface *surface, PointerMode mode);
  bool ReleaseConstraint() noexcept;
#endif
  std::uint32_t enterSerial{};
  std::chrono::milliseconds repeatDelay{};
  std::chrono::milliseconds repeatPeriod{};
  ScanCode repeating{};
  Clock::time_point nextRepeat{};

  // All listener callbacks are C entry points. Defer allocation or native errors until
  // the dispatch call returns to C++, including errors during the initial round trips.
  std::exception_ptr failure;
  template <class Function> void Guard(Function function) noexcept {
    if (!failure) {
      try {
        function();
      } catch (...) {
        failure = std::current_exception();
      }
    }
  }

  void Check() const {
    if (failure) {
      try {
        std::rethrow_exception(failure);
      } catch (const std::length_error &error) {
        throw std::runtime_error(error.what());
      }
    }
    if (wl_display_get_error(display.get())) {
      throw std::runtime_error("Wayland display connection failed");
    }
  }

  WaylandPeer *Lookup(wl_surface *surface) const {
    const auto entry = windows.find(surface);
    return entry == windows.end() ? nullptr : entry->second;
  }

  void Initialize(bool outputsOnly = false);
  void Bind(std::uint32_t name, std::string_view interface, std::uint32_t version);
  void PublishOutput(wl_output *output);
  std::vector<Monitor> Monitors() const;
  void Remove(std::uint32_t name);
  void Devices(std::uint32_t capabilities);
  void ReadKeymap(std::uint32_t format, int fd, std::uint32_t size);
  void Key(ScanCode code, bool down, bool repeated = false, bool entering = false);
  void Focus(WaylandPeer *window);
  void SetPointerFocus(WaylandPeer *window) noexcept {
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
    if (pointerFocus != window) {
      ReleaseConstraint();
    }
#endif
    pointerFocus = window;
  }
  void Dispatch(int timeout, int clipboard = -1, bool waitForEvent = false,
                Clock::time_point deadline = Clock::time_point::max());
  wl_cursor_image *CursorImage(Cursor shape) const;
  bool ShowCursor(Cursor shape);
};

// Only the application's main thread accesses this weak link. libdecor's context-level
// error callback has no user-data parameter. Publish the link before creating the context.
std::weak_ptr<Connection> &ActiveConnection() {
  static std::weak_ptr<Connection> active;
  return active;
}

std::shared_ptr<Connection> Connect() {
  auto connection = ActiveConnection().lock();
  if (!connection) {
    connection = std::make_shared<Connection>();
    ActiveConnection() = connection;
    connection->Initialize();
  }
  connection->Check();
  return connection;
}

class WaylandPeer final : public detail::WindowPeer {
public:
  explicit WaylandPeer(const WindowConfig &config)
      : connection(Connect()), surface(wl_compositor_create_surface(connection->compositor.get())),
        size(config.size), floatingSize(size), resizable(config.resizable) {
    if (!surface) {
      throw std::runtime_error("wl_compositor_create_surface failed");
    }

    static const wl_surface_listener surfaceCallbacks{
      .enter =
          [](void *data, wl_surface *, wl_output *output) {
            auto &self = *static_cast<WaylandPeer *>(data);
            self.connection->Guard([&] {
              if (self.connection->outputs.contains(output)) {
                self.outputs.insert(output);
                self.UpdateScale();
              }
            });
          },
      .leave =
          [](void *data, wl_surface *, wl_output *output) {
            auto &self = *static_cast<WaylandPeer *>(data);
            self.connection->Guard([&] { self.Leave(output); });
          }
    };
    if (wl_surface_add_listener(surface.get(), &surfaceCallbacks, this) < 0) {
      throw std::runtime_error("Wayland surface listener initialization failed");
    }
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
    AttachScale();
#endif

    static libdecor_frame_interface frameCallbacks{
      .configure =
          [](libdecor_frame *, libdecor_configuration *configuration, void *data) {
            auto &self = *static_cast<WaylandPeer *>(data);
            self.connection->Guard([&] { self.Configure(configuration); });
          },
      .close =
          [](libdecor_frame *, void *data) {
            auto &self = *static_cast<WaylandPeer *>(data);
            self.connection->Guard([&] { self.Emit(EventWindowCloseRequest{}); });
          },
      .commit =
          [](libdecor_frame *, void *data) {
            auto &self = *static_cast<WaylandPeer *>(data);
            wl_surface_commit(self.surface.get());
          }
    };
    frame.reset(libdecor_decorate(connection->decor.get(), surface.get(), &frameCallbacks, this));
    if (!frame) {
      throw std::runtime_error("libdecor_decorate failed");
    }

    libdecor_frame_set_app_id(frame.get(), "dune");
    libdecor_frame_set_title(frame.get(), config.title.c_str());
    if (config.borderless) {
      libdecor_frame_set_visibility(frame.get(), false);
    }
    if (!resizable) {
      libdecor_frame_unset_capabilities(frame.get(), LIBDECOR_ACTION_RESIZE);
    }

    connection->windows.emplace(surface.get(), this);
    try {
      libdecor_frame_map(frame.get());
      const auto deadline = Clock::now() + 10s;
      while (!configured) {
        connection->Dispatch(100);
        if (!configured && Clock::now() >= deadline) {
          throw std::runtime_error("Timed out waiting for the first Wayland surface configuration");
        }
      }
      const auto sent = Flush();
      if (!sent) {
        throw std::runtime_error(sent.error().Message());
      }
    } catch (...) {
      Detach();
      throw;
    }
  }

  ~WaylandPeer() override {
    DetachFamily();
    Detach();
    frame.reset();
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
    fractional.reset();
    viewport.reset();
#endif
    surface.reset();
    wl_display_flush(connection->display.get());
  }

  NativeHandle Handle() const override {
    return WaylandHandle{ connection->display.get(), surface.get() };
  }

  WindowCapabilities Capabilities() const override {
    return {
      .sizeLimits = resizable,
      .fullscreen = true,
      .cursor = connection->theme != nullptr,
      .clipboard = connection->transfers.Available(),
      .monitors = true,
      .fileDrop = connection->transfers.Available(),
      .customCursor = true,
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
      .relativeMouse = connection->Supports(PointerMode::Relative),
#endif
      .touch = connection->touch != nullptr,
#ifdef DUNE_WAYLAND_TABLET
      .pen = connection->tabletSeat != nullptr,
#endif
#ifdef DUNE_WAYLAND_TEXT_INPUT
      .composition = connection->textInput != nullptr,
#endif
#ifdef DUNE_WAYLAND_ICON
      .icon = connection->iconManager && libdecor_frame_get_xdg_toplevel(frame.get()),
#endif
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
      .cursorConfinement = connection->Supports(PointerMode::Confined),
#endif
      .decorations = true,
      .aspectRatio = resizable,
#ifdef DUNE_WAYLAND_SHELL
      .parent = libdecor_frame_get_xdg_toplevel(frame.get()) != nullptr,
      .hitTest = libdecor_frame_get_xdg_toplevel(frame.get()) != nullptr,
#endif
#ifdef DUNE_WAYLAND_TEXT_INPUT
      .textInputRect = connection->textInput != nullptr,
#endif
    };
  }
#ifdef DUNE_WAYLAND_TEXT_INPUT
  Recti textCaret{ 0, 0, 1, 1 };
  detail::Status SetTextInputRect(Rectf caret) override {
    if (!connection->textInput) {
      return detail::Unsupported("Wayland text input");
    }
    const int x = static_cast<int>(std::floor(caret.x)), y = static_cast<int>(std::floor(caret.y));
    textCaret = { x, y, std::max(1, static_cast<int>(std::ceil(caret.x + caret.width)) - x),
                  std::max(1, static_cast<int>(std::ceil(caret.y + caret.height)) - y) };
    if (connection->textFocus == this) {
      auto input = connection->textInput.get();
      zwp_text_input_v3_set_cursor_rectangle(input, textCaret.x, textCaret.y, textCaret.width,
                                             textCaret.height);
      zwp_text_input_v3_commit(input);
    }
    return {};
  }
#endif
#ifdef DUNE_WAYLAND_SHELL
  bool FrameButton(std::uint32_t serial, bool pressed) {
    if (!pressed) {
      return std::exchange(framePress, false);
    }
    framePress = false;
    if (!hitTest || !connection->seat || (state & LIBDECOR_WINDOW_STATE_FULLSCREEN)) {
      return false;
    }
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
    if (connection->lock || connection->confinement) {
      return false;
    }
#endif
    const auto zone = Classify(input.MousePosition());
    auto top = libdecor_frame_get_xdg_toplevel(frame.get());
    if (!top || zone == HitTest::Client) {
      return false;
    }
    if (zone == HitTest::Drag) {
      xdg_toplevel_move(top, connection->seat.get(), serial);
    } else {
      constexpr std::uint32_t edges[]{ XDG_TOPLEVEL_RESIZE_EDGE_NONE,   XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT,
                                       XDG_TOPLEVEL_RESIZE_EDGE_TOP,    XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT,
                                       XDG_TOPLEVEL_RESIZE_EDGE_RIGHT,  XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT,
                                       XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT,
                                       XDG_TOPLEVEL_RESIZE_EDGE_LEFT };
      xdg_toplevel_resize(top, connection->seat.get(), serial, edges[std::to_underlying(zone)]);
    }
    framePress = true;
    return true;
  }
  bool framePress{};
#endif
  WindowState ObserveState() const override {
    return { connection->keyboardFocus == this, {}, {}, (state & LIBDECOR_WINDOW_STATE_MAXIMIZED) != 0 };
  }
  detail::Status SetAspect(std::optional<Size2u> ratio) override {
    aspect = ratio;
    return {};
  }
#ifdef DUNE_WAYLAND_SHELL
  bool ChangeParent(detail::WindowPeer *next) noexcept override {
    auto *child = libdecor_frame_get_xdg_toplevel(frame.get());
    auto *owner =
        next ? libdecor_frame_get_xdg_toplevel(static_cast<WaylandPeer *>(next)->frame.get()) : nullptr;
    if (!child || (next && !owner)) {
      return false;
    }
    xdg_toplevel_set_parent(child, owner);
    wl_surface_commit(surface.get());
    return wl_display_flush(connection->display.get()) >= 0 || errno == EAGAIN;
  }
#endif

  Size2u Size() const override {
    return size;
  }
  Size2u FramebufferSize() const override {
    return detail::WaylandPixels(size, scale);
  }
  float ContentScale() const override {
    return static_cast<float>(scale) / 120.f;
  }

  detail::Status SetTitle(std::string_view title) override {
    if (title.size() > 4000) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Wayland titles are limited to 4000 bytes" });
    }
    libdecor_frame_set_title(frame.get(), std::string(title).c_str());
    return Flush();
  }

#ifdef DUNE_WAYLAND_ICON
  detail::Status SetIcon(std::span<const Color> source, Size2u dimensions) override {
    auto *manager = connection->iconManager.get();
    auto *toplevel = libdecor_frame_get_xdg_toplevel(frame.get());
    if (!manager || !toplevel) {
      return detail::Unsupported("Wayland per-window icons");
    }

    // The protocol requires a square, immutable shm buffer. Destroy the icon
    // before its buffer, after assigning it to the toplevel.
    std::optional<detail::WaylandBuffer> buffer;
    Resource<xdg_toplevel_icon_v1, xdg_toplevel_icon_v1_destroy> icon;
    if (!source.empty()) {
      const auto edge = std::max(dimensions.x, dimensions.y);
      try {
        buffer.emplace(connection->sharedMemory.get(), Size2u{ edge, edge },
                       detail::WaylandBuffer::Use::Writable);
        if (dimensions.x == dimensions.y) {
          buffer->Write(source);
        } else {
          std::vector<Color> square(edge * edge, Color::Transparent);
          const auto offset = ((edge - dimensions.y) / 2) * edge + (edge - dimensions.x) / 2;
          for (unsigned y = 0; y < dimensions.y; ++y) {
            std::copy_n(source.data() + y * dimensions.x, dimensions.x, square.data() + offset + y * edge);
          }
          buffer->Write(square);
        }
      } catch (const std::runtime_error &error) {
        return detail::PlatformError(error.what());
      }
      icon.reset(xdg_toplevel_icon_manager_v1_create_icon(manager));
      if (!icon) {
        return detail::PlatformError("Wayland icon allocation failed");
      }
      xdg_toplevel_icon_v1_add_buffer(icon.get(), buffer->Handle(), 1);
    }
    xdg_toplevel_icon_manager_v1_set_icon(manager, toplevel, icon.get());
    wl_surface_commit(surface.get());
    return Flush();
  }
#endif

  detail::Status SetSize(Size2u requested) override {
    if (!libdecor_frame_is_floating(frame.get())) {
      return detail::Unsupported("Resizing a compositor-controlled Wayland window");
    }
    if (Constrain(requested) != requested) {
      return std::unexpected(
          Error{ ErrorCode::InvalidArgument, "Requested size violates Wayland size limits" });
    }
    try {
      Commit(requested, nullptr);
    } catch (const std::length_error &error) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, error.what() });
    } catch (const std::runtime_error &error) {
      return detail::PlatformError(error.what());
    }
    return Flush();
  }

  detail::Status SetSizeLimits(Size2u minimum, std::optional<Size2u> maximum) override {
    if (!resizable) {
      return detail::Unsupported("Changing non-resizable size limits");
    }
    minSize = minimum;
    maxSize = maximum.value_or(Size2u{ 32767, 32767 });
    // Remove an old ceiling first, since the new minimum may exceed it.
    libdecor_frame_set_max_content_size(frame.get(), 0, 0);
    libdecor_frame_set_min_content_size(frame.get(), static_cast<int>(minimum.x),
                                        static_cast<int>(minimum.y));
    if (maximum) {
      libdecor_frame_set_max_content_size(frame.get(), static_cast<int>(maximum->x),
                                          static_cast<int>(maximum->y));
    }
    wl_surface_commit(surface.get());
    return Flush();
  }

  detail::Status SetFullscreen(bool enabled) override {
    if (enabled) {
      libdecor_frame_set_fullscreen(frame.get(), nullptr);
    } else {
      libdecor_frame_unset_fullscreen(frame.get());
    }
    return Flush();
  }

  detail::Status SetDecorated(bool enabled) override {
    // Only the libdecor frame changes. Leave content size and mapping under
    // the existing configure callback, including on tiled and fullscreen surfaces.
    libdecor_frame_set_visibility(frame.get(), enabled);
    wl_surface_commit(surface.get());
    return Flush();
  }

#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
  detail::Status SetRelativeMouse(bool enabled) override {
    return SetPointerMode(PointerMode::Relative, enabled);
  }

  detail::Status SetCursorConfined(bool enabled) override {
    return SetPointerMode(PointerMode::Confined, enabled);
  }
#endif

  detail::Status SetCursor(Cursor shape) override {
    if (shape != Cursor::Hidden && !connection->CursorImage(shape)) {
      return detail::Unsupported("Selected Wayland cursor theme shape");
    }
    if (connection->pointerFocus == this && !connection->ShowCursor(shape)) {
      return detail::PlatformError("Failed to load the Wayland cursor image");
    }
    customCursor.reset();
    cursor = shape;
    return Flush();
  }

  detail::Status SetCustomCursor(std::span<const Color> source, Size2u dimensions, Point2u hotspot) override {
    try {
      auto image = std::make_unique<detail::WaylandBuffer>(connection->sharedMemory.get(), dimensions,
                                                           detail::WaylandBuffer::Use::Writable);
      image->Write(source);
      customCursor = std::move(image);
    } catch (const std::runtime_error &error) {
      return detail::PlatformError(error.what());
    }
    cursorSize = dimensions;
    cursorHotspot = hotspot;
    if (connection->pointerFocus == this) {
      DisplayCursor();
    }
    return Flush();
  }

  void DisplayCursor() {
    if (customCursor) {
      auto *target = connection->cursorSurface.get();
      wl_pointer_set_cursor(connection->pointer.get(), connection->enterSerial, target,
                            static_cast<int>(cursorHotspot.x), static_cast<int>(cursorHotspot.y));
      // Read-only after initial upload. Reattaching to the same cursor surface
      // does not modify any pixels the compositor might still be reading.
      customCursor->Submit(target, cursorSize);
    } else {
      connection->ShowCursor(cursor);
    }
  }

  detail::Status Request(WindowAction action) override {
    switch (action) {
    case WindowAction::Minimize:
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
      if (connection->pointerFocus == this && !connection->ReleaseConstraint()) {
        return detail::PlatformError("Could not release the Wayland pointer before minimizing");
      }
#endif
      libdecor_frame_set_minimized(frame.get());
      break;
    case WindowAction::Maximize:
      if (!resizable) {
        return detail::Unsupported("Maximizing a fixed-size Wayland window");
      }
      libdecor_frame_set_maximized(frame.get());
      break;
    case WindowAction::Restore:
      if (libdecor_frame_is_floating(frame.get())) {
        return detail::Unsupported("Unminimizing a Wayland window");
      }
      libdecor_frame_unset_fullscreen(frame.get());
      libdecor_frame_unset_maximized(frame.get());
      break;
    case WindowAction::Focus:
#ifdef DUNE_WAYLAND_ACTIVATION
      return RequestFocus();
#else
      return detail::Unsupported("Wayland focus requests");
#endif
    case WindowAction::Attention:
      return detail::Unsupported("Wayland attention without activation");
    }
    return Flush();
  }

  void Leave(wl_output *output) {
    if (outputs.erase(output)) {
      UpdateScale();
    }
  }

#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
  void AttachScale() {
    if (!connection->viewporter || !connection->scaleManager || fractional) {
      return;
    }
    static const wp_fractional_scale_v1_listener callbacks{ .preferred_scale = [](void *data,
                                                                                  wp_fractional_scale_v1 *,
                                                                                  std::uint32_t preferred) {
      auto &self = *static_cast<WaylandPeer *>(data);
      self.connection->Guard([&] {
        (void)detail::WaylandPixels(self.size, preferred);
        self.preferredScale = preferred;
        self.UpdateScale();
      });
    } };
    viewport.reset(wp_viewporter_get_viewport(connection->viewporter.get(), surface.get()));
    fractional.reset(
        wp_fractional_scale_manager_v1_get_fractional_scale(connection->scaleManager.get(), surface.get()));
    if (!viewport || !fractional ||
        wp_fractional_scale_v1_add_listener(fractional.get(), &callbacks, this) < 0) {
      throw std::runtime_error("Wayland fractional scale initialization failed");
    }
  }
#endif

  void UpdateScale() {
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
    if (preferredScale) {
      if (configured && *preferredScale != scale) {
        Commit(size, nullptr, *preferredScale);
      }
      return;
    }
#endif
    if (wl_surface_get_version(surface.get()) < WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION ||
        outputs.empty()) {
      return;
    }
    unsigned next = 1;
    for (auto *output : outputs) {
      if (const auto *monitor = connection->outputs.at(output).properties.Current()) {
        next = std::max(next, static_cast<unsigned>(monitor->scale));
      }
    }
    if (next > 32767) {
      throw std::length_error("Wayland scale is too large");
    }
    next *= 120;
    if (configured && next != scale) {
      Commit(size, nullptr, next);
    }
  }

#if defined(DUNE_WAYLAND_PRESENTATION)
  detail::Status Present(Size2u pixels, std::span<const Color> source) {
    // At most three in-flight buffers, acquired lazily. Under backpressure dispatch
    // releases for a bounded time. Dispatch may reconfigure this window, so recheck
    // dimensions and reacquire a slot after each iteration.
    const auto deadline = Clock::now() + 100ms;
    for (;;) {
      if (pixels != FramebufferSize() || source.size() != static_cast<std::size_t>(pixels.x) * pixels.y) {
        return std::unexpected(
            Error{ ErrorCode::InvalidArgument, "Wayland image must match the current framebuffer" });
      }
      for (auto &slot : presentation) {
        if (!slot) {
          slot.emplace(connection->sharedMemory.get(), pixels, detail::WaylandBuffer::Use::Writable);
        }
        if (!slot->Busy()) {
          slot->Write(source);
          slot->Submit(surface.get(), size);
          return Flush();
        }
      }
      if (Clock::now() >= deadline) {
        return std::unexpected(
            Error{ ErrorCode::InvalidState, "Wayland compositor has not released a presentation buffer" });
      }
      connection->Dispatch(5);
    }
  }
#endif

private:
#ifdef DUNE_WAYLAND_ACTIVATION
  detail::Status RequestFocus() {
    if (!connection->activationManager) {
      return detail::Unsupported("Wayland focus requests");
    }
    if (connection->keyboardFocus == this) {
      return {};
    }
    if (!connection->keyboardFocus || !connection->seat || !connection->activationSerial) {
      return std::unexpected(Error{ ErrorCode::InvalidState,
                                    "Wayland focus requests require a focused key or button interaction" });
    }
    // One outstanding request per seat. Losing the source focus, closing
    // either window, or removing the manager retires the listener and token.
    static const xdg_activation_token_v1_listener callbacks{ .done = [](void *data,
                                                                        xdg_activation_token_v1 *token,
                                                                        const char *value) {
      auto &self = *static_cast<Connection *>(data);
      if (self.pendingFocus.get() == token) {
        if (value && *value) {
          xdg_activation_v1_activate(self.activationManager.get(), value, self.focusTarget);
        }
        self.pendingFocus.reset();
        self.focusTarget = nullptr;
      }
    } };
    connection->pendingFocus.reset(
        xdg_activation_v1_get_activation_token(connection->activationManager.get()));
    auto *token = connection->pendingFocus.get();
    if (!token || xdg_activation_token_v1_add_listener(token, &callbacks, connection.get()) < 0) {
      connection->CancelFocusRequest();
      return detail::PlatformError("Could not request a Wayland activation token");
    }
    connection->focusTarget = surface.get();
    xdg_activation_token_v1_set_serial(token, *connection->activationSerial, connection->seat.get());
    connection->activationSerial.reset();
    xdg_activation_token_v1_set_surface(token, connection->keyboardFocus->surface.get());
    xdg_activation_token_v1_set_app_id(token, "dune");
    xdg_activation_token_v1_commit(token);
    auto result = Flush();
    if (!result) {
      connection->CancelFocusRequest();
    }
    return result;
  }
#endif

  void Detach() noexcept {
#ifdef DUNE_WAYLAND_ACTIVATION
    if (connection->focusTarget == surface.get() || connection->keyboardFocus == this) {
      connection->CancelFocusRequest();
    }
#endif
    connection->transfers.Forget(this);
    connection->contacts.Forget(this);
#ifdef DUNE_WAYLAND_TABLET
    connection->ForgetTools(this);
#endif
#ifdef DUNE_WAYLAND_TEXT_INPUT
    if (connection->textFocus == this) {
      zwp_text_input_v3_disable(connection->textInput.get());
      zwp_text_input_v3_commit(connection->textInput.get());
      connection->textFocus = nullptr;
      connection->textBatch = {};
    }
#endif
    if (connection->pointerFocus == this) {
      connection->SetPointerFocus(nullptr);
    }
    if (connection->keyboardFocus == this) {
      connection->transfers.Focus(false);
      connection->keyboardFocus = nullptr;
      connection->repeating = 0;
    }
    connection->windows.erase(surface.get());
  }

#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
  detail::Status SetPointerMode(PointerMode mode, bool enabled) {
    if (!connection->Supports(mode)) {
      return detail::Unsupported(mode == PointerMode::Relative ? "Wayland relative mouse mode"
                                                               : "Wayland cursor confinement");
    }
    const bool requested =
        mode == PointerMode::Relative ? connection->lock != nullptr : connection->confinement != nullptr;
    if (!enabled) {
      if (requested && connection->pointerFocus == this && !connection->ReleaseConstraint()) {
        return detail::PlatformError("Could not release the Wayland pointer");
      }
      return {};
    }
    if (connection->pointerFocus != this || connection->keyboardFocus != this) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Wayland requires keyboard and pointer focus" });
    }
    if (requested) {
      return {};
    }
    // The protocol treats a second request, even before activation, as a fatal error.
    if (connection->lock || connection->confinement) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Another pointer mode is active or pending" });
    }
    if (!connection->RequestConstraint(surface.get(), mode)) {
      connection->ReleaseConstraint();
      return detail::PlatformError("Could not create the Wayland pointer constraint");
    }
    auto sent = Flush();
    if (!sent) {
      connection->ReleaseConstraint();
    }
    return sent;
  }
#endif

  detail::Status Flush() const {
    if (connection->failure || wl_display_get_error(connection->display.get()) ||
        (wl_display_flush(connection->display.get()) < 0 && errno != EAGAIN)) {
      return detail::PlatformError("Wayland request could not be sent");
    }
    return {};
  }

  Size2u Constrain(Size2u requested) const {
    return { std::clamp(requested.x, minSize.x, maxSize.x), std::clamp(requested.y, minSize.y, maxSize.y) };
  }

  void Configure(libdecor_configuration *configuration) {
    libdecor_window_state nextState = state;
    libdecor_configuration_get_window_state(configuration, &nextState);
    constexpr auto managedStates = LIBDECOR_WINDOW_STATE_MAXIMIZED | LIBDECOR_WINDOW_STATE_FULLSCREEN |
                                   LIBDECOR_WINDOW_STATE_TILED_LEFT | LIBDECOR_WINDOW_STATE_TILED_RIGHT |
                                   LIBDECOR_WINDOW_STATE_TILED_TOP | LIBDECOR_WINDOW_STATE_TILED_BOTTOM;
    const bool managed = (nextState & managedStates) != 0;
    Size2u requested = managed ? size : floatingSize;
    int width{}, height{};
    if ((managed || resizable) &&
        libdecor_configuration_get_content_size(configuration, frame.get(), &width, &height)) {
      if (width > 0) {
        requested.x = static_cast<unsigned>(width);
      }
      if (height > 0) {
        requested.y = static_cast<unsigned>(height);
      }
    }
    if (!managed && aspect) {
      const auto ratio = static_cast<double>(aspect->x) / aspect->y;
      const auto minimum = std::max<double>(minSize.y, minSize.x / ratio);
      const auto maximum = std::min<double>(maxSize.y, maxSize.x / ratio);
      if (minimum <= maximum) {
        const double suggested = requested.x != size.x ? requested.x / ratio : double(requested.y);
        const auto h = std::clamp(suggested, minimum, maximum);
        requested = { static_cast<unsigned>(std::lround(h * ratio)), static_cast<unsigned>(std::lround(h)) };
      }
    }
    state = nextState;
    Commit(managed ? requested : Constrain(requested), configuration, preferredScale);
    UpdateScale();
  }

  void Commit(Size2u requested, libdecor_configuration *configuration,
              std::optional<unsigned> newScale = {}) {
    const auto nextScale = newScale.value_or(scale);
    const bool resized = requested != size || scale != nextScale;
    std::optional<detail::WaylandBuffer> buffer;
    if (!configured || resized) {
      buffer.emplace(connection->sharedMemory.get(), detail::WaylandPixels(requested, nextScale),
                     detail::WaylandBuffer::Use::Blank);
    }

    Resource<libdecor_state, libdecor_state_free> content{ libdecor_state_new(
        static_cast<int>(requested.x), static_cast<int>(requested.y)) };
    if (!content) {
      throw std::runtime_error("libdecor_state_new failed");
    }
    // Acknowledge the xdg configure before attaching content. The buffer proxy can
    // be retired after commit because Dune never reuses or modifies its backing file.
    libdecor_frame_commit(frame.get(), content.get(), configuration);
    if (buffer) {
      auto bufferScale = static_cast<int>(nextScale / 120);
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
      if (viewport) {
        // The viewport maps the entire buffer, including fractional rounding.
        bufferScale = 1;
        wp_viewport_set_destination(viewport.get(), static_cast<int>(requested.x),
                                    static_cast<int>(requested.y));
      }
#endif
      if (wl_surface_get_version(surface.get()) >= WL_SURFACE_SET_BUFFER_SCALE_SINCE_VERSION) {
        wl_surface_set_buffer_scale(surface.get(), bufferScale);
      }
      buffer->Submit(surface.get(), requested);
#if defined(DUNE_WAYLAND_PRESENTATION)
      for (auto &slot : presentation) {
        slot.reset();
      }
#endif
    } else {
      wl_surface_commit(surface.get());
    }

    configured = true;
    size = requested;
    if (libdecor_frame_is_floating(frame.get())) {
      floatingSize = size;
    }
    if (nextScale != scale) {
      scale = nextScale;
      Emit(EventScaleChanged{ ContentScale() });
    }
    if (resized) {
      Emit(EventWindowResized{ size, FramebufferSize() });
    }
    if (buffer) {
      // The compositor retains content between commits. A new blank
      // backing buffer is the point at which the client must repaint.
      Emit(EventWindowExposed{});
    }
  }

  // Declare first so the connection outlives every dependent proxy, including cursor buffers.
  std::shared_ptr<Connection> connection;
  Resource<wl_surface, wl_surface_destroy> surface;
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
  Resource<wp_viewport, wp_viewport_destroy> viewport;
  Resource<wp_fractional_scale_v1, wp_fractional_scale_v1_destroy> fractional;
#endif
  Resource<libdecor_frame, libdecor_frame_unref> frame;
  std::unordered_set<wl_output *> outputs;
  Cursor cursor{ Cursor::Arrow };
  std::unique_ptr<detail::WaylandBuffer> customCursor;
  Size2u cursorSize{};
  Point2u cursorHotspot{};

#if defined(DUNE_WAYLAND_PRESENTATION)
  std::array<std::optional<detail::WaylandBuffer>, 3> presentation;
#endif
  Size2u size;
  Size2u floatingSize;
  Size2u minSize{ 1, 1 };
  Size2u maxSize{ 32767, 32767 };
  libdecor_window_state state{ LIBDECOR_WINDOW_STATE_NONE };
  unsigned scale{ 120 };
  std::optional<unsigned> preferredScale;
  bool resizable;
  std::optional<Size2u> aspect;
  bool configured{};
};

#ifdef DUNE_WAYLAND_TEXT_INPUT
void Connection::AttachText() {
  if (!seat || !textManager || textInput) {
    return;
  }
  static const zwp_text_input_v3_listener callbacks{
    .enter =
        [](void *data, zwp_text_input_v3 *input, wl_surface *surface) {
          auto &self = *static_cast<Connection *>(data);
          self.Guard([&] {
            self.LeaveText();
            if (auto *peer = self.Lookup(surface)) {
              self.textFocus = peer;
              zwp_text_input_v3_enable(input);
              const auto rect = peer->textCaret;
              zwp_text_input_v3_set_cursor_rectangle(input, rect.x, rect.y, rect.width, rect.height);
              zwp_text_input_v3_commit(input);
            }
          });
        },
    .leave =
        [](void *data, zwp_text_input_v3 *, wl_surface *) {
          auto &self = *static_cast<Connection *>(data);
          self.Guard([&] { self.LeaveText(); });
        },
    .preedit_string =
        [](void *data, zwp_text_input_v3 *, const char *text, std::int32_t, std::int32_t) {
          auto &self = *static_cast<Connection *>(data);
          self.Guard([&] {
            if (self.textFocus) {
              self.textBatch.StagePreedit(text);
            }
          });
        },
    .commit_string =
        [](void *data, zwp_text_input_v3 *, const char *text) {
          auto &self = *static_cast<Connection *>(data);
          self.Guard([&] {
            if (self.textFocus) {
              self.textBatch.StageCommit(text);
            }
          });
        },
    // Dune does not advertise surrounding document text.
    .delete_surrounding_text = [](void *, zwp_text_input_v3 *, std::uint32_t, std::uint32_t) {},
    .done =
        [](void *data, zwp_text_input_v3 *, std::uint32_t) {
          auto &self = *static_cast<Connection *>(data);
          self.Guard([&] {
            if (self.textFocus) {
              self.textBatch.Done(*self.textFocus);
            }
          });
        }
  };
  textInput.reset(zwp_text_input_manager_v3_get_text_input(textManager.get(), seat.get()));
  if (!textInput || zwp_text_input_v3_add_listener(textInput.get(), &callbacks, this) < 0) {
    throw std::runtime_error("Wayland text input initialization failed");
  }
}

void Connection::LeaveText() {
  if (textFocus) {
    textBatch.Clear(*textFocus);
    textFocus = nullptr;
    textBatch = {};
  }
}
#endif

#ifdef DUNE_WAYLAND_TABLET
#include "WaylandTablet.hpp"
void Connection::ForgetTools(WaylandPeer *peer) noexcept {
  if (tabletSeat) {
    tabletSeat->Forget(peer);
  }
}
#endif

void Connection::Initialize(bool outputsOnly) {
  if (!display) {
    throw std::runtime_error("wl_display_connect failed. Check WAYLAND_DISPLAY and XDG_RUNTIME_DIR.");
  }
  if (!outputsOnly) {
    xkb.reset(xkb_context_new(XKB_CONTEXT_NO_FLAGS));
    if (!xkb) {
      throw std::runtime_error("xkb_context_new failed");
    }
  }

  static const wl_registry_listener callbacks{
    .global =
        [](void *data, wl_registry *, std::uint32_t name, const char *interface, std::uint32_t version) {
          auto &self = *static_cast<Connection *>(data);
          self.Guard([&] { self.Bind(name, interface, version); });
        },
    .global_remove =
        [](void *data, wl_registry *, std::uint32_t name) {
          auto &self = *static_cast<Connection *>(data);
          self.Guard([&] { self.Remove(name); });
        },
  };
  // Standalone monitor queries need neither a seat nor a libdecor plugin.
  static const wl_registry_listener outputCallbacks{
    .global =
        [](void *data, wl_registry *registry, std::uint32_t name, const char *interface,
           std::uint32_t version) {
          if (std::string_view{ interface } == wl_output_interface.name) {
            callbacks.global(data, registry, name, interface, version);
          }
        },
    .global_remove = callbacks.global_remove
  };
  registry.reset(wl_display_get_registry(display.get()));
  if (!registry ||
      wl_registry_add_listener(registry.get(), outputsOnly ? &outputCallbacks : &callbacks, this) < 0 ||
      wl_display_roundtrip(display.get()) < 0) {
    throw std::runtime_error("Wayland registry initialization failed");
  }
  Check();
  // The registry callbacks above issued the output bind requests. Wait for
  // their initial state before returning a snapshot or mapping a window.
  if (wl_display_roundtrip(display.get()) < 0) {
    throw std::runtime_error("Wayland output initialization failed");
  }
  Check();
  if (outputsOnly) {
    return;
  }
  if (!compositor || !sharedMemory) {
    throw std::runtime_error("Wayland requires wl_compositor and wl_shm globals");
  }

  static libdecor_interface errors{ .error = [](libdecor *, libdecor_error, const char *message) {
    if (auto self = ActiveConnection().lock()) {
      self->Guard([&] { throw std::runtime_error(message ? message : "libdecor error"); });
    }
  } };
  decor.reset(libdecor_new(display.get(), &errors));
  Check();
  if (!decor) {
    throw std::runtime_error("libdecor_new failed. Check the installed libdecor plugin.");
  }

  theme.reset(wl_cursor_theme_load(nullptr, 24, sharedMemory.get()));
  cursorSurface.reset(wl_compositor_create_surface(compositor.get()));
  if (!cursorSurface) {
    throw std::runtime_error("Could not create the Wayland cursor surface");
  }
}

void Connection::Bind(std::uint32_t name, std::string_view interface, std::uint32_t version) {
  const auto bind = [&](const wl_interface &type, unsigned supported) {
    auto *proxy = wl_registry_bind(registry.get(), name, &type, std::min(version, supported));
    if (!proxy) {
      throw std::runtime_error(std::string("Wayland could not bind ") + type.name);
    }
    return proxy;
  };

  if (interface == wl_compositor_interface.name && !compositor) {
    // Surface v3 supplies the integer fallback. Fractional scale is a separate global.
    compositor.reset(static_cast<wl_compositor *>(bind(wl_compositor_interface, 3)));
  } else if (interface == wl_shm_interface.name && !sharedMemory) {
    sharedMemory.reset(static_cast<wl_shm *>(bind(wl_shm_interface, 1)));
  } else if (interface == wl_data_device_manager_interface.name && !dataManager) {
    dataManager.reset(static_cast<wl_data_device_manager *>(bind(wl_data_device_manager_interface, 3)));
    dataManagerName = name;
#ifdef DUNE_WAYLAND_ICON
  } else if (interface == xdg_toplevel_icon_manager_v1_interface.name && !iconManager) {
    // The caller supplies one raster image, irrespective of preferred sizes.
    static const xdg_toplevel_icon_manager_v1_listener callbacks{
      .icon_size = [](void *, xdg_toplevel_icon_manager_v1 *, std::int32_t) {},
      .done = [](void *, xdg_toplevel_icon_manager_v1 *) {}
    };
    iconManager.reset(
        static_cast<xdg_toplevel_icon_manager_v1 *>(bind(xdg_toplevel_icon_manager_v1_interface, 1)));
    iconManagerName = name;
    if (xdg_toplevel_icon_manager_v1_add_listener(iconManager.get(), &callbacks, this) < 0) {
      throw std::runtime_error("Wayland icon manager initialization failed");
    }
#endif
#ifdef DUNE_WAYLAND_ACTIVATION
  } else if (interface == xdg_activation_v1_interface.name && !activationManager) {
    activationManager.reset(static_cast<xdg_activation_v1 *>(bind(xdg_activation_v1_interface, 1)));
    activationManagerName = name;
#endif
#ifdef DUNE_WAYLAND_TABLET
  } else if (interface == zwp_tablet_manager_v2_interface.name && !tabletManager) {
    tabletManager.reset(static_cast<zwp_tablet_manager_v2 *>(bind(zwp_tablet_manager_v2_interface, 1)));
    tabletManagerName = name;
#endif
#ifdef DUNE_WAYLAND_TEXT_INPUT
  } else if (interface == zwp_text_input_manager_v3_interface.name && !textManager) {
    textManager.reset(static_cast<zwp_text_input_manager_v3 *>(bind(zwp_text_input_manager_v3_interface, 1)));
    textManagerName = name;
#endif
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
  } else if (interface == wp_viewporter_interface.name && !viewporter) {
    viewporter.reset(static_cast<wp_viewporter *>(bind(wp_viewporter_interface, 1)));
    viewporterName = name;
  } else if (interface == wp_fractional_scale_manager_v1_interface.name && !scaleManager) {
    scaleManager.reset(
        static_cast<wp_fractional_scale_manager_v1 *>(bind(wp_fractional_scale_manager_v1_interface, 1)));
    scaleManagerName = name;
#endif
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
  } else if (interface == zwp_pointer_constraints_v1_interface.name && !constraints) {
    constraints.reset(
        static_cast<zwp_pointer_constraints_v1 *>(bind(zwp_pointer_constraints_v1_interface, 1)));
    constraintsName = name;
  } else if (interface == zwp_relative_pointer_manager_v1_interface.name && !relativeManager) {
    relativeManager.reset(
        static_cast<zwp_relative_pointer_manager_v1 *>(bind(zwp_relative_pointer_manager_v1_interface, 1)));
    relativeManagerName = name;
#endif
  } else if (interface == wl_seat_interface.name && !seat) {
    static const wl_seat_listener callbacks{
      .capabilities =
          [](void *data, wl_seat *, std::uint32_t capabilities) {
            auto &self = *static_cast<Connection *>(data);
            self.Guard([&] { self.Devices(capabilities); });
          },
      .name = [](void *, wl_seat *, const char *) {},
    };
    seat.reset(static_cast<wl_seat *>(bind(wl_seat_interface, 4)));
    seatName = name;
    if (wl_seat_add_listener(seat.get(), &callbacks, this) < 0) {
      throw std::runtime_error("Wayland seat listener initialization failed");
    }
  } else if (interface == wl_output_interface.name) {
    if (outputs.size() >= 256) {
      throw std::length_error("Too many Wayland outputs");
    }
#ifdef WL_OUTPUT_NAME_SINCE_VERSION
    constexpr auto outputVersion = 4;
#else
    constexpr auto outputVersion = 2;
#endif
    static const wl_output_listener callbacks{
      .geometry =
          [](void *data, wl_output *output, std::int32_t x, std::int32_t y, std::int32_t, std::int32_t,
             std::int32_t, const char *make, const char *model, std::int32_t transform) {
            auto &self = *static_cast<Connection *>(data);
            self.Guard([&] {
              auto &properties = self.outputs.at(output).properties;
              const bool rotated =
                  transform == WL_OUTPUT_TRANSFORM_90 || transform == WL_OUTPUT_TRANSFORM_270 ||
                  transform == WL_OUTPUT_TRANSFORM_FLIPPED_90 || transform == WL_OUTPUT_TRANSFORM_FLIPPED_270;
              properties.Geometry({ x, y }, rotated);
              if (wl_output_get_version(output) < 4) {
                const std::string_view brand{ make ? make : "" }, product{ model ? model : "" };
                if (brand.size() + product.size() < 4096 && detail::ValidText(brand) &&
                    detail::ValidText(product)) {
                  std::string label{ brand };
                  if (!brand.empty() && !product.empty()) {
                    label += ' ';
                  }
                  label += product;
                  properties.Name(label);
                }
              }
              if (wl_output_get_version(output) < WL_OUTPUT_DONE_SINCE_VERSION) {
                self.PublishOutput(output);
              }
            });
          },
      .mode =
          [](void *data, wl_output *output, std::uint32_t flags, std::int32_t width, std::int32_t height,
             std::int32_t refresh) {
            auto &self = *static_cast<Connection *>(data);
            self.Guard([&] {
              self.outputs.at(output).properties.Mode({ width, height }, refresh,
                                                      flags & WL_OUTPUT_MODE_CURRENT);
              if (wl_output_get_version(output) < WL_OUTPUT_DONE_SINCE_VERSION) {
                self.PublishOutput(output);
              }
            });
          },
      .done =
          [](void *data, wl_output *output) {
            auto &self = *static_cast<Connection *>(data);
            self.Guard([&] { self.PublishOutput(output); });
          },
      .scale =
          [](void *data, wl_output *output, std::int32_t scale) {
            auto &self = *static_cast<Connection *>(data);
            self.Guard([&] { self.outputs.at(output).properties.Scale(scale); });
          },
#ifdef WL_OUTPUT_NAME_SINCE_VERSION
      .name =
          [](void *data, wl_output *output, const char *name) {
            auto &self = *static_cast<Connection *>(data);
            self.Guard([&] {
              if (name && detail::ValidText(name)) {
                self.outputs.at(output).properties.Name(name);
              }
            });
          },
      .description = [](void *, wl_output *, const char *) {},
#endif
    };
    Output output{ name, static_cast<wl_output *>(bind(wl_output_interface, outputVersion)) };
    auto *proxy = output.proxy.get();
    if (wl_output_add_listener(proxy, &callbacks, this) < 0) {
      throw std::runtime_error("wl_output_add_listener failed");
    }
    outputs.emplace(proxy, std::move(output));
  }
#ifdef DUNE_WAYLAND_TABLET
  if (seat && tabletManager && !tabletSeat) {
    tabletSeat = std::make_unique<TabletSeat>(*this);
  }
#endif
#ifdef DUNE_WAYLAND_TEXT_INPUT
  AttachText();
#endif
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
  if (viewporter && scaleManager && (name == viewporterName || name == scaleManagerName)) {
    for (const auto &entry : windows) {
      entry.second->AttachScale();
    }
  }
#endif
  // Either global can arrive first or be removed and re-advertised.
  if (seat && dataManager && !transfers.Available()) {
    transfers.Attach(dataManager.get(), seat.get(), this,
                     [](void *owner, wl_surface *surface) -> detail::WindowPeer * {
                       return static_cast<Connection *>(owner)->Lookup(surface);
                     });
    transfers.Focus(keyboardFocus != nullptr);
  }
}

void Connection::PublishOutput(wl_output *output) {
  if (!outputs.at(output).properties.Done() || windows.empty()) {
    return;
  }
  for (const auto &entry : windows) {
    entry.second->UpdateScale();
  }
  detail::EmitGlobal(EventMonitorsChanged{});
}

std::vector<Monitor> Connection::Monitors() const {
  // Registry IDs keep iteration deterministic even when global names collide.
  std::vector<const Output *> ready;
  for (const auto &[proxy, output] : outputs) {
    if (output.properties.Current()) {
      ready.push_back(&output);
    }
  }
  std::ranges::sort(ready, {}, &Output::name);
  std::vector<Monitor> result;
  result.reserve(ready.size());
  for (const auto *output : ready) {
    result.push_back(*output->properties.Current());
  }
  return result;
}

void Connection::Remove(std::uint32_t name) {
#ifdef DUNE_WAYLAND_ICON
  if (iconManager && iconManagerName == name) {
    iconManager.reset();
  }
#endif
#ifdef DUNE_WAYLAND_ACTIVATION
  if (activationManager && activationManagerName == name) {
    CancelFocusRequest();
    activationManager.reset();
  }
#endif
#ifdef DUNE_WAYLAND_TABLET
  if ((seat && name == seatName) || (tabletManager && name == tabletManagerName)) {
    tabletSeat.reset();
    if (name == tabletManagerName) {
      tabletManager.reset();
    }
  }
#endif
#ifdef DUNE_WAYLAND_FRACTIONAL_SCALE
  // Existing surface extensions live independently of the two factories.
  if (viewporter && name == viewporterName) {
    viewporter.reset();
  }
  if (scaleManager && name == scaleManagerName) {
    scaleManager.reset();
  }
#endif
#ifdef DUNE_WAYLAND_TEXT_INPUT
  if ((seat && name == seatName) || (textManager && name == textManagerName)) {
    LeaveText();
    textInput.reset();
    if (name == textManagerName) {
      textManager.reset();
    }
  }
#endif
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
  if (constraints && name == constraintsName) {
    ReleaseConstraint();
    constraints.reset();
    return;
  }
  if (relativeManager && name == relativeManagerName) {
    if (relative) {
      ReleaseConstraint();
    }
    relativeManager.reset();
    return;
  }
#endif
  if (dataManager && name == dataManagerName) {
    transfers.Detach();
    dataManager.reset();
    return;
  }
  if (seat && name == seatName) {
    Devices(0);
    transfers.Detach();
    seat.reset();
    return;
  }
  for (auto entry = outputs.begin(); entry != outputs.end(); ++entry) {
    if (entry->second.name == name) {
      for (const auto &window : windows) {
        window.second->Leave(entry->first);
      }
      const bool announced = entry->second.properties.Current() != nullptr;
      outputs.erase(entry);
      if (announced && !windows.empty()) {
        detail::EmitGlobal(EventMonitorsChanged{});
      }
      return;
    }
  }
}

void Connection::Dispatch(int timeout, int clipboard, bool waitForEvent, Clock::time_point deadline) {
  auto *native = display.get();
  Check();

  // A plugin can share the main queue or maintain its own descriptor. Drain both
  // without blocking; poll once so keyboard repeat and nonblocking polling agree.
  auto drain = [&] {
    errno = 0;
    if (libdecor_dispatch(decor.get(), 0) < 0 && errno != EINTR) {
      throw std::runtime_error("libdecor dispatch failed");
    }
    if (wl_display_dispatch_pending(native) < 0) {
      throw std::runtime_error("Wayland event dispatch failed");
    }
    Check();
    activation.Update(keyboardFocus != nullptr, detail::EmitGlobal);
  };
  drain();
  // A finite key-repeat or gamepad deadline must not delay an event that
  // drain already queued. Clipboard, configure and buffer waits are separate.
  if (waitForEvent && detail::Pending()) {
    timeout = 0;
  }

  if (wl_display_prepare_read(native) < 0) {
    if (errno != EAGAIN) {
      throw std::runtime_error("Wayland prepare_read failed");
    }
    return;
  }

  std::array<pollfd, 4 + detail::WaylandTransfer::PollSlots> fds{
    pollfd{ wl_display_get_fd(native), POLLIN, 0 }, pollfd{ libdecor_get_fd(decor.get()), POLLIN, 0 },
    pollfd{ clipboard, POLLIN, 0 },
    pollfd{ waitForEvent ? detail::WakePipe::Instance().Reader() : -1, POLLIN, 0 }
  };
  transfers.Watch(std::span{ fds }.subspan<4>(), timeout);
  if (fds[1].fd == fds[0].fd) {
    fds[1].fd = -1;
  }
  if (wl_display_flush(native) < 0) {
    if (errno != EAGAIN) {
      wl_display_cancel_read(native);
      throw std::runtime_error("Wayland flush failed");
    }
    fds[0].events |= POLLOUT;
  }
  if (waitForEvent && repeating) {
    deadline = std::min(deadline, nextRepeat);
  }
  const int result = poll(fds.data(), fds.size(), detail::WaitMilliseconds(deadline, timeout));
  const int pollError = errno;
  if (result > 0 && (fds[0].revents & POLLIN)) {
    if (wl_display_read_events(native) < 0) {
      throw std::runtime_error("Wayland read failed");
    }
  } else {
    wl_display_cancel_read(native);
  }
  if (result < 0 && pollError == EINTR) {
    return;
  }
  if (result < 0 || ((fds[0].revents | fds[1].revents | fds[3].revents) & (POLLERR | POLLHUP | POLLNVAL))) {
    throw std::runtime_error("Wayland display or decoration connection failed");
  }
  if (fds[3].revents & POLLIN) {
    detail::WakePipe::Instance().Drain();
  }
  drain();
  transfers.Service();
}

wl_cursor_image *Connection::CursorImage(Cursor shape) const {
  if (!theme) {
    return nullptr;
  }
  auto lookup = [&](const char *name, const char *alternate) -> wl_cursor_image * {
    auto *cursor = wl_cursor_theme_get_cursor(theme.get(), name);
    if (!cursor) {
      cursor = wl_cursor_theme_get_cursor(theme.get(), alternate);
    }
    return cursor && cursor->image_count ? cursor->images[0] : nullptr;
  };
  switch (shape) {
  case Cursor::Arrow:
    return lookup("default", "left_ptr");
  case Cursor::Text:
    return lookup("text", "xterm");
  case Cursor::Hand:
    return lookup("pointer", "hand2");
  case Cursor::Crosshair:
    return lookup("crosshair", "cross");
  case Cursor::Move:
    return lookup("move", "fleur");
  case Cursor::Grab:
    return lookup("grab", "openhand");
  case Cursor::Grabbing:
    return lookup("grabbing", "closedhand");
  case Cursor::ResizeHorizontal:
    return lookup("ew-resize", "sb_h_double_arrow");
  case Cursor::ResizeVertical:
    return lookup("ns-resize", "sb_v_double_arrow");
  case Cursor::ResizeNWSE:
    return lookup("nwse-resize", "top_left_corner");
  case Cursor::ResizeNESW:
    return lookup("nesw-resize", "top_right_corner");
  case Cursor::Wait:
    return lookup("wait", "watch");
  case Cursor::NotAllowed:
    return lookup("not-allowed", "forbidden");
  case Cursor::Help:
    return lookup("help", "question_arrow");
  case Cursor::Hidden:
    return nullptr;
  }
  return nullptr;
}

bool Connection::ShowCursor(Cursor shape) {
  if (shape == Cursor::Hidden) {
    wl_pointer_set_cursor(pointer.get(), enterSerial, nullptr, 0, 0);
    return true;
  }
  auto *image = CursorImage(shape);
  auto *buffer = image ? wl_cursor_image_get_buffer(image) : nullptr;
  if (!buffer) {
    return false;
  }
  wl_pointer_set_cursor(pointer.get(), enterSerial, cursorSurface.get(), static_cast<int>(image->hotspot_x),
                        static_cast<int>(image->hotspot_y));
  wl_surface_attach(cursorSurface.get(), buffer, 0, 0);
  wl_surface_damage(cursorSurface.get(), 0, 0, static_cast<int>(image->width),
                    static_cast<int>(image->height));
  wl_surface_commit(cursorSurface.get());
  return true;
}

MouseButton Button(std::uint32_t button) {
  switch (button) {
  case BTN_LEFT:
    return MouseButton::Left;
  case BTN_RIGHT:
    return MouseButton::Right;
  case BTN_MIDDLE:
    return MouseButton::Middle;
  case BTN_SIDE:
  case BTN_BACK:
    return MouseButton::Back;
  case BTN_EXTRA:
  case BTN_FORWARD:
    return MouseButton::Forward;
  default:
    return MouseButton::Other;
  }
}

float Coordinate(wl_fixed_t value) {
  return static_cast<float>(wl_fixed_to_double(value));
}

#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
bool Connection::ReleaseConstraint() noexcept {
  if (!lock && !confinement && !relative) {
    return true;
  }
  lockPosition.reset();
  relative.reset();
  lock.reset();
  confinement.reset();
  // Focus changes can be the last event dispatched before the application
  // suspends its event loop. Send the release without waiting for another poll.
  return wl_display_flush(display.get()) >= 0 || errno == EAGAIN;
}

bool Connection::RequestConstraint(wl_surface *surface, PointerMode mode) {
  // A null region follows the surface's input region across resizes. A one-shot
  // request cannot silently reactivate after the compositor releases it.
  constexpr auto lifetime = ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT;
  if (mode == PointerMode::Confined) {
    static const zwp_confined_pointer_v1_listener callbacks{
      .confined = [](void *, zwp_confined_pointer_v1 *) {},
      .unconfined =
          [](void *data, zwp_confined_pointer_v1 *proxy) {
            auto &self = *static_cast<Connection *>(data);
            if (self.confinement.get() == proxy) {
              self.ReleaseConstraint();
            }
          }
    };
    confinement.reset(zwp_pointer_constraints_v1_confine_pointer(constraints.get(), surface, pointer.get(),
                                                                 nullptr, lifetime));
    return confinement && zwp_confined_pointer_v1_add_listener(confinement.get(), &callbacks, this) == 0;
  }

  static const zwp_relative_pointer_v1_listener motionCallbacks{
    .relative_motion =
        [](void *data, zwp_relative_pointer_v1 *proxy, std::uint32_t, std::uint32_t, wl_fixed_t dx,
           wl_fixed_t dy, wl_fixed_t, wl_fixed_t) {
          auto &self = *static_cast<Connection *>(data);
          self.Guard([&] {
            // Until locked, the same movement can arrive as both relative and
            // absolute input in either order. Use only the absolute stream then.
            if (self.relative.get() == proxy && self.lockPosition && self.pointerFocus) {
              self.pointerFocus->Emit(
                  EventMouseMoved{ *self.lockPosition, { Coordinate(dx), Coordinate(dy) } });
            }
          });
        }
  };
  static const zwp_locked_pointer_v1_listener lockCallbacks{
    .locked =
        [](void *data, zwp_locked_pointer_v1 *proxy) {
          auto &self = *static_cast<Connection *>(data);
          if (self.lock.get() == proxy && self.pointerFocus) {
            self.lockPosition = self.pointerFocus->input.MousePosition();
          }
        },
    .unlocked =
        [](void *data, zwp_locked_pointer_v1 *proxy) {
          auto &self = *static_cast<Connection *>(data);
          if (self.lock.get() == proxy) {
            self.ReleaseConstraint();
          }
        }
  };
  relative.reset(zwp_relative_pointer_manager_v1_get_relative_pointer(relativeManager.get(), pointer.get()));
  if (!relative || zwp_relative_pointer_v1_add_listener(relative.get(), &motionCallbacks, this) < 0) {
    return false;
  }
  lock.reset(
      zwp_pointer_constraints_v1_lock_pointer(constraints.get(), surface, pointer.get(), nullptr, lifetime));
  return lock && zwp_locked_pointer_v1_add_listener(lock.get(), &lockCallbacks, this) == 0;
}
#endif

const wl_pointer_listener pointerCallbacks{
  .enter =
      [](void *data, wl_pointer *, std::uint32_t serial, wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] {
          connection.enterSerial = serial;
          connection.SetPointerFocus(connection.Lookup(surface));
          if (auto *peer = connection.pointerFocus) {
            peer->DisplayCursor();
            peer->Emit(EventMouseMoved{ { Coordinate(x), Coordinate(y) }, {} });
          }
        });
      },
  .leave = [](void *data, wl_pointer *, std::uint32_t,
              wl_surface *) { static_cast<Connection *>(data)->SetPointerFocus(nullptr); },
  .motion =
      [](void *data, wl_pointer *, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] {
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
          if (connection.lockPosition) {
            return;
          }
#endif
          if (auto *peer = connection.pointerFocus) {
            const Point2f position{ Coordinate(x), Coordinate(y) };
            peer->Emit(EventMouseMoved{ position, position - peer->input.MousePosition() });
          }
        });
      },
  .button =
      [](void *data, wl_pointer *, std::uint32_t serial, std::uint32_t, std::uint32_t button,
         std::uint32_t state) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] {
          if (auto *peer = connection.pointerFocus) {
            if (peer == connection.keyboardFocus) {
              connection.Input(serial);
            }
#ifdef DUNE_WAYLAND_SHELL
            if (button == BTN_LEFT && peer->FrameButton(serial, state == WL_POINTER_BUTTON_STATE_PRESSED)) {
              return;
            }
#endif
            peer->Emit(EventMouseButton{ Button(button), state == WL_POINTER_BUTTON_STATE_PRESSED,
                                         peer->input.MousePosition() });
          }
        });
      },
  .axis =
      [](void *data, wl_pointer *, std::uint32_t, std::uint32_t axis, wl_fixed_t value) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] {
          if (auto *peer = connection.pointerFocus) {
            Vector2f delta;
            if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
              delta.y = -Coordinate(value);
            } else {
              delta.x = Coordinate(value);
            }
            peer->Emit(EventScroll{ delta, true });
          }
        });
      }
};

void Connection::ReadKeymap(std::uint32_t format, int fd, std::uint32_t size) {
  repeating = 0;
  if (keyboardFocus) {
    keyboardFocus->UpdateModifiers(keyboardFocus->input, {});
  }
  if (format == WL_KEYBOARD_KEYMAP_FORMAT_NO_KEYMAP) {
    keyState.reset();
    return;
  }
  constexpr auto maxKeymap = 16u * 1024u * 1024u;
  if (format != WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 || !size || size > maxKeymap) {
    throw std::runtime_error("Unsupported Wayland keymap format or size");
  }

  // Read an owned copy so a truncated shared file cannot SIGBUS the client during parsing.
  std::string source(size, '\0');
  std::size_t offset = 0;
  while (offset < source.size()) {
    const auto count = pread(fd, source.data() + offset, source.size() - offset, static_cast<off_t>(offset));
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0) {
      throw std::runtime_error("Incomplete Wayland keymap");
    }
    offset += static_cast<std::size_t>(count);
  }

  Resource<xkb_keymap, xkb_keymap_unref> map{ xkb_keymap_new_from_string(
      xkb.get(), source.c_str(), XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS) };
  if (!map) {
    throw std::runtime_error("xkbcommon rejected the Wayland keymap");
  }
  keyState.reset(xkb_state_new(map.get()));
  if (!keyState) {
    throw std::runtime_error("Could not initialize the Wayland keyboard state");
  }
}

Flags<Modifier> Modifiers(xkb_state *state) {
  Flags<Modifier> result;
  if (state) {
    auto enabled = [&](const char *name) {
      return xkb_state_mod_name_is_active(state, name, XKB_STATE_MODS_EFFECTIVE) > 0;
    };
    result.Set(Modifier::Shift, enabled(XKB_MOD_NAME_SHIFT));
    result.Set(Modifier::Control, enabled(XKB_MOD_NAME_CTRL));
    result.Set(Modifier::Alt, enabled(XKB_MOD_NAME_ALT));
    result.Set(Modifier::Super, enabled(XKB_MOD_NAME_LOGO));
    result.Set(Modifier::CapsLock, enabled(XKB_MOD_NAME_CAPS));
  }
  return result;
}

void Connection::Key(ScanCode code, bool down, bool repeated, bool entering) {
  if (!keyboardFocus || code > std::numeric_limits<xkb_keycode_t>::max() - 8) {
    return;
  }
  // Wayland reports evdev positions. XKB numbering reserves the initial eight slots.
  const xkb_keycode_t key = code + 8;
  auto *state = keyState.get();
  const auto symbol = state ? xkb_state_key_get_one_sym(state, key) : XKB_KEY_NoSymbol;
  auto logical = symbol;
  auto physical = PhysicalKey::Unknown;
  if (state) {
    auto *map = xkb_state_get_keymap(state);
    if (const char *name = xkb_keymap_key_get_name(map, key)) {
      physical = detail::XkbPosition(name);
    }
    const auto layout = xkb_state_key_get_layout(state, key);
    const xkb_keysym_t *base{};
    if (layout != XKB_LAYOUT_INVALID && xkb_keymap_key_get_syms_by_level(map, key, layout, 0, &base) == 1 &&
        (symbol < XKB_KEY_KP_Space || symbol > XKB_KEY_KP_Equal)) {
      logical = *base;
    }
  }
  const EventKey event{ code, symbol, Modifiers(state), down, repeated, detail::XkbKey(logical), physical };
  if (entering) {
    // Keys already held when focus arrives update the snapshot without spuriously typing text.
    keyboardFocus->input.Apply(Event{ keyboardFocus->id, event });
    return;
  }
  const bool consumed = detail::DispatchShortcut(*keyboardFocus, event);
  if (!consumed) {
    keyboardFocus->Emit(event);
  }
  if (!down) {
    if (code == repeating) {
      repeating = 0;
    }
    return;
  }

  if (!state) {
    return;
  }
  if (!repeated && repeatPeriod.count() > 0 && xkb_keymap_key_repeats(xkb_state_get_keymap(state), key)) {
    repeating = code;
    nextRepeat = Clock::now() + repeatDelay;
  }
  if (consumed) {
    return;
  }

#ifdef DUNE_WAYLAND_TEXT_INPUT
  // The IM consumes the physical keys it handles. Continue translating
  // forwarded keys when no composition is active (including no IM installed).
  if (textFocus == keyboardFocus && textBatch.Composing()) {
    return;
  }
#endif
  std::array<char, 64> bytes{};
  const auto length = xkb_state_key_get_utf8(state, key, bytes.data(), bytes.size());
  if (length > 0 && static_cast<std::size_t>(length) < bytes.size() &&
      static_cast<unsigned char>(bytes[0]) >= 0x20 && bytes[0] != 0x7f) {
    keyboardFocus->Emit(EventText{ std::string(bytes.data(), static_cast<std::size_t>(length)) });
  }
}

void Connection::Focus(WaylandPeer *window) {
  repeating = 0;
  if (keyboardFocus != window) {
#ifdef DUNE_WAYLAND_ACTIVATION
    CancelFocusRequest();
#endif
#ifdef DUNE_WAYLAND_POINTER_PROTOCOLS
    ReleaseConstraint();
#endif
    if (keyboardFocus) {
      keyboardFocus->Emit(EventFocus{ false });
    }
    keyboardFocus = window;
    transfers.Focus(window != nullptr);
    if (keyboardFocus) {
      keyboardFocus->Emit(EventFocus{ true });
    }
  }
}

const wl_keyboard_listener keyboardCallbacks{
  .keymap =
      [](void *data, wl_keyboard *, std::uint32_t format, int fd, std::uint32_t size) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] { connection.ReadKeymap(format, fd, size); });
        close(fd);
      },
  .enter =
      [](void *data, wl_keyboard *, std::uint32_t, wl_surface *surface, wl_array *keys) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] {
          connection.Focus(connection.Lookup(surface));
          const auto *held = static_cast<const std::uint32_t *>(keys->data);
          for (std::size_t i = 0; i < keys->size / sizeof(std::uint32_t); ++i) {
            connection.Key(held[i], true, false, true);
          }
        });
      },
  .leave =
      [](void *data, wl_keyboard *, std::uint32_t, wl_surface *) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] { connection.Focus(nullptr); });
      },
  .key =
      [](void *data, wl_keyboard *, std::uint32_t serial, std::uint32_t, std::uint32_t key,
         std::uint32_t state) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] {
          connection.Input(serial);
          connection.Key(key, state == WL_KEYBOARD_KEY_STATE_PRESSED);
        });
      },
  .modifiers =
      [](void *data, wl_keyboard *, std::uint32_t, std::uint32_t depressed, std::uint32_t latched,
         std::uint32_t locked, std::uint32_t group) {
        auto &connection = *static_cast<Connection *>(data);
        if (connection.keyState) {
          xkb_state_update_mask(connection.keyState.get(), depressed, latched, locked, 0, 0, group);
          if (auto *peer = connection.keyboardFocus) {
            peer->UpdateModifiers(peer->input, Modifiers(connection.keyState.get()));
          }
        }
      },
  .repeat_info =
      [](void *data, wl_keyboard *, std::int32_t rate, std::int32_t delay) {
        auto &connection = *static_cast<Connection *>(data);
        connection.repeating = 0;
        connection.repeatDelay = std::chrono::milliseconds{ std::max(delay, 0) };
        connection.repeatPeriod = std::chrono::milliseconds{ rate > 0 ? std::max(1000 / rate, 1) : 0 };
      }
};

// Seat version 4 only sends position samples. A frame may span several reads.
const wl_touch_listener touchCallbacks{
  .down =
      [](void *data, wl_touch *, std::uint32_t, std::uint32_t, wl_surface *surface, std::int32_t id,
         wl_fixed_t x, wl_fixed_t y) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] {
          connection.contacts.Begin(connection.Lookup(surface), static_cast<std::uint32_t>(id),
                                    { Coordinate(x), Coordinate(y) });
        });
      },
  .up =
      [](void *data, wl_touch *, std::uint32_t, std::uint32_t, std::int32_t id) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] { connection.contacts.Update(static_cast<std::uint32_t>(id), {}, true); });
      },
  .motion =
      [](void *data, wl_touch *, std::uint32_t, std::int32_t id, wl_fixed_t x, wl_fixed_t y) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] {
          connection.contacts.Update(static_cast<std::uint32_t>(id), Point2f{ Coordinate(x), Coordinate(y) },
                                     false);
        });
      },
  .frame =
      [](void *data, wl_touch *) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] { connection.contacts.Frame(); });
      },
  .cancel =
      [](void *data, wl_touch *) {
        auto &connection = *static_cast<Connection *>(data);
        connection.Guard([&] { connection.contacts.CancelAll(); });
      }
};

void Connection::Devices(std::uint32_t capabilities) {
  if (!(capabilities & WL_SEAT_CAPABILITY_TOUCH)) {
    contacts.CancelAll();
    touch.reset();
  } else if (!touch) {
    touch.reset(wl_seat_get_touch(seat.get()));
    if (!touch || wl_touch_add_listener(touch.get(), &touchCallbacks, this) < 0) {
      throw std::runtime_error("Wayland touch initialization failed");
    }
  }
  if (!(capabilities & WL_SEAT_CAPABILITY_POINTER)) {
    auto *previous = pointerFocus;
    SetPointerFocus(nullptr);
    if (previous) {
      for (const auto button : { MouseButton::Left, MouseButton::Right, MouseButton::Middle,
                                 MouseButton::Back, MouseButton::Forward, MouseButton::Other }) {
        if (previous->input.Pressed(button)) {
          previous->Emit(EventMouseButton{ button, false, previous->input.MousePosition() });
        }
      }
    }
    pointer.reset();
  } else if (!pointer) {
    pointer.reset(wl_seat_get_pointer(seat.get()));
    if (!pointer || wl_pointer_add_listener(pointer.get(), &pointerCallbacks, this) < 0) {
      throw std::runtime_error("Wayland pointer initialization failed");
    }
  }
  if (!(capabilities & WL_SEAT_CAPABILITY_KEYBOARD)) {
    Focus(nullptr);
    keyboard.reset();
    keyState.reset();
    repeatPeriod = {};
  } else if (!keyboard) {
    keyboard.reset(wl_seat_get_keyboard(seat.get()));
    if (!keyboard || wl_keyboard_add_listener(keyboard.get(), &keyboardCallbacks, this) < 0) {
      throw std::runtime_error("Wayland keyboard initialization failed");
    }
  }
}
} // namespace

#if defined(DUNE_WAYLAND_PRESENTATION)
detail::Status detail::PresentWaylandSurface(wl_surface *surface, Size2u size,
                                             std::span<const Color> pixels) {
  auto connection = ActiveConnection().lock();
  auto *peer = connection ? connection->Lookup(surface) : nullptr;
  if (!peer) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Cannot present to a closed or foreign Wayland surface" });
  }
  try {
    connection->Check();
    return peer->Present(size, pixels);
  } catch (const std::length_error &error) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, error.what() });
  } catch (const std::runtime_error &error) {
    return PlatformError(error.what());
  }
}
#endif

std::unique_ptr<detail::WindowPeer> detail::CreatePeer(const WindowConfig &config) {
  if (config.opacity) {
    throw std::runtime_error("The Wayland backend does not support whole-window opacity");
  }
  if (!config.visible) {
    throw std::runtime_error("The Wayland backend does not support initially hidden windows");
  }
  if (config.title.size() > 4000) {
    throw std::invalid_argument("Wayland titles are limited to 4000 bytes");
  }
  if (!WaylandBuffer::Fits(config.size)) {
    throw std::invalid_argument("Window exceeds the signed Wayland shared-memory pool limit");
  }
  return std::make_unique<WaylandPeer>(config);
}

void detail::PrepareWake() {
  (void)WakePipe::Instance();
}

void detail::SignalWake() noexcept {
  WakePipe::Instance().Signal();
}

void detail::Pump(bool block, Clock::time_point deadline) {
  auto connection = Connect();
  int timeout = block ? -1 : 0;
#ifdef DUNE_WINDOW_GAMEPADS
  const int interval = SampleGamepads() ? 8 : 250;
  if (Pending()) {
    timeout = 0;
  } else {
    timeout = timeout < 0 ? interval : std::min(timeout, interval);
  }
#endif
  connection->Dispatch(timeout, -1, block, deadline);
  if (connection->repeating && Clock::now() >= connection->nextRepeat) {
    connection->Key(connection->repeating, true, true);
    connection->nextRepeat = Clock::now() + connection->repeatPeriod;
  }
}

std::expected<std::vector<Monitor>, Error> Monitors() {
  try {
    if (auto active = ActiveConnection().lock()) {
      // Do not dispatch unrelated keyboard or surface callbacks from a query.
      // The application event pump publishes completed monitor changes.
      active->Check();
      return active->Monitors();
    }
    Connection connection;
    connection.Initialize(true);
    return connection.Monitors();
  } catch (const std::length_error &error) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, error.what() });
  } catch (const std::runtime_error &error) {
    return detail::PlatformError(error.what());
  }
}

namespace {
std::expected<std::string, Error> ReceiveClipboard(const ClipboardFormat *requested = nullptr,
                                                   detail::clipboard::Formats *offered = nullptr) {
  try {
    auto connection = Connect();
    return connection->transfers.Read(
        connection->display.get(), [&](int wait, int fd) { connection->Dispatch(wait, fd); }, requested,
        offered);
  } catch (const std::runtime_error &error) {
    return detail::PlatformError(error.what());
  }
}

detail::Status PublishClipboard(std::string_view text, std::string type = {}) {
  try {
    auto connection = Connect();
    const auto sent = connection->transfers.Publish(connection->dataManager.get(), text, std::move(type));
    if (!sent) {
      return sent;
    }
    if (wl_display_flush(connection->display.get()) < 0 && errno != EAGAIN) {
      return detail::PlatformError("Wayland clipboard request could not be sent");
    }
    return {};
  } catch (const std::runtime_error &error) {
    return detail::PlatformError(error.what());
  }
}
} // namespace

std::expected<std::string, Error> ClipboardText() {
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Wayland clipboard requires the main thread and an open window" });
  }
  return ReceiveClipboard();
}

detail::Status SetClipboardText(std::string_view text) {
  if (text.size() > detail::MaxTransferBytes) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Wayland clipboard exceeds 4 MiB" });
  }
  if (!detail::ValidText(text)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid UTF-8 clipboard text" });
  }
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Wayland clipboard requires the main thread and an open window" });
  }
  return PublishClipboard(text);
}

namespace detail::clipboard {
std::expected<Formats, Error> Discover() {
  Formats offered;
  auto result = ReceiveClipboard(nullptr, &offered);
  if (!result) {
    return std::unexpected(result.error());
  }
  return offered;
}
Result Read(const ClipboardFormat &format) {
  if (format.kind == Kind::Text) {
    return ClipboardText();
  }
  auto data = ReceiveClipboard(&format);
  if (!data) {
    return std::unexpected(data.error());
  }
  return Decode(format.kind, std::move(*data));
}
Status Write(const ClipboardFormat &format, const ClipboardData &data) {
  auto bytes = Encode(data);
  if (!bytes) {
    return std::unexpected(bytes.error());
  }
  return PublishClipboard(*bytes, Mime(format));
}
} // namespace detail::clipboard
} // namespace dune

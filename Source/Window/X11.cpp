#ifdef DUNE_X11_XINPUT2
#include "LinuxContacts.hpp"
#endif
#include "Commands.hpp"
#include "CursorImage.hpp"
#include "KeyMapping.hpp"
#include "LinuxInput.hpp"
#include "LinuxWake.hpp"
#include "Peer.hpp"

#include <cwchar>
#include <exception>
#ifdef DUNE_X11_XRENDER
#include "Pixels.hpp"
#endif
#ifdef DUNE_X11_XRANDR
#include "X11Mode.hpp"
#endif

#include <algorithm>
#include <bit>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <map>
#include <poll.h>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Keep Xlib's preprocessor names out of Dune and standard library headers.
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#ifdef DUNE_X11_XINPUT2
#include <X11/extensions/XInput2.h>
#ifdef XI_TouchBegin
#define DUNE_X11_TOUCH 1
#endif
#endif
#ifdef DUNE_X11_XRANDR
#include <X11/extensions/Xrandr.h>
#endif
#ifdef DUNE_X11_XRENDER
#include <X11/extensions/Xrender.h>
#endif
#include <X11/keysym.h>

#undef Status

#include "X11Input.hpp"
#include "X11Transfer.hpp"
#ifdef DUNE_X11_XRANDR
#include "X11Fullscreen.hpp"
#endif
#ifdef DUNE_X11_TOUCH
#include "X11Pen.hpp"
#endif

namespace dune {
namespace {
#ifdef DUNE_X11_TOUCH
std::optional<int> TouchExtension(Display *display) {
  int opcode{}, eventBase{}, errorBase{};
  if (!XQueryExtension(display, "XInputExtension", &opcode, &eventBase, &errorBase)) {
    return {};
  }
  // A legacy XInput server can reject the XI2 version query itself.
  detail::x11::ForeignRequests requests(display);
  int major = 2, minor = 2;
  if (XIQueryVersion(display, &major, &minor) != Success || !requests.Check() || major < 2 ||
      (major == 2 && minor < 2)) {
    return {};
  }
  return opcode;
}

bool SelectTouch(Display *display, ::Window window) {
  // Only select the master stream so an attached device cannot report twice.
  unsigned char mask[XIMaskLen(XI_TouchEnd)]{};
  XISetMask(mask, XI_TouchBegin);
  XISetMask(mask, XI_TouchUpdate);
  XISetMask(mask, XI_TouchEnd);
  XIEventMask events{ XIAllMasterDevices, static_cast<int>(sizeof(mask)), mask };
  detail::x11::ForeignRequests requests(display);
  return XISelectEvents(display, window, &events, 1) == Success && requests.Check();
}
#endif

#ifdef DUNE_X11_XRANDR
std::optional<int> WatchMonitors(Display *display) {
  int eventBase{}, errorBase{}, major{}, minor{};
  if (!XRRQueryExtension(display, &eventBase, &errorBase) || !XRRQueryVersion(display, &major, &minor) ||
      major < 1 || (major == 1 && minor < 3)) {
    return {};
  }
  // Subscribe once per connection, independent of how many windows exist.
  int mask = RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask | RROutputChangeNotifyMask;
#ifdef RRResourceChangeNotifyMask
  if (major > 1 || minor >= 4) {
    mask |= RRResourceChangeNotifyMask;
  }
#endif
  XRRSelectInput(display, DefaultRootWindow(display), mask);
  return eventBase;
}

std::expected<std::vector<Monitor>, Error> QueryMonitors(Display *display) {
  const auto root = DefaultRootWindow(display);
  std::unique_ptr<XRRScreenResources, decltype(&XRRFreeScreenResources)> resources{
    XRRGetScreenResourcesCurrent(display, root), XRRFreeScreenResources
  };
  if (!resources) {
    return detail::PlatformError("Cannot query XRandR screen resources");
  }

  // Bound Dune's allocations and server round trips even if every output
  // references the entire mode table. The protocol uses 16-bit list lengths.
  if (resources->noutput < 0 || resources->nmode < 0 || (resources->noutput && !resources->outputs) ||
      (resources->nmode && !resources->modes)) {
    return detail::PlatformError("Invalid XRandR screen resources");
  }
  if (resources->noutput > 1024 || resources->nmode > 65535) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many XRandR outputs or modes" });
  }
  std::map<RRMode, DisplayMode> modes;
  for (int i = 0; i < resources->nmode; ++i) {
    const auto &mode = resources->modes[i];
    if (mode.width && mode.height) {
      const auto rate = detail::X11RefreshRate(mode.dotClock, mode.hTotal, mode.vTotal,
                                               mode.modeFlags & RR_Interlace, mode.modeFlags & RR_DoubleScan);
      modes.emplace(mode.id, DisplayMode{ { mode.width, mode.height }, rate });
    }
  }

  const auto primary = XRRGetOutputPrimary(display, root);
  std::vector<Monitor> monitors;
  int remainingModes = 262144;
  for (int i = 0; i < resources->noutput; ++i) {
    const auto id = resources->outputs[i];
    std::unique_ptr<XRROutputInfo, decltype(&XRRFreeOutputInfo)> output{
      XRRGetOutputInfo(display, resources.get(), id), XRRFreeOutputInfo
    };
    if (!output) {
      return detail::PlatformError("Cannot query XRandR output");
    }
    if (output->connection == RR_Disconnected || !output->crtc) {
      continue;
    }

    std::unique_ptr<XRRCrtcInfo, decltype(&XRRFreeCrtcInfo)> crtc{
      XRRGetCrtcInfo(display, resources.get(), output->crtc), XRRFreeCrtcInfo
    };
    if (!crtc || !crtc->mode || !crtc->width || !crtc->height || crtc->width > INT_MAX ||
        crtc->height > INT_MAX) {
      return detail::PlatformError("Invalid XRandR output geometry");
    }
    if (output->nameLen < 0 || (output->nameLen && !output->name) || output->nmode < 0 ||
        (output->nmode && !output->modes)) {
      return detail::PlatformError("Invalid XRandR output information");
    }
    if (output->nameLen > 4096 || output->nmode > 65535 || output->nmode > remainingModes) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "XRandR output information exceeds limits" });
    }
    remainingModes -= output->nmode;
    const auto current = modes.find(crtc->mode);
    if (current == modes.end()) {
      return detail::PlatformError("XRandR current mode missing from screen resources");
    }

    // Bounds are already rotated by the server. Physical modes retain their
    // advertised dimensions, even when multiple outputs share a single CRTC.
    std::string name;
    if (output->nameLen) {
      name.assign(output->name, static_cast<std::size_t>(output->nameLen));
    }
    if (name.empty() || !detail::ValidText(name)) {
      name = "Output " + std::to_string(id);
    }
    monitors.push_back({ std::move(name),
                         { crtc->x, crtc->y, static_cast<int>(crtc->width), static_cast<int>(crtc->height) },
                         1.f,
                         current->second.refreshRate,
                         id == primary,
                         { current->second } });
    auto &choices = monitors.back().modes;
    for (int j = 0; j < output->nmode; ++j) {
      if (auto mode = modes.find(output->modes[j]); mode != modes.end()) {
        choices.push_back(mode->second);
      }
    }
    std::ranges::sort(choices, {}, [](const DisplayMode &mode) {
      return std::tuple{ mode.pixels.x, mode.pixels.y, mode.refreshRate };
    });
    choices.erase(std::ranges::unique(choices).begin(), choices.end());
  }
  return monitors;
}
#endif

#ifdef DUNE_X11_XRENDER
// The server retains the cursor after XDefineCursor. Its source Picture
// and all temporary upload resources can be released immediately.
struct CursorUpload {
  Display *display;
  XImage *image{};
  Pixmap pixmap{};
  GC context{};
  Picture picture{};

  explicit CursorUpload(Display *display) : display(display) {}
  CursorUpload(const CursorUpload &) = delete;
  CursorUpload &operator=(const CursorUpload &) = delete;

  ~CursorUpload() {
    if (picture) {
      XRenderFreePicture(display, picture);
    }
    if (context) {
      XFreeGC(display, context);
    }
    if (pixmap) {
      XFreePixmap(display, pixmap);
    }
    if (image) {
      XDestroyImage(image);
    }
  }
};
#endif

class XPeer;
enum class PointerMode { Free, Confined, Relative };

struct Connection {
  Display *display = XOpenDisplay(nullptr);
  XIM inputMethod = display ? XOpenIM(display, nullptr, nullptr, nullptr) : nullptr;
  std::unordered_map<::Window, XPeer *> windows;
  std::array<PhysicalKey, 256> positions{};
  std::optional<detail::x11::Transfers> transfers;
  detail::Activation activation;
  bool checkFocus{};
  XPeer *pointerOwner{}; // XGrabPointer replaces any previous grab on this connection.
#ifdef DUNE_X11_TOUCH
  std::optional<int> touchOpcode;
  detail::x11::Pens pens;
#endif
#ifdef DUNE_X11_XRANDR
  std::optional<int> randrBase;
#endif
#ifdef DUNE_X11_XRENDER
  const XRenderPictFormat *cursorFormat{}; // Borrowed from XRender for this display.
#endif

  void RefreshKeys() {
    positions.fill(PhysicalKey::Unknown);
    if (auto *keyboard = XkbGetKeyboard(display, XkbNamesMask, XkbUseCoreKbd)) {
      if (keyboard->names && keyboard->names->keys) {
        for (unsigned i = keyboard->min_key_code; i <= keyboard->max_key_code; ++i) {
          std::string_view name{ keyboard->names->keys[i].name, XkbKeyNameLength };
          positions[i] = detail::XkbPosition(name.substr(0, name.find('\0')));
        }
      }
      XkbFreeKeyboard(keyboard, XkbAllComponentsMask, True);
    }
  }

  Connection() {
    // Prefer real release events, so the input snapshot distinguishes held
    // keys from independent presses even while the server generates repeats.
    if (display) {
      Bool supported{};
      XkbSetDetectableAutoRepeat(display, True, &supported);
      RefreshKeys();
#ifdef DUNE_X11_TOUCH
      touchOpcode = TouchExtension(display);
      if (touchOpcode) {
        detail::x11::WatchPens(display);
        pens = detail::x11::QueryPens(display);
      }
#endif
#ifdef DUNE_X11_XRANDR
      randrBase = WatchMonitors(display);
#endif
#ifdef DUNE_X11_XRENDER
      int eventBase{}, errorBase{}, major{}, minor{};
      if (XRenderQueryExtension(display, &eventBase, &errorBase) &&
          XRenderQueryVersion(display, &major, &minor) && (major > 0 || minor >= 5)) {
        cursorFormat = XRenderFindStandardFormat(display, PictStandardARGB32);
      }
#endif
    }
  }

  ~Connection() {
    transfers.reset();
    if (inputMethod) {
      XCloseIM(inputMethod);
    }
    if (display) {
      XCloseDisplay(display);
    }
  }
};

std::shared_ptr<Connection> Connect() {
  // Vulkan WSI may use Xlib from a presentation thread. Initialize before
  // the first XOpenDisplay, even if the application selects a GPU later.
  static const bool threaded = XInitThreads() != 0;
  if (!threaded) {
    throw std::runtime_error("Xlib could not initialize thread support");
  }
  static std::weak_ptr<Connection> existing;
  auto current = existing.lock();
  if (!current) {
    current = std::make_shared<Connection>();
    if (!current->display) {
      throw std::runtime_error("XOpenDisplay failed. Check DISPLAY and X server access.");
    }
    existing = current;
  }
  return current;
}

Flags<Modifier> Modifiers(unsigned state) {
  Flags<Modifier> result;
  result.Set(Modifier::Shift, state & ShiftMask);
  result.Set(Modifier::Control, state & ControlMask);
  result.Set(Modifier::Alt, state & Mod1Mask);
  result.Set(Modifier::Super, state & Mod4Mask);
  result.Set(Modifier::CapsLock, state & LockMask);
  return result;
}

class XPeer final : public detail::WindowPeer {
public:
  explicit XPeer(const WindowConfig &config) : resizable(config.resizable) {
    if (config.title.size() > 65535) {
      throw std::invalid_argument("X11 window title exceeds 65535 bytes");
    }
    if (!connection->transfers) {
      connection->transfers.emplace(display);
    }
    window = XCreateSimpleWindow(display, root, 0, 0, config.size.x, config.size.y, 0, 0, 0);
    if (!window) {
      throw std::runtime_error("XCreateSimpleWindow failed");
    }
    try {
      if (!XSetWMProtocols(display, window, &closeAtom, 1)) {
        throw std::runtime_error("Cannot register X11 close protocol");
      }
      if (config.opacity) {
        if (auto result = SetOpacity(*config.opacity); !result) {
          throw std::runtime_error(result.error().Message());
        }
      }
      connection->windows.emplace(window, this);
    } catch (...) {
      XDestroyWindow(display, window);
      throw;
    }

    connection->transfers->Advertise(window);
    long filterMask{};
    if (connection->inputMethod) {
      context = composition.Create(connection->inputMethod, window);
      if (!context) {
        // Prefer callback pre-edit, then a server-owned composition with a movable insertion spot.
        XPoint spot{};
        if (auto attributes = XVaCreateNestedList(0, XNSpotLocation, &spot, nullptr)) {
          context = XCreateIC(connection->inputMethod, XNInputStyle, XIMPreeditPosition | XIMStatusNothing,
                              XNClientWindow, window, XNFocusWindow, window, XNPreeditAttributes, attributes,
                              nullptr);
          XFree(attributes);
        }
      }
      if (!context) {
        context = XCreateIC(connection->inputMethod, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                            XNClientWindow, window, XNFocusWindow, window, nullptr);
      }
      if (context) {
        XGetICValues(context, XNFilterEvents, &filterMask, nullptr);
      }
    }
    XSelectInput(display, window,
                 StructureNotifyMask | KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask |
                     PointerMotionMask | FocusChangeMask | ExposureMask | PropertyChangeMask | filterMask);
#ifdef DUNE_X11_TOUCH
    touch = connection->touchOpcode && SelectTouch(display, window);
    SelectPens();
#endif
    if (!config.resizable) {
      Limits(config.size, config.size);
    }
    if (config.borderless) {
      SetDecorated(false);
    }
    SetTitle(config.title);
    if (config.visible) {
      SetVisible(true);
    }
    XFlush(display);
  }

  ~XPeer() override {
#ifdef DUNE_WINDOW_GTK_X11
    detail::CancelGtkPopup(*this);
#endif
    DetachFamily();
#ifdef DUNE_X11_XRANDR
    if (IsExclusiveFullscreen()) {
      exclusive.Restore(display);
    }
#endif
    ReleasePointer();
    connection->transfers->Detach(window);
    connection->windows.erase(window);
    connection->checkFocus = true;
    if (context) {
      XDestroyIC(context);
    }
    XDestroyWindow(display, window);
    XFlush(display);
  }

  NativeHandle Handle() const override {
    return X11Handle{ display, window, XVisualIDFromVisual(DefaultVisual(display, DefaultScreen(display))) };
  }
  WindowCapabilities Capabilities() const override {
    return {
      .position = true,
      .visibility = true,
      .sizeLimits = resizable,
      .opacity = Supports("_NET_WM_WINDOW_OPACITY"),
      .alwaysOnTop = Supports("_NET_WM_STATE_ABOVE"),
      .fullscreen = Supports("_NET_WM_STATE_FULLSCREEN"),
      .cursor = true,
      .attention = Supports("_NET_WM_STATE_DEMANDS_ATTENTION"),
      .clipboard = true,
#ifdef DUNE_X11_XRANDR
      .monitors = connection->randrBase.has_value(),
#endif
      .fileDrop = true,
#ifdef DUNE_X11_XRENDER
      .customCursor = connection->cursorFormat != nullptr,
#endif
      .relativeMouse = true,
#ifdef DUNE_X11_TOUCH
      .touch = touch,
      .pen = pen,
#endif
      .composition = composition.Supported(),
      .icon = Supports("_NET_WM_ICON"),
      .cursorConfinement = true,
      .decorations = true,
#ifdef DUNE_X11_XRANDR
      .exclusiveFullscreen = connection->randrBase.has_value() && Supports("_NET_WM_STATE_FULLSCREEN"),
      .placement = connection->randrBase.has_value(),
#endif
      .aspectRatio = resizable,
      .parent = true,
      .minimizedState = true,
      .hitTest = Supports("_NET_WM_MOVERESIZE"),
      .textInputRect = context != nullptr,
#ifdef DUNE_WINDOW_GTK_X11
      .contextMenu = detail::SupportsGtkPopup(*this),
#endif
    };
  }
  WindowState ObserveState() const override {
    ::Window focus{};
    int revert{};
    XGetInputFocus(display, &focus, &revert);
    WindowState result{ .focused = focus == window, .visible = {}, .minimized = minimized, .maximized = {} };
    XWindowAttributes attributes{};
    if (XGetWindowAttributes(display, window, &attributes)) {
      result.visible = attributes.map_state == IsViewable;
    }
    if (Supports("_NET_WM_STATE_MAXIMIZED_VERT") && Supports("_NET_WM_STATE_MAXIMIZED_HORZ")) {
      result.maximized = HasAtom(window, "_NET_WM_STATE", "_NET_WM_STATE_MAXIMIZED_VERT") &&
                         HasAtom(window, "_NET_WM_STATE", "_NET_WM_STATE_MAXIMIZED_HORZ");
    }
    return result;
  }
  std::expected<Recti, Error> FrameBounds() const override {
    return FrameBoundsAfterResize(Size());
  }
  std::expected<Recti, Error> FrameBoundsAfterResize(Size2u size) const override {
    // XResizeWindow sends a request to the manager. During restore, use the
    // requested client size even if ConfigureNotify has yet to arrive.
    int x{}, y{};
    ::Window child{};
    if (!XTranslateCoordinates(display, window, root, 0, 0, &x, &y, &child)) {
      return detail::PlatformError("Cannot translate window origin to desktop coordinates");
    }
    Recti bounds{ x, y, static_cast<int>(size.x), static_cast<int>(size.y) };
    // XTranslateCoordinates returns the client origin. Match the outer frame
    // requested by XMoveWindow under the default NorthWest gravity. Keep
    // client bounds when the manager omits or malforms the EWMH property.
    Atom type{};
    int format{};
    unsigned long count{}, after{};
    unsigned char *data{};
    const int result = XGetWindowProperty(display, window, AtomFor("_NET_FRAME_EXTENTS"), 0, 4, False,
                                          XA_CARDINAL, &type, &format, &count, &after, &data);
    if (result == Success && type == XA_CARDINAL && format == 32 && count == 4 && !after && data) {
      // Xlib expands each 32-bit CARDINAL to a native long, in left, right,
      // top, bottom order. X11 positions are signed 16-bit coordinates.
      const auto *sides = reinterpret_cast<const unsigned long *>(data);
      if (std::all_of(sides, sides + 4, [](auto side) { return side <= SHRT_MAX; })) {
        bounds.x -= static_cast<int>(sides[0]);
        bounds.y -= static_cast<int>(sides[2]);
        bounds.width += static_cast<int>(sides[0] + sides[1]);
        bounds.height += static_cast<int>(sides[2] + sides[3]);
      }
    }
    if (data) {
      XFree(data);
    }
    return bounds;
  }
  bool ChangeParent(detail::WindowPeer *next) noexcept override {
    if (next) {
      XSetTransientForHint(display, window, static_cast<XPeer *>(next)->window);
    } else {
      XDeleteProperty(display, window, XA_WM_TRANSIENT_FOR);
    }
    XFlush(display);
    return true;
  }
  detail::Status SetAspect(std::optional<Size2u> ratio) override {
    aspect = ratio;
    Limits(minSize, maxSize);
    XFlush(display);
    return {};
  }
  Size2u Size() const override {
    XWindowAttributes attributes{};
    if (!XGetWindowAttributes(display, window, &attributes)) {
      throw std::runtime_error("XGetWindowAttributes failed");
    }
    return { static_cast<unsigned>(attributes.width), static_cast<unsigned>(attributes.height) };
  }
  detail::Status SetTitle(std::string_view title) override {
    if (title.size() > 65535) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "X11 title exceeds 65535 bytes" });
    }
    XChangeProperty(display, window, AtomFor("_NET_WM_NAME"), AtomFor("UTF8_STRING"), 8, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(title.data()), static_cast<int>(title.size()));
    XFlush(display);
    return {};
  }
  detail::Status SetIcon(std::span<const Color> pixels, Size2u size) override {
    if (!Supports("_NET_WM_ICON")) {
      return detail::Unsupported("X11 window icons");
    }

    const auto property = AtomFor("_NET_WM_ICON");
    if (pixels.empty()) {
      XDeleteProperty(display, window, property);
      XFlush(display);
      return {};
    }

    // Replace the entire icon atomically. ChangeProperty uses six 32-bit words
    // plus width, height and pixels. BIG-REQUESTS adds a seventh header word.
    const auto words = 6 + 2 + static_cast<long>(pixels.size());
    if (words <= 65535 ? words > XMaxRequestSize(display) : words + 1 > XExtendedMaxRequestSize(display)) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Icon exceeds the X11 request size limit" });
    }

    // Xlib expects a native long per CARDINAL even on 64-bit hosts.
    std::vector<unsigned long> icon;
    icon.reserve(2 + pixels.size());
    icon.push_back(size.x);
    icon.push_back(size.y);
    for (const auto pixel : pixels) {
      icon.push_back(std::rotr(pixel.ToRGBA(), 8)); // EWMH uses straight 0xAARRGGBB.
    }
    XChangeProperty(display, window, property, XA_CARDINAL, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(icon.data()), static_cast<int>(icon.size()));
    XFlush(display);
    return {};
  }
  detail::Status SetSize(Size2u size) override {
    if (!resizable) {
      Limits(size, size);
    }
    XResizeWindow(display, window, size.x, size.y);
    XFlush(display);
    return {};
  }
  detail::Status SetPosition(Point2i position) override {
    if (position.x < SHRT_MIN || position.x > SHRT_MAX || position.y < SHRT_MIN || position.y > SHRT_MAX) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Position exceeds X11 coordinate range" });
    }
    XMoveWindow(display, window, position.x, position.y);
    XFlush(display);
    return {};
  }
  detail::Status SetVisible(bool visible) override {
    if (visible) {
      XMapWindow(display, window);
    } else {
      if (IsExclusiveFullscreen()) {
        if (auto result = SetExclusiveFullscreen({}); !result) {
          return result;
        }
      }
      ReleasePointer();
      XUnmapWindow(display, window);
    }
    XFlush(display);
    return {};
  }
  detail::Status SetSizeLimits(Size2u minimum, std::optional<Size2u> maximum) override {
    if (!resizable) {
      return detail::Unsupported("Changing non-resizable size limits");
    }
    Limits(minimum, maximum);
    XFlush(display);
    return {};
  }
  detail::Status SetOpacity(float opacity) override {
    if (!Supports("_NET_WM_WINDOW_OPACITY")) {
      return detail::Unsupported("X11 window opacity");
    }
    const auto property = AtomFor("_NET_WM_WINDOW_OPACITY");
    if (opacity == 1.f) {
      XDeleteProperty(display, window, property);
    } else {
      // Xlib expects a native long for the EWMH 32-bit CARDINAL.
      const auto value =
          static_cast<unsigned long>(std::round(static_cast<long double>(opacity) * 0xffffffffu));
      XChangeProperty(display, window, property, XA_CARDINAL, 32, PropModeReplace,
                      reinterpret_cast<const unsigned char *>(&value), 1);
    }
    XFlush(display);
    return {};
  }
  detail::Status SetAlwaysOnTop(bool enabled) override {
    return State("_NET_WM_STATE_ABOVE", enabled);
  }
  detail::Status SetFullscreen(bool enabled) override {
    auto result = State("_NET_WM_STATE_FULLSCREEN", enabled);
    if (result) {
      fullscreen = enabled;
    }
    return result;
  }
#ifdef DUNE_X11_XRANDR
  detail::Status SetExclusiveFullscreen(std::optional<DisplayMode> mode) override {
    if (!mode && IsExclusiveFullscreen()) {
      if (!exclusive.Restore(display)) {
        return detail::PlatformError("Cannot restore XRandR display mode");
      }
      exclusiveOwner = nullptr;
      return SetFullscreen(false);
    }
    if (!connection->randrBase || !Supports("_NET_WM_STATE_FULLSCREEN")) {
      return detail::Unsupported("Exclusive fullscreen");
    }
    if (!mode) {
      return {};
    }
    if (exclusiveOwner || fullscreen) {
      return ModeConflict();
    }
    if (auto result = exclusive.Enter(display, window, *mode); !result) {
      return result;
    }
    exclusiveOwner = this;
    if (auto result = SetFullscreen(true); !result) {
      if (!exclusive.Restore(display)) {
        return detail::PlatformError("Cannot roll back XRandR display mode");
      }
      exclusiveOwner = nullptr;
      return result;
    }
    return {};
  }
#endif
  detail::Status SetDecorated(bool enabled) override {
    // Motif flags = MWM_HINTS_DECORATIONS. The window manager may ignore the hint.
    const auto hints = AtomFor("_MOTIF_WM_HINTS");
    const unsigned long data[5]{ 2, 0, enabled ? 1UL : 0UL, 0, 0 };
    XChangeProperty(display, window, hints, hints, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(data), 5);
    XFlush(display);
    return {};
  }
  detail::Status SetCursorConfined(bool enabled) override {
    return SetPointerMode(PointerMode::Confined, enabled);
  }
  detail::Status SetRelativeMouse(bool enabled) override {
    return SetPointerMode(PointerMode::Relative, enabled);
  }
  detail::Status SetTextInputRect(Rectf caret) override {
    if (!context) {
      return detail::Unsupported("X11 input context");
    }
    XPoint spot{ static_cast<short>(std::floor(caret.x)),
                 static_cast<short>(std::ceil(caret.y + caret.height)) };
    auto attributes = XVaCreateNestedList(0, XNSpotLocation, &spot, nullptr);
    if (!attributes) {
      return detail::PlatformError("XIM spot allocation failed");
    }
    const auto rejected = XSetICValues(context, XNPreeditAttributes, attributes, nullptr) != nullptr;
    XFree(attributes);
    if (rejected) {
      return detail::Unsupported("XIM spot location");
    }
    return {};
  }
  detail::Status SetCursor(Cursor cursor) override {
    ::Cursor shape{};
    if (cursor == Cursor::Hidden) {
      const char pixel = 0;
      auto bitmap = XCreateBitmapFromData(display, window, &pixel, 1, 1);
      if (!bitmap) {
        return detail::PlatformError("X cursor mask allocation failed");
      }
      XColor color{};
      shape = XCreatePixmapCursor(display, bitmap, bitmap, &color, &color, 0, 0);
      XFreePixmap(display, bitmap);
    } else {
      if (cursor == Cursor::Grab || cursor == Cursor::Grabbing) {
        return detail::InstallShape(*this, cursor);
      }
      constexpr unsigned glyphs[]{ XC_left_ptr,
                                   XC_xterm,
                                   XC_hand2,
                                   XC_crosshair,
                                   0,
                                   XC_fleur,
                                   0,
                                   0,
                                   XC_sb_h_double_arrow,
                                   XC_sb_v_double_arrow,
                                   XC_top_left_corner,
                                   XC_top_right_corner,
                                   XC_watch,
                                   XC_X_cursor,
                                   XC_question_arrow };
      static_assert(std::size(glyphs) == std::to_underlying(Cursor::Help) + 1);
      shape = XCreateFontCursor(display, glyphs[std::to_underlying(cursor)]);
    }
    return InstallCursor(shape);
  }
#ifdef DUNE_X11_XRENDER
  detail::Status SetCustomCursor(std::span<const Color> pixels, Size2u size, Point2u hotspot) override {
    if (!connection->cursorFormat) {
      return detail::Unsupported("XRender ARGB cursors");
    }
    Size2u maximum{};
    if (!XQueryBestCursor(display, window, size.x, size.y, &maximum.x, &maximum.y)) {
      return detail::PlatformError("XQueryBestCursor failed");
    }
    if (size.x > maximum.x || size.y > maximum.y) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Cursor exceeds the X11 display limit" });
    }

    CursorUpload upload{ display };
    auto *image = XCreateImage(display, DefaultVisual(display, DefaultScreen(display)), 32, ZPixmap, 0,
                               nullptr, size.x, size.y, 32, 0);
    if (!image) {
      return detail::PlatformError("XCreateImage failed for cursor");
    }
    upload.image = image;
    image->data = static_cast<char *>(std::calloc(size.y, static_cast<std::size_t>(image->bytes_per_line)));
    if (!image->data) {
      return detail::PlatformError("X cursor image allocation failed");
    }
    // Let Xlib handle server byte order and row padding.
    for (unsigned y = 0; y < size.y; ++y) {
      for (unsigned x = 0; x < size.x; ++x) {
        const auto pixel = detail::PremultipliedArgb(pixels[y * size.x + x]);
        XPutPixel(image, static_cast<int>(x), static_cast<int>(y), pixel);
      }
    }

    upload.pixmap = XCreatePixmap(display, window, size.x, size.y, 32);
    if (!upload.pixmap) {
      return detail::PlatformError("XCreatePixmap failed for cursor");
    }
    upload.context = XCreateGC(display, upload.pixmap, 0, nullptr);
    if (!upload.context) {
      return detail::PlatformError("XCreateGC failed for cursor");
    }
    XPutImage(display, upload.pixmap, upload.context, image, 0, 0, 0, 0, size.x, size.y);
    upload.picture = XRenderCreatePicture(display, upload.pixmap, connection->cursorFormat, 0, nullptr);
    if (!upload.picture) {
      return detail::PlatformError("XRenderCreatePicture failed for cursor");
    }
    return InstallCursor(XRenderCreateCursor(display, upload.picture, hotspot.x, hotspot.y));
  }
#endif
  detail::Status Request(WindowAction action) override {
    switch (action) {
    case WindowAction::Minimize:
      if (!XIconifyWindow(display, window, DefaultScreen(display))) {
        return detail::PlatformError("XIconifyWindow failed");
      }
      ReleasePointer();
      break;
    case WindowAction::Focus:
      if (!Supports("_NET_ACTIVE_WINDOW")) {
        return detail::Unsupported("Focus request");
      }
      XMapRaised(display, window);
      return Message("_NET_ACTIVE_WINDOW", 1, CurrentTime, 0);
    case WindowAction::Attention:
      return State("_NET_WM_STATE_DEMANDS_ATTENTION", true);
    case WindowAction::Restore:
    case WindowAction::Maximize:
      if (!Supports("_NET_WM_STATE_MAXIMIZED_VERT") || !Supports("_NET_WM_STATE_MAXIMIZED_HORZ")) {
        return detail::Unsupported("Maximize or restore");
      }
      if (action == WindowAction::Restore) {
        XMapWindow(display, window);
      }
      return Message("_NET_WM_STATE", action == WindowAction::Maximize,
                     AtomFor("_NET_WM_STATE_MAXIMIZED_VERT"), AtomFor("_NET_WM_STATE_MAXIMIZED_HORZ"));
    }
    XFlush(display);
    return {};
  }

  void RefreshPointer(unsigned long serial) {
    if (pointerMode != PointerMode::Free && serial >= grabSerial) {
      const auto center = PointerCenter(pointerMode);
      if (!center) {
        ReleasePointer();
      } else if (pointerMode == PointerMode::Relative) {
        StartRelative(*center);
      }
    }
  }

#ifdef DUNE_X11_TOUCH
  void SelectPens() {
    pen = detail::x11::SelectPens(display, window, connection->pens);
  }

  void Touch(const XIDeviceEvent &event) {
    if (event.evtype == XI_Motion || event.evtype == XI_ButtonPress || event.evtype == XI_ButtonRelease) {
      auto source = connection->pens.find(event.sourceid);
      if (pen && source != connection->pens.end() && event.deviceid == event.sourceid) {
        Emit(source->second.Sample(event));
      }
      return;
    }
    if (!touch) {
      return;
    }
    const auto id = static_cast<std::uint32_t>(event.detail);
    const Point2f position{ static_cast<float>(event.event_x), static_cast<float>(event.event_y) };
    if (event.evtype == XI_TouchBegin) {
      contacts.Begin(this, id, position);
    } else {
      contacts.Update(id, position, event.evtype == XI_TouchEnd);
    }
    contacts.Frame();
  }
#endif

  void CheckInput() const {
    composition.Check();
  }

  void Dispatch(XEvent &event) {
    switch (event.type) {
    case Expose:
      if (!event.xexpose.count) {
        Emit(EventWindowExposed{});
      }
      break;
    case PropertyNotify: {
      // UnmapNotify alone also fires when the client hides a window.
      const auto property = AtomFor("WM_STATE");
      if (event.xproperty.atom == property) {
        Atom type{};
        int format{};
        unsigned long count{}, after{};
        unsigned char *data{};
        const int result = XGetWindowProperty(display, window, property, 0, 1, False, property, &type,
                                              &format, &count, &after, &data);
        const bool valid = result == Success && type == property && format == 32 && count == 1 && data;
        const bool iconic = valid && *reinterpret_cast<long *>(data) == IconicState;
        if (data) {
          XFree(data);
        }
        if (valid) {
          UpdateMinimized(iconic);
        }
      }
      break;
    }
    case ClientMessage:
      if (event.xclient.format == 32 && event.xclient.message_type == AtomFor("WM_PROTOCOLS") &&
          static_cast<Atom>(event.xclient.data.l[0]) == closeAtom) {
        Emit(EventWindowCloseRequest{});
      } else {
        connection->transfers->ClientMessageReceived(event.xclient, *this);
      }
      break;
    case ConfigureNotify: {
      RefreshPointer(event.xconfigure.serial);
      Size2u size{ static_cast<unsigned>(event.xconfigure.width),
                   static_cast<unsigned>(event.xconfigure.height) };
      Emit(EventWindowResized{ size, size });
      int x{}, y{};
      ::Window child{};
      if (XTranslateCoordinates(display, window, root, 0, 0, &x, &y, &child)) {
        Emit(EventWindowMoved{ { x, y } });
      }
      break;
    }
    case UnmapNotify:
      LeaveExclusive();
#ifdef DUNE_X11_TOUCH
      contacts.CancelAll();
#endif
      if (event.xunmap.serial >= grabSerial) {
        ReleasePointer();
      }
      break;
    case FocusIn:
    case FocusOut:
      // Temporary pointer and keyboard grabs do not change keyboard focus.
      if (event.xfocus.mode == NotifyGrab || event.xfocus.mode == NotifyUngrab) {
        break;
      }
      if (event.type == FocusOut) {
        LeaveExclusive();
      }
      if (event.type == FocusOut && event.xfocus.serial >= grabSerial) {
        ReleasePointer();
      }
      if (context) {
        if (event.type == FocusIn) {
          XSetICFocus(context);
        } else {
          XUnsetICFocus(context);
          if (composition.Supported()) {
            if (auto *discarded = Xutf8ResetIC(context)) {
              XFree(discarded);
            }
            composition.Clear();
          }
        }
      }
      connection->checkFocus = true;
      Emit(EventFocus{ event.type == FocusIn });
      break;
    case KeyPress:
    case KeyRelease:
      Keyboard(event.xkey);
      break;
    case MotionNotify:
      Motion(event.xmotion);
      break;
    case ButtonPress:
    case ButtonRelease: {
      unsigned button = event.xbutton.button;
      if (button >= 4 && button <= 7) {
        if (event.type == ButtonPress) {
          Emit(EventScroll{ { button == 6   ? -1.f
                              : button == 7 ? 1.f
                                            : 0.f,
                              button == 4   ? 1.f
                              : button == 5 ? -1.f
                                            : 0.f },
                            false });
        }
        break;
      }
      auto mapped = button == 1   ? MouseButton::Left
                    : button == 2 ? MouseButton::Middle
                    : button == 3 ? MouseButton::Right
                    : button == 8 ? MouseButton::Back
                    : button == 9 ? MouseButton::Forward
                                  : MouseButton::Other;
      const Point2i position{ event.xbutton.x, event.xbutton.y };
      if (pointerMode != PointerMode::Relative && event.xbutton.serial >= firstMotion) {
        previous = position;
      }
      if (button == Button1) {
        if (event.type == ButtonPress) {
          framePress = false;
          if (hitTest && !fullscreen && !IsExclusiveFullscreen() && pointerMode == PointerMode::Free) {
            const auto zone = Classify(PointerPosition(position));
            if (zone != HitTest::Client && Supports("_NET_WM_MOVERESIZE")) {
              // EWMH directions start at top-left (0), clockwise, then move (8).
              XUngrabPointer(display, event.xbutton.time);
              framePress = Message("_NET_WM_MOVERESIZE", event.xbutton.x_root, event.xbutton.y_root,
                                   std::to_underlying(zone) - 1)
                               .has_value();
              if (framePress) {
                break;
              }
            }
          }
        } else if (framePress) {
          // A quick release can reach us before the manager takes its grab.
          framePress = false;
          (void)Message("_NET_WM_MOVERESIZE", event.xbutton.x_root, event.xbutton.y_root, 11);
          break;
        }
      }
      Emit(EventMouseButton{ mapped, event.type == ButtonPress, PointerPosition(position) });
      break;
    }
    }
  }

private:
  void LeaveExclusive() {
    if (IsExclusiveFullscreen()) {
      if (auto result = SetExclusiveFullscreen({}); !result) {
        throw std::runtime_error(result.error().Message());
      }
    }
  }

  // X11 confines to the window as it moves. Relative input additionally needs
  // room for motion on both sides of the anchor, even when partly offscreen.
  std::optional<Point2i> PointerCenter(PointerMode mode) const {
    XWindowAttributes attributes{};
    Point2i origin{};
    ::Window child{};
    if (!XGetWindowAttributes(display, window, &attributes) || attributes.map_state != IsViewable ||
        !XTranslateCoordinates(display, window, root, 0, 0, &origin.x, &origin.y, &child)) {
      return {};
    }
    const auto screen = DefaultScreen(display);
    const Recti bounds{ -origin.x, -origin.y, DisplayWidth(display, screen), DisplayHeight(display, screen) };
    const auto visible = Intersection(Recti{ 0, 0, attributes.width, attributes.height }, bounds);
    if (!visible || (mode == PointerMode::Relative && (visible->width < 3 || visible->height < 3))) {
      return {};
    }
    return Point2i{ visible->x + visible->width / 2, visible->y + visible->height / 2 };
  }

  detail::Status SetPointerMode(PointerMode requested, bool enabled) {
    if (!enabled) {
      if (pointerMode == requested) {
        ReleasePointer();
      }
      return {};
    }
    if (connection->pointerOwner && pointerMode != requested) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Another pointer mode is active" });
    }

    ::Window focus{};
    int revert{};
    // Distinguish stale native notifications from focus loss during acquisition.
    const auto serial = NextRequest(display);
    if (!XGetInputFocus(display, &focus, &revert) || focus != window) {
      ReleasePointer();
      return std::unexpected(Error{ ErrorCode::InvalidState, "Pointer grab requires keyboard focus" });
    }
    if (pointerMode == requested) {
      return {};
    }
    const auto center = PointerCenter(requested);
    if (!center) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Insufficient visible area for pointer grab" });
    }

    // Leave the cursor unspecified so standard, custom and hidden shapes keep working.
    constexpr unsigned events = ButtonPressMask | ButtonReleaseMask | PointerMotionMask;
    const auto status =
        XGrabPointer(display, window, False, events, GrabModeAsync, GrabModeAsync, window, None, CurrentTime);
    if (status != GrabSuccess) {
      return detail::PlatformError("XGrabPointer failed");
    }
    connection->pointerOwner = this;
    // Focus can change while querying geometry and acquiring the grab. Release
    // it before any warp if another window now has keyboard focus.
    if (!XGetInputFocus(display, &focus, &revert) || focus != window) {
      ReleasePointer();
      return std::unexpected(Error{ ErrorCode::InvalidState, "Focus lost during pointer grab" });
    }
    pointerMode = requested;
    grabSerial = serial;
    if (requested == PointerMode::Relative) {
      StartRelative(*center);
    }
    return {};
  }

  void ReleasePointer() {
    if (connection->pointerOwner != this) {
      return;
    }
    if (pointerMode == PointerMode::Relative) {
      // Discard any queued warp before switching back to absolute coordinates.
      firstMotion = NextRequest(display);
      previous = anchor;
      warpSerial.reset();
    }
    XUngrabPointer(display, CurrentTime);
    XFlush(display);
    pointerMode = PointerMode::Free;
    connection->pointerOwner = nullptr;
  }

  void StartRelative(Point2i center) {
    anchor = center;
    firstMotion = NextRequest(display);
    Recenter();
  }

  void Recenter() {
    warpSerial = NextRequest(display);
    XWarpPointer(display, window, window, 0, 0, 0, 0, anchor.x, anchor.y);
    // Give subsequent real motion its own serial even when the warp was a no-op.
    XNoOp(display);
    XFlush(display);
  }

  Point2f PointerPosition(Point2i position) const {
    if (pointerMode == PointerMode::Relative) {
      position = anchor;
    }
    return { static_cast<float>(position.x), static_cast<float>(position.y) };
  }

  void Motion(const XMotionEvent &event) {
    if (event.serial < firstMotion) {
      return;
    }
    const Point2i position{ event.x, event.y };
    // Real events queued before a warp still use the old origin. Apply the
    // new origin only once the server has processed the warp request.
    if (warpSerial && event.serial >= *warpSerial) {
      const bool warped = event.serial == *warpSerial && position == anchor;
      warpSerial.reset();
      previous = anchor;
      if (warped) {
        return;
      }
    }
    const auto delta = position - previous;
    previous = position;
    if (pointerMode == PointerMode::Relative) {
      if (delta == Point2i{}) {
        return;
      }
      if (!warpSerial && position != anchor) {
        Recenter();
      }
    }
    Emit(EventMouseMoved{ PointerPosition(position),
                          { static_cast<float>(delta.x), static_cast<float>(delta.y) } });
  }

  detail::Status InstallCursor(::Cursor shape) {
    if (!shape) {
      return detail::PlatformError("X cursor allocation failed");
    }
    XDefineCursor(display, window, shape);
    XFreeCursor(display, shape);
    XFlush(display);
    return {};
  }
  Atom AtomFor(const char *name) const {
    return XInternAtom(display, name, False);
  }
  bool Supports(const char *name) const {
    return HasAtom(root, "_NET_SUPPORTED", name);
  }
  bool HasAtom(::Window target, const char *property, const char *name) const {
    Atom type{};
    int format{};
    unsigned long count{}, after{};
    unsigned char *data{};
    int result = XGetWindowProperty(display, target, AtomFor(property), 0, 4096, False, AnyPropertyType,
                                    &type, &format, &count, &after, &data);
    bool found = false;
    if (result == Success && type == XA_ATOM && format == 32 && data) {
      const auto *atoms = reinterpret_cast<Atom *>(data);
      found = std::find(atoms, atoms + count, AtomFor(name)) != atoms + count;
    }
    if (data) {
      XFree(data);
    }
    return found;
  }
  detail::Status Message(const char *name, long first, long second, long third) {
    if (!Supports(name)) {
      return detail::Unsupported(name);
    }
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = window;
    event.xclient.message_type = AtomFor(name);
    event.xclient.format = 32;
    event.xclient.data.l[0] = first;
    event.xclient.data.l[1] = second;
    event.xclient.data.l[2] = third;
    if (event.xclient.message_type == AtomFor("_NET_WM_STATE")) {
      event.xclient.data.l[3] = 1; // Application request.
    } else if (event.xclient.message_type == AtomFor("_NET_WM_MOVERESIZE")) {
      event.xclient.data.l[3] = Button1;
      event.xclient.data.l[4] = 1;
    }
    if (!XSendEvent(display, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &event)) {
      return detail::PlatformError("XSendEvent failed");
    }
    XFlush(display);
    return {};
  }
  detail::Status State(const char *state, bool enabled) {
    if (!Supports(state)) {
      return detail::Unsupported(state);
    }
    return Message("_NET_WM_STATE", enabled, AtomFor(state), 0);
  }
  void Limits(Size2u minimum, std::optional<Size2u> maximum) {
    XSizeHints hints{};
    minSize = minimum;
    maxSize = maximum;
    hints.flags = PMinSize;
    if (aspect) {
      hints.flags |= PAspect;
      hints.min_aspect.x = static_cast<int>(aspect->x);
      hints.min_aspect.y = static_cast<int>(aspect->y);
      hints.max_aspect = hints.min_aspect;
    }
    hints.min_width = minimum.x;
    hints.min_height = minimum.y;
    if (maximum) {
      hints.flags |= PMaxSize;
      hints.max_width = maximum->x;
      hints.max_height = maximum->y;
    }
    XSetWMNormalHints(display, window, &hints);
  }
  Flags<Modifier> KeyModifiers(const XKeyEvent &key, KeySym symbol) const {
    // XKeyEvent::state describes the moment before the transition.
    const bool down = key.type == KeyPress;
    auto flags = Modifiers(key.state);
    const auto held = [&](KeySym other) { return down || input.Pressed(XKeysymToKeycode(display, other)); };
    switch (symbol) {
    case XK_Shift_L:
      flags.Set(Modifier::Shift, held(XK_Shift_R));
      break;
    case XK_Shift_R:
      flags.Set(Modifier::Shift, held(XK_Shift_L));
      break;
    case XK_Control_L:
      flags.Set(Modifier::Control, held(XK_Control_R));
      break;
    case XK_Control_R:
      flags.Set(Modifier::Control, held(XK_Control_L));
      break;
    case XK_Alt_L:
      flags.Set(Modifier::Alt, held(XK_Alt_R));
      break;
    case XK_Alt_R:
      flags.Set(Modifier::Alt, held(XK_Alt_L));
      break;
    case XK_Super_L:
      flags.Set(Modifier::Super, held(XK_Super_R));
      break;
    case XK_Super_R:
      flags.Set(Modifier::Super, held(XK_Super_L));
      break;
    case XK_Caps_Lock:
      if (down && !input.Pressed(key.keycode)) {
        flags.Set(Modifier::CapsLock, !(key.state & LockMask));
      }
      break;
    }
    return flags;
  }

  void Keyboard(XKeyEvent &key) {
    const bool down = key.type == KeyPress;
    KeySym symbol{};
    // Keycode zero is an input-method commit without a physical key.
    if (key.keycode != 0) {
      symbol = XLookupKeysym(&key, 0);
      const auto physical = key.keycode < connection->positions.size() ? connection->positions[key.keycode]
                                                                       : PhysicalKey::Unknown;
      const auto group = XkbGroupForCoreState(key.state);
      auto logical = XkbKeycodeToKeysym(display, key.keycode, group, 0);
      if (!logical) {
        logical = symbol;
      }
      if (IsKeypadKey(logical)) {
        unsigned consumed{};
        XkbLookupKeySym(display, key.keycode, key.state, &consumed, &logical);
      }
      const EventKey transition{ key.keycode, static_cast<std::uint32_t>(symbol), KeyModifiers(key, symbol),
                                 down,        down && input.Pressed(key.keycode), detail::XkbKey(logical),
                                 physical };
      if (DispatchShortcut(*this, transition)) {
        return;
      }
      Emit(transition);
    }
    if (!down) {
      return;
    }

    char buffer[128];
    if (!context) {
      // XLookupString uses Latin-1. Convert high bytes explicitly, independent
      // of the host application's process-wide locale.
      const int length = XLookupString(&key, buffer, sizeof(buffer), &symbol, nullptr);
      std::string text;
      for (int i = 0; i < length; ++i) {
        const auto byte = static_cast<unsigned char>(buffer[i]);
        if (byte < 0x80) {
          text.push_back(buffer[i]);
        } else {
          text.push_back(static_cast<char>(0xc0 | (byte >> 6)));
          text.push_back(static_cast<char>(0x80 | (byte & 0x3f)));
        }
      }
      if (!text.empty() && detail::ValidText(text)) {
        Emit(EventText{ std::move(text) });
      }
      return;
    }

    int status{};
    int length = Xutf8LookupString(context, &key, buffer, sizeof(buffer), &symbol, &status);
    std::string text;
    if (status == XBufferOverflow && length > 0 && length <= 65535) {
      text.resize(static_cast<std::size_t>(length));
      length = Xutf8LookupString(context, &key, text.data(), length, &symbol, &status);
      if (length <= 0 || static_cast<std::size_t>(length) > text.size()) {
        return;
      }
      text.resize(static_cast<std::size_t>(length));
    } else if (length > 0 && static_cast<std::size_t>(length) <= sizeof(buffer)) {
      text.assign(buffer, static_cast<std::size_t>(length));
    }
    if ((status == XLookupChars || status == XLookupBoth) && !text.empty() && detail::ValidText(text)) {
      Emit(EventText{ std::move(text) });
    }
  }

  std::shared_ptr<Connection> connection = Connect();
  Display *display = connection->display;
  ::Window root = DefaultRootWindow(display);
  Atom closeAtom = AtomFor("WM_DELETE_WINDOW");
  ::Window window{};
  detail::x11::Composition composition{ *this };
  XIC context{};
#ifdef DUNE_X11_TOUCH
  bool touch{}, pen{};
  detail::LinuxContacts<XPeer> contacts;
#endif
  bool framePress{};
  bool fullscreen{};
#ifdef DUNE_X11_XRANDR
  detail::x11::Fullscreen exclusive;
#endif
  bool resizable;
  Size2u minSize{ 1, 1 };
  std::optional<Size2u> maxSize, aspect;
  PointerMode pointerMode{};
  unsigned long grabSerial{};
  unsigned long firstMotion{};
  std::optional<unsigned long> warpSerial;
  Point2i anchor{};
  Point2i previous{};
};

#ifdef DUNE_X11_TOUCH
void DispatchTouch(Connection &connection, XGenericEventCookie &cookie) {
  if (!connection.touchOpcode || cookie.extension != *connection.touchOpcode ||
      (cookie.evtype != XI_TouchBegin && cookie.evtype != XI_TouchUpdate && cookie.evtype != XI_TouchEnd &&
       cookie.evtype != XI_Motion && cookie.evtype != XI_ButtonPress && cookie.evtype != XI_ButtonRelease &&
       cookie.evtype != XI_HierarchyChanged) ||
      !XGetEventData(connection.display, &cookie)) {
    return;
  }
  // Release even when window lookup fails or emitting a sample throws.
  const auto release = [&](XGenericEventCookie *data) { XFreeEventData(connection.display, data); };
  const std::unique_ptr<XGenericEventCookie, decltype(release)> guard{ &cookie, release };
  if (cookie.evtype == XI_HierarchyChanged) {
    connection.pens = detail::x11::QueryPens(connection.display);
    for (const auto &entry : connection.windows) {
      entry.second->SelectPens();
    }
    return;
  }
  if (const auto *event = static_cast<const XIDeviceEvent *>(cookie.data)) {
    const auto entry = connection.windows.find(event->event);
    if (entry != connection.windows.end()) {
      entry->second->Touch(*event);
    }
  }
}
#endif
} // namespace

std::unique_ptr<detail::WindowPeer> detail::CreatePeer(const WindowConfig &config) {
  return std::make_unique<XPeer>(config);
}

void detail::PrepareWake() {
  (void)WakePipe::Instance();
}

void detail::SignalWake() noexcept {
  WakePipe::Instance().Signal();
}

void detail::Pump(bool block, Clock::time_point deadline) {
  auto connection = Connect();
  const auto refresh = [&] {
    if (connection->checkFocus) {
      // Query once after a focus change. A direct hand-off to a different
      // Dune window must not look like the app went into the background.
      ::Window focused{};
      int revert{};
      if (XGetInputFocus(connection->display, &focused, &revert)) {
        connection->activation.Update(connection->windows.contains(focused), EmitGlobal);
      }
      connection->checkFocus = false;
    }
  };
  refresh();
  if (block && Pending()) {
    return;
  }
  int timeout = -1;
#ifdef DUNE_WINDOW_GAMEPADS
  timeout = SampleGamepads() ? 8 : 250;
#endif
  if (connection->transfers) {
    timeout = connection->transfers->Timeout(timeout);
  }
  if (block && !Pending() && !XPending(connection->display)) {
    // Check Xlib's buffered queue before sleeping on its socket. A timeout
    // returns to WaitEvent to service transfers and controllers even while idle.
    auto &wake = WakePipe::Instance();
    pollfd inputs[]{ { ConnectionNumber(connection->display), POLLIN, 0 }, { wake.Reader(), POLLIN, 0 } };
    const int ready = poll(inputs, 2, WaitMilliseconds(deadline, timeout));
    if (!ready || (ready < 0 && errno == EINTR)) {
      return;
    }
    if (ready < 0 || ((inputs[0].revents | inputs[1].revents) & (POLLERR | POLLHUP | POLLNVAL))) {
      throw std::runtime_error("X11 display connection failed");
    }
    if (inputs[1].revents & POLLIN) {
      wake.Drain();
    }
  }
  // Nonblocking pumps must service native requests during a modal portal
  // even when earlier Dune events are waiting for the application.
  for (unsigned count = 0; count < 64 && (!block || !count || !Pending()) && XPending(connection->display);
       ++count) {
    XEvent event;
    XNextEvent(connection->display, &event);
    // A native request may start a transfer. Re-evaluate the next deadline
    // in the outer WaitEvent loop before another blocking read.
#ifdef DUNE_X11_TOUCH
    if (event.type == GenericEvent) {
      DispatchTouch(*connection, event.xcookie);
      continue;
    }
#endif
    if (connection->transfers && connection->transfers->Handle(event)) {
      continue;
    }
#ifdef DUNE_X11_XRANDR
    if (connection->randrBase) {
      const auto code = event.type - *connection->randrBase;
      if (code == RRScreenChangeNotify || code == RRNotify) {
        if (code == RRScreenChangeNotify) {
          // Keep the DisplayWidth/Height values used for pointer anchors current.
          XRRUpdateConfiguration(&event);
          if (connection->pointerOwner) {
            connection->pointerOwner->RefreshPointer(event.xany.serial);
          }
        }
        EmitGlobal(EventMonitorsChanged{});
        continue;
      }
    }
#endif
    if (event.type == MappingNotify) {
      XRefreshKeyboardMapping(&event.xmapping);
      connection->RefreshKeys();
    } else if (!XFilterEvent(&event, None)) {
      auto entry = connection->windows.find(event.xany.window);
      if (entry != connection->windows.end()) {
        entry->second->Dispatch(event);
      }
    }
    for (const auto &entry : connection->windows) {
      entry.second->CheckInput();
    }
    refresh();
  }
}

std::expected<std::vector<Monitor>, Error> Monitors() {
#ifdef DUNE_X11_XRANDR
  try {
    auto connection = Connect();
    if (!connection->randrBase) {
      return detail::Unsupported("XRandR 1.3 monitor enumeration");
    }
    return QueryMonitors(connection->display);
  } catch (const std::runtime_error &error) {
    return detail::PlatformError(error.what());
  }
#else
  return detail::Unsupported("Monitor enumeration");
#endif
}
std::expected<std::string, Error> ClipboardText() {
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "X11 clipboard requires the main thread and an open window" });
  }
  return Connect()->transfers->Read();
}
detail::Status SetClipboardText(std::string_view text) {
  if (text.size() > detail::MaxTransferBytes) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "X11 clipboard exceeds 4 MiB" });
  }
  if (!detail::ValidText(text)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected UTF-8 clipboard text" });
  }
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "X11 clipboard requires the main thread and an open window" });
  }
  return Connect()->transfers->Write(text);
}

namespace detail::clipboard {
std::expected<Formats, Error> Discover() {
  return Connect()->transfers->Discover();
}
Result Read(const ClipboardFormat &format) {
  if (format.kind == Kind::Text) {
    return ClipboardText();
  }
  auto data = Connect()->transfers->Read(&format);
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
  return Connect()->transfers->Write(*bytes, &format);
}
} // namespace detail::clipboard
} // namespace dune

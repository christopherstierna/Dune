#pragma once

#include <variant>

struct wl_display;
struct wl_surface;
struct _XDisplay;
struct HWND__;

namespace dune {
/// @addtogroup Window
/// @{

/// Borrowed Win32 HWND. Do not call DestroyWindow.
struct Win32Handle {
  HWND__ *window; ///< Native window handle owned by the peer.
};
/// Borrowed NSWindow and NSView. Use __bridge on the main thread.
struct AppKitHandle {
  void *window; ///< NSWindow for the top-level frame.
  void *view;   ///< NSView for client content.
};
/// Borrowed Display connection and XID. Leave event selection and queue ownership to Dune.
struct X11Handle {
  _XDisplay *display;     ///< Shared Xlib connection.
  unsigned long window;   ///< Client window resource ID.
  unsigned long visualId; ///< Visual used when choosing compatible graphics formats.
};
/// Borrowed compositor connection and surface. The role and event pump belong to Dune.
struct WaylandHandle {
  wl_display *display; ///< Shared Wayland display connection.
  wl_surface *surface; ///< Client drawing surface.
};
/// Typed native access, invalidated on window destruction.
using NativeHandle = std::variant<Win32Handle, AppKitHandle, X11Handle, WaylandHandle>;
/// @}
} // namespace dune

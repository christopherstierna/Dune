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
  HWND__ *window;
};
/// Borrowed NSWindow and NSView. Use __bridge on the main thread.
struct AppKitHandle {
  void *window;
  void *view;
};
/// Borrowed Display connection and XID. Leave event selection and queue ownership to Dune.
struct X11Handle {
  _XDisplay *display;
  unsigned long window;
  unsigned long visualId;
};
/// Borrowed compositor connection and surface. The role and event pump belong to Dune.
struct WaylandHandle {
  wl_display *display;
  wl_surface *surface;
};
/// Typed native access, invalidated on window destruction.
using NativeHandle = std::variant<Win32Handle, AppKitHandle, X11Handle, WaylandHandle>;
/// @}
} // namespace dune

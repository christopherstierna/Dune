# Native · Dune Window

[API index](../README.md) · [Window guide](../../Modules/Window.md) · [Interoperability/Graphics/OpenGL example](../../../Examples/Interoperability/Graphics/OpenGL.cpp)

Link `Dune::Window` and include [`<Dune/Window/Native.hpp>`](../../../Include/Dune/Window/Native.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## Win32Handle

```cpp
struct Win32Handle
```

Borrowed Win32 HWND. Do not call DestroyWindow.

| Member | Contract |
| --- | --- |
| `HWND__ *window` | Native window handle owned by the peer. |

## AppKitHandle

```cpp
struct AppKitHandle
```

Borrowed NSWindow and NSView. Use __bridge on the main thread.

| Member | Contract |
| --- | --- |
| `void *window` | NSWindow for the top-level frame. |
| `void *view` | NSView for client content. |

## X11Handle

```cpp
struct X11Handle
```

Borrowed Display connection and XID. Leave event selection and queue ownership to Dune.

| Member | Contract |
| --- | --- |
| `_XDisplay *display` | Shared Xlib connection. |
| `unsigned long window` | Client window resource ID. |
| `unsigned long visualId` | Visual used when choosing compatible graphics formats. |

## WaylandHandle

```cpp
struct WaylandHandle
```

Borrowed compositor connection and surface. The role and event pump belong to Dune.

| Member | Contract |
| --- | --- |
| `wl_display *display` | Shared Wayland display connection. |
| `wl_surface *surface` | Client drawing surface. |

## NativeHandle

```cpp
using NativeHandle = std::variant<Win32Handle, AppKitHandle, X11Handle, WaylandHandle>
```

Typed native access, invalidated on window destruction.

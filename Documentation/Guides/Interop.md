# Using an external graphics API

Link `Dune::Window` and include `<Dune/Window.hpp>`. No Dune renderer is required. Use `Window::Handle()` to inspect the tagged handle. [Metal.mm](../../Examples/Interoperability/Metal.mm) attaches a native layer, follows window size, presents a frame and releases the layer. The example links the Apple frameworks directly, including in renderer-disabled builds.

```cpp
auto handle = window.Handle();
if (const auto *native = std::get_if<dune::Win32Handle>(&handle)) {
  // Pass native->window to your graphics integration.
}
```

The handle is a value containing **borrowed** native references. Copies do not keep the resources alive. Keep the window alive and its surface in use by only one presenter at a time. Never destroy the native window, replace its event procedure, consume its protocol queue or disconnect its display. Keep platform UI calls on the main thread. The application owns all graphics objects it creates. Stop submitting, wait for the application's own outstanding work, release swapchains, contexts, layers and surfaces, then destroy the Dune window.

| Variant | Available fields | Typical host integration |
| --- | --- | --- |
| `AppKitHandle` | `window` and `view` as unretained opaque pointers | In ARC Objective-C++, bridge with `(__bridge NSView *)native.view`. Assign a CAMetalLayer and keep drawableSize in backing pixels. A Vulkan portability implementation can consume a Metal layer. |
| `Win32Handle` | HWND-compatible `window` | Supply the HWND to a Direct3D swapchain or Win32 Vulkan surface. For WGL leave `WindowConfig::opacity` unset to keep the private device context and choose a compatible pixel format once. Release host-acquired DC references as required by Win32. |
| `X11Handle` | Xlib `display`, XID `window`, `visualId` | Use the display and window for an Xlib Vulkan surface. Match an EGL or GLX framebuffer config to the existing visual. An arbitrary visual may be incompatible. |
| `WaylandHandle` | `display`, `surface` | Create the corresponding Vulkan surface or a host-owned EGL native window. Preserve the existing libdecor role. See [Wayland constraints](../Backends/Wayland.md). |

The X11 peer initializes Xlib threading before opening a display because [Vulkan presentation can use additional threads](https://docs.vulkan.org/spec/latest/chapters/VK_KHR_surface/wsi.html). Hosts that use Xlib before Dune need to call `XInitThreads()` first. Dune window operations remain main-thread only.

On resize or scale change, inspect `FramebufferSize()` and recreate size-dependent graphics objects as required. Skip presentation while the drawable has no area. On device loss, rebuild the host's own resources after synchronization. Window gives the application control of graphics initialization and presentation. Each example accepts `--once` and releases its resources before the window.

For a reproducible macOS check, pass `--once` to `DuneInteroperabilityMetal`. The process submits a clear pass and requires successful completion before returning. Live CTest registers it when examples, tests, window integration and Metal integration are enabled.

## Other standalone integrations

* [Vulkan](../../Examples/Interoperability/Graphics/Vulkan.cpp) uses Vulkan-Hpp and the loader from an installed SDK. It selects a graphics and presentation queue, clears a transfer-destination image, handles resize and owns synchronization. The [Apple bridge](../../Examples/Interoperability/Graphics/VulkanLayer.mm) attaches a Metal layer. The example deliberately waits after each frame to make resource ownership easy to follow.
* [OpenGL](../../Examples/Interoperability/Graphics/OpenGL.cpp) uses WGL on Windows, the legacy NSOpenGLView on macOS and EGL 1.5 with desktop OpenGL on Linux. On X11 choose a matching native visual and pass the address of the XID to the platform surface function. Wayland also requires `wayland-egl` to create and resize the native drawable. Dune owns the display connection and role in both cases.
* [Direct3D](../../Examples/Interoperability/Graphics/Direct3D.cpp) creates a hardware D3D11 device and flip-model DXGI swapchain. It releases the target view before resizing and leaves Alt-Enter handling with the application.

All three link only `Dune::Window` plus their own native dependencies. Check that `NativeVulkan`, `NativeOpenGL` and `NativeDirect3D` appear on the appropriate hosts with [live tests](../Development/Verification.md#native-graphics) selected.

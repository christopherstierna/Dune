#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#endif
#include "Loop.hpp"

#if defined(_WIN32)
// clang-format off
#include <windows.h>
#include <GL/gl.h>
// clang-format on
#elif defined(__APPLE__)
#define GL_SILENCE_DEPRECATION
#import <AppKit/AppKit.h>
#import <OpenGL/gl.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <vector>
#if defined(DUNE_EXAMPLE_WAYLAND)
#include <wayland-egl.h>
#else
#include <X11/Xlib.h>
#endif
#endif

namespace {
struct Context {
  Context() = default;
  Context(const Context &) = delete;
#if defined(_WIN32)
  HWND window{};
  HDC dc{};
  HGLRC gl{};

  void Open(dune::Window &owner) {
    window = std::get<dune::Win32Handle>(owner.Handle()).window;
    dc = GetDC(window);
    PIXELFORMATDESCRIPTOR descriptor{};
    descriptor.nSize = sizeof(descriptor);
    descriptor.nVersion = 1;
    descriptor.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    descriptor.iPixelType = PFD_TYPE_RGBA;
    descriptor.cColorBits = 32;
    descriptor.cDepthBits = 24;
    const auto format = dc ? ChoosePixelFormat(dc, &descriptor) : 0;
    if (!format || !SetPixelFormat(dc, format, &descriptor)) {
      throw std::runtime_error("Window has no compatible WGL pixel format");
    }
    gl = wglCreateContext(dc);
    if (!gl || !wglMakeCurrent(dc, gl)) {
      throw std::runtime_error("Cannot make WGL context current");
    }
  }
  void Resize(dune::Size2u) {}
  void Present() {
    if (!SwapBuffers(dc)) {
      throw std::runtime_error("SwapBuffers failed");
    }
  }
  ~Context() {
    if (gl) {
      wglMakeCurrent(nullptr, nullptr);
      wglDeleteContext(gl);
    }
    if (dc) {
      ReleaseDC(window, dc);
    }
  }
#elif defined(__APPLE__)
  NSOpenGLView *surface = nil;
  NSOpenGLContext *gl = nil;
  void Open(dune::Window &owner) {
    auto view = (__bridge NSView *)std::get<dune::AppKitHandle>(owner.Handle()).view;
    NSOpenGLPixelFormatAttribute attributes[] = { NSOpenGLPFAAccelerated, NSOpenGLPFADoubleBuffer,
                                                  NSOpenGLPFAColorSize, 24, 0 };
    auto format = [[NSOpenGLPixelFormat alloc] initWithAttributes:attributes];
    surface = [[NSOpenGLView alloc] initWithFrame:view.bounds pixelFormat:format];
    if (!surface) {
      throw std::runtime_error("Cannot create NSOpenGLView");
    }
    surface.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    surface.wantsBestResolutionOpenGLSurface = YES;
    [view addSubview:surface];
    gl = surface.openGLContext;
    if (!gl) {
      throw std::runtime_error("No macOS OpenGL context");
    }
    [gl makeCurrentContext];
    GLint interval = 1;
    [gl setValues:&interval forParameter:NSOpenGLContextParameterSwapInterval];
  }
  void Resize(dune::Size2u) {
    [gl update];
  }
  void Present() {
    [gl flushBuffer];
  }
  ~Context() {
    [NSOpenGLContext clearCurrentContext];
    [surface clearGLContext];
    [surface removeFromSuperview];
  }
#else
  EGLDisplay display = EGL_NO_DISPLAY;
  EGLSurface surface = EGL_NO_SURFACE;
  EGLContext gl = EGL_NO_CONTEXT;
#ifdef DUNE_EXAMPLE_WAYLAND
  wl_egl_window *drawable{};
#endif

  void Open(dune::Window &owner) {
#ifdef DUNE_EXAMPLE_WAYLAND
    const auto host = std::get<dune::WaylandHandle>(owner.Handle());
    display = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, host.display, nullptr);
#else
    auto host = std::get<dune::X11Handle>(owner.Handle());
    display = eglGetPlatformDisplay(EGL_PLATFORM_X11_KHR, host.display, nullptr);
#endif
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr) ||
        !eglBindAPI(EGL_OPENGL_API)) {
      throw std::runtime_error("EGL 1.5 desktop OpenGL is unavailable");
    }
    const EGLint request[] = { EGL_SURFACE_TYPE,
                               EGL_WINDOW_BIT,
                               EGL_RENDERABLE_TYPE,
                               EGL_OPENGL_BIT,
                               EGL_RED_SIZE,
                               8,
                               EGL_GREEN_SIZE,
                               8,
                               EGL_BLUE_SIZE,
                               8,
                               EGL_NONE };
    EGLint count{};
    if (!eglChooseConfig(display, request, nullptr, 0, &count) || !count) {
      throw std::runtime_error("No EGL window configurations");
    }
    std::vector<EGLConfig> configs(count);
    if (!eglChooseConfig(display, request, configs.data(), count, &count)) {
      throw std::runtime_error("Cannot enumerate EGL configurations");
    }
    EGLConfig selected{};
#ifdef DUNE_EXAMPLE_WAYLAND
    selected = configs.front();
    const auto size = owner.FramebufferSize();
    drawable = wl_egl_window_create(host.surface, static_cast<int>(size.x), static_cast<int>(size.y));
    if (!drawable) {
      throw std::runtime_error("Cannot create Wayland EGL window");
    }
    void *native = drawable;
#else
    for (auto config : configs) {
      EGLint visual{};
      if (eglGetConfigAttrib(display, config, EGL_NATIVE_VISUAL_ID, &visual) &&
          static_cast<unsigned long>(visual) == host.visualId) {
        selected = config;
        break;
      }
    }
    // EGL 1.5 takes a pointer to the XID, unlike eglCreateWindowSurface.
    void *native = &host.window;
#endif
    if (!selected) {
      throw std::runtime_error("No EGL configuration for the existing visual");
    }
    surface = eglCreatePlatformWindowSurface(display, selected, native, nullptr);
    gl = eglCreateContext(display, selected, EGL_NO_CONTEXT, nullptr);
    if (surface == EGL_NO_SURFACE || gl == EGL_NO_CONTEXT || !eglMakeCurrent(display, surface, surface, gl)) {
      throw std::runtime_error("Cannot bind desktop OpenGL via EGL");
    }
  }
  void Resize(dune::Size2u size) {
#ifdef DUNE_EXAMPLE_WAYLAND
    wl_egl_window_resize(drawable, static_cast<int>(size.x), static_cast<int>(size.y), 0, 0);
#else
    (void)size;
#endif
  }
  void Present() {
    if (!eglSwapBuffers(display, surface)) {
      throw std::runtime_error("EGL presentation failed");
    }
  }
  ~Context() {
    if (display != EGL_NO_DISPLAY) {
      eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
      if (gl != EGL_NO_CONTEXT) {
        eglDestroyContext(display, gl);
      }
      if (surface != EGL_NO_SURFACE) {
        eglDestroySurface(display, surface);
      }
      eglTerminate(display);
    }
#ifdef DUNE_EXAMPLE_WAYLAND
    if (drawable) {
      wl_egl_window_destroy(drawable);
    }
#endif
  }
#endif
};
} // namespace

int main(int argc, char **argv) try {
#ifdef __APPLE__
  @autoreleasepool {
#endif
    dune::Window window{ "Native OpenGL", 640, 360 };
    Context context;
    context.Open(window);
    dune::Size2u previous{};
    examples::Run(window, argc, argv, [&](dune::Size2u size, const auto &color) {
      if (size != previous) {
        context.Resize(size);
        previous = size;
      }
      glViewport(0, 0, static_cast<GLsizei>(size.x), static_cast<GLsizei>(size.y));
      glClearColor(color[0], color[1], color[2], color[3]);
      glClear(GL_COLOR_BUFFER_BIT);
      if (glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("OpenGL clear failed");
      }
      context.Present();
    });
#ifdef __APPLE__
  }
#endif
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

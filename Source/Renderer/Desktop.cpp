#include "Internal.hpp"

#include <bit>
#include <cstdlib>
#include <stdexcept>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(DUNE_RENDERER_X11)
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#elif defined(DUNE_RENDERER_WAYLAND)
#include "../Window/WaylandSurface.hpp"
#endif

namespace dune::detail {
#ifdef _WIN32
struct Desktop::State {
  HWND window;
  std::vector<std::uint32_t> pixels;
};

Desktop::Desktop(NativeHandle handle) : state(std::make_unique<State>()) {
  state->window = std::get<Win32Handle>(handle).window;
}
Desktop::~Desktop() = default;

std::expected<void, Error> Desktop::Present(const Image &image) {
  // Windows GDI expects a top-down BGRX DIB when biHeight is negative.
  const auto size = image.Size();
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = static_cast<LONG>(size.x);
  info.bmiHeader.biHeight = -static_cast<LONG>(size.y);
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  state->pixels.resize(image.Pixels().size());
  std::ranges::transform(image.Pixels(), state->pixels.begin(),
                         [](Color pixel) { return pixel.ToRGBA() >> 8; });

  HDC context = GetDC(state->window);
  if (!context) {
    return std::unexpected(Error{ ErrorCode::Platform, "GetDC failed" });
  }
  const int width = static_cast<int>(size.x), height = static_cast<int>(size.y);
  const int result = StretchDIBits(context, 0, 0, width, height, 0, 0, width, height, state->pixels.data(),
                                   &info, DIB_RGB_COLORS, SRCCOPY);
  ReleaseDC(state->window, context);
  if (result <= 0) {
    return std::unexpected(Error{ ErrorCode::Platform, "StretchDIBits failed" });
  }
  return {};
}
#elif defined(DUNE_RENDERER_X11)
struct Desktop::State {
  X11Handle handle;
  Visual *visual{};
  unsigned depth{};
  GC context{};
  XImage *buffer{};

  ~State() {
    if (buffer) {
      XDestroyImage(buffer);
    }
    if (context) {
      XFreeGC(handle.display, context);
    }
  }

  bool Resize(Size2u size) {
    if (buffer && buffer->width == static_cast<int>(size.x) && buffer->height == static_cast<int>(size.y)) {
      return true;
    }

    auto *next = XCreateImage(handle.display, visual, depth, ZPixmap, 0, nullptr, size.x, size.y, 32, 0);
    if (!next) {
      return false;
    }

    next->data = static_cast<char *>(std::calloc(size.y, static_cast<std::size_t>(next->bytes_per_line)));
    if (!next->data) {
      XDestroyImage(next);
      return false;
    }

    if (buffer) {
      XDestroyImage(buffer);
    }
    buffer = next;
    return true;
  }
};

Desktop::Desktop(NativeHandle native) : state(std::make_unique<State>()) {
  const auto handle = std::get<X11Handle>(native);
  XWindowAttributes attributes{};
  if (!XGetWindowAttributes(handle.display, handle.window, &attributes) ||
      attributes.visual->c_class != TrueColor) {
    throw std::runtime_error("X11 presentation requires a TrueColor visual");
  }

  state->handle = handle;
  state->visual = attributes.visual;
  state->depth = static_cast<unsigned>(attributes.depth);
  state->context = XCreateGC(handle.display, handle.window, 0, nullptr);
  if (!state->context) {
    throw std::runtime_error("XCreateGC failed");
  }
}

Desktop::~Desktop() = default;

std::expected<void, Error> Desktop::Present(const Image &image) {
  const auto size = image.Size();
  if (!state->Resize(size)) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot allocate XImage" });
  }

  const auto channel = [](std::uint8_t value, unsigned long mask) {
    if (!mask) {
      return 0UL;
    }
    const auto shift = std::countr_zero(mask);
    const auto maximum = static_cast<unsigned long long>(mask >> shift);
    return static_cast<unsigned long>((maximum * value + 127) / 255) << shift;
  };

  auto *buffer = state->buffer;
  for (unsigned y = 0; y < size.y; ++y) {
    for (unsigned x = 0; x < size.x; ++x) {
      const auto pixel = image.Pixels()[y * size.x + x];
      const auto packed = channel(pixel.r, buffer->red_mask) | channel(pixel.g, buffer->green_mask) |
                          channel(pixel.b, buffer->blue_mask);
      XPutPixel(buffer, static_cast<int>(x), static_cast<int>(y), packed);
    }
  }

  const auto handle = state->handle;
  XPutImage(handle.display, handle.window, state->context, buffer, 0, 0, 0, 0, size.x, size.y);
  XFlush(handle.display);
  return {};
}
#elif defined(DUNE_RENDERER_WAYLAND)
struct Desktop::State {
  wl_surface *surface;
};

Desktop::Desktop(NativeHandle native) : state(std::make_unique<State>()) {
  state->surface = std::get<WaylandHandle>(native).surface;
}

Desktop::~Desktop() = default;

std::expected<void, Error> Desktop::Present(const Image &image) {
  return PresentWaylandSurface(state->surface, image.Size(), image.Pixels());
}
#endif
} // namespace dune::detail

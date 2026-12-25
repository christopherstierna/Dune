#include "Check.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

#include <Dune/Window.hpp>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#endif

namespace {
constexpr dune::Size2u size{ 3, 2 };
using Pixels = std::array<dune::Color, size.x * size.y>;

#if defined(_WIN32)
// Draw onto white to check transparency without relying on the reserved byte
// of a bitmap returned by GetDIBits. WM_GETICON returns a borrowed handle.
void CheckPixels(HICON icon, std::span<const dune::Color> expected) {
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = size.x;
  info.bmiHeader.biHeight = -static_cast<LONG>(size.y);
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;

  HDC context = CreateCompatibleDC(nullptr);
  CHECK(context);
  void *bits{};
  auto bitmap = CreateDIBSection(context, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
  CHECK(bitmap && bits);
  auto previous = SelectObject(context, bitmap);
  CHECK(previous && previous != HGDI_ERROR);

  auto *pixels = static_cast<std::uint32_t *>(bits);
  std::fill_n(pixels, expected.size(), 0xffffffffu);
  CHECK(DrawIconEx(context, 0, 0, icon, size.x, size.y, 0, nullptr, DI_NORMAL));
  CHECK(GdiFlush());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    const auto color = expected[i];
    const auto overWhite = [alpha = color.a](unsigned channel) {
      return (channel * alpha + 127) / 255 + 255 - alpha;
    };
    const auto rgb = (overWhite(color.r) << 16) | (overWhite(color.g) << 8) | overWhite(color.b);
    CHECK((pixels[i] & 0x00ffffffu) == rgb);
  }
  CHECK(SelectObject(context, previous) == bitmap);
  CHECK(DeleteObject(bitmap));
  CHECK(DeleteDC(context));
}
#endif

void CheckIcon(const dune::Window &window, std::span<const dune::Color> expected = {}) {
#if defined(_WIN32)
  const auto handle = std::get<dune::Win32Handle>(window.Handle()).window;
  for (const auto slot : { ICON_BIG, ICON_SMALL }) {
    const auto icon = reinterpret_cast<HICON>(SendMessageW(handle, WM_GETICON, slot, 0));
    CHECK((icon == nullptr) == expected.empty());
    if (icon) {
      CheckPixels(icon, expected);
    }
  }
#else
  const auto handle = std::get<dune::X11Handle>(window.Handle());
  const auto property = XInternAtom(handle.display, "_NET_WM_ICON", False);
  Atom type{};
  int format{};
  unsigned long count{}, after{};
  unsigned char *data{};
  CHECK(XGetWindowProperty(handle.display, handle.window, property, 0, 2 + size.x * size.y, False,
                           XA_CARDINAL, &type, &format, &count, &after, &data) == Success);
  if (expected.empty()) {
    CHECK(type == None && count == 0);
  } else {
    CHECK(type == XA_CARDINAL && format == 32 && count == 2 + expected.size() && after == 0 && data);
    const auto *words = reinterpret_cast<const unsigned long *>(data);
    CHECK(words[0] == size.x && words[1] == size.y);
    for (std::size_t i = 0; i < expected.size(); ++i) {
      // Xlib may sign-extend 32-bit property values into native longs.
      const auto argb = static_cast<std::uint32_t>(words[2 + i]);
      const auto color = expected[i];
      CHECK(argb == ((std::uint32_t{ color.a } << 24) | (std::uint32_t{ color.r } << 16) |
                     (std::uint32_t{ color.g } << 8) | color.b));
    }
  }
  if (data) {
    XFree(data);
  }
#endif
}

void CheckDecorations(dune::Window &window, bool resizable) {
  const auto pixels = window.FramebufferSize();
  for (bool enabled : { false, true }) {
    CHECK(window.SetDecorated(enabled));
    CHECK(window.FramebufferSize() == pixels);
#if defined(_WIN32)
    const auto handle = std::get<dune::Win32Handle>(window.Handle()).window;
    const auto style = static_cast<DWORD>(GetWindowLongPtrW(handle, GWL_STYLE));
    CHECK(((style & WS_CAPTION) == WS_CAPTION) == enabled);
    CHECK(((style & WS_THICKFRAME) != 0) == resizable);
    CHECK(((style & WS_POPUP) != 0) == !enabled);
    CHECK(!IsWindowVisible(handle));
#else
    // Inspect the request on the unmapped client. A WM may ignore the hint.
    const auto handle = std::get<dune::X11Handle>(window.Handle());
    const auto property = XInternAtom(handle.display, "_MOTIF_WM_HINTS", False);
    Atom type{};
    int format{};
    unsigned long count{}, after{};
    unsigned char *data{};
    CHECK(XGetWindowProperty(handle.display, handle.window, property, 0, 5, False, property, &type, &format,
                             &count, &after, &data) == Success);
    CHECK(type == property && format == 32 && count == 5 && !after && data);
    const auto *words = reinterpret_cast<const unsigned long *>(data);
    CHECK((words[0] & 2) && words[2] == static_cast<unsigned long>(enabled));
    XFree(data);
    CHECK(window.Capabilities().sizeLimits == resizable);
#endif
  }
}

#if !defined(_WIN32)
void CheckOpacity(dune::Window &window) {
  const auto handle = std::get<dune::X11Handle>(window.Handle());
  const auto property = XInternAtom(handle.display, "_NET_WM_WINDOW_OPACITY", False);
  if (!window.Capabilities().opacity) {
    const auto unavailable = window.SetOpacity(.5f);
    CHECK(!unavailable && unavailable.error().Code() == dune::ErrorCode::Unsupported);
    return;
  }
  for (float opacity : { 0.f, .5f, 1.f }) {
    CHECK(window.SetOpacity(opacity));
    Atom type{};
    int format{};
    unsigned long count{}, after{};
    unsigned char *data{};
    CHECK(XGetWindowProperty(handle.display, handle.window, property, 0, 1, False, XA_CARDINAL, &type,
                             &format, &count, &after, &data) == Success);
    if (opacity == 1) {
      CHECK(type == None && count == 0);
    } else {
      CHECK(type == XA_CARDINAL && format == 32 && count == 1 && !after && data);
      const auto alpha = static_cast<std::uint32_t>(*reinterpret_cast<const unsigned long *>(data));
      CHECK(alpha == (opacity == 0 ? 0u : 0x80000000u));
    }
    if (data) {
      XFree(data);
    }
  }
}
#endif
} // namespace

int main() {
  dune::Window first{ dune::WindowConfig{ .title = "First icon", .visible = false } };
  dune::Window second{ dune::WindowConfig{
      .title = "Second icon", .resizable = false, .borderless = true, .visible = false } };
  CheckDecorations(first, true);
  CheckDecorations(second, false);
#if !defined(_WIN32)
  CheckOpacity(first);
  if (!first.Capabilities().icon) {
    std::cout << "Window manager does not advertise _NET_WM_ICON\n";
    return 77;
  }
#endif
  CHECK(first.Capabilities().icon);
  CHECK(second.Capabilities().icon);
  const Pixels original{ dune::Color::Red,   dune::Color{ 64, 128, 192, 128 },
                         dune::Color::Blue,  dune::Color{ 12, 34, 56, 0 },
                         dune::Color::Green, dune::Color::Black };
  auto reversed = original;
  std::ranges::reverse(reversed);
  CHECK(first.SetIcon(original, size));
  CheckIcon(first, original);
  CheckIcon(second);

  CHECK(second.SetIcon(original, size));
  CHECK(first.SetIcon(reversed, size));
  CheckIcon(first, reversed);
  CheckIcon(second, original);

  CHECK(second.ResetIcon());
  CheckIcon(second);
  CheckIcon(first, reversed);
  CHECK(first.ResetIcon());
  CheckIcon(first);
}

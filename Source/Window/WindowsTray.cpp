#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "Tray.hpp"
#include "WindowsImage.hpp"

// The shell and common control headers depend on windows.h.
#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

namespace dune::detail {
namespace {
constexpr UINT TrayMessage = WM_APP + 1;

struct StatusItem final : TrayPeer {
  using TrayPeer::TrayPeer;
  NOTIFYICONDATAW data{};
  Menu menu;
  UINT created = RegisterWindowMessageW(L"TaskbarCreated");

  ~StatusItem() override {
    if (data.hWnd) {
      RemoveWindowSubclass(data.hWnd, HandleMessage, 1);
      Shell_NotifyIconW(NIM_DELETE, &data);
      DestroyWindow(data.hWnd);
    }
    if (data.hIcon) {
      DestroyIcon(data.hIcon);
    }
  }

  bool Add() {
    data.uVersion = NOTIFYICON_VERSION_4;
    return Shell_NotifyIconW(NIM_ADD, &data) && Shell_NotifyIconW(NIM_SETVERSION, &data);
  }

  static LRESULT CALLBACK HandleMessage(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR,
                                        DWORD_PTR user) {
    auto &item = *reinterpret_cast<StatusItem *>(user);
    if (message == item.created && item.created) {
      item.Add();
      return 0;
    }
    if (message != TrayMessage) {
      return DefSubclassProc(window, message, wParam, lParam);
    }
    try {
      switch (LOWORD(lParam)) {
      case NIN_SELECT:
      case NIN_KEYSELECT:
        EmitGlobal(EventTrayClick{ item.id, MouseButton::Left });
        break;
      case WM_MBUTTONUP:
        EmitGlobal(EventTrayClick{ item.id, MouseButton::Middle });
        break;
      case WM_CONTEXTMENU:
        EmitGlobal(EventTrayClick{ item.id, MouseButton::Right });
        if (!item.menu.empty()) {
          SetForegroundWindow(window);
          const Point2f position{ static_cast<float>(GET_X_LPARAM(wParam)),
                                  static_cast<float>(GET_Y_LPARAM(wParam)) };
          (void)PopupMenu(nullptr, item.menu, window, position);
          PostMessageW(window, WM_NULL, 0, 0);
        }
        break;
      }
    } catch (...) {
      // Never unwind through the shell's window procedure.
    }
    return 0;
  }
};
} // namespace

std::expected<std::unique_ptr<TrayPeer>, Error> RegisterTray(std::uint64_t id, const CommandIcon &icon,
                                                             std::string_view tooltip, const Menu &menu) {
  auto peer = std::make_unique<StatusItem>(id);
  peer->menu = menu;
  auto &data = peer->data;
  data.cbSize = sizeof(data);
  data.uID = 1;
  data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
  data.uCallbackMessage = TrayMessage;
  data.hIcon = CreateWindowImage(icon.pixels, icon.size);
  if (!data.hIcon) {
    return PlatformError("Cannot create tray icon image");
  }
  if (!tooltip.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, tooltip.data(),
                                               static_cast<int>(tooltip.size()), data.szTip, 127)) {
    return PlatformError("Cannot convert tray tooltip");
  }
  // An invisible top-level window receives shell callbacks even with all documents hidden.
  // A message-only window would miss the TaskbarCreated broadcast after Explorer restarts.
  data.hWnd = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
  if (!data.hWnd ||
      !SetWindowSubclass(data.hWnd, StatusItem::HandleMessage, 1, reinterpret_cast<DWORD_PTR>(peer.get()))) {
    return PlatformError("Cannot create tray event window");
  }
  if (!peer->Add()) {
    return Unsupported("Windows notification area");
  }
  return peer;
}
} // namespace dune::detail

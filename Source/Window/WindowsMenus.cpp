#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Commands.hpp"
#include "Pixels.hpp"

#include <algorithm>
#include <cmath>
#include <windows.h>

namespace dune::detail {
struct NativeMenu {
  HMENU menu{};
  std::vector<CommandId> ids;
  using Bitmap = std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)>;
  std::vector<Bitmap> images;
  bool cancelled{};

  ~NativeMenu() {
    if (menu) {
      DestroyMenu(menu);
    }
  }

  HBITMAP Image(const CommandIcon &icon) {
    BITMAPINFO info{};
    auto &header = info.bmiHeader;
    header.biSize = sizeof(header);
    header.biWidth = static_cast<LONG>(icon.size.x);
    header.biHeight = -static_cast<LONG>(icon.size.y);
    header.biPlanes = 1;
    header.biBitCount = 32;
    header.biCompression = BI_RGB;
    void *data{};
    Bitmap image{ CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &data, nullptr, 0), DeleteObject };
    if (!image || !data) {
      return nullptr;
    }
    std::ranges::transform(icon.pixels, static_cast<std::uint32_t *>(data), PremultipliedArgb);
    images.push_back(std::move(image));
    return images.back().get();
  }
};

namespace {
std::wstring Label(const std::string &text, const Shortcut *shortcut = nullptr) {
  std::string escaped;
  for (char c : text) {
    escaped += c;
    if (c == '&') {
      escaped += '&';
    }
  }
  if (shortcut) {
    escaped += '\t';
    const auto mods = shortcut->modifiers;
    if (mods.Contains(Modifier::Control)) {
      escaped += "Ctrl+";
    }
    if (mods.Contains(Modifier::Alt)) {
      escaped += "Alt+";
    }
    if (mods.Contains(Modifier::Shift)) {
      escaped += "Shift+";
    }
    if (mods.Contains(Modifier::Super)) {
      escaped += "Win+";
    }
    if (mods.Contains(Modifier::CapsLock)) {
      escaped += "Caps+";
    }
    escaped += std::visit([](auto key) { return KeyName(key); }, shortcut->key);
  }
  std::wstring result(escaped.size(), L'\0');
  result.resize(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, escaped.data(),
                                    static_cast<int>(escaped.size()), result.data(),
                                    static_cast<int>(result.size())));
  return result;
}

bool Fill(NativeMenu &native, HMENU parent, const Menu &menu, const WindowPeer *owner) {
  UINT position{};
  for (const auto &entry : menu) {
    MENUITEMINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = MIIM_FTYPE;
    std::wstring text;
    if (entry.command) {
      const auto *command = FindCommand(entry.command, owner);
      if (!command) {
        return false;
      }
      text = Label(command->label, command->shortcut ? &*command->shortcut : nullptr);
      native.ids.push_back(entry.command);
      info.fMask |= MIIM_ID | MIIM_STATE | MIIM_STRING;
      info.wID = static_cast<UINT>(native.ids.size());
      info.fState =
          (command->enabled ? MFS_ENABLED : MFS_DISABLED) | (command->checked ? MFS_CHECKED : MFS_UNCHECKED);
      info.fType = command->radioGroup ? MFT_RADIOCHECK : MFT_STRING;
      if (!command->icon.pixels.empty()) {
        info.fMask |= MIIM_BITMAP;
        info.hbmpItem = native.Image(command->icon);
        if (!info.hbmpItem) {
          return false;
        }
      }
    } else if (!entry.children.empty()) {
      text = Label(entry.label);
      info.fMask |= MIIM_SUBMENU | MIIM_STRING;
      info.hSubMenu = CreatePopupMenu();
      if (!info.hSubMenu) {
        return false;
      }
    } else {
      info.fType = MFT_SEPARATOR;
    }
    info.dwTypeData = text.data();
    if (!InsertMenuItemW(parent, position++, TRUE, &info)) {
      if (info.hSubMenu) {
        DestroyMenu(info.hSubMenu);
      }
      return false;
    }
    if (info.hSubMenu && !Fill(native, info.hSubMenu, entry.children, owner)) {
      return false;
    }
  }
  return true;
}
} // namespace

bool MenuSelection(WindowPeer &owner, unsigned index) {
  if (!owner.nativeBar || !index || index > owner.nativeBar->ids.size()) {
    return false;
  }
  (void)InvokeCommand(&owner, owner.nativeBar->ids[index - 1]);
  return true;
}

Status InstallBar(WindowPeer &owner, const Menu &menu) {
  const auto handle = std::get<Win32Handle>(owner.Handle()).window;
  std::shared_ptr<NativeMenu> next;
  if (!menu.empty()) {
    next = std::make_shared<NativeMenu>();
    next->menu = CreateMenu();
    if (!next->menu || !Fill(*next, next->menu, menu, &owner)) {
      return PlatformError("Cannot create native menu bar");
    }
  }
  RECT client{}, frame{};
  if (!GetClientRect(handle, &client) || !GetWindowRect(handle, &frame)) {
    return PlatformError("Cannot measure window before changing menu");
  }
  const auto previous = GetMenu(handle);
  if (!SetMenu(handle, next ? next->menu : nullptr)) {
    return PlatformError("SetMenu failed");
  }
  // AdjustWindowRectExForDpi assumes one menu row. Measure the actual
  // nonclient delta in pixels, including wrapped bars and fractional DPI.
  const auto resize = [&](int dx, int dy) {
    return SetWindowPos(handle, nullptr, 0, 0, frame.right - frame.left + dx, frame.bottom - frame.top + dy,
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
  };
  const auto preserve = [&] {
    if (IsIconic(handle) || IsZoomed(handle) || !client.right || !client.bottom) {
      return true;
    }
    RECT after{};
    if (!GetClientRect(handle, &after)) {
      return false;
    }
    return EqualRect(&client, &after) || (resize(client.right - after.right, client.bottom - after.bottom) &&
                                          GetClientRect(handle, &after) && EqualRect(&client, &after));
  };
  if (!DrawMenuBar(handle) || !preserve()) {
    SetMenu(handle, previous);
    DrawMenuBar(handle);
    resize(0, 0);
    return PlatformError("Could not preserve client bounds while changing the menu");
  }
  owner.nativeBar = std::move(next);
  return {};
}

void DestroyMenus(WindowPeer &owner) {
  if (owner.nativeBar) {
    const auto hwnd = std::get<Win32Handle>(owner.Handle()).window;
    if (!SetMenu(hwnd, nullptr)) {
      // DestroyWindow releases a menu that is still attached.
      owner.nativeBar->menu = nullptr;
    }
    owner.nativeBar.reset();
  }
  if (owner.popup) {
    owner.popup->cancelled = true;
    EndMenu();
    owner.popup.reset();
  }
}

Status PopupMenu(WindowPeer *owner, const Menu &menu, void *native, Point2f position) {
  if (owner && owner->popup) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Already tracking a popup" });
  }
  auto popup = std::make_shared<NativeMenu>();
  popup->menu = CreatePopupMenu();
  if (!popup->menu || !Fill(*popup, popup->menu, menu, owner)) {
    return PlatformError("Cannot create popup menu");
  }
  const auto hwnd = owner ? std::get<Win32Handle>(owner->Handle()).window : static_cast<HWND>(native);
  const float scale = owner ? owner->ContentScale() : 1;
  POINT point{ std::lround(position.x * scale), std::lround(position.y * scale) };
  if (owner) {
    if (!ClientToScreen(hwnd, &point)) {
      return PlatformError("Cannot place popup");
    }
    owner->popup = popup;
  }
  SetLastError(ERROR_SUCCESS);
  const auto item = static_cast<unsigned>(TrackPopupMenuEx(
      popup->menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, point.x, point.y, hwnd, nullptr));
  const auto error = GetLastError();
  if (popup->cancelled) {
    return {};
  }
  if (owner) {
    owner->popup.reset();
  }
  if (!item) {
    if (error != ERROR_SUCCESS && error != ERROR_CANCELLED) {
      return PlatformError("TrackPopupMenuEx failed");
    }
    return {};
  }
  if (item > popup->ids.size()) {
    return PlatformError("Unexpected menu selection");
  }
  return InvokeCommand(owner, popup->ids[item - 1]);
}
} // namespace dune::detail

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "Services.hpp"
#include "WindowsImage.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>

namespace dune::detail {
namespace {
std::optional<DWORD> Preference(const wchar_t *key, const wchar_t *name) {
  DWORD value{};
  DWORD bytes = sizeof(value);
  if (RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &value, &bytes) ==
      ERROR_SUCCESS) {
    return value;
  }
  return std::nullopt;
}

Color SystemColor(int role) {
  const auto rgb = GetSysColor(role);
  return { GetRValue(rgb), GetGValue(rgb), GetBValue(rgb) };
}

template <std::size_t N> bool Wide(std::string_view input, wchar_t (&output)[N]) {
  return input.empty() ||
         MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input.data(), static_cast<int>(input.size()),
                             output, static_cast<int>(N - 1)) > 0;
}

constexpr UINT Callback = WM_APP + 1;
HWND receiver{};

struct Balloon {
  NotificationId id{};
  Clock::time_point expiry{};
  std::optional<NotificationAction> action;
};

// Distinct shell IDs prevent a late dismissal from selecting a different submission.
// No dynamic allocation or application dispatch in a native message callback.
std::array<Balloon, 64> balloons;

LRESULT CALLBACK Receive(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR) {
  if (message == Callback) {
    for (auto &item : balloons) {
      if (item.id && static_cast<UINT>(item.id) == wParam && !item.action) {
        if (lParam == NIN_BALLOONUSERCLICK) {
          item.action = NotificationAction::Activated;
        } else if (lParam == NIN_BALLOONHIDE || lParam == NIN_BALLOONTIMEOUT) {
          item.action = NotificationAction::Dismissed;
        }
        break;
      }
    }
    return 0;
  }
  return DefSubclassProc(window, message, wParam, lParam);
}

void Remove(Balloon &item) {
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  data.hWnd = receiver;
  data.uID = static_cast<UINT>(item.id);
  item = {};
  Shell_NotifyIconW(NIM_DELETE, &data);
}
} // namespace

std::expected<SystemAppearance, Error> NativeAppearance(bool) {
  SystemAppearance result;
  if (auto light = Preference(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                              L"AppsUseLightTheme")) {
    result.mode = *light ? AppearanceMode::Light : AppearanceMode::Dark;
  }
  DWORD color{};
  BOOL opaque{};
  if (SUCCEEDED(DwmGetColorizationColor(&color, &opaque))) {
    result.accent = Color::FromRGBA((color << 8) | 255u);
  }
  result.background = SystemColor(COLOR_WINDOW);
  result.surface = SystemColor(COLOR_BTNFACE);
  result.text = SystemColor(COLOR_WINDOWTEXT);
  result.selection = SystemColor(COLOR_HIGHLIGHT);
  result.selectedText = SystemColor(COLOR_HIGHLIGHTTEXT);
  HIGHCONTRASTW contrast{};
  contrast.cbSize = sizeof(contrast);
  if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)) {
    result.highContrast = (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
  }
  BOOL animations{};
  if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0)) {
    result.reducedMotion = !animations;
  }
  return result;
}

std::expected<NotificationStatus, Error> NativeNotificationStatus() {
  if (!GetShellWindow()) {
    return NotificationStatus{};
  }
  NotificationStatus service{ .available = true, .activation = true, .dismissal = true };
  if (Preference(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"EnableBalloonTips") ==
          0 ||
      Preference(L"Software\\Microsoft\\Windows\\CurrentVersion\\PushNotifications", L"ToastEnabled") == 0) {
    service.permission = NotificationPermission::Denied;
  }
  return service;
}

Status NativeRequestPermission() {
  return Unsupported("Notification permission request");
}

NotificationReply NativeNotify(NotificationId identifier, const Notification &notification) {
  NOTIFYICONDATAW data{};
  data.cbSize = sizeof(data);
  if (!Wide(notification.title, data.szInfoTitle) || !Wide(notification.body, data.szInfo)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Notification exceeds Windows text limits" });
  }
  if (notification.body.empty()) {
    // An empty szInfo asks the shell to remove the balloon.
    data.szInfo[0] = L' ';
  }
  auto slot = std::ranges::find(balloons, 0u, &Balloon::id);
  if (slot == balloons.end()) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many pending Windows notifications" });
  }
  if (!receiver) {
    receiver = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                               GetModuleHandleW(nullptr), nullptr);
    if (!receiver || !SetWindowSubclass(receiver, Receive, 1, 0)) {
      if (receiver) {
        DestroyWindow(receiver);
        receiver = nullptr;
      }
      return PlatformError("Cannot create the shell notification receiver");
    }
  }
  std::unique_ptr<std::remove_pointer_t<HICON>, decltype(&DestroyIcon)> icon{ nullptr, DestroyIcon };
  if (!notification.icon.empty()) {
    icon.reset(CreateWindowImage(notification.icon, notification.size));
    if (!icon) {
      return PlatformError("Cannot create notification icon");
    }
  }
  data.hWnd = receiver;
  data.uID = static_cast<UINT>(identifier);
  data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_INFO;
  data.uCallbackMessage = Callback;
  data.hIcon = icon ? icon.get() : LoadIconW(nullptr, MAKEINTRESOURCEW(32512));
  data.hBalloonIcon = icon.get();
  data.dwInfoFlags = icon ? NIIF_USER | NIIF_LARGE_ICON : NIIF_INFO;
  slot->id = identifier;
  slot->expiry = Clock::now() + std::chrono::minutes{ 1 };
  if (!Shell_NotifyIconW(NIM_ADD, &data)) {
    *slot = {};
    return PlatformError("Shell rejected notification");
  }
  return Submission::Accepted;
}

void PollNativeServices() {
  const auto now = Clock::now();
  for (auto &item : balloons) {
    if (item.action) {
      EmitGlobal(EventNotification{ item.id, *item.action });
      Remove(item);
    } else if (item.id && item.expiry <= now) {
      // The shell may suppress a notification without any terminal callback.
      Remove(item);
    }
  }
}

void ReleaseNativeServices() {
  if (receiver) {
    for (auto &item : balloons) {
      if (item.id) {
        Remove(item);
      }
    }
    RemoveWindowSubclass(receiver, Receive, 1);
    DestroyWindow(receiver);
    receiver = nullptr;
  }
}
} // namespace dune::detail

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "Commands.hpp"
#include "CursorImage.hpp"
#include "KeyMapping.hpp"
#include "Peer.hpp"
#include "Win32Contacts.hpp"
#include "WindowsImage.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <exception>
#include <limits>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>
#include <windows.h>

// The IME, shell and extended input headers depend on windows.h.
#include <imm.h>
#include <shellapi.h>
#include <windowsx.h>

namespace dune {
namespace {
constexpr wchar_t ClassName[] = L"Dune.Window.0.1";

HANDLE WakeHandle() {
  static const std::unique_ptr<void, decltype(&CloseHandle)> handle{
    CreateEventW(nullptr, FALSE, FALSE, nullptr), CloseHandle
  };
  return handle.get();
}

Key LogicalKey(unsigned code, PhysicalKey physical) {
  if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9')) {
    return detail::CharacterKey(code);
  }
  if (code >= VK_F1 && code <= VK_F24) {
    return static_cast<Key>(std::to_underlying(Key::F1) + code - VK_F1);
  }
  if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) {
    return static_cast<Key>(std::to_underlying(Key::Keypad0) + code - VK_NUMPAD0);
  }
  switch (code) {
  case VK_ESCAPE:
    return Key::Escape;
  case VK_RETURN:
    return physical == PhysicalKey::KeypadEnter ? Key::KeypadEnter : Key::Enter;
  case VK_SPACE:
    return Key::Space;
  case VK_TAB:
    return Key::Tab;
  case VK_BACK:
    return Key::Backspace;
  case VK_PAUSE:
    return Key::Pause;
  case VK_INSERT:
    return Key::Insert;
  case VK_DELETE:
    return Key::Delete;
  case VK_HOME:
    return Key::Home;
  case VK_END:
    return Key::End;
  case VK_PRIOR:
    return Key::PageUp;
  case VK_NEXT:
    return Key::PageDown;
  case VK_LEFT:
    return Key::Left;
  case VK_RIGHT:
    return Key::Right;
  case VK_UP:
    return Key::Up;
  case VK_DOWN:
    return Key::Down;
  case VK_CAPITAL:
  case VK_NUMLOCK:
  case VK_SCROLL:
  case VK_SNAPSHOT:
  case VK_CONTROL:
  case VK_SHIFT:
  case VK_MENU:
  case VK_LWIN:
  case VK_RWIN:
  case VK_APPS:
  case VK_DIVIDE:
  case VK_MULTIPLY:
  case VK_ADD:
  case VK_SUBTRACT:
  case VK_DECIMAL:
    return static_cast<Key>(physical);
  default:
    // OEM punctuation changes with the active layout. MAPVK_VK_TO_CHAR
    // leaves dead-key and IME state untouched.
    return detail::CharacterKey(MapVirtualKeyW(code, MAPVK_VK_TO_CHAR));
  }
}

std::wstring Wide(std::string_view text) {
  if (text.empty()) {
    return {};
  }
  if (text.size() > INT_MAX) {
    throw std::length_error("Text exceeds Win32 limits");
  }
  int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                                   nullptr, 0);
  std::wstring result(length, L'\0');
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                           result.data(), length)) {
    throw std::invalid_argument("Invalid UTF-8 string");
  }
  return result;
}

std::string Utf8(std::wstring_view text) {
  if (text.empty() || text.size() > INT_MAX) {
    return {};
  }
  int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0,
                                   nullptr, nullptr);
  std::string result(length, '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr,
                      nullptr);
  return result;
}

std::string ReadComposition(HWND window) {
  const auto release = [window](HIMC context) { ImmReleaseContext(window, context); };
  const std::unique_ptr<std::remove_pointer_t<HIMC>, decltype(release)> context{ ImmGetContext(window),
                                                                                 release };
  if (!context) {
    return {};
  }

  // IMM reports bytes, excluding a terminator. Discard missing, oversized or
  // changing snapshots without interfering with the native commit path.
  constexpr LONG maxBytes = 64 * 1024;
  const LONG bytes = ImmGetCompositionStringW(context.get(), GCS_COMPSTR, nullptr, 0);
  if (bytes <= 0 || bytes > maxBytes || bytes % sizeof(wchar_t)) {
    return {};
  }
  std::wstring text(static_cast<std::size_t>(bytes) / sizeof(wchar_t), L'\0');
  if (ImmGetCompositionStringW(context.get(), GCS_COMPSTR, text.data(), static_cast<DWORD>(bytes)) != bytes ||
      text.find(L'\0') != std::wstring::npos) {
    return {};
  }
  return Utf8(text);
}

Flags<Modifier> Modifiers() {
  Flags<Modifier> result;
  result.Set(Modifier::Shift, GetKeyState(VK_SHIFT) < 0);
  result.Set(Modifier::Control, GetKeyState(VK_CONTROL) < 0);
  result.Set(Modifier::Alt, GetKeyState(VK_MENU) < 0);
  result.Set(Modifier::Super, GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0);
  result.Set(Modifier::CapsLock, GetKeyState(VK_CAPITAL) & 1);
  return result;
}

// Win32 may enter the procedure from a synchronous API call as well as from
// DispatchMessage. Preserve the first failure until control returns to C++.
thread_local std::exception_ptr dispatchError;
thread_local bool applicationActive{};

void CheckDispatch() {
  if (dispatchError) {
    std::rethrow_exception(std::exchange(dispatchError, nullptr));
  }
}

LRESULT CALLBACK WindowProcedure(HWND handle, UINT message, WPARAM wParam, LPARAM lParam) noexcept;

struct WindowClass {
  WNDCLASSW descriptor{};
  explicit WindowClass(bool layered) {
    descriptor.lpfnWndProc = WindowProcedure;
    descriptor.hInstance = GetModuleHandleW(nullptr);
    descriptor.lpszClassName = layered ? L"Dune.LayeredWindow.0.1" : ClassName;
    // CS_OWNDC is incompatible with WS_EX_LAYERED. Keep the stable DC by
    // default and use a separate class for explicit opacity requests.
    descriptor.style = layered ? 0 : CS_OWNDC;
    if (!RegisterClassW(&descriptor)) {
      throw std::runtime_error("RegisterClassW failed");
    }
  }
  ~WindowClass() {
    UnregisterClassW(descriptor.lpszClassName, descriptor.hInstance);
  }
  static const WindowClass &Get(bool layered) {
    if (layered) {
      static WindowClass transparent{ true };
      return transparent;
    }
    static WindowClass standard{ false };
    return standard;
  }
};

DWORD WindowStyle(bool decorated, bool resizable) {
  if (!decorated) {
    return resizable ? WS_POPUP | WS_THICKFRAME : WS_POPUP;
  }
  return resizable ? WS_OVERLAPPEDWINDOW : WS_OVERLAPPEDWINDOW & ~(WS_MAXIMIZEBOX | WS_THICKFRAME);
}

RECT VirtualDesktop() {
  const auto left = GetSystemMetrics(SM_XVIRTUALSCREEN);
  const auto top = GetSystemMetrics(SM_YVIRTUALSCREEN);
  return { left, top, left + GetSystemMetrics(SM_CXVIRTUALSCREEN),
           top + GetSystemMetrics(SM_CYVIRTUALSCREEN) };
}

detail::Win32TouchSurface TouchSurface(const POINTER_INFO &info) {
  const auto surface = [](RECT frame) {
    return detail::Win32TouchSurface{ static_cast<int>(frame.left), static_cast<int>(frame.top),
                                      static_cast<int>(frame.right), static_cast<int>(frame.bottom) };
  };
  RECT device{}, display{};
  if (info.sourceDevice && GetPointerDeviceRects(info.sourceDevice, &device, &display) &&
      surface(display).Valid()) {
    return surface(display);
  }
  // Some sources have no device handle. Keep the monitor at contact start
  // as the normalization surface for the entire sequence.
  MONITORINFO monitor{};
  monitor.cbSize = sizeof(monitor);
  const auto target = MonitorFromPoint(info.ptPixelLocation, MONITOR_DEFAULTTONEAREST);
  return target && GetMonitorInfoW(target, &monitor) ? surface(monitor.rcMonitor)
                                                     : detail::Win32TouchSurface{};
}

enum class PointerMode { Free, Confined, Relative };

class WinPeer final : public detail::WindowPeer {
public:
  explicit WinPeer(const WindowConfig &config)
      : style(WindowStyle(!config.borderless, config.resizable)), layered(config.opacity.has_value()) {
    const auto &descriptor = WindowClass::Get(layered).descriptor;
    const auto title = Wide(config.title);
    handle = CreateWindowExW(layered ? WS_EX_LAYERED : 0, descriptor.lpszClassName, title.c_str(), style,
                             CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr,
                             descriptor.hInstance, nullptr);
    if (!handle) {
      throw std::runtime_error("CreateWindowExW failed");
    }
    try {
      SetLastError(0);
      SetWindowLongPtrW(handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
      if (GetLastError() != 0 || !SetSize(config.size)) {
        throw std::runtime_error("Unable to initialize Win32 client area");
      }
      DragAcceptFiles(handle, TRUE);
      AddClipboardFormatListener(handle);
      if (config.opacity) {
        if (auto result = SetOpacity(*config.opacity); !result) {
          throw std::runtime_error(result.error().Message());
        }
      }
      if (config.visible) {
        ShowWindow(handle, SW_SHOW);
      }
      CheckDispatch();
    } catch (...) {
      Destroy();
      throw;
    }
  }

  ~WinPeer() override {
    DetachMenus(*this);
    DetachFamily();
    Destroy();
  }
  NativeHandle Handle() const override {
    return Win32Handle{ handle };
  }
  WindowCapabilities Capabilities() const override {
    return { .position = true,
             .visibility = true,
             .sizeLimits = true,
             .opacity = layered,
             .alwaysOnTop = true,
             .fullscreen = true,
             .cursor = true,
             .attention = true,
             .clipboard = true,
             .monitors = true,
             .fileDrop = true,
             .customCursor = true,
             .relativeMouse = true,
             .touch = true,
             .pen = true,
             .composition = true,
             .icon = true,
             .cursorConfinement = true,
             .decorations = true,
             .exclusiveFullscreen = true,
             .placement = true,
             .aspectRatio = (style & WS_THICKFRAME) != 0,
             .parent = true,
             .minimizedState = true,
             .hitTest = true,
             .textInputRect = true,
             .menuBar = true,
             .contextMenu = true };
  }
  WindowState ObserveState() const override {
    return { GetFocus() == handle, IsWindowVisible(handle) != FALSE, IsIconic(handle) != FALSE,
             IsZoomed(handle) != FALSE };
  }
  std::expected<Recti, Error> FrameBounds() const override {
    RECT frame{};
    if (!GetWindowRect(handle, &frame)) {
      return detail::PlatformError("GetWindowRect failed");
    }
    return Recti{ static_cast<int>(frame.left), static_cast<int>(frame.top),
                  static_cast<int>(frame.right - frame.left), static_cast<int>(frame.bottom - frame.top) };
  }
  detail::Status SetAspect(std::optional<Size2u> ratio) override {
    aspect = ratio;
    return {};
  }
  bool ChangeParent(detail::WindowPeer *next) noexcept override {
    const auto owner = next ? static_cast<WinPeer *>(next)->handle : nullptr;
    SetLastError(0);
    return SetWindowLongPtrW(handle, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner)) != 0 ||
           GetLastError() == 0;
  }
  Size2u FramebufferSize() const override {
    RECT rect{};
    if (!GetClientRect(handle, &rect)) {
      throw std::runtime_error("GetClientRect failed");
    }
    return { static_cast<unsigned>(rect.right), static_cast<unsigned>(rect.bottom) };
  }
  float ContentScale() const override {
    const auto dpi = GetDpiForWindow(handle);
    if (!dpi) {
      throw std::runtime_error("GetDpiForWindow failed");
    }
    return static_cast<float>(dpi) / 96.f;
  }
  Size2u Size() const override {
    auto pixels = FramebufferSize();
    auto scale = ContentScale();
    return { static_cast<unsigned>(std::lround(pixels.x / scale)),
             static_cast<unsigned>(std::lround(pixels.y / scale)) };
  }
  detail::Status SetTitle(std::string_view title) override {
    if (title.size() > INT_MAX) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Title exceeds Windows text limit" });
    }
    if (!SetWindowTextW(handle, Wide(title).c_str())) {
      return detail::PlatformError("SetWindowTextW failed");
    }
    return {};
  }
  detail::Status SetIcon(std::span<const Color> pixels, Size2u size) override {
    const auto next = pixels.empty() ? nullptr : detail::CreateWindowImage(pixels, size, std::nullopt);
    if (!pixels.empty() && !next) {
      return detail::PlatformError("Could not create the Win32 window icon");
    }
    // The window borrows both sizes. Release our old icon only after replacing
    // both slots, and never take ownership of handles installed by a host.
    SendMessageW(handle, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(next));
    SendMessageW(handle, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(next));
    icon.reset(next);
    return {};
  }
  detail::Status SetSize(Size2u size) override {
    const auto rect = Outer(size);
    if (!rect || !SetWindowPos(handle, nullptr, 0, 0, rect->right - rect->left, rect->bottom - rect->top,
                               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)) {
      return detail::PlatformError("Could not change window size");
    }
    return {};
  }
  detail::Status SetPosition(Point2i position) override {
    if (!SetWindowPos(handle, nullptr, position.x, position.y, 0, 0,
                      SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE)) {
      return detail::PlatformError("Could not change window position");
    }
    return {};
  }
  detail::Status SetVisible(bool visible) override {
    if (!visible) {
      if (auto result = SetExclusiveFullscreen({}); !result) {
        return result;
      }
      if (!ReleasePointer()) {
        return detail::PlatformError("Could not release the Win32 cursor before hiding the window");
      }
      EndDrag();
    }
    ShowWindow(handle, visible ? SW_SHOWNA : SW_HIDE);
    return {};
  }
  detail::Status SetSizeLimits(Size2u minimum, std::optional<Size2u> maximum) override {
    minSize = minimum;
    maxSize = maximum;
    return {};
  }
  detail::Status SetOpacity(float opacity) override {
    if (!layered) {
      return std::unexpected(
          Error{ ErrorCode::Unsupported, "Set WindowConfig::opacity at creation on Win32" });
    }
    const auto alpha = static_cast<BYTE>(std::lround(opacity * 255.f));
    if (!SetLayeredWindowAttributes(handle, 0, alpha, LWA_ALPHA)) {
      return detail::PlatformError("SetLayeredWindowAttributes failed");
    }
    return {};
  }
  detail::Status SetAlwaysOnTop(bool enabled) override {
    if (!SetWindowPos(handle, enabled ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)) {
      return detail::PlatformError("Could not change z-order");
    }
    return {};
  }
  detail::Status SetDecorated(bool enabled) override {
    if (fullscreen || IsIconic(handle) || IsZoomed(handle)) {
      return std::unexpected(
          Error{ ErrorCode::InvalidState, "Restore the window before changing decorations" });
    }
    const auto next = WindowStyle(enabled, (style & WS_THICKFRAME) != 0);
    if (style == next) {
      return {};
    }

    // Work in device pixels to avoid rounding the client size twice at fractional scales.
    RECT bounds{}, previousBounds{};
    const auto dpi = GetDpiForWindow(handle);
    const auto extended = static_cast<DWORD>(GetWindowLongPtrW(handle, GWL_EXSTYLE));
    if (!dpi || !ClientBounds(bounds) || !GetWindowRect(handle, &previousBounds) ||
        !AdjustWindowRectExForDpi(&bounds, next, GetMenu(handle) != nullptr, extended, dpi)) {
      return detail::PlatformError("Could not measure the Win32 window frame");
    }

    const auto current = static_cast<DWORD>(GetWindowLongPtrW(handle, GWL_STYLE));
    const auto updated = (current & ~(WS_POPUP | WS_OVERLAPPEDWINDOW)) | next;
    SetLastError(0);
    if (!SetWindowLongPtrW(handle, GWL_STYLE, updated) && GetLastError()) {
      return detail::PlatformError("Could not change Win32 decorations");
    }
    // WM_GETMINMAXINFO can run synchronously inside SetWindowPos.
    const auto previous = std::exchange(style, next);
    const auto applyFrame = [&](const RECT &rect) {
      return SetWindowPos(handle, nullptr, rect.left, rect.top, rect.right - rect.left,
                          rect.bottom - rect.top, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
    };
    if (!applyFrame(bounds)) {
      style = previous;
      SetWindowLongPtrW(handle, GWL_STYLE, current);
      applyFrame(previousBounds);
      return detail::PlatformError("Could not apply Win32 frame bounds");
    }
    return {};
  }
  detail::Status SetFullscreen(bool enabled) override {
    if (enabled == fullscreen) {
      return {};
    }
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (enabled) {
      // A resolution change can move a window to another display. Use the
      // placement saved before the switch and never cover the wrong monitor.
      if (!GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &info) ||
          (changingMode ? displayName != info.szDevice : !GetWindowPlacement(handle, &placement))) {
        return detail::PlatformError("Failed to query monitor and window placement");
      }
    }
    const auto previous =
        SetWindowLongPtrW(handle, GWL_STYLE,
                          (enabled ? WS_POPUP : style) | (GetWindowLongPtrW(handle, GWL_STYLE) & WS_VISIBLE));
    if (!previous) {
      return detail::PlatformError("Could not update window style");
    }
    const auto &r = info.rcMonitor;
    const auto flags = SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE;
    // SetWindowPos may query size limits synchronously. Windowed constraints
    // must not prevent the popup from filling its monitor.
    fullscreen = enabled;
    const bool success =
        enabled ? SetWindowPos(handle, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, flags)
                : RestorePlacement() &&
                      SetWindowPos(handle, nullptr, 0, 0, 0, 0, flags | SWP_NOMOVE | SWP_NOSIZE);
    if (!success) {
      fullscreen = !enabled;
      SetWindowLongPtrW(handle, GWL_STYLE, previous);
      return detail::PlatformError("Fullscreen placement failed");
    }
    return {};
  }
  detail::Status SetExclusiveFullscreen(std::optional<DisplayMode> mode) override {
    if (changingMode) {
      return ModeConflict();
    }
    if (!mode) {
      if (!IsExclusiveFullscreen()) {
        return {};
      }
      if (!RestoreMode()) {
        return detail::PlatformError("Cannot restore Win32 display settings");
      }
      if (fullscreen) {
        return SetFullscreen(false);
      }
      // A display switch can move the HWND even when its popup placement
      // fails. Reapply the saved position after the desktop is restored.
      if (!RestorePlacement()) {
        return detail::PlatformError("Cannot restore Win32 window placement");
      }
      return {};
    }
    if (exclusiveOwner || fullscreen || !IsWindowVisible(handle) || IsIconic(handle) ||
        GetFocus() != handle) {
      return ModeConflict();
    }

    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof(monitor);
    originalMode.dmSize = sizeof(originalMode);
    if (!GetWindowPlacement(handle, &placement) ||
        !GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor) ||
        !EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &originalMode)) {
      return detail::PlatformError("Cannot read Win32 display settings");
    }
    DEVMODEW next{};
    next.dmSize = sizeof(next);
    std::optional<DEVMODEW> candidate;
    for (DWORD i = 0; EnumDisplaySettingsW(monitor.szDevice, i, &next); ++i) {
      if (next.dmPelsWidth == mode->pixels.x && next.dmPelsHeight == mode->pixels.y &&
          next.dmBitsPerPel == originalMode.dmBitsPerPel &&
          (!mode->refreshRate || mode->refreshRate == next.dmDisplayFrequency)) {
        candidate = next;
        if (mode->refreshRate || next.dmDisplayFrequency == originalMode.dmDisplayFrequency) {
          break;
        }
      }
    }
    if (!candidate) {
      return ModeUnavailable();
    }
    next = *candidate;
    displayName = monitor.szDevice;
    if (ChangeDisplaySettingsExW(displayName.c_str(), &next, nullptr, CDS_TEST, nullptr) !=
        DISP_CHANGE_SUCCESSFUL) {
      return ModeUnavailable();
    }
    // Never persist the transient setting in the registry. Messages can
    // re-enter Dispatch while the display and non-client frame are changing.
    changingMode = true;
    const auto changed =
        ChangeDisplaySettingsExW(displayName.c_str(), &next, nullptr, CDS_FULLSCREEN, nullptr);
    changingMode = false;
    if (changed != DISP_CHANGE_SUCCESSFUL) {
      return detail::PlatformError("Win32 rejected the fullscreen display mode");
    }
    exclusiveOwner = this;
    changingMode = true;
    auto placed = SetFullscreen(true);
    changingMode = false;
    if (!placed || GetFocus() != handle || !IsWindowVisible(handle) || IsIconic(handle) ||
        !IsExclusiveFullscreen()) {
      if (auto result = SetExclusiveFullscreen({}); !result) {
        return result;
      }
      if (!placed) {
        return placed;
      }
      return ModeConflict();
    }
    return {};
  }

  detail::Status SetTextInputRect(Rectf caret) override {
    auto context = ImmGetContext(handle);
    if (!context) {
      return detail::Unsupported("Win32 input context");
    }
    const auto scale = ContentScale();
    CANDIDATEFORM candidate{};
    candidate.dwStyle = CFS_EXCLUDE;
    candidate.rcArea = { static_cast<LONG>(std::floor(caret.x * scale)),
                         static_cast<LONG>(std::floor(caret.y * scale)),
                         static_cast<LONG>(std::ceil((caret.x + caret.width) * scale)),
                         static_cast<LONG>(std::ceil((caret.y + caret.height) * scale)) };
    candidate.ptCurrentPos = { candidate.rcArea.left, candidate.rcArea.bottom };
    const auto positioned = ImmSetCandidateWindow(context, &candidate);
    ImmReleaseContext(handle, context);
    if (!positioned) {
      return detail::PlatformError("ImmSetCandidateWindow failed");
    }
    textCaret = caret;
    return {};
  }
  detail::Status SetCursor(Cursor shape) override {
    if (shape == Cursor::Grab || shape == Cursor::Grabbing) {
      return detail::InstallShape(*this, shape);
    }
    static const LPCWSTR names[]{ IDC_ARROW,    IDC_IBEAM,    IDC_HAND, IDC_CROSS,  nullptr,
                                  IDC_SIZEALL,  nullptr,      nullptr,  IDC_SIZEWE, IDC_SIZENS,
                                  IDC_SIZENWSE, IDC_SIZENESW, IDC_WAIT, IDC_NO,     IDC_HELP };
    static_assert(std::size(names) == std::to_underlying(Cursor::Help) + 1);
    auto next = shape == Cursor::Hidden ? nullptr : LoadCursorW(nullptr, names[std::to_underlying(shape)]);
    if (!next && shape != Cursor::Hidden) {
      return detail::PlatformError("LoadCursorW failed");
    }
    SelectCursor(next);
    customCursor.reset();
    return {};
  }
  detail::Status SetCustomCursor(std::span<const Color> pixels, Size2u size, Point2u hotspot) override {
    const auto next = detail::CreateWindowImage(pixels, size, hotspot);
    if (!next) {
      return detail::PlatformError("Could not create the Win32 cursor");
    }
    SelectCursor(next);
    customCursor.reset(next);
    return {};
  }
  detail::Status SetCursorConfined(bool enabled) override {
    return SetPointerMode(PointerMode::Confined, enabled);
  }
  detail::Status SetRelativeMouse(bool enabled) override {
    return SetPointerMode(PointerMode::Relative, enabled);
  }
  detail::Status Request(WindowAction action) override {
    switch (action) {
    case WindowAction::Minimize:
      if (auto result = SetExclusiveFullscreen({}); !result) {
        return result;
      }
      ShowWindow(handle, SW_MINIMIZE);
      break;
    case WindowAction::Maximize:
      ShowWindow(handle, SW_MAXIMIZE);
      break;
    case WindowAction::Restore:
      ShowWindow(handle, SW_RESTORE);
      break;
    case WindowAction::Focus:
      if (!SetForegroundWindow(handle)) {
        return detail::PlatformError("Foreground access denied");
      }
      break;
    case WindowAction::Attention: {
      FLASHWINFO info{ sizeof(FLASHWINFO), handle, FLASHW_TRAY, 3, 0 };
      FlashWindowEx(&info);
      break;
    }
    }
    return {};
  }

  static EventKey Transition(UINT message, WPARAM wParam, LPARAM lParam) {
    const bool pressed = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
    const auto scan = static_cast<ScanCode>((lParam >> 16) & 0x1ff);
    const auto code = static_cast<std::uint32_t>(wParam);
    const auto physical = code == VK_PAUSE ? PhysicalKey::Pause : detail::WindowsPosition(scan);
    return { scan,
             code,
             Modifiers(),
             pressed,
             pressed && static_cast<bool>(lParam & (1L << 30)),
             LogicalKey(code, physical),
             physical };
  }

  // Resolve the logical/physical conflict first. Only the winning binding can
  // participate in native acceleration, including after a keyboard layout change.
  static bool Accelerate(detail::WindowPeer &owner, CommandId command, void *native) {
    auto &self = static_cast<WinPeer &>(owner);
    auto *message = static_cast<MSG *>(native);
    const auto mods = Modifiers();
    BYTE flags = FVIRTKEY | FNOINVERT;
    if (mods.Contains(Modifier::Shift)) {
      flags |= FSHIFT;
    }
    if (mods.Contains(Modifier::Control)) {
      flags |= FCONTROL;
    }
    if (mods.Contains(Modifier::Alt)) {
      flags |= FALT;
    }
    ACCEL entry{ flags, static_cast<WORD>(message->wParam), AcceleratorId };
    auto table = CreateAcceleratorTableW(&entry, 1);
    if (!table) {
      return false;
    }
    self.accelerating = command;
    const bool handled = TranslateAcceleratorW(self.handle, table, message) != 0;
    self.accelerating = 0;
    DestroyAcceleratorTable(table);
    return handled;
  }

  LRESULT Dispatch(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_COMMAND:
      if (!lParam && HIWORD(wParam) == 1 && LOWORD(wParam) == AcceleratorId && accelerating) {
        (void)detail::InvokeCommand(this, std::exchange(accelerating, 0));
        return 0;
      }
      if (!lParam && !HIWORD(wParam) && detail::MenuSelection(*this, LOWORD(wParam))) {
        return 0;
      }
      break;
    case WM_CLIPBOARDUPDATE: {
      // Every live HWND listens. Queue one application event per observed revision.
      static DWORD previous{};
      const auto current = GetClipboardSequenceNumber();
      if (!current || previous != current) {
        previous = current;
        detail::EmitGlobal(EventClipboardChanged{});
      }
      return 0;
    }
    case WM_CLOSE:
      Emit(EventWindowCloseRequest{});
      return 0;
    case WM_CANCELMODE:
    case WM_ENTERMENULOOP:
    case WM_ENTERSIZEMOVE:
      CancelInteraction();
      break;
    case WM_SHOWWINDOW:
      if (!wParam) {
        CancelInteraction();
      }
      break;
    case WM_WINDOWPOSCHANGED:
      if (reinterpret_cast<WINDOWPOS *>(lParam)->flags & SWP_HIDEWINDOW) {
        LeaveExclusive();
        CancelInteraction();
      }
      break;
    case WM_PAINT:
      Emit(EventWindowExposed{});
      break;
    case WM_SIZE:
      if (wParam == SIZE_MINIMIZED || wParam == SIZE_RESTORED || wParam == SIZE_MAXIMIZED) {
        UpdateMinimized(wParam == SIZE_MINIMIZED);
      }
      if (wParam == SIZE_MINIMIZED) {
        LeaveExclusive();
        CancelInteraction();
      } else {
        RefreshPointer();
      }
      Emit(EventWindowResized{ Size(), FramebufferSize() });
      break;
    case WM_MOVE: {
      RefreshPointer();
      // WM_MOVE packs signed 16-bit client coordinates. SetPosition uses the
      // outer window origin, which can exceed that range on a large desktop.
      RECT bounds{};
      if (!IsIconic(handle) && GetWindowRect(handle, &bounds)) {
        Emit(EventWindowMoved{ { static_cast<int>(bounds.left), static_cast<int>(bounds.top) } });
      }
      break;
    }
    case WM_DISPLAYCHANGE:
      CancelContacts();
      RefreshPointer();
      detail::EmitGlobal(EventMonitorsChanged{});
      break;
    case WM_DPICHANGED: {
      auto area = reinterpret_cast<RECT *>(lParam);
      if (!SetWindowPos(handle, nullptr, area->left, area->top, area->right - area->left,
                        area->bottom - area->top, SWP_NOACTIVATE | SWP_NOZORDER)) {
        throw std::runtime_error("Could not apply DPI-adjusted window bounds");
      }
      Emit(EventScaleChanged{ ContentScale() });
      return 0;
    }
    case WM_SIZING: {
      if (!aspect || fullscreen) {
        break;
      }
      RECT frame{};
      RECT client{};
      if (!GetWindowRect(handle, &frame) || !GetClientRect(handle, &client)) {
        break;
      }
      const auto dx = frame.right - frame.left - client.right;
      const auto dy = frame.bottom - frame.top - client.bottom;
      auto &proposed = *reinterpret_cast<RECT *>(lParam);
      const auto ratio = static_cast<double>(aspect->x) / aspect->y;
      const auto scale = ContentScale();
      const auto low = minSize.value_or(Size2u{ 1, 1 });
      const auto high = maxSize.value_or(Size2u{ 32767, 32767 });
      const auto minimum = std::max<double>(low.y, low.x / ratio) * scale;
      const auto maximum = std::min<double>(high.y, high.x / ratio) * scale;
      if (minimum > maximum) {
        break;
      }
      const bool vertical = wParam == WMSZ_TOP || wParam == WMSZ_BOTTOM;
      const double height = std::clamp(vertical ? double(proposed.bottom - proposed.top - dy)
                                                : (proposed.right - proposed.left - dx) / ratio,
                                       minimum, maximum);
      const auto width = std::lround(height * ratio) + dx;
      const auto outerHeight = std::lround(height) + dy;
      if (wParam == WMSZ_LEFT || wParam == WMSZ_TOPLEFT || wParam == WMSZ_BOTTOMLEFT) {
        proposed.left = proposed.right - width;
      } else {
        proposed.right = proposed.left + width;
      }
      if (wParam == WMSZ_TOP || wParam == WMSZ_TOPLEFT || wParam == WMSZ_TOPRIGHT) {
        proposed.top = proposed.bottom - outerHeight;
      } else {
        proposed.bottom = proposed.top + outerHeight;
      }
      return TRUE;
    }
    case WM_GETMINMAXINFO: {
      auto info = reinterpret_cast<MINMAXINFO *>(lParam);
      if (!fullscreen) {
        const auto trackSize = [&](Size2u size) -> POINT {
          const auto rect = Outer(size);
          if (!rect) {
            throw std::runtime_error("Cannot convert window limits to device pixels");
          }
          return { rect->right - rect->left, rect->bottom - rect->top };
        };
        if (minSize) {
          info->ptMinTrackSize = trackSize(*minSize);
        }
        if (maxSize) {
          info->ptMaxTrackSize = trackSize(*maxSize);
        }
      }
      return 0;
    }
    case WM_ACTIVATEAPP:
      if (!wParam) {
        LeaveExclusive();
        CancelInteraction();
      }
      // Each top-level HWND receives WM_ACTIVATEAPP. Clean up each peer
      // above but enqueue only one transition for the application.
      if (applicationActive != (wParam != 0)) {
        detail::EmitGlobal(EventActivation{ wParam != 0 });
        applicationActive = wParam != 0;
      }
      break;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
      highSurrogate = 0;
      // Retry an interrupted clip release when returning from another desktop.
      if (message == WM_SETFOCUS && pointerMode == PointerMode::Free) {
        DropPointer();
      }
      if (message == WM_KILLFOCUS) {
        LeaveExclusive();
        CancelInteraction();
        ClearComposition();
      }
      Emit(EventFocus{ message == WM_SETFOCUS });
      break;
    case WM_NCHITTEST: {
      const auto native = DefWindowProcW(handle, message, wParam, lParam);
      if (native != HTCLIENT || !hitTest || fullscreen || pointerMode != PointerMode::Free) {
        return native;
      }
      POINT point{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
      if (!ScreenToClient(handle, &point)) {
        return native;
      }
      const float scale = ContentScale();
      const auto zone = Classify({ point.x / scale, point.y / scale });
      if (zone == HitTest::Drag) {
        return HTCAPTION;
      }
      if (IsZoomed(handle)) {
        return native;
      }
      constexpr int regions[]{ HTCLIENT,      HTTOPLEFT, HTTOP,        HTTOPRIGHT, HTRIGHT,
                               HTBOTTOMRIGHT, HTBOTTOM,  HTBOTTOMLEFT, HTLEFT };
      return regions[std::to_underlying(zone)];
    }
    case WM_SETCURSOR:
      if (LOWORD(lParam) == HTCLIENT) {
        ::SetCursor(cursor);
        return TRUE;
      }
      break;
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP: {
      Emit(Transition(message, wParam, lParam));
      break;
    }
    case WM_IME_SETCONTEXT:
      if (!wParam) {
        ClearComposition();
      }
      break;
    case WM_IME_STARTCOMPOSITION:
      if (textCaret) {
        (void)SetTextInputRect(*textCaret);
      }
      [[fallthrough]];
    case WM_INPUTLANGCHANGE:
    case WM_IME_ENDCOMPOSITION:
      ClearComposition();
      break;
    case WM_IME_COMPOSITION:
      UpdateComposition(lParam);
      // Keep native candidate UI and let DefWindowProcW route the result
      // through WM_IME_CHAR to WM_CHAR. Only WM_CHAR emits committed text.
      break;
    case WM_CHAR: {
      wchar_t value = static_cast<wchar_t>(wParam);
      if (value >= 0xd800 && value <= 0xdbff) {
        highSurrogate = value;
      } else {
        std::wstring text;
        if (highSurrogate && value >= 0xdc00 && value <= 0xdfff) {
          text.push_back(highSurrogate);
        }
        highSurrogate = 0;
        text.push_back(value);
        Emit(EventText{ Utf8(text) });
      }
      return 0;
    }
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    case WM_POINTERLEAVE:
    case WM_POINTERCAPTURECHANGED:
      ObservePointer(message, GET_POINTERID_WPARAM(wParam));
      // Forward the whole stream to DefWindowProcW. Selectively consuming
      // pointer messages can disrupt native gestures and mouse promotion.
      break;
#ifdef WM_POINTERROUTEDAWAY
    case WM_POINTERROUTEDAWAY:
      CancelContacts();
      break;
#endif
    case WM_MOUSEMOVE: {
      if (pointerMode == PointerMode::Relative) {
        RelativeMotion();
        break;
      }
      const auto point = Point(lParam);
      const auto previous = LastPosition();
      if (pendingCenter && point == previous) {
        // A final recenter message may arrive after disabling relative input.
        // Keep the new baseline until a real sample updates InputState.
        break;
      }
      pendingCenter = false;
      Emit(EventMouseMoved{ point, point - previous });
      break;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP: {
      const auto button = message <= WM_LBUTTONUP                  ? MouseButton::Left
                          : message <= WM_RBUTTONUP                ? MouseButton::Right
                          : message <= WM_MBUTTONUP                ? MouseButton::Middle
                          : GET_XBUTTON_WPARAM(wParam) == XBUTTON1 ? MouseButton::Back
                                                                   : MouseButton::Forward;
      const bool down = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MBUTTONDOWN ||
                        message == WM_XBUTTONDOWN;
      // Keep receiving the matching release across borders. A host may
      // already have captured the mouse, even for this same HWND.
      if (down && !GetCapture()) {
        SetCapture(handle);
        ownsCapture = GetCapture() == handle;
      }
      pendingCenter = false;
      Emit(EventMouseButton{ button, down, Point(lParam) });
      constexpr auto buttons = MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2;
      if (!down && !(LOWORD(wParam) & buttons)) {
        EndDrag();
      }
      return message == WM_XBUTTONDOWN || message == WM_XBUTTONUP ? TRUE : 0;
    }
    case WM_CAPTURECHANGED: {
      ownsCapture = false;
      const auto position = LastPosition();
      if (lParam && reinterpret_cast<HWND>(lParam) != handle) {
        DropPointer();
      }
      for (auto button : { MouseButton::Left, MouseButton::Right, MouseButton::Middle, MouseButton::Back,
                           MouseButton::Forward }) {
        if (input.Pressed(button)) {
          pendingCenter = false;
          Emit(EventMouseButton{ button, false, position });
        }
      }
      break;
    }
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
      auto delta = GET_WHEEL_DELTA_WPARAM(wParam) / static_cast<float>(WHEEL_DELTA);
      Emit(EventScroll{ message == WM_MOUSEWHEEL ? Vector2f{ 0, delta } : Vector2f{ delta, 0 }, false });
      break;
    }
    case WM_DROPFILES: {
      auto drop = reinterpret_cast<HDROP>(wParam);
      std::unique_ptr<std::remove_pointer_t<HDROP>, decltype(&DragFinish)> owner(drop, DragFinish);
      EventFilesDropped files;
      const auto count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
      for (UINT index = 0; index < count; ++index) {
        const auto length = DragQueryFileW(drop, index, nullptr, 0);
        if (!length || length == UINT_MAX) {
          throw std::runtime_error("Invalid dropped-file path length");
        }
        std::wstring file(length + 1, L'\0');
        if (DragQueryFileW(drop, index, file.data(), length + 1)) {
          file.resize(length);
          files.paths.emplace_back(file);
        }
      }
      Emit(std::move(files));
      return 0;
    }
    }
    return DefWindowProcW(handle, message, wParam, lParam);
  }

private:
  void ClearComposition() {
    if (composing) {
      Emit(EventComposition{});
      composing = false;
    }
  }

  void UpdateComposition(LPARAM flags) {
    // An update with no GCS flags cancels the composition. Caret and
    // attribute changes alone leave the current pre-edit text intact.
    constexpr LPARAM changes = GCS_COMPSTR | GCS_COMPATTR | GCS_COMPCLAUSE | GCS_COMPREADSTR |
                               GCS_COMPREADATTR | GCS_COMPREADCLAUSE | GCS_CURSORPOS | GCS_DELTASTART |
                               GCS_RESULTSTR | GCS_RESULTCLAUSE | GCS_RESULTREADSTR | GCS_RESULTREADCLAUSE;
    if (!(flags & changes) || GetFocus() != handle) {
      ClearComposition();
      return;
    }
    // A partial commit can also supply the next pre-edit in the same message.
    if (flags & GCS_RESULTSTR) {
      ClearComposition();
    }
    if (flags & GCS_COMPSTR) {
      auto text = ReadComposition(handle);
      if (text.empty()) {
        ClearComposition();
      } else {
        Emit(EventComposition{ std::move(text) });
        composing = true;
      }
    }
  }

  void ObservePointer(UINT message, UINT32 pointer) {
    const auto emit = [this](const auto &event) { Emit(event); };
    // Capture notifications have no fresh position. Pointer data is valid
    // only until retrieval of the next message on this thread.
    POINTER_INFO info{};
    if (message == WM_POINTERCAPTURECHANGED || message == WM_POINTERLEAVE ||
        !GetPointerInfo(pointer, &info) || info.pointerId != pointer || info.hwndTarget != handle ||
        (info.pointerFlags & POINTER_FLAG_CANCELED) || !IsWindowVisible(handle) || IsIconic(handle)) {
      contacts.Cancel(pointer, emit);
      return;
    }

    const bool touching = (info.pointerFlags & POINTER_FLAG_INCONTACT) != 0;
    if (message == WM_POINTERDOWN && !touching) {
      contacts.Cancel(pointer, emit);
      return;
    }
    auto point = info.ptPixelLocation;
    if (info.pointerType == PT_TOUCH) {
      const Point2i pixel{ static_cast<int>(point.x), static_cast<int>(point.y) };
      if (message == WM_POINTERDOWN) {
        contacts.BeginTouch(pointer, pixel, TouchSurface(info), emit);
      } else if (touching || message == WM_POINTERUP) {
        contacts.UpdateTouch(pointer, pixel, message == WM_POINTERUP, emit);
      } else {
        contacts.Cancel(pointer, emit);
      }
    } else if (info.pointerType == PT_PEN) {
      POINTER_PEN_INFO pen{};
      if (!GetPointerPenInfo(pointer, &pen) || !ScreenToClient(handle, &point)) {
        contacts.Cancel(pointer, emit);
        return;
      }
      const auto sample = detail::Win32PenSample(
          { static_cast<int>(point.x), static_cast<int>(point.y) }, ContentScale(),
          touching && (pen.penMask & PEN_MASK_PRESSURE) ? pen.pressure : 0,
          pen.penMask & PEN_MASK_TILT_X ? pen.tiltX : 0, pen.penMask & PEN_MASK_TILT_Y ? pen.tiltY : 0);
      if (message == WM_POINTERUPDATE && !touching) {
        // Hover updates have no contact lifetime or pressure.
        contacts.Cancel(pointer, emit);
        Emit(sample);
      } else {
        const auto phase = message == WM_POINTERDOWN ? TouchPhase::Began
                           : message == WM_POINTERUP ? TouchPhase::Ended
                                                     : TouchPhase::Moved;
        contacts.Pen(pointer, phase, sample, emit);
      }
    }
  }

  void CancelContacts() {
    contacts.CancelAll([this](const auto &event) { Emit(event); });
  }

  void EndDrag() noexcept {
    if (ownsCapture && GetCapture() == handle) {
      ReleaseCapture();
    }
    ownsCapture = false;
  }

  void CancelInteraction() {
    DropPointer();
    EndDrag();
    CancelContacts();
  }

  bool ClientBounds(RECT &rect) const noexcept {
    POINT origin{};
    return GetClientRect(handle, &rect) && ClientToScreen(handle, &origin) &&
           OffsetRect(&rect, origin.x, origin.y);
  }

  bool CanLockPointer() const noexcept {
    const auto capture = GetCapture();
    return GetFocus() == handle && GetForegroundWindow() == handle && IsWindowVisible(handle) &&
           !IsIconic(handle) && (!capture || capture == handle);
  }

  // ClipCursor affects the entire desktop. Never release or replace a different
  // rectangle installed by a host while this peer was active.
  bool ReleasePointer() noexcept {
    // Stop recentering immediately. Keep the rectangle for a cleanup retry
    // if the input desktop temporarily denies access to the cursor.
    const auto previous = std::exchange(pointerMode, PointerMode::Free);
    if (IsRectEmpty(&clip)) {
      return true;
    }
    RECT current{};
    if (!GetClipCursor(&current)) {
      return false;
    }
    if (EqualRect(&current, &clip)) {
      if (!ClipCursor(nullptr)) {
        return false;
      }
      if (previous == PointerMode::Relative) {
        pendingCenter = true;
      }
    }
    clip = {};
    return true;
  }

  void DropPointer() {
    // Focus and capture cleanup must still run if the native release fails.
    if (!ReleasePointer() && !dispatchError) {
      dispatchError = std::make_exception_ptr(std::runtime_error("Could not release the Win32 cursor"));
    }
  }

  detail::Status SetPointerMode(PointerMode mode, bool enabled) {
    if (pointerMode == PointerMode::Free && !ReleasePointer()) {
      return detail::PlatformError("Could not complete the previous Win32 cursor release");
    }
    if (!enabled) {
      if (pointerMode == mode && !ReleasePointer()) {
        return detail::PlatformError("Could not release the Win32 cursor");
      }
      return {};
    }
    if (!CanLockPointer() || (pointerMode != PointerMode::Free && pointerMode != mode)) {
      return std::unexpected(
          Error{ ErrorCode::InvalidState, "Pointer mode requires focus and no competing mode" });
    }

    RECT current{}, client{}, bounds{};
    const auto desktop = VirtualDesktop();
    if (!GetClipCursor(&current) || !ClientBounds(client)) {
      return detail::PlatformError("Could not query Win32 cursor bounds");
    }
    const auto &expected = pointerMode == PointerMode::Free ? desktop : clip;
    if (!EqualRect(&current, &expected)) {
      pointerMode = PointerMode::Free;
      clip = {};
      return std::unexpected(Error{ ErrorCode::InvalidState, "Another application changed the cursor clip" });
    }

    // The virtual desktop can contain gaps. Center on the largest visible
    // monitor intersection, which is also safe for partially offscreen windows.
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!IntersectRect(&bounds, &client, &desktop) ||
        !GetMonitorInfoW(MonitorFromRect(&bounds, MONITOR_DEFAULTTONULL), &monitor)) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Window has no visible client area" });
    }
    POINT center{};
    if (mode == PointerMode::Relative) {
      RECT area{};
      if (!IntersectRect(&area, &bounds, &monitor.rcMonitor) || area.right - area.left < 3 ||
          area.bottom - area.top < 3) {
        return std::unexpected(
            Error{ ErrorCode::InvalidState, "Client area is too small for relative motion" });
      }
      center = { std::midpoint(area.left, area.right), std::midpoint(area.top, area.bottom) };
    }
    if (pointerMode == PointerMode::Relative && EqualRect(&clip, &bounds) && center.x == anchor.x &&
        center.y == anchor.y) {
      localAnchor = { center.x - client.left, center.y - client.top };
      return {};
    }
    if (!ClipCursor(&bounds)) {
      return detail::PlatformError("ClipCursor failed");
    }
    clip = bounds;
    if (mode == PointerMode::Relative) {
      pendingCenter = false;
      if (!SetCursorPos(center.x, center.y)) {
        pointerMode = PointerMode::Free;
        ReleasePointer();
        return detail::PlatformError("Could not center the Win32 cursor");
      }
      anchor = center;
      localAnchor = { center.x - client.left, center.y - client.top };
    }
    pointerMode = mode;
    return {};
  }

  void RefreshPointer() {
    if (pointerMode != PointerMode::Free && !SetPointerMode(pointerMode, true)) {
      DropPointer();
    }
  }

  void RelativeMotion() {
    // Raw Input registrations are process-wide. Use OS-scaled pointer motion
    // and sample the current position to discard stale and synthetic warp events.
    RECT current{};
    POINT position{};
    if (!CanLockPointer() || !GetClipCursor(&current) || !EqualRect(&current, &clip) ||
        !GetCursorPos(&position)) {
      DropPointer();
      return;
    }
    if (position.x == anchor.x && position.y == anchor.y) {
      return;
    }
    if (!SetCursorPos(anchor.x, anchor.y)) {
      DropPointer();
      throw std::runtime_error("Could not recenter the Win32 cursor");
    }
    const auto scale = ContentScale();
    Emit(EventMouseMoved{ { localAnchor.x / scale, localAnchor.y / scale },
                          { (position.x - anchor.x) / scale, (position.y - anchor.y) / scale } });
  }

  void SelectCursor(HCURSOR next) noexcept {
    cursor = next;
    // WM_SETCURSOR need not arrive until the next movement. Replace a selected
    // custom cursor before releasing it, even if the pointer has since left.
    POINT point{};
    RECT client{};
    if ((customCursor && GetCursor() == customCursor.get()) ||
        (GetCursorPos(&point) && WindowFromPoint(point) == handle && ScreenToClient(handle, &point) &&
         GetClientRect(handle, &client) && PtInRect(&client, point))) {
      ::SetCursor(next);
    }
  }

  bool RestorePlacement() const noexcept {
    auto restore = placement;
    if (!IsWindowVisible(handle)) {
      restore.showCmd = SW_HIDE;
    } else if (IsIconic(handle)) {
      restore.showCmd = SW_SHOWMINNOACTIVE;
    } else if (GetFocus() != handle && restore.showCmd == SW_SHOWNORMAL) {
      restore.showCmd = SW_SHOWNOACTIVATE;
    }
    return SetWindowPlacement(handle, &restore) != FALSE;
  }

  bool RestoreMode() noexcept {
    if (!IsExclusiveFullscreen() || changingMode) {
      return true;
    }
    changingMode = true;
    const auto result = ChangeDisplaySettingsExW(displayName.c_str(), &originalMode, nullptr, 0, nullptr);
    changingMode = false;
    if (result != DISP_CHANGE_SUCCESSFUL) {
      return false;
    }
    exclusiveOwner = nullptr;
    return true;
  }

  void LeaveExclusive() {
    if (IsExclusiveFullscreen() && !changingMode) {
      // Finish focus, capture and IME cleanup even if mode restoration fails.
      if (auto result = SetExclusiveFullscreen({}); !result && !dispatchError) {
        dispatchError = std::make_exception_ptr(std::runtime_error(result.error().Message()));
      }
    }
  }

  void Destroy() noexcept {
    ReleasePointer();
    RestoreMode();
    SetWindowLongPtrW(handle, GWLP_USERDATA, 0);
    EndDrag();
    if (customCursor && GetCursor() == customCursor.get()) {
      ::SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    }
    RemoveClipboardFormatListener(handle);
    DestroyWindow(handle);
  }

  std::optional<RECT> Outer(Size2u size) const {
    const auto dpi = GetDpiForWindow(handle);
    if (!dpi || dpi > INT_MAX) {
      return std::nullopt;
    }
    const auto width = MulDiv(static_cast<int>(size.x), static_cast<int>(dpi), 96);
    const auto height = MulDiv(static_cast<int>(size.y), static_cast<int>(dpi), 96);
    RECT result{ 0, 0, width, height };
    if (width <= 0 || height <= 0 ||
        !AdjustWindowRectExForDpi(&result, fullscreen ? WS_POPUP : style, GetMenu(handle) != nullptr, 0,
                                  dpi)) {
      return std::nullopt;
    }
    return result;
  }

  Point2f Point(LPARAM data) const {
    float scale = ContentScale();
    if (pointerMode == PointerMode::Relative) {
      return { localAnchor.x / scale, localAnchor.y / scale };
    }
    return { GET_X_LPARAM(data) / scale, GET_Y_LPARAM(data) / scale };
  }

  Point2f LastPosition() const {
    if (pointerMode == PointerMode::Relative) {
      return Point(0);
    }
    // The client may have moved or changed DPI since the last successful warp.
    auto center = anchor;
    if (pendingCenter && ScreenToClient(handle, &center)) {
      const auto scale = ContentScale();
      return { center.x / scale, center.y / scale };
    }
    return input.MousePosition();
  }

  HWND handle{};
  DWORD style{};
  bool layered{};
  detail::Win32Contacts contacts;
  PointerMode pointerMode{};
  RECT clip{};
  POINT anchor{}, localAnchor{};
  bool pendingCenter{};
  bool ownsCapture{};
  std::unique_ptr<std::remove_pointer_t<HICON>, decltype(&DestroyIcon)> icon{ nullptr, DestroyIcon };
  std::unique_ptr<std::remove_pointer_t<HCURSOR>, decltype(&DestroyCursor)> customCursor{ nullptr,
                                                                                          DestroyCursor };
  HCURSOR cursor = LoadCursorW(nullptr, IDC_ARROW);
  std::optional<Size2u> minSize, maxSize, aspect;
  WINDOWPLACEMENT placement{ sizeof(WINDOWPLACEMENT) };
  std::optional<Rectf> textCaret;
  wchar_t highSurrogate{};
  static constexpr WORD AcceleratorId = 0x7fff;
  CommandId accelerating{};
  bool composing{};
  bool fullscreen{};
  bool changingMode{};
  DEVMODEW originalMode{};
  std::wstring displayName;
};

LRESULT CALLBACK WindowProcedure(HWND handle, UINT message, WPARAM wParam, LPARAM lParam) noexcept {
  auto peer = reinterpret_cast<WinPeer *>(GetWindowLongPtrW(handle, GWLP_USERDATA));
  if (!peer) {
    return DefWindowProcW(handle, message, wParam, lParam);
  }

  try {
    return peer->Dispatch(message, wParam, lParam);
  } catch (...) {
    if (!dispatchError) {
      dispatchError = std::current_exception();
    }
    return 0;
  }
}

struct Clipboard {
  bool opened;
  ~Clipboard() {
    if (opened) {
      CloseClipboard();
    }
  }
};

BOOL CALLBACK CollectMonitor(HMONITOR handle, HDC, LPRECT, LPARAM data) noexcept try {
  MONITORINFOEXW info{};
  info.cbSize = sizeof(info);
  if (!GetMonitorInfoW(handle, &info)) {
    return FALSE;
  }
  DEVMODEW mode{};
  mode.dmSize = sizeof(mode);
  if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
    return FALSE;
  }
  const auto depth = mode.dmBitsPerPel;
  auto &rect = info.rcMonitor;
  auto &monitors = *reinterpret_cast<std::vector<Monitor> *>(data);
  monitors.push_back({ Utf8(info.szDevice),
                       { static_cast<int>(rect.left), static_cast<int>(rect.top),
                         static_cast<int>(rect.right - rect.left), static_cast<int>(rect.bottom - rect.top) },
                       rect.right > rect.left && mode.dmPelsWidth
                           ? static_cast<float>(mode.dmPelsWidth) / (rect.right - rect.left)
                           : 1.f,
                       mode.dmDisplayFrequency > 1 ? static_cast<double>(mode.dmDisplayFrequency) : 0.0,
                       static_cast<bool>(info.dwFlags & MONITORINFOF_PRIMARY),
                       {} });
  auto &choices = monitors.back().modes;
  for (DWORD index = 0; EnumDisplaySettingsW(info.szDevice, index, &mode); ++index) {
    if (mode.dmBitsPerPel != depth) {
      continue;
    }
    const DisplayMode choice{
      { static_cast<unsigned>(mode.dmPelsWidth), static_cast<unsigned>(mode.dmPelsHeight) },
      mode.dmDisplayFrequency > 1 ? static_cast<double>(mode.dmDisplayFrequency) : 0.0
    };
    if (choice.pixels.x && choice.pixels.y && std::ranges::find(choices, choice) == choices.end()) {
      choices.push_back(choice);
    }
  }
  return TRUE;
} catch (...) {
  // EnumDisplayMonitors reports failure to its caller when enumeration stops.
  return FALSE;
}
} // namespace

std::unique_ptr<detail::WindowPeer> detail::CreatePeer(const WindowConfig &config) {
  if (!HasWindows()) {
    applicationActive = false;
  }
  return std::make_unique<WinPeer>(config);
}

void detail::PrepareWake() {
  if (!WakeHandle()) {
    throw std::runtime_error("Could not create the Win32 wake event");
  }
}

void detail::SignalWake() noexcept {
  SetEvent(WakeHandle());
}

void detail::Pump(bool block, Clock::time_point deadline) {
  CheckDispatch();
#ifdef DUNE_WINDOW_GAMEPADS
  const int interval = SampleGamepads() ? 8 : 250;
#else
  constexpr int interval = -1;
#endif
  // A controller change may be the only input. WaitEvent will sample again
  // after this bounded wait. Always service native input even with a busy stick.
  const auto timeout = static_cast<DWORD>(WaitMilliseconds(deadline, interval));
  const HANDLE handle = WakeHandle();
  if (block && !Pending() &&
      MsgWaitForMultipleObjectsEx(1, &handle, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) {
    throw std::runtime_error("Win32 message wait failed");
  }
  MSG message{};
  for (int count = 0; count < 64; ++count) {
    if (!PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
      break;
    }
    if (message.message == WM_QUIT) {
      EmitGlobal(EventQuit{});
      return;
    }
    if ((message.message == WM_KEYDOWN || message.message == WM_SYSKEYDOWN) && message.hwnd &&
        message.wParam != VK_PROCESSKEY && message.wParam != VK_PACKET &&
        GetClassLongPtrW(message.hwnd, GCLP_WNDPROC) == reinterpret_cast<ULONG_PTR>(WindowProcedure)) {
      auto *peer = reinterpret_cast<WinPeer *>(GetWindowLongPtrW(message.hwnd, GWLP_USERDATA));
      if (peer &&
          DispatchShortcut(*peer, WinPeer::Transition(message.message, message.wParam, message.lParam),
                           WinPeer::Accelerate, &message)) {
        CheckDispatch();
        if (Pending()) {
          break;
        }
        continue;
      }
    }
    TranslateMessage(&message);
    DispatchMessageW(&message);
    CheckDispatch();
    if (Pending()) {
      break;
    }
  }
  CheckDispatch();
}

std::expected<std::vector<Monitor>, Error> Monitors() {
  std::vector<Monitor> result;
  if (!EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&result))) {
    return detail::PlatformError("Monitor enumeration failed");
  }
  return result;
}

std::expected<std::string, Error> ClipboardText() {
  Clipboard clipboard{ OpenClipboard(nullptr) != FALSE };
  if (!clipboard.opened) {
    return detail::PlatformError("Clipboard is busy");
  }
  auto handle = static_cast<HGLOBAL>(GetClipboardData(CF_UNICODETEXT));
  auto text = handle ? static_cast<const wchar_t *>(GlobalLock(handle)) : nullptr;
  if (!text) {
    return detail::PlatformError("No clipboard text");
  }
  struct Unlock {
    HGLOBAL handle;
    ~Unlock() {
      GlobalUnlock(handle);
    }
  } lock{ handle };

  const auto limit = GlobalSize(handle) / sizeof(wchar_t);
  const auto length = wcsnlen(text, limit);
  if (length == limit || length > INT_MAX) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid clipboard text length" });
  }
  return Utf8({ text, length });
}

detail::Status SetClipboardText(std::string_view text) {
  if (!detail::ValidText(text) || text.size() > INT_MAX) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected UTF-8 clipboard text" });
  }

  auto owner = GetActiveWindow();
  if (!owner) {
    return detail::PlatformError("Clipboard writes require an active window");
  }
  auto value = Wide(text);
  Clipboard clipboard{ OpenClipboard(owner) != FALSE };
  if (!clipboard.opened) {
    return detail::PlatformError("Clipboard is busy");
  }
  if (value.size() >= std::numeric_limits<std::size_t>::max() / sizeof(wchar_t)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Clipboard text exceeds addressable size" });
  }
  const auto bytes = (value.size() + 1) * sizeof(wchar_t);
  auto handle = GlobalAlloc(GMEM_MOVEABLE, bytes);
  auto target = handle ? GlobalLock(handle) : nullptr;
  if (!target) {
    GlobalFree(handle);
    return detail::PlatformError("Could not allocate clipboard text");
  }
  std::memcpy(target, value.c_str(), bytes);
  GlobalUnlock(handle);
  if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, handle)) {
    GlobalFree(handle);
    return detail::PlatformError("Clipboard write failed");
  }
  return {};
}
} // namespace dune

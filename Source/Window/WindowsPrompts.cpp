#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "Prompts.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <vector>
#include <windows.h>

// Common control and dialog declarations depend on windows.h.
#include <cderr.h>
#include <commctrl.h>
#include <commdlg.h>

namespace dune::detail {
namespace {
std::wstring Wide(std::string_view text) {
  // The shared entry points already verified the size and encoding.
  std::wstring result(text.size(), 0);
  if (!text.empty()) {
    result.resize(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                      static_cast<int>(text.size()), result.data(),
                                      static_cast<int>(result.size())));
  }
  return result;
}

std::expected<std::string, Error> Utf8(std::wstring_view text, int limit) {
  if (text.empty()) {
    return std::string{};
  }
  const int count = static_cast<int>(text.size());
  const int bytes =
      WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), count, nullptr, 0, nullptr, nullptr);
  if (!bytes) {
    return PlatformError("Cannot convert Windows dialog text");
  }
  if (bytes > limit) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Windows dialog text exceeds its size limit" });
  }
  std::string value(bytes, 0);
  if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), count, value.data(), bytes, nullptr,
                          nullptr) != bytes) {
    return PlatformError("Cannot convert Windows dialog text");
  }
  return value;
}

// A standard DLGTEMPLATE with no resources or static children. The dialog manager
// owns the modal loop, keyboard navigation and re-enabling the owner on exit.
struct alignas(DWORD) Template {
  DLGTEMPLATE header{
    WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT, 0, 0, 0, 0, 280, 0
  };
  WORD menu{};
  WORD windowClass{};
  wchar_t title{};
  WORD points{ 9 };
  wchar_t face[9]{ L"Segoe UI" };
};

constexpr int FirstButton = 100;

HWND Control(HWND parent, const wchar_t *type, const wchar_t *text, DWORD style, int id, int x, int y,
             int width, int height) {
  RECT rect{ x, y, x + width, y + height };
  if (!MapDialogRect(parent, &rect)) {
    return nullptr;
  }
  HWND child =
      CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style, rect.left, rect.top,
                      rect.right - rect.left, rect.bottom - rect.top, parent,
                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
  if (child) {
    SendMessageW(child, WM_SETFONT, SendMessageW(parent, WM_GETFONT, 0, 0), FALSE);
  }
  return child;
}

struct Prompt {
  std::wstring title;
  std::wstring message;
  const wchar_t *icon = IDI_INFORMATION;
  std::vector<std::wstring> labels;
  int defaultIndex{};
  std::wstring initial;
  bool password{};
  std::span<wchar_t> input;
  int length{};
  const ProgressCallback *poll{};
  std::optional<Error> failure;
  HWND edit{};
  HWND bar{};
  HWND busy{};
  int animation = -1;
  int columns = 3;
  int rowHeight = 22;

  explicit Prompt(const MessageOptions &options) : title(Wide(options.title)) {
    // The multiline Windows edit control expects CRLF.
    for (wchar_t ch : Wide(options.message)) {
      if (ch == L'\n' && (message.empty() || message.back() != L'\r')) {
        message += L'\r';
      }
      message += ch;
    }
  }

  int ButtonsTop() const {
    return poll || !input.empty() ? 94 : 70;
  }

  INT_PTR Run(NativeHandle owner) {
    Template layout;
    const int rows = (static_cast<int>(labels.size()) + columns - 1) / columns;
    layout.header.cy = static_cast<short>(ButtonsTop() + rows * rowHeight + 6);
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr), &layout.header,
                                   std::get<Win32Handle>(owner).window, Dispatch,
                                   reinterpret_cast<LPARAM>(this));
  }

  bool Initialize(HWND dialog) {
    HWND image = Control(dialog, L"STATIC", L"", SS_ICON, 10, 10, 10, 22, 22);
    if (!SetWindowTextW(dialog, title.c_str()) || !image ||
        !Control(dialog, L"EDIT", message.c_str(), ES_MULTILINE | ES_READONLY | WS_VSCROLL, 11, 38, 10, 232,
                 52)) {
      return false;
    }
    SendMessageW(image, STM_SETICON, reinterpret_cast<WPARAM>(LoadIconW(nullptr, icon)), 0);
    if (!input.empty()) {
      const DWORD style = WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL | (password ? ES_PASSWORD : 0);
      edit = Control(dialog, L"EDIT", initial.c_str(), style, 12, 10, 68, 260, 16);
      if (!edit) {
        return false;
      }
      // One excess unit distinguishes oversize paste from a valid maximum-length value.
      SendMessageW(edit, EM_SETLIMITTEXT, input.size() - 1, 0);
      SendMessageW(edit, EM_SETSEL, 0, -1);
    }
    if (poll) {
      bar = Control(dialog, PROGRESS_CLASSW, L"", 0, 13, 10, 68, 260, 14);
      busy = Control(dialog, PROGRESS_CLASSW, L"", PBS_MARQUEE, 14, 10, 68, 260, 14);
      if (!bar || !busy) {
        return false;
      }
      ShowWindow(bar, SW_HIDE);
      SendMessageW(bar, PBM_SETRANGE32, 0, 1000);
      if (!SendMessageW(busy, PBM_SETMARQUEE, TRUE, 0)) {
        // Hosts without a version 6 common-controls manifest lack marquee support.
        DestroyWindow(busy);
        busy = Control(dialog, L"STATIC", L"Working", SS_CENTER, 14, 10, 68, 260, 14);
        animation = 0;
      }
      if (!busy || !SetTimer(dialog, 1, 40, nullptr)) {
        return false;
      }
    }
    const int width = 264 / columns;
    const int count = static_cast<int>(labels.size());
    for (int i = 0; i < count; ++i) {
      const int x = 274 - width * std::min(columns - i % columns, count - i);
      const int y = ButtonsTop() + i / columns * rowHeight;
      const DWORD style = WS_TABSTOP | BS_MULTILINE | (i == defaultIndex ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
      if (!Control(dialog, L"BUTTON", labels[i].c_str(), style, FirstButton + i, x, y, width - 4,
                   rowHeight - 4)) {
        return false;
      }
    }
    SendMessageW(dialog, DM_SETDEFID, FirstButton + defaultIndex, 0);
    SetFocus(edit ? edit : GetDlgItem(dialog, FirstButton + defaultIndex));
    return true;
  }

  void Update(HWND dialog) {
    auto state = PollProgress(*poll);
    if (!state) {
      failure = std::move(state.error());
      EndDialog(dialog, -1);
    } else if (state->finished) {
      EndDialog(dialog, IDOK);
    } else {
      ShowWindow(busy, state->fraction ? SW_HIDE : SW_SHOWNA);
      ShowWindow(bar, state->fraction ? SW_SHOWNA : SW_HIDE);
      if (state->fraction) {
        SendMessageW(bar, PBM_SETPOS, static_cast<WPARAM>(*state->fraction * 1000), 0);
      } else if (animation >= 0) {
        animation = (animation + 1) % 24;
        if (animation % 6 == 0) {
          constexpr const wchar_t *frames[]{ L"Working", L"Working.", L"Working..", L"Working..." };
          SetWindowTextW(busy, frames[animation / 6]);
        }
      }
    }
  }

  static INT_PTR CALLBACK Dispatch(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
      SetWindowLongPtrW(dialog, DWLP_USER, lParam);
      if (!reinterpret_cast<Prompt *>(lParam)->Initialize(dialog)) {
        EndDialog(dialog, -1);
      }
      return FALSE; // Initialize set focus explicitly.
    }
    auto *self = reinterpret_cast<Prompt *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (!self) {
      return FALSE;
    }
    if (message == WM_TIMER && wParam == 1 && self->poll) {
      self->Update(dialog);
      return TRUE;
    }
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
      EndDialog(dialog, IDCANCEL);
      return TRUE;
    }
    if (message == WM_COMMAND && HIWORD(wParam) == BN_CLICKED) {
      const int id = LOWORD(wParam) == IDOK ? FirstButton + self->defaultIndex : LOWORD(wParam);
      if (id >= FirstButton && id < FirstButton + static_cast<int>(self->labels.size())) {
        if (self->edit && id == FirstButton) {
          SetLastError(ERROR_SUCCESS);
          self->length = GetWindowTextW(self->edit, self->input.data(), static_cast<int>(self->input.size()));
          if (!self->length && GetLastError() != ERROR_SUCCESS) {
            EndDialog(dialog, -1);
            return TRUE;
          }
        }
        EndDialog(dialog, id);
        return TRUE;
      }
    }
    return FALSE;
  }
};

// Both movable blocks belong to the caller, including after a partial failure.
struct PrintBlock {
  HGLOBAL handle;
  void *data;
  SIZE_T bytes;
  explicit PrintBlock(HGLOBAL block)
      : handle(block), data(block ? GlobalLock(block) : nullptr), bytes(block ? GlobalSize(block) : 0) {}
  PrintBlock(const PrintBlock &) = delete;
  PrintBlock &operator=(const PrintBlock &) = delete;
  ~PrintBlock() {
    if (data) {
      GlobalUnlock(handle);
    }
    if (handle) {
      GlobalFree(handle);
    }
  }
};
} // namespace

DialogSelection<std::size_t> NativeChoice(NativeHandle owner, const Choice &choice) {
  Prompt prompt{ choice.options };
  if (choice.kind == MessageKind::Warning) {
    prompt.icon = IDI_WARNING;
  } else if (choice.kind == MessageKind::Error) {
    prompt.icon = IDI_ERROR;
  } else if (choice.kind == MessageKind::Question) {
    prompt.icon = IDI_QUESTION;
  }
  prompt.defaultIndex = static_cast<int>(choice.defaultIndex);
  for (const auto &button : choice.buttons) {
    auto &label = prompt.labels.emplace_back();
    for (wchar_t ch : Wide(button.label)) {
      if (ch == L'&') {
        label += L'&'; // Literal ampersand, not a mnemonic.
      }
      label += ch;
    }
    if (button.label.size() > 12) {
      prompt.columns = 1;
      prompt.rowHeight = 34;
    }
  }
  const auto result = prompt.Run(owner);
  if (result == IDCANCEL) {
    return std::nullopt;
  }
  if (result < FirstButton) {
    return PlatformError("Windows choice dialog failed");
  }
  return static_cast<std::size_t>(result - FirstButton);
}

DialogSelection<std::string> NativeInput(NativeHandle owner, const MessageOptions &options,
                                         std::string_view initial, bool password) {
  Prompt prompt{ options };
  prompt.labels = { L"OK", L"Cancel" };
  prompt.initial = Wide(initial);
  prompt.password = password;
  std::array<wchar_t, MaxInputBytes + 2> buffer{};
  prompt.input = buffer;
  const auto result = prompt.Run(owner);
  if (result == IDCANCEL || result == FirstButton + 1) {
    return std::nullopt;
  }
  if (result != FirstButton) {
    return PlatformError("Windows input dialog failed");
  }
  auto text = Utf8({ buffer.data(), static_cast<std::size_t>(prompt.length) }, MaxInputBytes);
  SecureZeroMemory(buffer.data(), sizeof(buffer));
  return text;
}

DialogSelection<Color> NativeColor(NativeHandle owner, Color initial) {
  COLORREF custom[16]{};
  CHOOSECOLORW picker{};
  picker.lStructSize = sizeof(picker);
  picker.hwndOwner = std::get<Win32Handle>(owner).window;
  picker.rgbResult = RGB(initial.r, initial.g, initial.b);
  picker.lpCustColors = custom;
  picker.Flags = CC_FULLOPEN | CC_RGBINIT;
  if (!ChooseColorW(&picker)) {
    if (CommDlgExtendedError()) {
      return PlatformError("Windows color dialog failed");
    }
    return std::nullopt;
  }
  return Color{ GetRValue(picker.rgbResult), GetGValue(picker.rgbResult), GetBValue(picker.rgbResult),
                initial.a };
}

std::expected<bool, Error> NativeProgress(NativeHandle owner, const MessageOptions &options,
                                          const ProgressCallback &poll) {
  INITCOMMONCONTROLSEX controls{ sizeof(controls), ICC_PROGRESS_CLASS };
  if (!InitCommonControlsEx(&controls)) {
    return Unsupported("Windows progress controls");
  }
  Prompt prompt{ options };
  prompt.labels = { L"Cancel" };
  prompt.poll = &poll;
  const auto result = prompt.Run(owner);
  if (prompt.failure) {
    return std::unexpected(std::move(*prompt.failure));
  }
  if (result == IDCANCEL || result == FirstButton) {
    return false;
  }
  if (result != IDOK) {
    return PlatformError("Windows progress dialog failed");
  }
  return true;
}

DialogSelection<PrintSettings> NativePrint(NativeHandle owner) {
  PRINTDLGW dialog{};
  dialog.lStructSize = sizeof(dialog);
  dialog.hwndOwner = std::get<Win32Handle>(owner).window;
  dialog.nCopies = 1;
  // Selection only. Request neither a printer DC nor print-to-file.
  dialog.Flags = PD_HIDEPRINTTOFILE | PD_NOSELECTION | PD_NOPAGENUMS | PD_NOWARNING;
  const bool accepted = PrintDlgW(&dialog) != FALSE;
  const DWORD error = accepted ? 0 : CommDlgExtendedError();
  PrintBlock names{ dialog.hDevNames };
  PrintBlock mode{ dialog.hDevMode };
  if (!accepted) {
    if (!error) {
      return std::nullopt;
    }
    if (error == PDERR_NODEFAULTPRN || error == PDERR_NODEVICES || error == PDERR_LOADDRVFAILURE ||
        error == PDERR_PRINTERNOTFOUND) {
      return Unsupported("Windows printer selection");
    }
    return PlatformError("Windows print dialog failed");
  }
  if (!names.data || names.bytes < sizeof(DEVNAMES)) {
    return PlatformError("Missing printer name");
  }
  const auto offset = static_cast<const DEVNAMES *>(names.data)->wDeviceOffset;
  const auto units = names.bytes / sizeof(wchar_t);
  if (offset < sizeof(DEVNAMES) / sizeof(wchar_t) || offset >= units) {
    return PlatformError("Invalid printer name offset");
  }
  std::wstring_view printer{ static_cast<const wchar_t *>(names.data) + offset,
                             std::min<SIZE_T>(units - offset, 1025) };
  const auto length = printer.find(L'\0');
  if (!length || length == std::wstring_view::npos) {
    return PlatformError("Missing or excessive printer name");
  }
  auto name = Utf8(printer.substr(0, length), 1024);
  if (!name) {
    return std::unexpected(name.error());
  }
  bool landscape = false;
  if (mode.handle) {
    if (!mode.data || mode.bytes < sizeof(DEVMODEW)) {
      return PlatformError("Cannot read Windows printer settings");
    }
    const auto *settings = static_cast<const DEVMODEW *>(mode.data);
    landscape = (settings->dmFields & DM_ORIENTATION) && settings->dmOrientation == DMORIENT_LANDSCAPE;
  }
  return PrintSettings{ std::move(*name), dialog.nCopies, landscape };
}
} // namespace dune::detail

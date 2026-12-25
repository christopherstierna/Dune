#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Dialogs.hpp"

#include <windows.h>
// The shell interfaces use Win32 types.
#include <shobjidl.h>
#include <wrl/client.h>

namespace dune::detail {
namespace {
using Microsoft::WRL::ComPtr;

std::wstring Wide(const std::string &text) {
  // Common validation has checked the encoding and capped every input.
  std::wstring result(text.size(), 0);
  const int count =
      MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
                          result.data(), static_cast<int>(result.size()));
  result.resize(count);
  return result;
}

Status Append(Selection &selection, IShellItem &item) {
  PWSTR name{};
  if (FAILED(item.GetDisplayName(SIGDN_FILESYSPATH, &name)) || !name) {
    return PlatformError("Cannot obtain a local file dialog path");
  }
  std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> release(name, CoTaskMemFree);
  return selection.Add(name);
}
} // namespace

DialogResult NativeDialog(NativeHandle owner, Dialog kind, const FileDialogOptions &options) {
  const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  if (FAILED(initialized)) {
    return PlatformError("File dialogs require a Win32 STA thread");
  }
  struct Apartment {
    ~Apartment() {
      CoUninitialize();
    }
  } apartment;

  ComPtr<IFileDialog> dialog;
  const auto &classId = kind == Dialog::Save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog;
  const auto created = CoCreateInstance(classId, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
  if (created == REGDB_E_CLASSNOTREG) {
    return Unsupported("Common Item Dialog");
  }
  if (FAILED(created)) {
    return PlatformError("Cannot create the Common Item Dialog");
  }
  FILEOPENDIALOGOPTIONS flags{};
  if (FAILED(dialog->GetOptions(&flags))) {
    return PlatformError("Cannot read dialog options");
  }
  flags |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
  if (kind == Dialog::Save) {
    flags |= FOS_OVERWRITEPROMPT;
  } else if (kind == Dialog::Directory) {
    flags |= FOS_PICKFOLDERS;
  } else {
    flags |= FOS_FILEMUSTEXIST;
    if (kind == Dialog::Multiple) {
      flags |= FOS_ALLOWMULTISELECT;
    }
  }
  if (FAILED(dialog->SetOptions(flags)) ||
      (!options.title.empty() && FAILED(dialog->SetTitle(Wide(options.title).c_str()))) ||
      (!options.suggestedName.empty() && FAILED(dialog->SetFileName(Wide(options.suggestedName).c_str())))) {
    return PlatformError("Cannot configure the file dialog");
  }
  if (!options.initialDirectory.empty()) {
    ComPtr<IShellItem> folder;
    if (FAILED(
            SHCreateItemFromParsingName(options.initialDirectory.c_str(), nullptr, IID_PPV_ARGS(&folder))) ||
        FAILED(dialog->SetFolder(folder.Get()))) {
      return PlatformError("Cannot set the initial directory");
    }
  }
  std::vector<std::wstring> strings;
  std::vector<COMDLG_FILTERSPEC> filters;
  strings.reserve(options.filters.size() * 2);
  for (const auto &filter : options.filters) {
    auto &name = strings.emplace_back(Wide(filter.name));
    auto &pattern = strings.emplace_back();
    for (const auto &extension : filter.extensions) {
      if (!pattern.empty()) {
        pattern += L';';
      }
      pattern += L"*." + Wide(extension);
    }
    filters.push_back({ name.c_str(), pattern.c_str() });
  }
  if (!filters.empty() && FAILED(dialog->SetFileTypes(static_cast<UINT>(filters.size()), filters.data()))) {
    return PlatformError("Cannot configure file filters");
  }
  const HRESULT shown = dialog->Show(std::get<Win32Handle>(owner).window);
  if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
    return std::nullopt;
  }
  if (FAILED(shown)) {
    return PlatformError("Common Item Dialog failed");
  }
  Selection selection;
  if (kind == Dialog::Multiple) {
    ComPtr<IFileOpenDialog> open;
    ComPtr<IShellItemArray> items;
    DWORD count{};
    if (FAILED(dialog.As(&open)) || FAILED(open->GetResults(&items)) || FAILED(items->GetCount(&count))) {
      return PlatformError("Cannot obtain selected files");
    }
    if (count > MaxDroppedFiles) {
      return DialogLimit();
    }
    for (DWORD i = 0; i < count; ++i) {
      ComPtr<IShellItem> item;
      if (FAILED(items->GetItemAt(i, &item))) {
        return PlatformError("Cannot obtain a selected file");
      }
      if (auto added = Append(selection, *item.Get()); !added) {
        return std::unexpected(added.error());
      }
    }
  } else {
    ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(&item))) {
      return PlatformError("Cannot obtain selection");
    }
    if (auto added = Append(selection, *item.Get()); !added) {
      return std::unexpected(added.error());
    }
  }
  return std::move(selection.paths);
}
} // namespace dune::detail

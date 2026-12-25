#include "Dialogs.hpp"

#include <algorithm>

namespace dune {
namespace {
using detail::Dialog;

bool ValidOptions(Dialog kind, const FileDialogOptions &options) {
  const auto &directory = options.initialDirectory;
  const auto &name = options.suggestedName;
  if (options.title.size() > 1024 || !detail::ValidText(options.title) || options.filters.size() > 16 ||
      (kind == Dialog::Directory && !options.filters.empty()) || (!name.empty() && kind != Dialog::Save) ||
      name.size() > 255 || !detail::ValidText(name) || name == "." || name == ".." ||
      name.find_first_of("/\\:") != std::string::npos ||
      std::ranges::any_of(name, [](unsigned char ch) { return ch < 32; })) {
    return false;
  }
  if (!directory.empty()) {
    if (directory.native().size() > 32767 || !directory.is_absolute() ||
        directory.native().find(std::filesystem::path::value_type{}) !=
            std::filesystem::path::string_type::npos) {
      return false;
    }
#ifndef _WIN32
    if (!detail::ValidText(directory.native())) {
      return false;
    }
#endif
  }
  for (const auto &filter : options.filters) {
    if (filter.name.empty() || filter.name.size() > 256 || !detail::ValidText(filter.name) ||
        filter.extensions.empty() || filter.extensions.size() > 16) {
      return false;
    }
    for (const auto &suffix : filter.extensions) {
      if (suffix.empty() || suffix.size() > 32 ||
          suffix.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") !=
              std::string::npos) {
        return false;
      }
    }
  }
  return true;
}

detail::DialogResult Show(const Window &owner, Dialog kind, const FileDialogOptions &options) {
  if (!detail::IsWindowThread() || !owner.IsOpen()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "File dialogs require a live owner on the window thread" });
  }
  if (!ValidOptions(kind, options)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid file dialog options" });
  }
  auto result = detail::NativeDialog(owner.Handle(), kind, options);
  if (result && *result && ((*result)->empty() || (kind != Dialog::Multiple && (*result)->size() != 1))) {
    return detail::PlatformError("Unexpected number of selected paths");
  }
  return result;
}

FileDialogResult Single(const Window &owner, Dialog kind, const FileDialogOptions &options) {
  auto result = Show(owner, kind, options);
  if (!result) {
    return std::unexpected(result.error());
  }
  if (!*result) {
    return std::nullopt;
  }
  return std::move((*result)->front());
}
} // namespace

FileDialogResult OpenFileDialog(const Window &owner, const FileDialogOptions &options) {
  return Single(owner, Dialog::Open, options);
}
detail::DialogResult OpenFilesDialog(const Window &owner, const FileDialogOptions &options) {
  return Show(owner, Dialog::Multiple, options);
}
FileDialogResult SaveFileDialog(const Window &owner, const FileDialogOptions &options) {
  return Single(owner, Dialog::Save, options);
}
FileDialogResult SelectDirectoryDialog(const Window &owner, const FileDialogOptions &options) {
  return Single(owner, Dialog::Directory, options);
}
} // namespace dune

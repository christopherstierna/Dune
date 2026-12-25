#pragma once

#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <Dune/Core/Error.hpp>
#include <Dune/Window/Export.hpp>

namespace dune {
class Window;
/// @addtogroup Window
/// @{

/// Named group of file extensions. Filters guide selection and do not validate file contents.
struct FileFilter {
  std::string name;                    ///< Nonempty UTF-8 label up to 256 bytes.
  std::vector<std::string> extensions; ///< 1–16 extensions, each 1–32 ASCII letters or digits without a dot.
};

/// Options borrowed during a synchronous native dialog. All text excludes embedded NUL.
struct FileDialogOptions {
  std::string title;                      ///< Optional UTF-8 caption, at most 1024 bytes.
  std::filesystem::path initialDirectory; ///< Empty or absolute directory hint, up to 32767 native units.
  /// Save only. UTF-8 filename up to 255 bytes. Excludes "." and "..", separators, colons and C0 controls.
  std::string suggestedName;
  std::vector<FileFilter> filters; ///< At most 16 groups. Omit for directory selection.
};

/// Selection owns its local path. Cancellation is a successful empty optional.
/// Calls require a live owner on the main thread. Unsupported means the native service is unavailable.
using FileDialogResult = std::expected<std::optional<std::filesystem::path>, Error>;

/// Prompt for one existing file. Invalid options fail before native UI is shown.
[[nodiscard]] DUNE_WINDOW_API FileDialogResult OpenFileDialog(const Window &owner,
                                                              const FileDialogOptions &options = {});
/// Prompt for up to 1024 existing files, 4 MiB total native path storage.
/// Same owner, cancellation and error contract as OpenFileDialog.
[[nodiscard]] DUNE_WINDOW_API std::expected<std::optional<std::vector<std::filesystem::path>>, Error>
OpenFilesDialog(const Window &owner, const FileDialogOptions &options = {});
/// Select an output path with native overwrite confirmation. Does not write or reserve the file.
[[nodiscard]] DUNE_WINDOW_API FileDialogResult SaveFileDialog(const Window &owner,
                                                              const FileDialogOptions &options = {});
/// Prompt for one directory. Same owner and cancellation contract as OpenFileDialog.
[[nodiscard]] DUNE_WINDOW_API FileDialogResult SelectDirectoryDialog(const Window &owner,
                                                                     const FileDialogOptions &options = {});
/// @}
} // namespace dune

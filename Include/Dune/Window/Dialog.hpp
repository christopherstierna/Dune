#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Dune/Core/Color.hpp>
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

/// A selection owns its value. Cancellation or dismissal returns an empty optional.
/// All dialogs are synchronous. Keep the owner and options alive on the main thread through dismissal.
/// InvalidState indicates a wrong thread, dead owner or nested dialog. Unsupported means unavailable UI.
template <typename T> using DialogSelection = std::expected<std::optional<T>, Error>;

/// Prompt text is plain UTF-8 without embedded NUL. Invalid options fail before presentation.
struct MessageOptions {
  std::string title;   ///< Optional title up to 1024 bytes.
  std::string message; ///< Nonempty message up to 8192 bytes.
};

/// Display an informational prompt. Acknowledgment returns true.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<bool> InformationDialog(const Window &owner,
                                                                      const MessageOptions &options);
/// Display a warning. Acknowledgment returns true.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<bool> WarningDialog(const Window &owner,
                                                                  const MessageOptions &options);
/// Display an error. Acknowledgment returns true.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<bool> ErrorDialog(const Window &owner,
                                                                const MessageOptions &options);
/// Return true for Yes, false for No (the default), or an empty optional on dismissal.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<bool> YesNoDialog(const Window &owner,
                                                                const MessageOptions &options);

/// An explicit choice about unsaved edits. Cancellation has no value.
enum class SaveDecision {
  Save,   ///< Attempt a save and check its result before closing.
  Discard ///< Close without writing.
};

/// Offer Save (default), Discard and Cancel. Cancel and dismissal keep edits. Performs no I/O.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<SaveDecision>
SaveDiscardCancelDialog(const Window &owner, const MessageOptions &options);

/// One application-defined action, independent of the desktop's button order.
struct DialogButton {
  std::uint32_t id{}; ///< Unique within this dialog. Zero is valid.
  std::string label;  ///< Single-line UTF-8 label, 1–64 bytes without NUL.
};

/// Custom button IDs must be unique. Both configured actions must refer to existing buttons.
struct ButtonDialogOptions {
  MessageOptions prompt;                 ///< Title and message.
  std::vector<DialogButton> buttons;     ///< One to eight actions.
  std::uint32_t defaultId{};             ///< Action for Return.
  std::optional<std::uint32_t> cancelId; ///< Action for Escape or dismissal. Omit for an empty result.
};

/// Return the chosen action ID, including the configured cancel ID on dismissal.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<std::uint32_t>
CustomButtonDialog(const Window &owner, const ButtonDialogOptions &options);

/// Choose an sRGB color, preserving the initial alpha. Cancellation leaves the caller's color unchanged.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<Color> ColorDialog(const Window &owner, Color initial);
/// Edit a single line of UTF-8. Initial and accepted values allow 0–4096 bytes without CR, LF or NUL.
/// An accepted empty string is distinct from cancellation.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<std::string>
TextInputDialog(const Window &owner, const MessageOptions &options, std::string_view initial = {});
/// Start with an empty masked field. Same limits as TextInputDialog. Only acceptance returns a string.
/// The value is ordinary application memory. Keep it out of logs and diagnostics.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<std::string> PasswordInputDialog(const Window &owner,
                                                                               const MessageOptions &options);

/// Snapshot returned by the application's short, nonblocking progress callback.
struct ProgressState {
  std::optional<double> fraction; ///< Finite fraction in [0,1] or empty for indeterminate progress.
  bool finished{};                ///< End the dialog. Reaching 1 alone does not close it.
};

/// Polled periodically on the main thread during ProgressDialog. Do not pump events, change the owner,
/// start dialogs or throw. Synchronize any shared state with the worker.
using ProgressCallback = std::function<ProgressState()>;

/// Return true on completion, false on a cancellation request. The application stops its own work.
/// An empty callback or invalid fraction returns InvalidArgument. A thrown exception returns InvalidState.
[[nodiscard]] DUNE_WINDOW_API std::expected<bool, Error>
ProgressDialog(const Window &owner, const MessageOptions &options, const ProgressCallback &poll);

/// Plain UTF-8 application details without embedded NUL.
struct AboutOptions {
  std::string name;    ///< Application name, 1–256 bytes.
  std::string version; ///< Version label, 1–128 bytes.
  std::string credits; ///< Optional credits up to 8000 bytes.
};

/// Display caller-supplied application details. Acknowledgment returns true.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<bool> AboutDialog(const Window &owner,
                                                                const AboutOptions &options);

/// Selected printer and portable settings. Availability may change after selection.
struct PrintSettings {
  std::string printer;       ///< Printer name in UTF-8, 1–1024 bytes.
  std::uint32_t copies{ 1 }; ///< Requested copy count, 1–9999.
  bool landscape{};          ///< Landscape orientation if true, portrait otherwise.
};

/// Select a printer and settings without submitting a job. Only the fields of PrintSettings are returned.
[[nodiscard]] DUNE_WINDOW_API DialogSelection<PrintSettings> PrintDialog(const Window &owner);
/// @}
} // namespace dune

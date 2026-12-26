# Dialog · Dune Window

[API index](../README.md) · [Window guide](../../Modules/Window.md) · [Applications](../../../Examples/README.md)

Link `Dune::Window` and include [`<Dune/Window/Dialog.hpp>`](../../../Include/Dune/Window/Dialog.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## FileFilter

```cpp
struct FileFilter
```

Named group of file extensions. Filters guide selection and do not validate file contents.

| Member | Contract |
| --- | --- |
| `std::string name` | Nonempty UTF-8 label up to 256 bytes. |
| `std::vector<std::string> extensions` | 1–16 extensions, each 1–32 ASCII letters or digits without a dot. |

## FileDialogOptions

See the [file dialog guide](../../Modules/Window.md#choose-files-and-directories). A selection grants no guarantee about later access. Check the subsequent read or write independently.

```cpp
struct FileDialogOptions
```

Options borrowed during a synchronous native dialog. All text excludes embedded NUL.

| Member | Contract |
| --- | --- |
| `std::string title` | Optional UTF-8 caption, at most 1024 bytes. |
| `std::filesystem::path initialDirectory` | Empty or absolute directory hint, up to 32767 native units. |
| `std::string suggestedName` | Save only. UTF-8 filename up to 255 bytes. Excludes "." and "..", separators, colons and C0 controls. |
| `std::vector<FileFilter> filters` | At most 16 groups. Omit for directory selection. |

## FileDialogResult

```cpp
using FileDialogResult = std::expected<std::optional<std::filesystem::path>, Error>
```

Selection owns its local path. Cancellation is a successful empty optional. Calls require a live owner on the main thread. Unsupported means the native service is unavailable.

## OpenFileDialog

```cpp
FileDialogResult OpenFileDialog(const Window &owner, const FileDialogOptions &options = {})
```

Prompt for one existing file. Invalid options fail before native UI is shown.

## OpenFilesDialog

```cpp
std::expected<std::optional<std::vector<std::filesystem::path>>, Error> OpenFilesDialog(const Window &owner, const FileDialogOptions &options = {})
```

Prompt for up to 1024 existing files, 4 MiB total native path storage. Same owner, cancellation and error contract as OpenFileDialog.

## SaveFileDialog

```cpp
FileDialogResult SaveFileDialog(const Window &owner, const FileDialogOptions &options = {})
```

Select an output path with native overwrite confirmation. Does not write or reserve the file.

## SelectDirectoryDialog

```cpp
FileDialogResult SelectDirectoryDialog(const Window &owner, const FileDialogOptions &options = {})
```

Prompt for one directory. Same owner and cancellation contract as OpenFileDialog.

## DialogSelection

See [native dialogs](../../Modules/Window.md#native-dialogs) for owner, cancellation and error handling and [backend support](../../Backends/Window.md#native-dialogs) for required services.

```cpp
template <typename T> using DialogSelection = std::expected<std::optional<T>, Error>
```

A selection owns its value. Cancellation or dismissal returns an empty optional. All dialogs are synchronous. Keep the owner and options alive on the main thread through dismissal. InvalidState indicates a wrong thread, dead owner or nested dialog. Unsupported means unavailable UI.

## MessageOptions

```cpp
struct MessageOptions
```

Prompt text is plain UTF-8 without embedded NUL. Invalid options fail before presentation.

| Member | Contract |
| --- | --- |
| `std::string title` | Optional title up to 1024 bytes. |
| `std::string message` | Nonempty message up to 8192 bytes. |

## InformationDialog

```cpp
DialogSelection<bool> InformationDialog(const Window &owner, const MessageOptions &options)
```

Display an informational prompt. Acknowledgment returns true.

## WarningDialog

```cpp
DialogSelection<bool> WarningDialog(const Window &owner, const MessageOptions &options)
```

Display a warning. Acknowledgment returns true.

## ErrorDialog

```cpp
DialogSelection<bool> ErrorDialog(const Window &owner, const MessageOptions &options)
```

Display an error. Acknowledgment returns true.

## YesNoDialog

```cpp
DialogSelection<bool> YesNoDialog(const Window &owner, const MessageOptions &options)
```

Return true for Yes, false for No (the default), or an empty optional on dismissal.

## SaveDecision

```cpp
enum class SaveDecision
```

An explicit choice about unsaved edits. Cancellation has no value.

| Enumerator | Contract |
| --- | --- |
| `Save` | Attempt a save and check its result before closing. |
| `Discard` | Close without writing. |

## SaveDiscardCancelDialog

See [closing an edited document](../../Modules/Window.md#closing-an-edited-document) and the [tested close handler](../../../Examples/Renderer/Document.hpp).

```cpp
DialogSelection<SaveDecision> SaveDiscardCancelDialog(const Window &owner, const MessageOptions &options)
```

Offer Save (default), Discard and Cancel. Cancel and dismissal keep edits. Performs no I/O.

## DialogButton

```cpp
struct DialogButton
```

One application-defined action, independent of the desktop's button order.

| Member | Contract |
| --- | --- |
| `std::uint32_t id{}` | Unique within this dialog. Zero is valid. |
| `std::string label` | Single-line UTF-8 label, 1–64 bytes without NUL. |

## ButtonDialogOptions

```cpp
struct ButtonDialogOptions
```

Custom button IDs must be unique. Both configured actions must refer to existing buttons.

| Member | Contract |
| --- | --- |
| `MessageOptions prompt` | Title and message. |
| `std::vector<DialogButton> buttons` | One to eight actions. |
| `std::uint32_t defaultId{}` | Action for Return. |
| `std::optional<std::uint32_t> cancelId` | Action for Escape or dismissal. Omit for an empty result. |

## CustomButtonDialog

```cpp
DialogSelection<std::uint32_t> CustomButtonDialog(const Window &owner, const ButtonDialogOptions &options)
```

Return the chosen action ID, including the configured cancel ID on dismissal.

## ColorDialog

```cpp
DialogSelection<Color> ColorDialog(const Window &owner, Color initial)
```

Choose an sRGB color, preserving the initial alpha. Cancellation leaves the caller's color unchanged.

## TextInputDialog

```cpp
DialogSelection<std::string> TextInputDialog(const Window &owner, const MessageOptions &options, std::string_view initial = {})
```

Edit a single line of UTF-8. Initial and accepted values allow 0–4096 bytes without CR, LF or NUL. An accepted empty string is distinct from cancellation.

## PasswordInputDialog

```cpp
DialogSelection<std::string> PasswordInputDialog(const Window &owner, const MessageOptions &options)
```

Start with an empty masked field. Same limits as TextInputDialog. Only acceptance returns a string. The value is ordinary application memory. Keep it out of logs and diagnostics.

## ProgressState

```cpp
struct ProgressState
```

Snapshot returned by the application's short, nonblocking progress callback.

| Member | Contract |
| --- | --- |
| `std::optional<double> fraction` | Finite fraction in [0,1] or empty for indeterminate progress. |
| `bool finished{}` | End the dialog. Reaching 1 alone does not close it. |

## ProgressCallback

```cpp
using ProgressCallback = std::function<ProgressState()>
```

Polled periodically on the main thread during ProgressDialog. Do not pump events, change the owner, start dialogs or throw. Synchronize any shared state with the worker.

## ProgressDialog

```cpp
std::expected<bool, Error> ProgressDialog(const Window &owner, const MessageOptions &options, const ProgressCallback &poll)
```

Return true on completion, false on a cancellation request. The application stops its own work. An empty callback or invalid fraction returns InvalidArgument. A thrown exception returns InvalidState.

## AboutOptions

```cpp
struct AboutOptions
```

Plain UTF-8 application details without embedded NUL.

| Member | Contract |
| --- | --- |
| `std::string name` | Application name, 1–256 bytes. |
| `std::string version` | Version label, 1–128 bytes. |
| `std::string credits` | Optional credits up to 8000 bytes. |

## AboutDialog

```cpp
DialogSelection<bool> AboutDialog(const Window &owner, const AboutOptions &options)
```

Display caller-supplied application details. Acknowledgment returns true.

## PrintSettings

```cpp
struct PrintSettings
```

Selected printer and portable settings. Availability may change after selection.

| Member | Contract |
| --- | --- |
| `std::string printer` | Printer name in UTF-8, 1–1024 bytes. |
| `std::uint32_t copies{ 1 }` | Requested copy count, 1–9999. |
| `bool landscape{}` | Landscape orientation if true, portrait otherwise. |

## PrintDialog

```cpp
DialogSelection<PrintSettings> PrintDialog(const Window &owner)
```

Select a printer and settings without submitting a job. Only the fields of PrintSettings are returned.

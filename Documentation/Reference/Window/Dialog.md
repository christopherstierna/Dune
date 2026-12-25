# Dialog · Dune Window

[API index](../README.md) · [Window guide](../../Modules/Window.md) · [Window/FileBrowser example](../../../Examples/Window/FileBrowser.cpp)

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

See the [file browser](../../../Examples/Window/FileBrowser.cpp). A selection grants no guarantee about later access. Check the subsequent read or write independently.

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

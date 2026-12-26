# Clipboard · Dune Window

[API index](../README.md) · [Clipboard guide](../../Modules/Clipboard.md) · [Window/Clipboard example](../../../Examples/Window/Clipboard.cpp)

Link `Dune::Window` and include [`<Dune/Window/Clipboard.hpp>`](../../../Include/Dune/Window/Clipboard.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## ClipboardKind

```cpp
enum class ClipboardKind
```

A single clipboard representation. File paths and markup are untrusted data.

| Enumerator | Contract |
| --- | --- |
| `Text` | UTF-8 string, also available via ClipboardText() and SetClipboardText(). |
| `Image` | ClipboardImage, independent of Renderer. |
| `Files` | Vector of absolute filesystem paths. |
| `Html` | UTF-8 HTML fragment, without embedded NUL. |
| `Rtf` | Rich Text Format bytes in a string, without embedded NUL. |
| `Custom` | Arbitrary bytes in a string, including embedded NUL. |

## ClipboardFormat

```cpp
struct ClipboardFormat
```

One offered type. A custom name is a lowercase ASCII identifier, 1–64 bytes, starting with a letter, followed by letters, digits or hyphens.

| Member | Contract |
| --- | --- |
| `ClipboardKind kind{}` | Determines the ClipboardData alternative. |
| `std::string name{}` | Required for Custom, empty for built-in formats. |
| `bool operator==(const ClipboardFormat &) const = default` | Compare the representation kind and exact custom name. |

## ClipboardImage

```cpp
struct ClipboardImage
```

Row-major, top-down straight sRGB pixels. Each axis is 1–8192, at most 1,000,000 pixels total.

| Member | Contract |
| --- | --- |
| `Size2u size` | Width and height in pixels. |
| `std::vector<Color> pixels` | Exactly width times height entries. |

## ClipboardData

```cpp
using ClipboardData = std::variant<std::string, ClipboardImage, std::vector<std::filesystem::path>>
```

Strings hold text, HTML, RTF or custom bytes as specified by ClipboardKind. File lists contain 1–1024 absolute paths of at most 4096 native units each.

## ClipboardFormats

```cpp
std::expected<std::vector<ClipboardFormat>, Error> ClipboardFormats()
```

Snapshot of recognized formats. Call on the window thread with a live window. Availability may change before a read. Wayland also requires keyboard focus.

## ReadClipboard

```cpp
std::expected<ClipboardData, Error> ReadClipboard(const ClipboardFormat &format)
```

Read one representation on the window thread with a live window. Linux can pump events during transfers. Extended transfers are bounded to 4 MiB including native framing.

## WriteClipboard

```cpp
std::expected<void, Error> WriteClipboard(const ClipboardFormat &format, const ClipboardData &data)
```

Replace the clipboard with one representation. Same thread and size limits as ReadClipboard. Keep a window open and pump events on Linux. On Wayland write from a focused input event. A mismatched data alternative or invalid format returns InvalidArgument.

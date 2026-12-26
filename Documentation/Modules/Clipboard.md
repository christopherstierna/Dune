# Exchange clipboard data

Link `Dune::Window` and include `<Dune/Window.hpp>`. Use the main thread with a live window. The [clipboard example](../../Examples/Window/Clipboard.cpp) works with every optional module off. Launch it in a desktop session.

```sh
cmake --preset core
cmake --build --preset core --target DuneWindowClipboard
Build/Presets/core/Examples/DuneWindowClipboard
```

Press V to list recognized formats and read image dimensions. C replaces the system clipboard with a two-by-two RGBA sample. Leave the example running to serve other clients on Linux. Try V after copying a small image from another application. Use [ClipboardText and SetClipboardText](Window.md#clipboard-and-file-drops) for ordinary UTF-8 text.

[GUI text fields](GUI.md#editing-text) use these text operations for primary+C, X and V. For deterministic replay, supply a private string in `GUIInput::clipboard`. Password fields suppress copying and cutting.

## Paste on request

Call [ClipboardFormats](../Reference/Window/Clipboard.md) to decide which actions to offer. Access the data when the user requests it. A format can disappear between discovery and the read. An empty list means no recognized formats were offered. A failed operation carries a `dune::Error`.

```cpp
#include <Dune/Window.hpp>
#include <iostream>

void PasteImage() {
  auto pasted = dune::ReadClipboard({ dune::ClipboardKind::Image });
  if (!pasted) {
    std::cerr << pasted.error().Message() << '\n';
    return;
  }
  const auto &image = std::get<dune::ClipboardImage>(*pasted);
  std::cout << image.size.x << " by " << image.size.y << " pixels\n";
}
```

`EventClipboardChanged` has window ID zero. It hints that cached formats may be stale. Changes can be combined or repeated. Refresh formats even without an event when opening a Paste menu.

## Copy one representation

[WriteClipboard](../Reference/Window/Clipboard.md) takes a `ClipboardFormat` and a matching `ClipboardData`. A successful write replaces previous content. The native service can fail after clearing it. The application keeps ownership of its input. Read results own their data.

| ClipboardKind | C++ value | Limits |
| --- | --- | --- |
| Text | `std::string` | UTF-8, no embedded NUL. The existing text-only API retains its platform limits. |
| Image | `dune::ClipboardImage` | Width and height from 1 to 8192, at most 1,000,000 pixels. Supply exactly width × height [Color](../Reference/Core/Color.md) values, top row first, straight sRGB with alpha. |
| Files | `std::vector<std::filesystem::path>` | 1–1024 absolute paths of up to 4096 native units each. On macOS and Linux supply local UTF-8 paths without control characters or a double leading slash. |
| Html | `std::string` | UTF-8 fragment without embedded NUL. Windows adds the CF_HTML header and extracts the fragment on read. |
| Rtf | `std::string` | Rich Text Format bytes without embedded NUL. |
| Custom | `std::string` | Arbitrary bytes, including NUL. Both parties must agree on the name and encoding. |

Use an empty name for built-in formats. For custom types use 1–64 lowercase ASCII letters, digits or hyphens, beginning with a letter. Here a four-byte value contains two zero bytes.

```cpp
#include <Dune/Window.hpp>

std::expected<void, dune::Error> CopySelection() {
  return dune::WriteClipboard({ dune::ClipboardKind::Custom, "selection-v1" },
                              std::string("A\0B\0", 4));
}
```

Allow room for native framing in the 4 MiB transfer limit. File URLs can grow when characters require escaping. Treat pasted paths, markup and bytes as untrusted. Dune checks representation boundaries and encoding. Applications decide which files to open and how to interpret markup.

## Backend details

| Desktop | Representations and notifications |
| --- | --- |
| macOS | The general pasteboard supplies file URLs, HTML and RTF. Images offer BMP and PNG. PNG and TIFF reads use the first image, with sRGB conversion and possible rounding of translucent colors. The pump samples the pasteboard change count. |
| Windows | The active window owns writes. DIBV5 images, Unicode file drops, HTML Format and Rich Text Format use the system clipboard. Reads also accept supported DIB data. Clipboard listeners receive update messages. |
| X11 | TARGETS discovery and delayed selection transfers include `image/bmp`, `text/uri-list`, `text/html` and `text/rtf`. Changes cover local publication and loss of ownership. Changes between two external owners can go unnoticed. |
| Wayland | The data device uses the same MIME types. A new selection can trigger an event on focus gain. Reads and discovery require keyboard focus. Publish from a focused key or button interaction. |

The bitmap reader accepts uncompressed 24- or 32-bit RGB and standard 32-bit BGRA masks in V4/V5 headers. A missing alpha mask means opaque pixels. A PNG-only Linux offer has no supported image format. Named data uses `org.dune.clipboard.<name>` on macOS and Windows and `application/x-dune-<name>` on Linux. Windows stores a four-byte little-endian length before custom data to exclude allocation padding.

On Linux, reads can wait up to one second for a responsive peer. Wayland dispatch can queue other events during a read. Keep pumping until consumers have received the data. Selection ownership can end at shutdown. See [Linux clipboard and drop details](../Backends/Window.md#linux-clipboard-and-drops).

[Headless tests](../../Tests/Clipboard.cpp) exercise bounds, malformed bitmaps, HTML offsets and URI lists. The [AppKit test](../../Tests/MacClipboard.mm) uses a unique private pasteboard. Check delayed transfers, clipboard manager persistence and exchange with independent applications on each target desktop.

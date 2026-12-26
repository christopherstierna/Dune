#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <variant>
#include <vector>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Error.hpp>
#include <Dune/Core/Geometry.hpp>
#include <Dune/Window/Export.hpp>

namespace dune {
/// @addtogroup Window
/// @{

/// A single clipboard representation. File paths and markup are untrusted data.
enum class ClipboardKind {
  Text,  ///< UTF-8 string, also available via ClipboardText() and SetClipboardText().
  Image, ///< ClipboardImage, independent of Renderer.
  Files, ///< Vector of absolute filesystem paths.
  Html,  ///< UTF-8 HTML fragment, without embedded NUL.
  Rtf,   ///< Rich Text Format bytes in a string, without embedded NUL.
  Custom ///< Arbitrary bytes in a string, including embedded NUL.
};

/// One offered type. A custom name is a lowercase ASCII identifier, 1–64 bytes,
/// starting with a letter, followed by letters, digits or hyphens.
struct ClipboardFormat {
  ClipboardKind kind{}; ///< Determines the ClipboardData alternative.
  std::string name{};   ///< Required for Custom, empty for built-in formats.
  /// Compare the representation kind and exact custom name.
  bool operator==(const ClipboardFormat &) const = default;
};

/// Row-major, top-down straight sRGB pixels. Each axis is 1–8192, at most 1,000,000 pixels total.
struct ClipboardImage {
  Size2u size;               ///< Width and height in pixels.
  std::vector<Color> pixels; ///< Exactly width times height entries.
};

/// Strings hold text, HTML, RTF or custom bytes as specified by ClipboardKind.
/// File lists contain 1–1024 absolute paths of at most 4096 native units each.
using ClipboardData = std::variant<std::string, ClipboardImage, std::vector<std::filesystem::path>>;

/// Snapshot of recognized formats. Call on the window thread with a live window.
/// Availability may change before a read. Wayland also requires keyboard focus.
[[nodiscard]] DUNE_WINDOW_API std::expected<std::vector<ClipboardFormat>, Error> ClipboardFormats();
/// Read one representation on the window thread with a live window. Linux can pump
/// events during transfers. Extended transfers are bounded to 4 MiB including native framing.
[[nodiscard]] DUNE_WINDOW_API std::expected<ClipboardData, Error>
ReadClipboard(const ClipboardFormat &format);
/// Replace the clipboard with one representation. Same thread and size limits as ReadClipboard.
/// Keep a window open and pump events on Linux. On Wayland write from a focused input event.
/// A mismatched data alternative or invalid format returns InvalidArgument.
[[nodiscard]] DUNE_WINDOW_API std::expected<void, Error> WriteClipboard(const ClipboardFormat &format,
                                                                        const ClipboardData &data);
/// @}
} // namespace dune

#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <Dune/Core/Error.hpp>
#include <Dune/Core/Export.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// How to publish a synchronous file write.
enum class WriteMode {
  Direct, ///< Truncate or create. An I/O error can leave a partial file.
  Atomic  ///< Close a new sibling before replacing the destination in one rename. No direct-write fallback.
};

/// Read a file into owned bytes, checking maxBytes before allocation and during input.
/// Empty or NUL-containing paths return InvalidArgument. Read failures return Io and excess data returns
/// LimitExceeded. All file operations are synchronous. Synchronize concurrent changes to the same path.
[[nodiscard]] DUNE_CORE_API std::expected<std::vector<std::byte>, Error>
ReadBytes(const std::filesystem::path &path, std::size_t maxBytes = 64 * 1024 * 1024);

/// Read UTF-8 bytes without newline or BOM conversion. Same limits and path rules as ReadBytes.
/// Embedded U+0000 is valid. Malformed input returns InvalidData.
[[nodiscard]] DUNE_CORE_API std::expected<std::string, Error>
ReadText(const std::filesystem::path &path, std::size_t maxBytes = 64 * 1024 * 1024);

/// Write the borrowed bytes as-is without creating parent directories. Same path rules as ReadBytes.
/// Atomic mode replaces a directory entry, including a symlink, without guaranteeing power-loss durability.
/// A failed replacement returns Io and leaves the previous file intact. Unknown modes return InvalidArgument.
[[nodiscard]] DUNE_CORE_API std::expected<void, Error> WriteBytes(const std::filesystem::path &path,
                                                                  std::span<const std::byte> bytes,
                                                                  WriteMode mode = WriteMode::Direct);

/// Validate borrowed UTF-8 before opening the file. InvalidData leaves it untouched.
/// No newline or BOM conversion. Otherwise follows WriteBytes.
[[nodiscard]] DUNE_CORE_API std::expected<void, Error>
WriteText(const std::filesystem::path &path, std::string_view text, WriteMode mode = WriteMode::Direct);
/// @}
} // namespace dune

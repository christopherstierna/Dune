#pragma once

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

#include <Dune/Core/Error.hpp>
#include <Dune/Core/Export.hpp>

namespace dune {
/// @addtogroup Core
/// @{

/// Per-application storage classes. Pass a single portable identifier to ApplicationDirectory.
enum class ApplicationFolder {
  Configuration, ///< User preferences and other settings.
  Data,          ///< Persistent application data.
  Cache,         ///< Regenerable content.
  State          ///< Local history, logs and other persistent session state.
};

/// Application-independent user and process locations.
enum class SystemLocation {
  Temporary,  ///< Temporary directory selected by the system.
  Home,       ///< Current user's home.
  Documents,  ///< User documents, honoring redirection where supported.
  Downloads,  ///< User downloads, honoring redirection where supported.
  Executable, ///< Full path to the running executable file.
  Resources   ///< Bundle resources on macOS, otherwise the executable's directory.
};

/// Return an absolute path without creating directories. The leaf need not exist.
/// identifier must be a nonempty UTF-8 path component of at most 255 bytes without control characters,
/// Windows reserved names or punctuation, trailing spaces or dots. Invalid arguments return InvalidArgument.
/// An unresolved location returns Platform and an inaccessible path or non-directory returns Io.
[[nodiscard]] DUNE_CORE_API std::expected<std::filesystem::path, Error>
ApplicationDirectory(ApplicationFolder folder, std::string_view identifier);

/// Resolve a location without creating it. User folders may be absent. Unknown locations return
/// InvalidArgument. Missing system information returns Platform. Inaccessible paths return Io.
/// Synchronize environment changes with all path lookups. Each result owns its native path.
[[nodiscard]] DUNE_CORE_API std::expected<std::filesystem::path, Error> SystemPath(SystemLocation location);

/// Owned host snapshot. Missing strings are empty and an unknown processor count is zero.
struct SystemInfo {
  std::string osName;           ///< OS family, e.g. macOS.
  std::string osVersion;        ///< OS release, or kernel release on Linux.
  std::string architecture;     ///< Native machine architecture reported by the OS.
  unsigned logicalProcessors{}; ///< Hardware concurrency hint for this process.
};

/// Query the running host on any thread without initializing a window, graphics or audio device.
[[nodiscard]] DUNE_CORE_API SystemInfo GetSystemInfo();
/// @}
} // namespace dune

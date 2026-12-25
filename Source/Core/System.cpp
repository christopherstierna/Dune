#include "Utf8.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <memory>
// clang-format off
#include <windows.h>
#include <shlobj.h>
// clang-format on
#else
#include <sys/utsname.h>
#include <unistd.h>
#ifdef __APPLE__
#include "MacSystem.hpp"
#else
#include <pwd.h>
#endif
#endif

#include <Dune/Core/File.hpp>
#include <Dune/Core/System.hpp>

namespace dune {
namespace {
using Path = std::filesystem::path;
using Result = std::expected<Path, Error>;

bool ValidIdentifier(std::string_view id) {
  if (id.empty() || id.size() > 255 || !detail::ValidUtf8(id, false) || id.back() == '.' ||
      id.back() == ' ' || id.find_first_of("<>:\"/\\|?*") != id.npos ||
      std::ranges::any_of(id, [](unsigned char ch) { return ch < 32 || ch == 127; })) {
    return false;
  }
  std::string stem{ id.substr(0, id.find('.')) };
  while (!stem.empty() && stem.back() == ' ') {
    stem.pop_back();
  }
  for (auto &ch : stem) {
    if (ch >= 'a' && ch <= 'z') {
      ch -= 'a' - 'A';
    }
  }
  if (stem == "CON" || stem == "NUL" || stem == "AUX" || stem == "PRN") {
    return false;
  }
  return !((stem.starts_with("COM") || stem.starts_with("LPT")) &&
           ((stem.size() == 4 && stem.back() >= '1' && stem.back() <= '9') || stem.substr(3) == "¹" ||
            stem.substr(3) == "²" || stem.substr(3) == "³"));
}

Result Unavailable() {
  return std::unexpected(Error{ ErrorCode::Platform, "Could not resolve system location" });
}

// A first launch commonly precedes creation of any application folder. Verify the
// nearest existing directory so an inaccessible prefix cannot look like success.
Result Directory(Path path, bool mayBeMissing = true) {
  if (!path.is_absolute()) {
    return Unavailable();
  }
  std::error_code error;
  auto current = path;
  for (;;) {
    const auto status = std::filesystem::status(current, error);
    if (std::filesystem::is_directory(status)) {
#ifndef _WIN32
      if (access(current.c_str(), X_OK) != 0) {
        break;
      }
#endif
      return path;
    }
    if (!mayBeMissing || status.type() != std::filesystem::file_type::not_found ||
        current == current.root_path()) {
      break;
    }
    current = current.parent_path();
  }
  return std::unexpected(Error{ ErrorCode::Io, "System location is inaccessible or not a directory" });
}

#ifdef _WIN32
Path KnownFolder(REFKNOWNFOLDERID id) {
  PWSTR name = nullptr;
  const auto status = SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &name);
  const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> storage{ name, CoTaskMemFree };
  return SUCCEEDED(status) && name ? Path{ name } : Path{};
}

Path Executable() {
  std::array<wchar_t, 32768> buffer;
  const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
  return length && length < buffer.size() ? Path{ buffer.data(), buffer.data() + length } : Path{};
}

Result NativePath(SystemLocation location) {
  switch (location) {
  case SystemLocation::Home:
    return KnownFolder(FOLDERID_Profile);
  case SystemLocation::Documents:
    return KnownFolder(FOLDERID_Documents);
  case SystemLocation::Downloads:
    return KnownFolder(FOLDERID_Downloads);
  case SystemLocation::Executable:
    return Executable();
  case SystemLocation::Resources:
    return Executable().parent_path();
  case SystemLocation::Temporary:
    std::error_code error;
    return std::filesystem::temp_directory_path(error);
  }
  return Unavailable();
}
#elif defined(__APPLE__)
Result NativePath(SystemLocation location) {
  return detail::MacSystemPath(location);
}
#else
Path AbsoluteEnvironment(const char *variable) {
  const char *value = std::getenv(variable);
  return value && *value == '/' ? Path{ value } : Path{};
}

Result Home() {
  auto path = AbsoluteEnvironment("HOME");
  if (path.empty()) {
    std::array<char, 65536> buffer;
    passwd entry{}, *found = nullptr;
    if (getpwuid_r(getuid(), &entry, buffer.data(), buffer.size(), &found) != 0 || !found || !entry.pw_dir) {
      return Unavailable();
    }
    path = entry.pw_dir;
  }
  return Directory(std::move(path), false);
}

Result XdgBase(const char *variable, const char *fallback) {
  auto overridePath = AbsoluteEnvironment(variable);
  if (!overridePath.empty()) {
    return overridePath;
  }
  auto home = Home();
  if (!home) {
    return home;
  }
  return *home / fallback;
}

Result XdgFolder(SystemLocation location) {
  auto home = Home();
  if (!home) {
    return home;
  }
  const bool documents = location == SystemLocation::Documents;
  auto config = XdgBase("XDG_CONFIG_HOME", ".config");
  if (!config) {
    return config;
  }
  const auto file = *config / "user-dirs.dirs";
  std::error_code error;
  if (std::filesystem::exists(file, error) || error) {
    const auto contents = ReadText(file, 64 * 1024);
    if (!contents) {
      return std::unexpected(contents.error());
    }
    const std::string_view prefix = documents ? "XDG_DOCUMENTS_DIR=\"" : "XDG_DOWNLOAD_DIR=\"";
    std::string_view lines = *contents;
    while (!lines.empty()) {
      const auto end = lines.find('\n');
      auto line = lines.substr(0, end);
      lines.remove_prefix(end == lines.npos ? lines.size() : end + 1);
      if (!line.starts_with(prefix)) {
        continue;
      }
      line.remove_prefix(prefix.size());
      std::string value;
      if (line.starts_with("$HOME/") || line.starts_with("$HOME\"")) {
        value = home->native();
        line.remove_prefix(5);
      }
      // Only decode quoted paths. Neither evaluate variables nor execute a shell.
      while (!line.empty() && line.front() != '"') {
        if (line.front() == '\\' && line.size() > 1) {
          line.remove_prefix(1);
        }
        value += line.front();
        line.remove_prefix(1);
      }
      if (!line.empty() && value.starts_with('/') && !value.contains('\0')) {
        return Path{ value };
      }
    }
  }
  return *home / (documents ? "Documents" : "Downloads");
}

Result NativePath(SystemLocation location) {
  std::error_code error;
  switch (location) {
  case SystemLocation::Home:
    return Home();
  case SystemLocation::Documents:
  case SystemLocation::Downloads:
    return XdgFolder(location);
  case SystemLocation::Executable:
  case SystemLocation::Resources: {
    const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
    return location == SystemLocation::Executable ? executable : executable.parent_path();
  }
  case SystemLocation::Temporary:
    return std::filesystem::temp_directory_path(error);
  }
  return Unavailable();
}
#endif
} // namespace

std::expected<Path, Error> ApplicationDirectory(ApplicationFolder folder, std::string_view identifier) {
  if (folder < ApplicationFolder::Configuration || folder > ApplicationFolder::State ||
      !ValidIdentifier(identifier)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid application identifier or folder" });
  }
  const Path name{ std::u8string{ identifier.begin(), identifier.end() } };
#ifdef __APPLE__
  auto base = detail::MacApplicationBase(folder);
  if (folder == ApplicationFolder::Cache) {
    return Directory(base / name);
  }
  const char *type = folder == ApplicationFolder::Configuration ? "Configuration"
                     : folder == ApplicationFolder::Data        ? "Data"
                                                                : "State";
  return Directory(base / name / type);
#elif defined(_WIN32)
  if (folder == ApplicationFolder::Configuration) {
    return Directory(KnownFolder(FOLDERID_RoamingAppData) / name);
  }
  const char *type = folder == ApplicationFolder::Cache  ? "Cache"
                     : folder == ApplicationFolder::Data ? "Data"
                                                         : "State";
  return Directory(KnownFolder(FOLDERID_LocalAppData) / name / type);
#else
  static constexpr std::array variables{ "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME",
                                         "XDG_STATE_HOME" };
  static constexpr std::array defaults{ ".config", ".local/share", ".cache", ".local/state" };
  const auto index = static_cast<std::size_t>(folder);
  auto base = XdgBase(variables[index], defaults[index]);
  if (!base) {
    return base;
  }
  return Directory(*base / name);
#endif
}

std::expected<Path, Error> SystemPath(SystemLocation location) {
  if (location < SystemLocation::Temporary || location > SystemLocation::Resources) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Unknown system location" });
  }
  auto path = NativePath(location);
  if (!path) {
    return path;
  }
  if (location == SystemLocation::Executable) {
    std::error_code error;
    if (!path->is_absolute()) {
      return Unavailable();
    }
    if (!std::filesystem::is_regular_file(*path, error)) {
      return std::unexpected(Error{ ErrorCode::Io, "Running executable is unavailable" });
    }
    return path;
  }
  return Directory(std::move(*path),
                   location == SystemLocation::Documents || location == SystemLocation::Downloads);
}

SystemInfo GetSystemInfo() {
  SystemInfo result{};
  result.logicalProcessors = std::thread::hardware_concurrency();
#ifdef _WIN32
  result.osName = "Windows";
  SYSTEM_INFO info{};
  GetNativeSystemInfo(&info);
  switch (info.wProcessorArchitecture) {
  case PROCESSOR_ARCHITECTURE_AMD64:
    result.architecture = "x86_64";
    break;
  case PROCESSOR_ARCHITECTURE_ARM64:
    result.architecture = "arm64";
    break;
  case PROCESSOR_ARCHITECTURE_INTEL:
    result.architecture = "x86";
    break;
  case PROCESSOR_ARCHITECTURE_ARM:
    result.architecture = "arm";
    break;
  }
  // GetVersionEx may report the compatibility version selected by a client's manifest.
  using VersionFunction = LONG(WINAPI *)(OSVERSIONINFOW *);
  if (auto module = GetModuleHandleW(L"ntdll.dll")) {
    if (auto query = reinterpret_cast<VersionFunction>(GetProcAddress(module, "RtlGetVersion"))) {
      OSVERSIONINFOW version{};
      version.dwOSVersionInfoSize = sizeof(version);
      if (query(&version) == 0) {
        result.osVersion = std::to_string(version.dwMajorVersion) + "." +
                           std::to_string(version.dwMinorVersion) + "." +
                           std::to_string(version.dwBuildNumber);
      }
    }
  }
#else
  utsname info{};
  if (uname(&info) == 0) {
    result.architecture = info.machine;
    result.osName = info.sysname;
    result.osVersion = info.release;
  }
#ifdef __APPLE__
  result.osName = "macOS";
  result.osVersion = detail::MacVersion();
#endif
#endif
  return result;
}
} // namespace dune

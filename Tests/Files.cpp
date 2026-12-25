#include "Check.hpp"

#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <string_view>

#include <Dune/Core.hpp>

namespace {
using namespace dune;
namespace fs = std::filesystem;
using namespace std::string_view_literals;

template <class T> bool FailedWith(const std::expected<T, Error> &result, ErrorCode code) {
  return !result && result.error().Code() == code;
}

void CheckLocations(const fs::path &root) {
  const auto system = GetSystemInfo();
  CHECK(!system.osName.empty() && !system.osVersion.empty() && !system.architecture.empty());
  CHECK(system.logicalProcessors != 0);

  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  CHECK(FailedWith(SystemPath(static_cast<SystemLocation>(100)), ErrorCode::InvalidArgument));
  for (auto location : { SystemLocation::Home, SystemLocation::Documents, SystemLocation::Downloads,
                         SystemLocation::Temporary, SystemLocation::Executable, SystemLocation::Resources }) {
    const auto path = SystemPath(location);
    CHECK(path && path->is_absolute());
    if (location == SystemLocation::Executable) {
      CHECK(fs::is_regular_file(*path));
    }
  }

  for (auto invalid : { ""sv, "."sv, ".."sv, "a/b"sv, "a\\b"sv, "/tmp"sv, "a\0b"sv, "A:"sv, "nul.txt"sv,
                        "a."sv, "COM1"sv, "a "sv, "\x80"sv }) {
    const auto path = ApplicationDirectory(ApplicationFolder::Data, invalid);
    CHECK(!path && path.error().Code() == ErrorCode::InvalidArgument);
  }
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  CHECK(!ApplicationDirectory(static_cast<ApplicationFolder>(100), "A"));
  CHECK(!ApplicationDirectory(ApplicationFolder::State, std::string(256, 'x')));

#ifdef __linux__
  // This executable is single-threaded. Limit environment overrides to the test process.
  CHECK(setenv("HOME", root.c_str(), 1) == 0);
  CHECK(unsetenv("XDG_CONFIG_HOME") == 0);
  CHECK(setenv("XDG_DATA_HOME", "relative", 1) == 0);
  CHECK(setenv("XDG_CACHE_HOME", (root / "Cached").c_str(), 1) == 0);
  CHECK(unsetenv("XDG_STATE_HOME") == 0);
  CHECK(ApplicationDirectory(ApplicationFolder::Configuration, "A") == root / ".config/A");
  CHECK(ApplicationDirectory(ApplicationFolder::Data, "A") == root / ".local/share/A");
  CHECK(ApplicationDirectory(ApplicationFolder::Cache, "A") == root / "Cached/A");
  CHECK(ApplicationDirectory(ApplicationFolder::State, "A") == root / ".local/state/A");
  CHECK(SystemPath(SystemLocation::Documents) == root / "Documents");
#endif
  for (auto folder : { ApplicationFolder::Configuration, ApplicationFolder::Cache, ApplicationFolder::Data,
                       ApplicationFolder::State }) {
    auto path = ApplicationDirectory(folder, "Düne 📂");
    CHECK(path && path->is_absolute());
    CHECK(path->u8string().contains(u8"Düne 📂"));
  }
  CHECK(fs::is_empty(root));
#ifdef __linux__
  CHECK(fs::create_directory(root / ".config"));
  const auto config = root / ".config/user-dirs.dirs";
  CHECK(WriteText(config, "XDG_DOWNLOAD_DIR=\"$HOME/My Files\"\nXDG_DOCUMENTS_DIR=\"$HOME/My Docs\"\n"));
  CHECK(SystemPath(SystemLocation::Downloads) == root / "My Files");
  CHECK(SystemPath(SystemLocation::Documents) == root / "My Docs");
  CHECK(setenv("XDG_CONFIG_HOME", config.c_str(), 1) == 0);
  CHECK(FailedWith(ApplicationDirectory(ApplicationFolder::Configuration, "A"), ErrorCode::Io));
#endif
}

void CheckFiles(const fs::path &root) {
  const auto file = root / u8"雪-🎨.txt";
  CHECK(FailedWith(ReadBytes(file), ErrorCode::Io));
  CHECK(FailedWith(ReadText({}), ErrorCode::InvalidArgument));
#ifndef _WIN32
  // The byte count of a character device is unavailable in file metadata.
  CHECK(FailedWith(ReadBytes("/dev/zero", 65536), ErrorCode::LimitExceeded));
#endif
  CHECK(WriteText(file, {}));
  CHECK(ReadText(file, 0) == "");
  CHECK(WriteBytes(file, {}, WriteMode::Atomic));
  const auto empty = ReadBytes(file, 0);
  CHECK(empty && empty->empty());

  constexpr auto text = "héllo\r\n\0🎨"sv;
  CHECK(WriteText(file, text, WriteMode::Atomic));
  CHECK(ReadText(file, text.size()) == text);
  CHECK(FailedWith(ReadText(file, text.size() - 1), ErrorCode::LimitExceeded));
  CHECK(FailedWith(ReadBytes(file, 0), ErrorCode::LimitExceeded));
  const fs::path invalid{ file.native() + fs::path::value_type{} + file.native() };
  CHECK(FailedWith(ReadBytes(invalid), ErrorCode::InvalidArgument));
  CHECK(FailedWith(WriteBytes(invalid, {}), ErrorCode::InvalidArgument));
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  CHECK(FailedWith(WriteText(file, "", static_cast<WriteMode>(100)), ErrorCode::InvalidArgument));

  for (auto broken : { "\xc0\x80"sv, "\xc3"sv, "\xed\xa0\x80"sv, "\xf4\x90\x80\x80"sv }) {
    CHECK(FailedWith(WriteText(file, broken, WriteMode::Atomic), ErrorCode::InvalidData));
  }
  CHECK(ReadText(file) == text);
  // A nonempty directory forces the final rename to fail, even for privileged test users.
  const auto occupied = root / "Occupied";
  CHECK(fs::create_directory(occupied));
  CHECK(WriteText(occupied / "Previous", "saved"));
  const auto before = std::distance(fs::directory_iterator{ root }, fs::directory_iterator{});
  CHECK(FailedWith(WriteText(occupied, "bad", WriteMode::Atomic), ErrorCode::Io));
  CHECK(ReadText(occupied / "Previous") == "saved");
  CHECK(before == std::distance(fs::directory_iterator{ root }, fs::directory_iterator{}));
#ifndef _WIN32
  fs::permissions(root, fs::perms::owner_read | fs::perms::owner_exec);
  if (auto result = WriteText(file, "bad", WriteMode::Atomic); !result) {
    CHECK(FailedWith(result, ErrorCode::Io));
    CHECK(ReadText(file) == text);
  }
  fs::permissions(root, fs::perms::owner_all);
#else
  fs::permissions(file, fs::perms::owner_read);
  CHECK(!WriteText(file, "bad", WriteMode::Atomic));
  CHECK(ReadText(file) == text);
  fs::permissions(file, fs::perms::owner_all);
#endif

  for (std::size_t count : { 1, 65535, 65536, 65537, 131072 }) {
    std::vector<std::byte> bytes(count);
    bytes.back() = std::byte{ 0xff };
    CHECK(WriteBytes(file, bytes));
    CHECK(ReadBytes(file, bytes.size()) == bytes);
    CHECK(FailedWith(ReadBytes(file, bytes.size() - 1), ErrorCode::LimitExceeded));
    CHECK(FailedWith(ReadText(file), ErrorCode::InvalidData));
  }
  CHECK(WriteText(file, "done"));
  CHECK(ReadText(file) == "done");
  CHECK(!WriteText(root / "absent/child", "sample", WriteMode::Atomic));
  CHECK(!fs::exists(root / "absent"));
}
} // namespace

int main() {
  const auto temp = dune::SystemPath(dune::SystemLocation::Temporary);
  CHECK(temp);
  const auto root = *temp / ("DuneFiles-" + std::to_string(dune::Clock::now().time_since_epoch().count()));
  CHECK(std::filesystem::create_directory(root));
  CheckLocations(root);
  CheckFiles(root);
  std::filesystem::remove_all(root);
}

#include "Utf8.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <memory>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <atomic>
#include <windows.h>
#else
#include <cstdlib>
#include <unistd.h>
#endif

#include <Dune/Core/File.hpp>

namespace dune {
namespace {
using Path = std::filesystem::path;
using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;

bool ValidPath(const Path &path) {
  return !path.empty() && path.native().find(Path::value_type{}) == Path::string_type::npos;
}

template <class Buffer> std::expected<Buffer, Error> Read(const Path &path, std::size_t limit) {
  if (!ValidPath(path)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected a file path without NUL" });
  }
  Buffer result;
  limit = std::min(limit, result.max_size());
  std::error_code error;
  const auto size = std::filesystem::file_size(path, error);
  if (!error && size > limit) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "File size exceeds read limit" });
  }
#ifdef _WIN32
  File input{ _wfopen(path.c_str(), L"rb"), std::fclose };
#else
  File input{ std::fopen(path.c_str(), "rb"), std::fclose };
#endif
  if (!input) {
    return std::unexpected(Error{ ErrorCode::Io, "Could not open file for reading" });
  }

  // File size is only a hint. Handle growing files and virtual files reporting zero.
  std::array<typename Buffer::value_type, 65536> block;
  if (!error && size <= block.size()) {
    result.reserve(static_cast<std::size_t>(size));
  }
  for (;;) {
    const auto remaining = limit - result.size();
    const auto requested = remaining < block.size() ? remaining + 1 : block.size();
    const auto count = std::fread(block.data(), 1, requested, input.get());
    if (count > remaining) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "File contents exceed read limit" });
    }
    result.insert(result.end(), block.begin(), block.begin() + count);
    if (count != requested) {
      if (std::ferror(input.get()) || !std::feof(input.get())) {
        return std::unexpected(Error{ ErrorCode::Io, "Could not finish reading file" });
      }
      return result;
    }
  }
}

struct PendingWrite {
  Path temporary;
  File output{ nullptr, std::fclose };

  ~PendingWrite() {
    output.reset();
    if (!temporary.empty()) {
      std::error_code ignored;
      std::filesystem::remove(temporary, ignored);
    }
  }

  bool Open(const Path &path, WriteMode mode) {
    if (mode == WriteMode::Direct) {
#ifdef _WIN32
      output.reset(_wfopen(path.c_str(), L"wb"));
#else
      output.reset(std::fopen(path.c_str(), "wb"));
#endif
      return output != nullptr;
    }
    // Exclusive creation never truncates an existing sibling, even after a collision.
#ifdef _WIN32
    static std::atomic_uint sequence{};
    for (unsigned attempt = 0; attempt < 64; ++attempt) {
      auto name = path.parent_path() / (L".dune-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                        std::to_wstring(sequence.fetch_add(1)));
      if (name == path) {
        continue;
      }
      output.reset(_wfopen(name.c_str(), L"wbx"));
      if (output) {
        temporary = std::move(name);
        return true;
      }
      if (errno != EEXIST) {
        break;
      }
    }
    return false;
#else
    auto name = (path.parent_path() / ".dune-XXXXXX").native();
    const int descriptor = mkstemp(name.data());
    if (descriptor == -1) {
      return false;
    }
    output.reset(fdopen(descriptor, "wb"));
    if (!output) {
      close(descriptor);
      unlink(name.c_str());
      return false;
    }
    temporary = std::move(name);
    return true;
#endif
  }

  bool Commit(const Path &path) {
    if (std::fclose(output.release()) != 0) {
      return false;
    }
    if (!temporary.empty()) {
#ifdef _WIN32
      if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return false;
      }
#else
      if (std::rename(temporary.c_str(), path.c_str()) != 0) {
        return false;
      }
#endif
      temporary.clear();
    }
    return true;
  }
};
} // namespace

std::expected<std::vector<std::byte>, Error> ReadBytes(const Path &path, std::size_t maxBytes) {
  return Read<std::vector<std::byte>>(path, maxBytes);
}

std::expected<std::string, Error> ReadText(const Path &path, std::size_t maxBytes) {
  auto text = Read<std::string>(path, maxBytes);
  if (text && !detail::ValidUtf8(*text)) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "File contains malformed UTF-8" });
  }
  return text;
}

std::expected<void, Error> WriteBytes(const Path &path, std::span<const std::byte> bytes, WriteMode mode) {
  if (!ValidPath(path) || (mode != WriteMode::Direct && mode != WriteMode::Atomic)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid file path or write mode" });
  }
  PendingWrite pending;
  if (!pending.Open(path, mode)) {
    return std::unexpected(Error{ ErrorCode::Io, "Could not open file for writing" });
  }
  if (!bytes.empty() && (std::fwrite(bytes.data(), 1, bytes.size(), pending.output.get()) != bytes.size() ||
                         std::ferror(pending.output.get()))) {
    return std::unexpected(Error{ ErrorCode::Io, "Incomplete file write" });
  }
  if (!pending.Commit(path)) {
    return std::unexpected(Error{ ErrorCode::Io, "Could not close or replace destination file" });
  }
  return {};
}

std::expected<void, Error> WriteText(const Path &path, std::string_view text, WriteMode mode) {
  if (!detail::ValidUtf8(text)) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Expected UTF-8 text" });
  }
  return WriteBytes(path, std::as_bytes(std::span{ text }), mode);
}
} // namespace dune

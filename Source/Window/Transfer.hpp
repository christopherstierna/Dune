#pragma once

#include "Utf8.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dune::detail {
inline constexpr std::size_t MaxTransferBytes = 4 * 1024 * 1024;
inline constexpr std::size_t MaxDroppedFiles = 1024;

namespace uri {
constexpr bool Prefix(std::string_view text, std::string_view lower) {
  if (text.size() < lower.size()) {
    return false;
  }
  for (std::size_t i = 0; i < lower.size(); ++i) {
    const auto c = text[i];
    if ((c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c) != lower[i]) {
      return false;
    }
  }
  return true;
}

constexpr int Hex(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

// Decode only the path, after distinguishing an authority from a local slash.
// A plus sign is literal in a URI path. Never resolve a host or touch the disk.
inline std::string LocalPath(std::string_view line) {
  if (!Prefix(line, "file:/")) {
    return {};
  }
  line.remove_prefix(5);
  if (line.starts_with("//")) {
    line.remove_prefix(2);
    if (Prefix(line, "localhost/")) {
      line.remove_prefix(9);
    }
  }
  if (!line.starts_with('/') || line.starts_with("//") || line.size() > 3 * 4096) {
    return {};
  }
  std::string path;
  for (std::size_t i = 0; i < line.size(); ++i) {
    char c = line[i];
    if (c == '%') {
      if (i + 2 >= line.size()) {
        return {};
      }
      const auto high = Hex(line[i + 1]);
      const auto low = Hex(line[i + 2]);
      if (high < 0 || low < 0) {
        return {};
      }
      c = static_cast<char>(high * 16 + low);
      if (c == '/') {
        return {};
      }
      i += 2;
    } else if (c == '?' || c == '#' || c == ' ') {
      return {};
    }
    if (static_cast<unsigned char>(c) < 32 || c == 127 || path.size() == 4096) {
      return {};
    }
    path += c;
  }
  if (!ValidText(path)) {
    return {};
  }
  return path;
}
} // namespace uri

// Skip comments, non-file schemes and malformed entries. Reject an oversized
// transfer as a whole so the receiver never mistakes a partial list for success.
inline std::vector<std::filesystem::path> ParseFileUris(std::string_view data) {
  std::vector<std::filesystem::path> paths;
  if (data.size() > MaxTransferBytes) {
    return paths;
  }
  while (!data.empty()) {
    const auto end = data.find('\n');
    auto line = data.substr(0, end);
    data.remove_prefix(end == std::string_view::npos ? data.size() : end + 1);
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    auto path = uri::LocalPath(line);
    if (!path.empty()) {
      if (paths.size() == MaxDroppedFiles) {
        return {};
      }
#ifdef _WIN32
      // Portable parser tests must also treat the decoded bytes as UTF-8.
      paths.emplace_back(std::u8string(path.begin(), path.end()));
#else
      paths.emplace_back(std::move(path));
#endif
    }
  }
  return paths;
}
} // namespace dune::detail

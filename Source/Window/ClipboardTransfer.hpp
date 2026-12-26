#pragma once

#include "Peer.hpp"
#include "Transfer.hpp"

#include <algorithm>

#include <Dune/Window/Clipboard.hpp>

namespace dune::detail::clipboard {
using Files = std::vector<std::filesystem::path>;
using Formats = std::vector<ClipboardFormat>;
using Kind = ClipboardKind;
using Result = std::expected<ClipboardData, Error>;

inline auto InvalidData() {
  return std::unexpected(Error{ ErrorCode::InvalidData, "Malformed clipboard representation" });
}

inline auto Limit() {
  return std::unexpected(Error{ ErrorCode::LimitExceeded, "Clipboard transfer exceeds limits" });
}

inline bool ValidName(std::string_view name) {
  const auto letter = [](char c) { return c >= 'a' && c <= 'z'; };
  return !name.empty() && name.size() <= 64 && letter(name.front()) &&
         std::ranges::all_of(name, [&](char c) { return letter(c) || (c >= '0' && c <= '9') || c == '-'; });
}

inline void Add(Formats &types, ClipboardFormat type) {
  if (std::ranges::find(types, type) == types.end()) {
    types.push_back(std::move(type));
  }
}

inline bool ValidDimensions(std::uint64_t width, std::uint64_t height) {
  return width && height && width <= 8192 && height <= 8192 && width * height <= 1000000;
}

inline bool ValidString(Kind kind, std::string_view data) {
  return kind == Kind::Custom || (kind == Kind::Rtf ? data.find('\0') == data.npos : ValidText(data));
}

inline bool ValidPath(const std::filesystem::path &path) {
  const auto &native = path.native();
  if (native.size() > 4096 || !path.is_absolute() ||
      native.find(std::filesystem::path::value_type{}) != native.npos) {
    return false;
  }
#ifdef _WIN32
  return true;
#else
  return ValidText(native) && !native.starts_with("//") &&
         std::ranges::none_of(native, [](unsigned char c) { return c < 32 || c == 127; });
#endif
}

std::expected<Formats, Error> Discover();
Result Read(const ClipboardFormat &format);
Status Write(const ClipboardFormat &format, const ClipboardData &data);
} // namespace dune::detail::clipboard

#pragma once

#include "ClipboardBitmap.hpp"

namespace dune::detail::clipboard {
inline constexpr std::string_view CustomPrefix = "application/x-dune-";

inline std::string Mime(const ClipboardFormat &format) {
  switch (format.kind) {
  case Kind::Image:
    return "image/bmp";
  case Kind::Files:
    return "text/uri-list";
  case Kind::Html:
    return "text/html";
  case Kind::Rtf:
    return "text/rtf";
  case Kind::Text:
    return "text/plain";
  case Kind::Custom:
    return std::string(CustomPrefix) + format.name;
  }
  return {};
}

inline void AddMime(Formats &types, std::string_view type) {
  if (type == "UTF8_STRING" || type == "text/plain;charset=utf-8" || type == "text/plain;charset=UTF-8") {
    Add(types, { Kind::Text });
  } else if (type.starts_with(CustomPrefix)) {
    const auto name = type.substr(CustomPrefix.size());
    if (ValidName(name)) {
      Add(types, { Kind::Custom, std::string(name) });
    }
  } else {
    for (auto kind : { Kind::Text, Kind::Image, Kind::Files, Kind::Html, Kind::Rtf }) {
      if (type == Mime({ kind })) {
        Add(types, { kind });
      }
    }
  }
}

#ifndef _WIN32
inline std::expected<std::string, Error> Encode(const ClipboardData &data) {
  if (const auto *image = std::get_if<ClipboardImage>(&data)) {
    return Bitmap(*image, true);
  }
  if (const auto *bytes = std::get_if<std::string>(&data)) {
    return *bytes;
  }
  std::string output;
  constexpr std::string_view hex = "0123456789ABCDEF";
  for (const auto &path : std::get<Files>(data)) {
    if (path.native().starts_with("//")) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected a local clipboard path" });
    }
    std::string uri = "file://";
    for (unsigned char c : path.native()) {
      if (c < 32 || c == 127) {
        return std::unexpected(Error{ ErrorCode::InvalidArgument, "Control character in clipboard path" });
      }
      if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
          std::string_view("/.-_~").find(c) != std::string_view::npos) {
        uri += static_cast<char>(c);
      } else {
        uri += '%';
        uri += hex[c / 16];
        uri += hex[c % 16];
      }
    }
    uri += "\r\n";
    if (uri.size() > MaxTransferBytes - output.size()) {
      return Limit();
    }
    output += uri;
  }
  return output;
}
#endif

inline Result Decode(Kind kind, std::string bytes) {
  if (kind == Kind::Image) {
    return ParseBitmap(bytes, true);
  }
  if (kind == Kind::Files) {
    Files files;
    std::string_view lines = bytes;
    while (!lines.empty()) {
      const auto end = lines.find('\n');
      auto line = lines.substr(0, end);
      lines.remove_prefix(end == line.npos ? lines.size() : end + 1);
      if (line.ends_with('\r')) {
        line.remove_suffix(1);
      }
      if (line.empty() || line.starts_with('#')) {
        continue;
      }
      if (files.size() == MaxDroppedFiles) {
        return Limit();
      }
      auto path = uri::LocalPath(line);
      if (path.empty()) {
        return InvalidData();
      }
      files.emplace_back(std::move(path));
    }
    if (files.empty()) {
      return InvalidData();
    }
    return files;
  }
  return bytes;
}
} // namespace dune::detail::clipboard

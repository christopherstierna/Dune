#include "ClipboardTransfer.hpp"

namespace dune {
namespace {
namespace clip = detail::clipboard;
bool ValidFormat(const ClipboardFormat &format) {
  return format.kind == ClipboardKind::Custom
             ? clip::ValidName(format.name)
             : format.kind >= ClipboardKind::Text && format.kind <= ClipboardKind::Rtf && format.name.empty();
}

auto WrongThread() {
  return std::unexpected(
      Error{ ErrorCode::InvalidState, "Clipboard requires a live window on its main thread" });
}
auto InvalidFormat() {
  return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid clipboard format or payload" });
}
} // namespace

std::expected<std::vector<ClipboardFormat>, Error> ClipboardFormats() {
  if (!detail::IsWindowThread()) {
    return WrongThread();
  }
  return clip::Discover();
}

std::expected<ClipboardData, Error> ReadClipboard(const ClipboardFormat &format) {
  if (!ValidFormat(format)) {
    return InvalidFormat();
  }
  if (!detail::IsWindowThread()) {
    return WrongThread();
  }
  auto result = clip::Read(format);
  if (result) {
    if (const auto *bytes = std::get_if<std::string>(&*result);
        bytes && !clip::ValidString(format.kind, *bytes)) {
      return clip::InvalidData();
    }
  }
  return result;
}

detail::Status WriteClipboard(const ClipboardFormat &format, const ClipboardData &data) {
  if (!ValidFormat(format)) {
    return InvalidFormat();
  }
  if (format.kind == ClipboardKind::Image) {
    const auto *image = std::get_if<ClipboardImage>(&data);
    if (!image || !clip::ValidDimensions(image->size.x, image->size.y) ||
        image->pixels.size() != image->size.x * image->size.y) {
      return InvalidFormat();
    }
  } else if (format.kind == ClipboardKind::Files) {
    const auto *files = std::get_if<clip::Files>(&data);
    if (!files || files->empty() || files->size() > detail::MaxDroppedFiles) {
      return InvalidFormat();
    }
    std::size_t total{};
    for (const auto &path : *files) {
      if (!clip::ValidPath(path)) {
        return InvalidFormat();
      }
      total += (path.native().size() + 1) * sizeof(std::filesystem::path::value_type);
      if (total > detail::MaxTransferBytes) {
        return clip::Limit();
      }
    }
  } else {
    const auto *bytes = std::get_if<std::string>(&data);
    if (!bytes) {
      return InvalidFormat();
    }
    if (bytes->size() > detail::MaxTransferBytes) {
      return clip::Limit();
    }
    if (!clip::ValidString(format.kind, *bytes)) {
      return InvalidFormat();
    }
  }
  if (!detail::IsWindowThread()) {
    return WrongThread();
  }
#ifndef _WIN32
  if (format.kind == ClipboardKind::Text) {
    return SetClipboardText(std::get<std::string>(data));
  }
#endif
  return clip::Write(format, data);
}
} // namespace dune

#include "MacClipboard.hpp"

namespace dune::detail::clipboard {
std::expected<Formats, Error> Discover() {
  @autoreleasepool {
    return Offered(NSPasteboard.generalPasteboard);
  }
}

Result Read(const ClipboardFormat &format) {
  @autoreleasepool {
    return Paste(NSPasteboard.generalPasteboard, format);
  }
}

Status Write(const ClipboardFormat &format, const ClipboardData &data) {
  @autoreleasepool {
    return Copy(NSPasteboard.generalPasteboard, format, data);
  }
}
} // namespace dune::detail::clipboard

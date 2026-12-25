#pragma once

#include "Dialogs.hpp"

#import <AppKit/AppKit.h>

namespace dune::detail {
// A dismissed panel can leave an active application without a key window.
// Restore the live owner without activating an application in the background.
struct DialogPresentation {
  explicit DialogPresentation(NativeHandle owner) {
    if (NSThread.isMainThread && !NSApp.modalWindow) {
      window = (__bridge NSWindow *)std::get<AppKitHandle>(owner).window;
    }
  }
  ~DialogPresentation() {
    if (window.visible && !window.miniaturized && NSApp.active) {
      [window makeKeyWindow];
    }
  }
  NSWindow *window = nil;
};

inline auto CannotPresent() {
  return std::unexpected(Error{ ErrorCode::InvalidState, "Cannot start an AppKit modal dialog here" });
}

inline std::expected<std::string, Error> DialogText(NSString *value, std::size_t limit) {
  const auto count = [value lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
  if (count > limit) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Dialog text exceeds its UTF-8 limit" });
  }
  if (!value || (!count && value.length)) {
    return PlatformError("Cannot convert AppKit dialog text");
  }
  std::string result(count, '\0');
  if (count && ![value getBytes:result.data()
                        maxLength:count
                       usedLength:nullptr
                         encoding:NSUTF8StringEncoding
                          options:0
                            range:NSMakeRange(0, value.length)
                   remainingRange:nullptr]) {
    return PlatformError("Cannot convert AppKit dialog text");
  }
  return result;
}

inline DialogSelection<PrintSettings> PrinterSelection(NSString *printer, NSNumber *number, bool landscape) {
  if (!printer.length) {
    return Unsupported("Selected printer");
  }
  const auto copies = number ? number.integerValue : 1;
  if (copies < 1 || copies > 9999) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Invalid print copy count" });
  }
  auto name = DialogText(printer, 1024);
  if (!name) {
    return std::unexpected(name.error());
  }
  return PrintSettings{ std::move(*name), static_cast<std::uint32_t>(copies), landscape };
}

inline DialogResult PathsFromUrls(NSArray<NSURL *> *urls) {
  if (urls.count > MaxDroppedFiles) {
    return DialogLimit();
  }
  Selection selected;
  for (NSURL *url in urls) {
    const auto *path = url.isFileURL ? url.fileSystemRepresentation : nullptr;
    if (!path) {
      return PlatformError("AppKit did not return a local file");
    }
    if (auto added = selected.Add(path); !added) {
      return std::unexpected(added.error());
    }
  }
  return std::move(selected.paths);
}
} // namespace dune::detail

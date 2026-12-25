#pragma once

#include "Dialogs.hpp"

#import <Foundation/Foundation.h>

namespace dune::detail {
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

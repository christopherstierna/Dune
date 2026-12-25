#include "MacSystem.hpp"

#import <Foundation/Foundation.h>

namespace dune::detail {
namespace {
std::filesystem::path Path(NSURL *url) {
  const char *path = url.fileSystemRepresentation;
  return path ? path : "";
}

std::filesystem::path UserFolder(NSSearchPathDirectory directory) {
  return Path(
      [NSFileManager.defaultManager URLsForDirectory:directory inDomains:NSUserDomainMask].firstObject);
}
} // namespace

std::filesystem::path MacApplicationBase(ApplicationFolder folder) {
  @autoreleasepool {
    return UserFolder(folder == ApplicationFolder::Cache ? NSCachesDirectory : NSApplicationSupportDirectory);
  }
}

std::filesystem::path MacSystemPath(SystemLocation location) {
  @autoreleasepool {
    switch (location) {
    case SystemLocation::Home:
      return Path(NSFileManager.defaultManager.homeDirectoryForCurrentUser);
    case SystemLocation::Documents:
      return UserFolder(NSDocumentDirectory);
    case SystemLocation::Downloads:
      return UserFolder(NSDownloadsDirectory);
    case SystemLocation::Executable:
      return Path(NSBundle.mainBundle.executableURL);
    case SystemLocation::Resources:
      if ([NSBundle.mainBundle.bundleURL.pathExtension isEqualToString:@"app"]) {
        return Path(NSBundle.mainBundle.resourceURL);
      }
      return Path(NSBundle.mainBundle.executableURL).parent_path();
    case SystemLocation::Temporary:
      return Path(NSFileManager.defaultManager.temporaryDirectory);
    }
    return {};
  }
}

std::string MacVersion() {
  @autoreleasepool {
    const auto version = NSProcessInfo.processInfo.operatingSystemVersion;
    return std::to_string(version.majorVersion) + "." + std::to_string(version.minorVersion) + "." +
           std::to_string(version.patchVersion);
  }
}
} // namespace dune::detail

#include "MacSelection.hpp"

#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace dune::detail {
DialogResult NativeDialog(NativeHandle, Dialog kind, const FileDialogOptions &options) {
  @autoreleasepool {
    if (![NSThread isMainThread] || NSApp.modalWindow) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Cannot start an AppKit modal panel here" });
    }
    NSOpenPanel *open = kind == Dialog::Save ? nil : [NSOpenPanel openPanel];
    NSSavePanel *panel = kind == Dialog::Save ? [NSSavePanel savePanel] : open;
    if (!panel) {
      return Unsupported("AppKit file panels");
    }
    open.canChooseDirectories = kind == Dialog::Directory;
    open.canChooseFiles = kind != Dialog::Directory;
    open.allowsMultipleSelection = kind == Dialog::Multiple;
    if (!options.title.empty()) {
      panel.title = [NSString stringWithUTF8String:options.title.c_str()];
    }
    if (!options.initialDirectory.empty()) {
      NSString *directory = [NSString stringWithUTF8String:options.initialDirectory.c_str()];
      if (!directory) {
        return PlatformError("Cannot convert the initial directory");
      }
      panel.directoryURL = [NSURL fileURLWithPath:directory isDirectory:YES];
    }
    if (!options.suggestedName.empty()) {
      NSString *name = [NSString stringWithUTF8String:options.suggestedName.c_str()];
      if (!name) {
        return PlatformError("Cannot convert the suggested filename");
      }
      panel.nameFieldStringValue = name;
    }
    if (!options.filters.empty()) {
      NSMutableArray<UTType *> *types = [NSMutableArray array];
      for (const auto &filter : options.filters) {
        for (const auto &extension : filter.extensions) {
          NSString *suffix = [NSString stringWithUTF8String:extension.c_str()];
          UTType *type = suffix ? [UTType typeWithFilenameExtension:suffix] : nil;
          if (!type) {
            return PlatformError("Cannot map AppKit file extension");
          }
          [types addObject:type];
        }
      }
      panel.allowedContentTypes = types;
    }
    const auto response = [panel runModal];
    if (response == NSModalResponseCancel) {
      return std::nullopt;
    }
    if (response != NSModalResponseOK || (!open && !panel.URL)) {
      return PlatformError("AppKit file panel failed");
    }
    NSArray<NSURL *> *urls = open ? open.URLs : @[ panel.URL ];
    return PathsFromUrls(urls);
  }
}
} // namespace dune::detail

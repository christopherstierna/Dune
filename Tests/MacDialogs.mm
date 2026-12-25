#include "../Source/Window/MacSelection.hpp"
#include "Check.hpp"

#import <AppKit/AppKit.h>

#include <Dune/Window.hpp>

namespace {
// Interact only with this process's native panel, never other applications.
void CancelNextPanel() {
  auto *timer = [NSTimer timerWithTimeInterval:0.1
                                       repeats:YES
                                         block:^(NSTimer *sender) {
                                           if ([NSApp.modalWindow isKindOfClass:NSSavePanel.class]) {
                                             [sender invalidate];
                                             [(NSSavePanel *)NSApp.modalWindow cancel:nil];
                                           }
                                         }];
  [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
}
} // namespace

int main() {
  @autoreleasepool {
    using namespace dune;
    Window owner{ "Dialog owner", 400, 200 };
    const auto id = owner.Id();
    auto native = (__bridge NSWindow *)std::get<AppKitHandle>(owner.Handle()).window;
    FileDialogOptions options;
    options.title = "Résumé";
    options.initialDirectory = std::filesystem::temp_directory_path();
    options.filters = { { "Documents", { "txt", "md" } } };
    CancelNextPanel();
    const auto files = OpenFilesDialog(owner, options);
    CHECK(files && !*files && owner.Id() == id);
    options.suggestedName = "Résumé.txt";
    CancelNextPanel();
    const auto output = SaveFileDialog(owner, options);
    CHECK(output && !*output && owner.SetTitle("Owner still active"));
    CHECK(!NSApp.active || native.keyWindow);
    // Exercise native URL conversion without relying on the remote panel's selection UI.
    const auto selected = detail::PathsFromUrls(
        @[ [NSURL fileURLWithPath:@"/tmp/東京.txt"], [NSURL fileURLWithPath:@"/tmp/a b.txt"] ]);
    CHECK(selected && *selected && (*selected)->size() == 2);
    CHECK((*selected)->front() == "/tmp/東京.txt" && (*selected)->back() == "/tmp/a b.txt");
    NSURL *remote = [NSURL URLWithString:@"https://example.com"];
    CHECK(remote);
    CHECK(!detail::PathsFromUrls(@[ remote ]));
    CancelNextPanel();
    const auto directory = SelectDirectoryDialog(owner);
    CHECK(directory && !*directory && owner.IsOpen());
  }
}

#include "Check.hpp"

#import <AppKit/AppKit.h>

#include <Dune/Renderer.hpp>
#include <Dune/Window.hpp>

namespace {
// Respond only to the modal loop in this process. No system input is sent.
auto Pick(const dune::Window &owner, NSModalResponse response) {
  auto *timer = [NSTimer timerWithTimeInterval:0.02
                                       repeats:YES
                                         block:^(NSTimer *sender) {
                                           if (NSApp.modalWindow) {
                                             [sender invalidate];
                                             [NSApp stopModalWithCode:response];
                                           }
                                         }];
  [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
  auto result = dune::PickFont(owner);
  [timer invalidate];
  return result;
}
} // namespace

int main() {
  @autoreleasepool {
    dune::Window window{ "Font picker test", 320, 180 };
    const auto cancelled = Pick(window, NSAlertSecondButtonReturn);
    CHECK(cancelled && !*cancelled);
    const auto selected = Pick(window, NSAlertFirstButtonReturn);
    CHECK(selected && *selected);
    const auto &font = **selected;
    const auto fonts = dune::SystemFonts();
    CHECK(fonts && dune::FindSystemFont(*fonts, font.family, font.style) == font);
    CHECK(dune::LayoutText("Preview", { .fontName = font.family, .fontFace = font.style }));
    CHECK(window.IsOpen());
  }
}

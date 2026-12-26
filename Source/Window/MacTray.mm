#include "MacImage.hpp"
#include "Tray.hpp"

#include <algorithm>

@interface DuneTrayTarget : NSObject {
@public
  std::uint64_t iconId;
  dune::Menu menu;
}
- (void)clicked:(NSStatusBarButton *)sender;
@end

@implementation DuneTrayTarget
- (void)clicked:(NSStatusBarButton *)sender {
  if (!iconId) {
    return;
  }
  try {
    const auto button = NSApp.currentEvent.type == NSEventTypeRightMouseUp ? dune::MouseButton::Right
                                                                           : dune::MouseButton::Left;
    dune::detail::EmitGlobal(dune::EventTrayClick{ iconId, button });
    if (button == dune::MouseButton::Right && !menu.empty()) {
      // AppKit places a popup relative to the bottom edge of the status button.
      const float y = sender.isFlipped ? static_cast<float>(NSMaxY(sender.bounds)) : 0;
      (void)dune::detail::PopupMenu(nullptr, menu, (__bridge void *)sender, { 0, y });
    }
  } catch (...) {
    // Never unwind through AppKit.
  }
}
@end

namespace dune::detail {
namespace {
struct StatusItem final : TrayPeer {
  using TrayPeer::TrayPeer;
  NSStatusItem *item = nil;
  DuneTrayTarget *target = nil;

  ~StatusItem() override {
    @autoreleasepool {
      if (target) {
        target->iconId = 0;
      }
      if (item) {
        item.button.action = nullptr;
        item.button.target = nil;
        [NSStatusBar.systemStatusBar removeStatusItem:item];
      }
    }
  }
};
} // namespace

std::expected<std::unique_ptr<TrayPeer>, Error> RegisterTray(std::uint64_t id, const CommandIcon &icon,
                                                             std::string_view tooltip, const Menu &menu) {
  @autoreleasepool {
    NSImage *image = MacImage(icon.pixels, icon.size);
    if (!image) {
      return PlatformError("Cannot create status item image");
    }
    const CGFloat scale = 18.0 / std::max(icon.size.x, icon.size.y);
    image.size = NSMakeSize(icon.size.x * scale, icon.size.y * scale);
    auto peer = std::make_unique<StatusItem>(id);
    peer->item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
    NSStatusBarButton *button = peer->item.button;
    if (!button) {
      return Unsupported("AppKit status item");
    }
    peer->target = [DuneTrayTarget new];
    peer->target->iconId = id;
    peer->target->menu = menu;
    button.image = image;
    if (!tooltip.empty()) {
      button.toolTip = [[NSString alloc] initWithBytes:tooltip.data()
                                                length:tooltip.size()
                                              encoding:NSUTF8StringEncoding];
      button.accessibilityLabel = button.toolTip;
    }
    button.target = peer->target;
    button.action = @selector(clicked:);
    [button sendActionOn:NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp];
    return peer;
  }
}
} // namespace dune::detail

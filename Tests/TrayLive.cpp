#include "Check.hpp"

#include <array>
#include <optional>

#ifdef __OBJC__
#import <AppKit/AppKit.h>
#endif

#include <Dune/Window.hpp>

#ifdef __OBJC__
namespace {
// Locate only a button created by this process. No screen access or system-wide input.
NSStatusBarButton *FindButton(NSView *view) {
  if ([view isKindOfClass:NSStatusBarButton.class] && [view.toolTip isEqualToString:@"Dune tray test"]) {
    return (NSStatusBarButton *)view;
  }
  for (NSView *child in view.subviews) {
    if (auto *button = FindButton(child)) {
      return button;
    }
  }
  return nil;
}

NSStatusBarButton *FindButton() {
  for (NSWindow *window in NSApp.windows) {
    if (auto *button = FindButton(window.contentView)) {
      return button;
    }
  }
  return nil;
}

// Drive our own status button, then select a command once AppKit starts tracking.
void SelectMenu(NSStatusBarButton *button, std::uint64_t icon, bool quit) {
  __block bool sawMenu = false;
  auto *center = NSNotificationCenter.defaultCenter;
  auto select = ^(NSNotification *notice) {
    NSMenu *popup = notice.object;
    NSMenu *nested = popup.itemArray.firstObject.submenu;
    auto action = ^(NSTimer *) {
      if ([nested.title isEqualToString:@"Window"]) {
        if (quit) {
          [popup performActionForItemAtIndex:2];
        } else {
          [nested performActionForItemAtIndex:0];
        }
        sawMenu = true;
      }
      [popup cancelTracking];
    };
    auto *timer = [NSTimer timerWithTimeInterval:0.08 repeats:NO block:action];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSEventTrackingRunLoopMode];
  };
  auto observer =
      [center addObserverForName:NSMenuDidBeginTrackingNotification object:nil queue:nil usingBlock:select];
  auto point = [button convertPoint:NSMakePoint(NSMidX(button.bounds), NSMidY(button.bounds)) toView:nil];
  for (auto type : { NSEventTypeRightMouseDown, NSEventTypeRightMouseUp }) {
    auto *event = [NSEvent mouseEventWithType:type
                                     location:point
                                modifierFlags:0
                                    timestamp:NSProcessInfo.processInfo.systemUptime
                                 windowNumber:button.window.windowNumber
                                      context:nil
                                  eventNumber:1
                                   clickCount:1
                                     pressure:1.0];
    CHECK(event);
    [NSApp postEvent:event atStart:NO];
  }
  int right{}, selected{};
  while (auto event = dune::PollEvent()) {
    if (auto *click = event.GetIf<dune::EventTrayClick>()) {
      CHECK(!event.Window() && click->id == icon && click->button == dune::MouseButton::Right);
      ++right;
    }
    if (auto *action = event.GetIf<dune::EventCommand>()) {
      CHECK(!quit && !event.Window() && action->id == 5);
      ++selected;
    }
    if (event.IsType<dune::EventQuit>()) {
      CHECK(quit && !event.Window());
      ++selected;
    }
  }
  [center removeObserver:observer];
  CHECK(sawMenu && right == 1 && selected == 1);
}
} // namespace
#endif

int main() {
  using namespace dune;
  std::optional<TrayIcon> retained;
  {
    Window window{ WindowConfig{ .title = "Tray test", .visible = WindowBackendName() == "Wayland" } };
    const CommandIcon icon{ { 2, 1 }, { Color::Blue, Color::White } };
    const std::array commands{ Command{ 5, "Restore" },
                               Command{ .id = 6, .label = "Quit", .role = CommandRole::Quit } };
    CHECK(SetApplicationCommands(commands));
    const auto invalid = TrayIcon::Create(icon, "", { { 7 } });
    CHECK(!invalid && invalid.error().Code() == ErrorCode::InvalidArgument);

    auto item = TrayIcon::Create(icon, "Dune tray test", { { 0, "Window", { { 5 } } }, {}, { 6 } });
    if (!item && item.error().Code() == ErrorCode::Unsupported) {
      std::cerr << item.error().Message() << '\n';
      return 77;
    }
    CHECK(item && item->Id());
    const auto id = item->Id();
    auto moved = std::move(*item);
    CHECK(!item->Id() && moved.Id() == id);
    Window owner{ std::move(window) };
    CHECK(owner.IsOpen());
#ifdef __OBJC__
    NSStatusBarButton *button = FindButton();
    @autoreleasepool {
      CHECK(button && button.image);
      [button performClick:nil];
      int received{};
      while (auto event = PollEvent()) {
        if (auto *click = event.GetIf<EventTrayClick>()) {
          CHECK(!event.Window() && click->id == id && click->button == MouseButton::Left);
          ++received;
        }
      }
      CHECK(received == 1);
      SelectMenu(button, id, false);
      CHECK(owner.SetVisible(true));
      CHECK(owner.State().visible == true);
      CHECK(owner.SetVisible(false));
      CHECK(owner.State().visible == false);
      SelectMenu(button, id, true);
      [button performClick:nil];
    }
#endif
    auto another = TrayIcon::Create(icon, "Replacement");
    CHECK(another && another->Id() != id);
    moved = std::move(*another);
    CHECK(!another->Id() && moved.Id() != id);
#ifdef __OBJC__
    CHECK(!button.target && !button.action);
#endif
    while (auto event = PollEvent()) {
      CHECK(!event.IsType<EventTrayClick>());
    }
    retained.emplace(std::move(moved));
  }
  CHECK(!PollEvent());
  retained.reset();
}

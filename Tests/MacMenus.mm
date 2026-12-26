#include "Check.hpp"

#import <AppKit/AppKit.h>
#include <array>

#include <Dune/Window.hpp>

namespace {
using namespace dune;
NSWindow *Native(const Window &window) {
  return (__bridge NSWindow *)std::get<AppKitHandle>(window.Handle()).window;
}

void Drain(CommandId expected = 0, WindowId window = 0, bool quit = false) {
  while (auto event = PollEvent()) {
    if (const auto *command = event.GetIf<EventCommand>()) {
      CHECK(expected && expected == command->id && event.Window() == window);
      expected = 0;
    }
    if (event.IsType<EventQuit>()) {
      CHECK(quit && !event.Window());
      quit = false;
    }
    CHECK(!event.IsType<EventText>());
  }
  CHECK(!expected && !quit);
}

void KeyEvent(NSWindow *window, bool down, bool repeat = false) {
  auto *event = [NSEvent keyEventWithType:down ? NSEventTypeKeyDown : NSEventTypeKeyUp
                                 location:NSZeroPoint
                            modifierFlags:NSEventModifierFlagCommand
                                timestamp:NSProcessInfo.processInfo.systemUptime
                             windowNumber:window.windowNumber
                                  context:nil
                               characters:@"s"
              charactersIgnoringModifiers:@"s"
                                isARepeat:repeat
                                  keyCode:1];
  CHECK(event);
  [NSApp postEvent:event atStart:YES];
}

// Operate on this process's popup only, inside AppKit's nested tracking loop.
void Popup(Window &window, bool select) {
  auto *center = NSNotificationCenter.defaultCenter;
  __block BOOL seen = NO;
  id observer =
      [center addObserverForName:NSMenuDidBeginTrackingNotification
                          object:nil
                           queue:nil
                      usingBlock:^(NSNotification *note) {
                        NSMenu *popup = note.object;
                        if ([popup itemWithTitle:@"Nested"]) {
                          seen = YES;
                          dispatch_async(dispatch_get_main_queue(), ^{
                            if (select) {
                              [[[popup itemWithTitle:@"Nested"] submenu] performActionForItemAtIndex:0];
                            }
                            [popup cancelTracking];
                          });
                        }
                      }];
  CHECK(window.ShowContextMenu({ { 0, "Nested", { { 1 } } } }, { 198, 98 }));
  [center removeObserver:observer];
  CHECK(seen);
  Drain(select ? 1 : 0, window.Id());
}
} // namespace

int main() {
  using namespace dune;
  @autoreleasepool {
    Window first{ "One", 200, 100 };
    NSMenu *original = NSApp.mainMenu;
    auto *host = [NSMenu new];
    NSApp.mainMenu = host;
    const auto primary = Shortcut{ Key::S, Modifier::Primary };
    std::array commands{ Command{ 1, "Save", primary }, Command{ 2, "A", {}, true, true, 1 },
                         Command{ 3, "B", {}, true, false, 1 } };
    commands[0].icon = { { 1, 1 }, { Color::Blue } };
    const std::array roles{ Command{ .id = 4, .label = "About", .role = CommandRole::About },
                            Command{ .id = 5, .label = "Settings", .role = CommandRole::Settings },
                            Command{ .id = 6,
                                     .label = "Quit",
                                     .shortcut = Shortcut{ Key::Q, Modifier::Primary },
                                     .role = CommandRole::Quit } };
    const Menu bar{ { 0, "File", { { 1 }, {}, { 0, "Choices", { { 2 }, { 3 } } }, { 4 }, { 5 }, { 6 } } } };
    CHECK(SetApplicationCommands(roles) && first.SetCommands(commands));
    [Native(first) makeKeyAndOrderFront:nil];
    CHECK(first.SetMenuBar(bar));
    [Native(first) becomeKeyWindow];
    Drain();
    auto file = [] { return [NSApp.mainMenu itemWithTitle:@"File"].submenu; };

    CHECK(file() && file().numberOfItems == 3);
    NSMenuItem *save = [file() itemAtIndex:0];
    CHECK(save.image && [save.keyEquivalent isEqualToString:@"s"]);
    CHECK([[file() itemAtIndex:2].submenu itemAtIndex:0].state == NSControlStateValueOn);
    [file() performActionForItemAtIndex:0];
    Drain(1, first.Id());
    KeyEvent(Native(first), true);
    Drain(1, first.Id());
    CHECK(first.Input().Pressed(Key::S));
    KeyEvent(Native(first), true, true);
    Drain();
    KeyEvent(Native(first), false);
    Drain();
    CHECK(!first.Input().Pressed(Key::S));
    // Shortcuts must not run through a second AppKit equivalent during pre-edit.
    auto *client = (NSView<NSTextInputClient> *)Native(first).contentView;
    [client setMarkedText:@"編" selectedRange:NSMakeRange(1, 0) replacementRange:NSMakeRange(NSNotFound, 0)];
    KeyEvent(Native(first), true);
    Drain();
    KeyEvent(Native(first), false);
    Drain();
    CHECK(client.hasMarkedText);
    [client unmarkText];
    Drain();
    commands[0].enabled = false;
    CHECK(first.SetCommands(commands));
    KeyEvent(Native(first), true);
    Drain();
    KeyEvent(Native(first), false);
    Drain();
    commands[0].enabled = true;
    CHECK(first.SetCommands(commands));
    {
      Window second{ "Two", 200, 100 };
      commands[0].enabled = false;
      commands[0].label = "Locked";
      commands[0].shortcut = Shortcut{ Key::D, Modifier::Primary };
      commands[1].checked = false;
      commands[2].checked = true;
      CHECK(second.SetCommands(commands) && second.SetMenuBar(bar));
      [Native(first) resignKeyWindow];
      [Native(second) makeKeyAndOrderFront:nil];
      [Native(second) becomeKeyWindow];
      Drain();
      CHECK([[file() itemAtIndex:0].title isEqualToString:@"Locked"] && ![file() itemAtIndex:0].enabled);
      CHECK([[file() itemAtIndex:2].submenu itemAtIndex:1].state == NSControlStateValueOn);
      commands[0].enabled = true;
      commands[0].label = "Updated";
      CHECK(second.SetCommands(commands));
      CHECK([[file() itemAtIndex:0].keyEquivalent isEqualToString:@"d"]);
      Window moved{ std::move(second) };
      [file() performActionForItemAtIndex:0];
      Drain(1, moved.Id());
      auto *app = [NSApp.mainMenu itemAtIndex:0].submenu;
      [app performActionForItemAtIndex:[app indexOfItemWithTitle:@"About"]];
      Drain(4);
      [app performActionForItemAtIndex:[app indexOfItemWithTitle:@"Settings"]];
      Drain(5);
      [app performActionForItemAtIndex:[app indexOfItemWithTitle:@"Quit"]];
      Drain(0, 0, true);
    }
    [Native(first) makeKeyAndOrderFront:nil];
    [Native(first) becomeKeyWindow];
    Drain();
    CHECK([[file() itemAtIndex:0].title isEqualToString:@"Save"]);
    Popup(first, false);
    Popup(first, true);
    CHECK(first.SetMenuBar({}));
    CHECK(NSApp.mainMenu == host);
    NSApp.mainMenu = original;
  }
}

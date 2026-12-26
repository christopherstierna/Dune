#include "Commands.hpp"
#include "MacImage.hpp"

#import <AppKit/AppKit.h>

using namespace dune;

@interface DuneMenuTarget : NSObject
@property(nonatomic, assign) detail::WindowPeer *owner;
@property(nonatomic) BOOL popup;
@property(nonatomic) CommandId selection;
@end

@implementation DuneMenuTarget
- (void)requestQuit:(NSMenuItem *)item {
  if (self.owner) {
    detail::EmitGlobal(EventQuit{});
  }
}
- (void)choose:(NSMenuItem *)item {
  const auto command = [item.representedObject unsignedLongLongValue];
  if (self.popup) {
    self.selection = command;
  } else if (self.owner) {
    (void)detail::InvokeCommand(self.owner, command);
  }
}
@end

namespace dune::detail {
struct NativeMenu {
  NSMenu *menu = [NSMenu new];
  DuneMenuTarget *target = [DuneMenuTarget new];
  ~NativeMenu() {
    target.owner = nullptr;
  }
};

namespace {
NSMenu *hostMenu;
WindowPeer *active{};

NSString *Title(const std::string &text) {
  return [NSString stringWithUTF8String:text.c_str()];
}

void Equivalent(NSMenuItem *item, const Shortcut &shortcut) {
  auto *logical = std::get_if<Key>(&shortcut.key);
  if (!logical || shortcut.modifiers.Contains(Modifier::CapsLock)) {
    return;
  }
  unichar code{};
  if (*logical >= Key::A && *logical <= Key::Z) {
    code = 'a' + std::to_underlying(*logical) - std::to_underlying(Key::A);
  } else if (*logical >= Key::Digit0 && *logical <= Key::Digit9) {
    code = '0' + std::to_underlying(*logical) - std::to_underlying(Key::Digit0);
  } else if (*logical >= Key::F1 && *logical <= Key::F24) {
    code = NSF1FunctionKey + std::to_underlying(*logical) - std::to_underlying(Key::F1);
  } else if (*logical >= Key::Enter && *logical <= Key::Slash) {
    constexpr char keys[] = "\r\033\b\t -=[]\\;'`,./";
    code = keys[std::to_underlying(*logical) - std::to_underlying(Key::Enter)];
  } else {
    return;
  }
  NSEventModifierFlags mask = 0;
  if (shortcut.modifiers.Contains(Modifier::Super)) {
    mask |= NSEventModifierFlagCommand;
  }
  if (shortcut.modifiers.Contains(Modifier::Control)) {
    mask |= NSEventModifierFlagControl;
  }
  if (shortcut.modifiers.Contains(Modifier::Shift)) {
    mask |= NSEventModifierFlagShift;
  }
  if (shortcut.modifiers.Contains(Modifier::Alt)) {
    mask |= NSEventModifierFlagOption;
  }
  item.keyEquivalent = [NSString stringWithCharacters:&code length:1];
  item.keyEquivalentModifierMask = mask;
}

NSMenuItem *Leaf(const Command &command, DuneMenuTarget *target) {
  auto *label = Title(command.label);
  if (!label) {
    return nil;
  }
  auto *item = [[NSMenuItem alloc] initWithTitle:label action:@selector(choose:) keyEquivalent:@""];
  item.representedObject = @(command.id);
  item.target = target;
  item.enabled = command.enabled;
  item.state = command.checked ? NSControlStateValueOn : NSControlStateValueOff;
  if (command.radioGroup) {
    item.onStateImage = [NSImage imageNamed:NSImageNameMenuOnStateTemplate];
    if (@available(macOS 11.0, *)) {
      item.onStateImage = [NSImage imageWithSystemSymbolName:@"circle.fill"
                                    accessibilityDescription:@"Selected"];
    }
  }
  if (!command.icon.pixels.empty()) {
    auto *image = MacImage(command.icon.pixels, command.icon.size);
    if (!image) {
      return nil;
    }
    image.size = NSMakeSize(16, 16);
    item.image = image;
  }
  if (command.shortcut && !target.popup) {
    Equivalent(item, *command.shortcut);
  }
  return item;
}

bool Fill(NSMenu *parent, const Menu &menu, DuneMenuTarget *target, NSMutableDictionary *roles) {
  parent.autoenablesItems = NO;
  for (const auto &entry : menu) {
    if (entry.command) {
      const auto *command = FindCommand(entry.command, target.owner);
      if (!command) {
        return false;
      }
      auto *item = Leaf(*command, target);
      if (!item) {
        return false;
      }
      if (roles && command->role != CommandRole::Action) {
        roles[@(std::to_underlying(command->role))] = item;
      } else {
        [parent addItem:item];
      }
    } else if (!entry.children.empty()) {
      auto *label = Title(entry.label);
      if (!label) {
        return false;
      }
      auto *child = [[NSMenu alloc] initWithTitle:label];
      if (!Fill(child, entry.children, target, roles)) {
        return false;
      }
      if (child.numberOfItems) {
        [parent addItemWithTitle:child.title action:nil keyEquivalent:@""].submenu = child;
      }
    } else {
      [parent addItem:NSMenuItem.separatorItem];
    }
  }
  return true;
}
} // namespace

void FocusBar(WindowPeer &owner, bool focused) {
  if (focused && owner.nativeBar) {
    if (!active) {
      hostMenu = NSApp.mainMenu;
    }
    active = &owner;
    NSApp.mainMenu = owner.nativeBar->menu;
  } else if (active == &owner) {
    if (NSApp.mainMenu == owner.nativeBar->menu) {
      NSApp.mainMenu = hostMenu;
    }
    active = nullptr;
    hostMenu = nil;
  }
}

Status InstallBar(WindowPeer &owner, const Menu &menu) {
  @autoreleasepool {
    std::shared_ptr<NativeMenu> next;
    if (!menu.empty()) {
      next = std::make_shared<NativeMenu>();
      next->target.owner = &owner;
      auto *roles = [NSMutableDictionary dictionary];
      auto *app = [[NSMenu alloc] initWithTitle:NSProcessInfo.processInfo.processName];
      app.autoenablesItems = NO;
      [next->menu addItemWithTitle:app.title action:nil keyEquivalent:@""].submenu = app;
      if (!Fill(next->menu, menu, next->target, roles)) {
        return PlatformError("Cannot create native menu items");
      }
      for (auto role : { CommandRole::About, CommandRole::Settings, CommandRole::Quit }) {
        if (NSMenuItem *item = roles[@(std::to_underlying(role))]) {
          if (app.numberOfItems) {
            [app addItem:NSMenuItem.separatorItem];
          }
          [app addItem:item];
        }
      }
      if (!roles[@(std::to_underlying(CommandRole::Quit))]) {
        if (app.numberOfItems) {
          [app addItem:NSMenuItem.separatorItem];
        }
        auto *quit = [app addItemWithTitle:[@"Quit " stringByAppendingString:app.title]
                                    action:@selector(requestQuit:)
                             keyEquivalent:@"q"];
        quit.target = next->target;
      }
    }
    const bool focused = active == &owner || owner.ObserveState().focused;
    FocusBar(owner, false);
    owner.nativeBar = std::move(next);
    if (focused) {
      FocusBar(owner, true);
    }
    return {};
  }
}

void DestroyMenus(WindowPeer &owner) {
  FocusBar(owner, false);
  owner.nativeBar.reset();
  if (owner.popup) {
    owner.popup->target.owner = nullptr;
    [owner.popup->menu cancelTracking];
    owner.popup.reset();
  }
}

Status PopupMenu(WindowPeer *owner, const Menu &menu, void *native, Point2f position) {
  @autoreleasepool {
    if (owner && owner->popup) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Already tracking a popup" });
    }
    auto popup = std::make_shared<NativeMenu>();
    popup->target.owner = owner;
    popup->target.popup = YES;
    if (!Fill(popup->menu, menu, popup->target, nil)) {
      return PlatformError("Cannot build popup menu");
    }
    if (owner) {
      native = std::get<AppKitHandle>(owner->Handle()).view;
      owner->popup = popup;
    }
    [popup->menu popUpMenuPositioningItem:nil
                               atLocation:NSMakePoint(position.x, position.y)
                                   inView:(__bridge NSView *)native];
    if (owner) {
      if (!popup->target.owner) {
        return {};
      }
      owner->popup.reset();
    }
    if (auto id = popup->target.selection) {
      return InvokeCommand(owner, id);
    }
    return {};
  }
}
} // namespace dune::detail

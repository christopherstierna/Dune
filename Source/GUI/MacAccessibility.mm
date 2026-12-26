#include "Accessibility.hpp"

#import <AppKit/AppKit.h>

@interface DuneGUIElement : NSAccessibilityElement {
@public
  std::weak_ptr<dune::detail::GUIActions> actions;
  dune::GUIElement element;
}
@end

@implementation DuneGUIElement
- (BOOL)send:(dune::GUIAction)action {
  auto queue = actions.lock();
  return queue && queue->Send(element, action);
}
- (BOOL)accessibilityPerformPress {
  return [self send:dune::GUIAction::Activate];
}
- (BOOL)accessibilityPerformIncrement {
  return [self send:dune::GUIAction::Increment];
}
- (BOOL)accessibilityPerformDecrement {
  return [self send:dune::GUIAction::Decrement];
}
- (BOOL)accessibilityPerformCancel {
  return [self send:dune::GUIAction::Dismiss];
}
- (BOOL)isAccessibilityFocused {
  return element.focused;
}
- (void)setAccessibilityFocused:(BOOL)focused {
  if (focused && !element.focused) {
    [self send:dune::GUIAction::Focus];
  }
}
- (BOOL)isAccessibilitySelectorAllowed:(SEL)selector {
  using dune::GUIAction;
  if (selector == @selector(accessibilityPerformPress)) {
    return element.actions.Contains(GUIAction::Activate);
  }
  if (selector == @selector(accessibilityPerformIncrement)) {
    return element.actions.Contains(GUIAction::Increment);
  }
  if (selector == @selector(accessibilityPerformDecrement)) {
    return element.actions.Contains(GUIAction::Decrement);
  }
  if (selector == @selector(accessibilityPerformCancel)) {
    return element.actions.Contains(GUIAction::Dismiss);
  }
  if (selector == @selector(setAccessibilityFocused:)) {
    return element.actions.Contains(GUIAction::Focus);
  }
  return [super isAccessibilitySelectorAllowed:selector];
}
@end

namespace dune::detail {
namespace {
NSAccessibilityRole Role(GUIRole role) {
  switch (role) {
  case GUIRole::Label:
    return NSAccessibilityStaticTextRole;
  case GUIRole::Image:
    return NSAccessibilityImageRole;
  case GUIRole::Checkbox:
  case GUIRole::Switch:
    return NSAccessibilityCheckBoxRole;
  case GUIRole::Radio:
  case GUIRole::Tab:
    return NSAccessibilityRadioButtonRole;
  case GUIRole::Slider:
    return NSAccessibilitySliderRole;
  case GUIRole::SpinButton:
    return NSAccessibilityIncrementorRole;
  case GUIRole::Progress:
    return NSAccessibilityProgressIndicatorRole;
  case GUIRole::Search:
  case GUIRole::Password:
  case GUIRole::TextField:
    return NSAccessibilityTextFieldRole;
  case GUIRole::Scroll:
    return NSAccessibilityScrollAreaRole;
  case GUIRole::Splitter:
    return NSAccessibilitySplitterRole;
  case GUIRole::Combo:
    return NSAccessibilityPopUpButtonRole;
  case GUIRole::List:
    return NSAccessibilityListRole;
  case GUIRole::ListItem:
  case GUIRole::TreeItem:
    return NSAccessibilityRowRole;
  case GUIRole::Table:
    return NSAccessibilityTableRole;
  case GUIRole::Column:
    return NSAccessibilityColumnRole;
  case GUIRole::MenuBar:
    return NSAccessibilityMenuBarRole;
  case GUIRole::MenuItem:
    return NSAccessibilityMenuItemRole;
  case GUIRole::ToolBar:
    return NSAccessibilityToolbarRole;
  case GUIRole::Button:
  case GUIRole::Pin:
  case GUIRole::Node:
    return NSAccessibilityButtonRole;
  default:
    return NSAccessibilityGroupRole;
  }
}

struct MacBridge final : GUIBridge {
  NSView *__weak view;
  std::weak_ptr<GUIActions> actions;
  NSArray *original;
  NSAccessibilityRole role;
  BOOL wasElement;
  NSMutableDictionary<NSNumber *, DuneGUIElement *> *items = [NSMutableDictionary dictionary];
  GUIId focus{};

  MacBridge(NSView *view, const std::shared_ptr<GUIActions> &actions)
      : view(view), actions(actions), original(view.accessibilityChildren), role(view.accessibilityRole),
        wasElement(view.isAccessibilityElement) {
    view.accessibilityElement = YES;
    view.accessibilityRole = NSAccessibilityGroupRole;
  }
  ~MacBridge() override {
    NSView *owner = view;
    owner.accessibilityChildren = original;
    owner.accessibilityRole = role;
    owner.accessibilityElement = wasElement;
  }
  std::expected<void, Error> Publish(const GUIFrame &frame) override {
    NSView *owner = view;
    if (!owner.window) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "GUI owner has closed" });
    }
    auto children = [NSMutableArray arrayWithCapacity:frame.elements.size()];
    auto current = [NSMutableDictionary<NSNumber *, DuneGUIElement *> dictionary];
    bool changed = false;
    for (const auto &e : frame.elements) {
      DuneGUIElement *child = e.id ? items[@(e.id)] : nil;
      bool updated = child && (child->element.value != e.value || child->element.selected != e.selected);
      if (!child) {
        child = [DuneGUIElement new];
        child->actions = actions;
        child.accessibilityParent = owner;
        changed |= e.id != 0;
      }
      if (e.id) {
        current[@(e.id)] = child;
      }
      child->element = e;
      child.accessibilityRole = Role(e.role);
      child.accessibilitySubrole = e.role == GUIRole::Password ? NSAccessibilitySecureTextFieldSubrole
                                   : e.role == GUIRole::Search ? NSAccessibilitySearchFieldSubrole
                                                               : nil;
      child.accessibilityLabel = [NSString stringWithUTF8String:e.name.c_str()];
      child.accessibilityValue = [NSString stringWithUTF8String:e.value.c_str()];
      if (e.role == GUIRole::Checkbox || e.role == GUIRole::Switch || e.role == GUIRole::Radio ||
          e.role == GUIRole::Tab) {
        child.accessibilityValue = @(e.selected);
      }
      child.accessibilityEnabled = !e.disabled;
      child.accessibilitySelected = e.selected;
      child.accessibilityExpanded = e.expanded;
      auto r = e.bounds;
      auto local = NSMakeRect(r.x, r.y, r.width, r.height);
      child.accessibilityFrame = [owner.window convertRectToScreen:[owner convertRect:local toView:nil]];
      [children addObject:child];
      if (updated) {
        NSAccessibilityPostNotification(child, NSAccessibilityValueChangedNotification);
      }
    }
    for (NSNumber *key in items) {
      if (!current[key]) {
        DuneGUIElement *old = items[key];
        old->actions.reset();
        NSAccessibilityPostNotification(old, NSAccessibilityUIElementDestroyedNotification);
        changed = true;
      }
    }
    owner.accessibilityChildren = children;
    items = current;
    if (changed) {
      NSAccessibilityPostNotification(owner, NSAccessibilityLayoutChangedNotification);
    }
    if (frame.focus != focus) {
      focus = frame.focus;
      id target = items[@(focus)];
      NSAccessibilityPostNotification(target ? target : owner,
                                      NSAccessibilityFocusedUIElementChangedNotification);
    }
    return {};
  }
};
} // namespace

std::expected<std::unique_ptr<GUIBridge>, Error> OpenGUIBridge(Window &window,
                                                               const std::shared_ptr<GUIActions> &actions) {
  auto handle = window.Handle();
  const auto *appkit = std::get_if<AppKitHandle>(&handle);
  if (!appkit || ![NSThread isMainThread]) {
    return std::unexpected(Error{ ErrorCode::InvalidState,
                                  "GUI accessibility requires a live AppKit window on the main thread" });
  }
  return std::make_unique<MacBridge>((__bridge NSView *)appkit->view, actions);
}
} // namespace dune::detail

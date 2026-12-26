#include "Commands.hpp"
#include "CursorImage.hpp"
#include "KeyMapping.hpp"
#include "MacImage.hpp"
#include "Peer.hpp"
#include "Pointer.hpp"

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace dune;

namespace {
void RequireMainThread() {
  if (![NSThread isMainThread]) {
    throw std::logic_error("AppKit requires the main thread");
  }
}

NSString *String(std::string_view text) {
  return [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
}

std::string Text(id value) {
  NSString *string = [value isKindOfClass:NSAttributedString.class] ? [value string] : value;
  if (!string) {
    return {};
  }
  const char *data = string.UTF8String;
  return data ? std::string(data, [string lengthOfBytesUsingEncoding:NSUTF8StringEncoding]) : std::string{};
}

CGFloat DesktopTop() {
  return NSMaxY(NSScreen.screens.firstObject.frame);
}

Point2i Origin(NSRect rect) {
  return { static_cast<int>(std::lround(NSMinX(rect))),
           static_cast<int>(std::lround(DesktopTop() - NSMaxY(rect))) };
}

Size2u Dimensions(NSRect rect) {
  return { static_cast<unsigned>(std::lround(rect.size.width)),
           static_cast<unsigned>(std::lround(rect.size.height)) };
}

Flags<Modifier> Modifiers(NSEvent *event) {
  const auto flags = event.modifierFlags;
  Flags<Modifier> result;
  result.Set(Modifier::Shift, flags & NSEventModifierFlagShift);
  result.Set(Modifier::Control, flags & NSEventModifierFlagControl);
  result.Set(Modifier::Alt, flags & NSEventModifierFlagOption);
  result.Set(Modifier::Super, flags & NSEventModifierFlagCommand);
  result.Set(Modifier::CapsLock, flags & NSEventModifierFlagCapsLock);
  return result;
}

EventKey KeyboardEvent(NSEvent *event, bool pressed) {
  NSString *characters = event.charactersIgnoringModifiers;
  std::uint32_t key = characters.length ? [characters characterAtIndex:0] : 0;
  if (characters.length > 1 && CFStringIsSurrogateHighCharacter(key)) {
    key = CFStringGetLongCharacterForSurrogatePair(key, [characters characterAtIndex:1]);
  }
  const auto physical = detail::ApplePosition(event.keyCode);
  auto symbol = key;
  // charactersIgnoringModifiers still applies Shift. Resolve the base layout
  // without affecting composition or replacing the legacy native scalar.
  if (event.modifierFlags & NSEventModifierFlagShift) {
    if (@available(macOS 10.15, *)) {
      NSString *base = [event charactersByApplyingModifiers:0];
      if (base.length == 1) {
        symbol = [base characterAtIndex:0];
      }
    }
  }
  return { event.keyCode,
           key,
           Modifiers(event),
           pressed,
           static_cast<bool>(event.isARepeat),
           detail::AppleKey(physical, symbol),
           physical };
}

NSInteger clipboardRevision{};

NSEvent *WakeMessage() {
  static NSEvent *event = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                             location:NSZeroPoint
                                        modifierFlags:0
                                            timestamp:0
                                         windowNumber:0
                                              context:nil
                                              subtype:0
                                                data1:0
                                                data2:0];
  return event;
}
} // namespace

@interface DuneApplicationDelegate : NSObject <NSApplicationDelegate>
@end

@implementation DuneApplicationDelegate
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
  detail::EmitGlobal(EventQuit{});
  return NSTerminateCancel;
}
@end

@interface DuneWindow : NSWindow
@end
// AppKit retains the view through the window. Clear its C++ backpointer before
// closing because queued Objective-C messages may still retain the view.
@interface DuneView : NSView <NSWindowDelegate, NSTextInputClient>
@property(nonatomic, assign) detail::WindowPeer *peer;
@property(nonatomic, strong) NSCursor *cursor;
@property(nonatomic, copy) NSString *marked;
@property(nonatomic) NSRange selection;
@property(nonatomic) BOOL fullscreenTransition;
@property(nonatomic) BOOL confined;
@property(nonatomic) NSRect candidate;
@property(nonatomic) NSPoint confinedPosition;
@property(nonatomic) HitTest frameAction;
@property(nonatomic) NSRect frameStart;
@property(nonatomic) NSPoint pressScreen;
@property(nonatomic) BOOL relative;
- (BOOL)beginFramePress:(NSEvent *)event;
- (NSPoint)bounded:(NSPoint)point;
- (BOOL)placeCursor;
- (void)keepInside;
@end

@implementation DuneWindow
- (BOOL)canBecomeKeyWindow {
  return YES;
}
- (BOOL)canBecomeMainWindow {
  return YES;
}
// NSWindow may claim a corner press before its content view receives mouseDown:.
// Only intercept custom frame gestures. Keep client clicks and the native frame on AppKit's path.
- (void)sendEvent:(NSEvent *)event {
  if ([self.contentView isKindOfClass:DuneView.class]) {
    auto *view = (DuneView *)self.contentView;
    if (event.type == NSEventTypeLeftMouseDown && [view beginFramePress:event]) {
      return;
    }
    if (view.frameAction != HitTest::Client) {
      if (event.type == NSEventTypeLeftMouseDragged) {
        [view mouseDragged:event];
        return;
      }
      if (event.type == NSEventTypeLeftMouseUp) {
        [view mouseUp:event];
        return;
      }
    }
  }
  [super sendEvent:event];
}
@end

@implementation DuneView
- (BOOL)isFlipped {
  return YES;
}
- (BOOL)acceptsFirstResponder {
  return YES;
}

- (void)emit:(Event::Payload)payload {
  if (self.peer) {
    self.peer->Emit(std::move(payload));
  }
}

- (BOOL)windowShouldClose:(NSWindow *)sender {
  [self emit:EventWindowCloseRequest{}];
  return NO;
}
- (void)windowDidExpose:(NSNotification *)notification {
  [self emit:EventWindowExposed{}];
}
- (void)windowDidChangeOcclusionState:(NSNotification *)notification {
  if (self.window.occlusionState & NSWindowOcclusionStateVisible) {
    [self emit:EventWindowExposed{}];
  }
}
- (void)windowDidMiniaturize:(NSNotification *)notification {
  if (self.peer) {
    self.peer->UpdateMinimized(true);
  }
}
- (void)windowDidDeminiaturize:(NSNotification *)notification {
  if (self.peer) {
    self.peer->UpdateMinimized(false);
  }
}
// The fullscreen style bit changes during the animation. Do not rebuild
// the window's frame until AppKit finishes the transition in either direction.
- (void)windowWillEnterFullScreen:(NSNotification *)notification {
  self.fullscreenTransition = YES;
}
- (void)windowDidEnterFullScreen:(NSNotification *)notification {
  self.fullscreenTransition = NO;
}
- (void)windowDidFailToEnterFullScreen:(NSWindow *)window {
  self.fullscreenTransition = NO;
}
- (void)windowWillExitFullScreen:(NSNotification *)notification {
  self.fullscreenTransition = YES;
}
- (void)windowDidExitFullScreen:(NSNotification *)notification {
  self.fullscreenTransition = NO;
}
- (void)windowDidFailToExitFullScreen:(NSWindow *)window {
  self.fullscreenTransition = NO;
}
- (void)rebasePointer {
  if (self.confined) {
    self.confinedPosition = [self bounded:[self convertPoint:self.window.mouseLocationOutsideOfEventStream
                                                    fromView:nil]];
    [self keepInside];
  }
}
- (void)windowDidResize:(NSNotification *)notification {
  [self rebasePointer];
  [self emit:EventWindowResized{ Dimensions(self.bounds),
                                 Dimensions([self convertRectToBacking:self.bounds]) }];
}
- (void)windowDidMove:(NSNotification *)notification {
  [self rebasePointer];
  [self emit:EventWindowMoved{ Origin(self.window.frame) }];
}
- (void)windowDidChangeBackingProperties:(NSNotification *)notification {
  [self emit:EventScaleChanged{ static_cast<float>(self.window.backingScaleFactor) }];
  [self windowDidResize:notification];
}
- (void)windowDidBecomeKey:(NSNotification *)notification {
  if (self.peer) {
    detail::FocusBar(*self.peer, true);
  }
  [self emit:EventFocus{ true }];
}
- (void)windowDidResignKey:(NSNotification *)notification {
  self.frameAction = HitTest::Client;
  if (self.peer) {
    detail::FocusBar(*self.peer, false);
    (void)self.peer->SetRelativeMouse(false);
    (void)self.peer->SetCursorConfined(false);
    if (self.peer->IsExclusiveFullscreen()) {
      (void)self.peer->SetExclusiveFullscreen(std::nullopt);
    }
  }
  [self unmarkText];
  [self emit:EventFocus{ false }];
}

- (void)keyDown:(NSEvent *)event {
  const auto key = KeyboardEvent(event, true);
  if (self.peer && detail::DispatchShortcut(*self.peer, key)) {
    return;
  }
  [self emit:key];
  if ((event.modifierFlags & NSEventModifierFlagCommand) &&
      [event.charactersIgnoringModifiers isEqualToString:@"q"]) {
    detail::EmitGlobal(EventQuit{});
  } else {
    [self interpretKeyEvents:@[ event ]];
  }
}
- (void)keyUp:(NSEvent *)event {
  [self emit:KeyboardEvent(event, false)];
}
- (void)flagsChanged:(NSEvent *)event {
  const bool pressed = CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, event.keyCode);
  const auto position = detail::ApplePosition(event.keyCode);
  [self emit:EventKey{ event.keyCode, 0, Modifiers(event), pressed, false, static_cast<Key>(position),
                       position }];
}

- (void)insertText:(id)value replacementRange:(NSRange)range {
  [self unmarkText];
  [self emit:EventText{ Text(value) }];
}
- (void)setMarkedText:(id)value selectedRange:(NSRange)range replacementRange:(NSRange)replacement {
  self.marked = [value isKindOfClass:NSAttributedString.class] ? [value string] : value;
  self.selection = range;
  [self emit:EventComposition{ Text(self.marked) }];
}
- (void)unmarkText {
  if (self.marked.length) {
    self.marked = nil;
    self.selection = NSMakeRange(NSNotFound, 0);
    [self emit:EventComposition{}];
  }
}
- (BOOL)hasMarkedText {
  return self.marked.length != 0;
}
- (NSRange)markedRange {
  return self.hasMarkedText ? NSMakeRange(0, self.marked.length) : NSMakeRange(NSNotFound, 0);
}
- (NSRange)selectedRange {
  return self.hasMarkedText ? self.selection : NSMakeRange(NSNotFound, 0);
}
- (NSArray<NSAttributedStringKey> *)validAttributesForMarkedText {
  return @[];
}
- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)range
                                                actualRange:(NSRangePointer)actual {
  if (!self.hasMarkedText || range.location > self.marked.length ||
      range.length > self.marked.length - range.location) {
    return nil;
  }
  if (actual) {
    *actual = range;
  }
  return [[NSAttributedString alloc] initWithString:[self.marked substringWithRange:range]];
}
- (NSUInteger)characterIndexForPoint:(NSPoint)point {
  return NSNotFound;
}
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual {
  if (actual) {
    *actual = self.markedRange;
  }
  return [self.window convertRectToScreen:[self convertRect:self.candidate toView:nil]];
}
- (void)doCommandBySelector:(SEL)selector {
  // Editing commands are handled by the client's key event stream.
}

- (void)resetCursorRects {
  [self addCursorRect:self.bounds cursor:self.cursor ? self.cursor : NSCursor.arrowCursor];
}
// Keep system acceleration and display scaling. The relative mode alone
// dissociates the pointer. Never integrate device deltas into absolute positions.
- (NSPoint)bounded:(NSPoint)point {
  const auto size = self.bounds.size;
  const auto p = detail::ConfinedPoint({ point.x, point.y }, { size.width, size.height },
                                       self.window.backingScaleFactor);
  return NSMakePoint(p.x, p.y);
}
- (BOOL)placeCursor {
  if (NSIsEmptyRect(self.bounds)) {
    return NO;
  }
  const auto current = [self convertPoint:self.window.mouseLocationOutsideOfEventStream fromView:nil];
  const auto point = [self bounded:current];
  if (NSEqualPoints(point, current)) {
    return YES;
  }
  const auto screen = [self.window convertPointToScreen:[self convertPoint:point toView:nil]];
  if (CGWarpMouseCursorPosition(CGPointMake(screen.x, DesktopTop() - screen.y)) != kCGErrorSuccess) {
    return NO;
  }
  self.confinedPosition = point;
  return YES;
}
- (void)keepInside {
  if (self.confined && self.peer && self.window.keyWindow && ![self placeCursor]) {
    (void)self.peer->SetCursorConfined(false);
  }
}
- (void)mouseExited:(NSEvent *)event {
  [self keepInside];
}
- (Point2f)point:(NSEvent *)event {
  auto point = [self convertPoint:event.locationInWindow fromView:nil];
  if (self.confined) {
    point = [self bounded:point];
  }
  return { static_cast<float>(point.x), static_cast<float>(point.y) };
}
- (void)mouseMoved:(NSEvent *)event {
  const auto point = [self point:event];
  Vector2f delta{ static_cast<float>(event.deltaX), static_cast<float>(event.deltaY) };
  if (self.confined) {
    delta = point - Point2f{ static_cast<float>(self.confinedPosition.x),
                             static_cast<float>(self.confinedPosition.y) };
    self.confinedPosition = NSMakePoint(point.x, point.y);
    [self keepInside];
  }
  [self emit:EventMouseMoved{ point, delta }];
}
- (void)mouseDragged:(NSEvent *)event {
  if (self.frameAction != HitTest::Client) {
    const auto screen = [self.window convertPointToScreen:event.locationInWindow];
    const auto rect = self.frameStart;
    if (self.frameAction == HitTest::Drag) {
      // AppKit normally consumes the drag. Some event sources continue delivering it locally.
      [self.window setFrameOrigin:NSMakePoint(rect.origin.x + screen.x - self.pressScreen.x,
                                              rect.origin.y + screen.y - self.pressScreen.y)];
    } else {
      const auto minimum = self.window.contentMinSize;
      const auto maximum = self.window.contentMaxSize;
      const auto aspect = self.window.contentAspectRatio;
      const auto next = detail::ResizeFrame(
          { NSMinX(rect), -NSMaxY(rect), rect.size.width, rect.size.height }, self.frameAction,
          { screen.x - self.pressScreen.x, self.pressScreen.y - screen.y }, { minimum.width, minimum.height },
          { maximum.width, maximum.height }, { aspect.width, aspect.height });
      const auto content = NSMakeRect(next.x, -next.y - next.height, next.width, next.height);
      [self.window setFrame:[self.window frameRectForContentRect:content] display:YES];
    }
    return;
  }
  [self mouseMoved:event];
}
- (void)rightMouseDragged:(NSEvent *)event {
  [self mouseMoved:event];
}
- (void)otherMouseDragged:(NSEvent *)event {
  [self mouseMoved:event];
}

- (void)button:(NSEvent *)event pressed:(bool)pressed {
  auto button = static_cast<MouseButton>(std::min<NSInteger>(event.buttonNumber, 5));
  [self emit:EventMouseButton{ button, pressed, [self point:event] }];
}
- (BOOL)beginFramePress:(NSEvent *)event {
  self.frameAction = HitTest::Client;
  if (!self.peer || !self.peer->hitTest || self.confined || self.relative || self.fullscreenTransition ||
      (self.window.styleMask & NSWindowStyleMaskFullScreen) || self.peer->IsExclusiveFullscreen()) {
    return NO;
  }
  const auto point = [self point:event];
  if (!NSPointInRect(NSMakePoint(point.x, point.y), self.bounds)) {
    return NO;
  }
  const auto hit = self.peer->Classify(point);
  if (hit == HitTest::Client) {
    return NO;
  }
  self.frameAction = hit;
  self.pressScreen = [self.window convertPointToScreen:event.locationInWindow];
  if (hit == HitTest::Drag) {
    self.frameStart = self.window.frame;
    [self.window performWindowDragWithEvent:event];
  } else {
    self.frameStart = [self.window contentRectForFrameRect:self.window.frame];
  }
  return YES;
}
- (void)mouseDown:(NSEvent *)event {
  [self button:event pressed:true];
}
- (void)mouseUp:(NSEvent *)event {
  if (event.buttonNumber == 0 && self.frameAction != HitTest::Client) {
    self.frameAction = HitTest::Client;
    return;
  }
  [self button:event pressed:false];
}
- (void)rightMouseDown:(NSEvent *)event {
  [self mouseDown:event];
}
- (void)rightMouseUp:(NSEvent *)event {
  [self mouseUp:event];
}
- (void)otherMouseDown:(NSEvent *)event {
  [self mouseDown:event];
}
- (void)otherMouseUp:(NSEvent *)event {
  [self mouseUp:event];
}
- (void)scrollWheel:(NSEvent *)event {
  [self emit:EventScroll{
                 { static_cast<float>(event.scrollingDeltaX), static_cast<float>(event.scrollingDeltaY) },
                 static_cast<bool>(event.hasPreciseScrollingDeltas) }];
}

- (void)touches:(NSEvent *)event phase:(NSTouchPhase)phase state:(TouchPhase)state {
  for (NSTouch *touch in [event touchesMatchingPhase:phase inView:self]) {
    const auto position = touch.normalizedPosition;
    auto contact = reinterpret_cast<std::uintptr_t>((__bridge void *)touch.identity);
    [self emit:EventTouch{ contact,
                           state,
                           { static_cast<float>(position.x), static_cast<float>(1 - position.y) },
                           touch.type == NSTouchTypeIndirect }];
  }
}
- (void)touchesBeganWithEvent:(NSEvent *)event {
  [self touches:event phase:NSTouchPhaseBegan state:TouchPhase::Began];
}
- (void)touchesMovedWithEvent:(NSEvent *)event {
  [self touches:event phase:NSTouchPhaseMoved state:TouchPhase::Moved];
}
- (void)touchesEndedWithEvent:(NSEvent *)event {
  [self touches:event phase:NSTouchPhaseEnded state:TouchPhase::Ended];
}
- (void)touchesCancelledWithEvent:(NSEvent *)event {
  [self touches:event phase:NSTouchPhaseCancelled state:TouchPhase::Cancelled];
}
- (void)tabletPoint:(NSEvent *)event {
  [self emit:EventPen{ [self point:event],
                       event.pressure,
                       { static_cast<float>(event.tilt.x), static_cast<float>(event.tilt.y) } }];
}

- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
  return sender.draggingSourceOperationMask & NSDragOperationCopy;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
  EventFilesDropped files;
  auto options = @{ NSPasteboardURLReadingFileURLsOnlyKey : @YES };
  for (NSURL *url in [sender.draggingPasteboard readObjectsForClasses:@[ NSURL.class ] options:options]) {
    if (url.fileSystemRepresentation) {
      files.paths.emplace_back(url.fileSystemRepresentation);
    }
  }
  if (files.paths.empty()) {
    return NO;
  }
  [self emit:std::move(files)];
  return YES;
}
@end

namespace dune {
namespace {
void Initialize() {
  RequireMainThread();
  static const bool initialized = [] {
    const bool owned = NSApp == nil;
    [NSApplication sharedApplication];
    if (owned) {
      static DuneApplicationDelegate *delegate = [DuneApplicationDelegate new];
      NSApp.delegate = delegate;
      [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
      [NSApp finishLaunching];
    }
    return true;
  }();
  (void)initialized;
}

class Observers {
public:
  Observers() {
    NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
    screens = [center addObserverForName:NSApplicationDidChangeScreenParametersNotification
                                  object:NSApp
                                   queue:nil
                              usingBlock:^(NSNotification *) {
                                detail::EmitGlobal(EventMonitorsChanged{});
                              }];
    foreground = [center addObserverForName:NSApplicationDidBecomeActiveNotification
                                     object:NSApp
                                      queue:nil
                                 usingBlock:^(NSNotification *) {
                                   detail::EmitGlobal(EventActivation{ true });
                                 }];
    background = [center addObserverForName:NSApplicationDidResignActiveNotification
                                     object:NSApp
                                      queue:nil
                                 usingBlock:^(NSNotification *) {
                                   detail::EmitGlobal(EventActivation{ false });
                                 }];
  }
  ~Observers() {
    [NSNotificationCenter.defaultCenter removeObserver:screens];
    [NSNotificationCenter.defaultCenter removeObserver:foreground];
    [NSNotificationCenter.defaultCenter removeObserver:background];
  }

private:
  id screens, foreground, background;
};

std::shared_ptr<Observers> Observe() {
  static std::weak_ptr<Observers> weak;
  auto active = weak.lock();
  if (!active) {
    active = std::make_shared<Observers>();
    weak = active;
  }
  return active;
}

class AppKitPeer final : public detail::WindowPeer {
  static constexpr NSWindowStyleMask decorations =
      NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskMiniaturizable;

public:
  explicit AppKitPeer(const WindowConfig &config) {
    NSWindowStyleMask style = config.borderless ? NSWindowStyleMaskBorderless : decorations;
    if (config.resizable) {
      style |= NSWindowStyleMaskResizable;
    }

    auto rect = NSMakeRect(0, 0, config.size.x, config.size.y);
    window = [[DuneWindow alloc] initWithContentRect:rect
                                           styleMask:style
                                             backing:NSBackingStoreBuffered
                                               defer:NO];
    view = [[DuneView alloc] initWithFrame:rect];
    if (!window || !view) {
      throw std::runtime_error("Unable to create AppKit window and view");
    }

    window.releasedWhenClosed = NO;
    window.title = String(config.title);
    window.acceptsMouseMovedEvents = YES;
    view.peer = this;
    view.candidate = NSMakeRect(0, 0, 1, 16);
    [view addTrackingArea:[[NSTrackingArea alloc]
                              initWithRect:NSZeroRect
                                   options:NSTrackingMouseEnteredAndExited | NSTrackingActiveInKeyWindow |
                                           NSTrackingInVisibleRect
                                     owner:view
                                  userInfo:nil]];
    view.allowedTouchTypes = NSTouchTypeMaskIndirect | NSTouchTypeMaskDirect;
    window.contentView = view;
    window.delegate = view;
    [view registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
    [window makeFirstResponder:view];
    [window center];
    if (config.opacity) {
      window.alphaValue = *config.opacity;
    }
    if (config.visible) {
      [window makeKeyAndOrderFront:nil];
    }
  }

  ~AppKitPeer() override {
    @autoreleasepool {
      DetachMenus(*this);
      DetachFamily();
      if (mouseOwner == this) {
        if (view.relative) {
          CGAssociateMouseAndMouseCursorPosition(true);
        }
        mouseOwner = nullptr;
      }
      view.confined = NO;
      view.peer = nullptr;
      if (!RestoreMode() && originalMode) {
        CGDisplayModeRelease(originalMode);
      }
      window.delegate = nil;
      [window close];
    }
  }
  NativeHandle Handle() const override {
    return AppKitHandle{ (__bridge void *)window, (__bridge void *)view };
  }
  WindowCapabilities Capabilities() const override {
    return { .position = true,
             .visibility = true,
             .sizeLimits = true,
             .opacity = true,
             .alwaysOnTop = true,
             .fullscreen = true,
             .cursor = true,
             .attention = true,
             .clipboard = true,
             .monitors = true,
             .fileDrop = true,
             .customCursor = true,
             .relativeMouse = true,
             .touch = true,
             .pen = true,
             .composition = true,
             .cursorConfinement = true,
             .decorations = true,
             .exclusiveFullscreen = true,
             .placement = true,
             .aspectRatio = (window.styleMask & NSWindowStyleMaskResizable) != 0,
             .parent = true,
             .minimizedState = true,
             .hitTest = true,
             .textInputRect = true,
             .menuBar = true,
             .contextMenu = true };
  }
  detail::Status SetTextInputRect(Rectf caret) override {
    view.candidate = NSMakeRect(caret.x, caret.y, caret.width, caret.height);
    [view.inputContext invalidateCharacterCoordinates];
    return {};
  }
  static bool CheckConfinement() {
    if (mouseOwner && mouseOwner->view.confined) {
      [mouseOwner->view keepInside];
      return true;
    }
    return false;
  }
  WindowState ObserveState() const override {
    return { bool(window.keyWindow), bool(window.visible), bool(window.miniaturized), bool(window.zoomed) };
  }
  std::expected<Recti, Error> FrameBounds() const override {
    const auto origin = Origin(window.frame);
    const auto size = Dimensions(window.frame);
    return Recti{ origin.x, origin.y, static_cast<int>(size.x), static_cast<int>(size.y) };
  }
  detail::Status SetAspect(std::optional<Size2u> ratio) override {
    window.contentAspectRatio = ratio ? NSMakeSize(ratio->x, ratio->y) : NSZeroSize;
    return {};
  }
  bool ChangeParent(detail::WindowPeer *next) noexcept override {
    [window.parentWindow removeChildWindow:window];
    if (next) {
      auto *owner = static_cast<AppKitPeer *>(next)->window;
      [owner addChildWindow:window ordered:NSWindowAbove];
    }
    return true;
  }
  Size2u Size() const override {
    return Dimensions(view.bounds);
  }
  Size2u FramebufferSize() const override {
    return Dimensions([view convertRectToBacking:view.bounds]);
  }
  float ContentScale() const override {
    return static_cast<float>(window.backingScaleFactor);
  }

  detail::Status SetTitle(std::string_view title) override {
    window.title = String(title);
    return {};
  }
  detail::Status SetSize(Size2u size) override {
    [window setContentSize:NSMakeSize(size.x, size.y)];
    return {};
  }
  detail::Status SetPosition(Point2i position) override {
    [window setFrameTopLeftPoint:NSMakePoint(position.x, DesktopTop() - position.y)];
    return {};
  }
  detail::Status SetVisible(bool visible) override {
    if (visible) {
      [window orderFront:nil];
    } else {
      if (!RestoreMode()) {
        return detail::PlatformError("Could not release the captured display");
      }
      [window orderOut:nil];
    }
    return {};
  }
  detail::Status SetSizeLimits(Size2u minimum, std::optional<Size2u> maximum) override {
    window.contentMinSize = NSMakeSize(minimum.x, minimum.y);
    window.contentMaxSize =
        maximum ? NSMakeSize(maximum->x, maximum->y) : NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    return {};
  }
  detail::Status SetOpacity(float opacity) override {
    window.alphaValue = opacity;
    return {};
  }
  detail::Status SetAlwaysOnTop(bool enabled) override {
    window.level = enabled ? NSFloatingWindowLevel : NSNormalWindowLevel;
    return {};
  }
  detail::Status SetFullscreen(bool enabled) override {
    if (enabled != static_cast<bool>(window.styleMask & NSWindowStyleMaskFullScreen)) {
      [window toggleFullScreen:nil];
    }
    return {};
  }
  detail::Status SetExclusiveFullscreen(std::optional<DisplayMode> mode) override {
    @autoreleasepool {
      if (switching) {
        return ModeConflict();
      }
      if (!mode) {
        if (!RestoreMode()) {
          return detail::PlatformError("Could not restore the previous Core Graphics display mode");
        }
        return {};
      }
      if (exclusiveOwner || !window.keyWindow || !window.visible || window.miniaturized ||
          window.inLiveResize || view.fullscreenTransition ||
          (window.styleMask & NSWindowStyleMaskFullScreen)) {
        return ModeConflict();
      }
      NSNumber *number = window.screen.deviceDescription[@"NSScreenNumber"];
      if (!number) {
        return ModeUnavailable();
      }
      const auto display = number.unsignedIntValue;
      __attribute__((objc_precise_lifetime)) NSArray *modes =
          CFBridgingRelease(CGDisplayCopyAllDisplayModes(display, nullptr));
      CGDisplayModeRef match{};
      for (NSObject *object in modes) {
        auto candidate = (__bridge CGDisplayModeRef)object;
        if (CGDisplayModeGetPixelWidth(candidate) == mode->pixels.x &&
            CGDisplayModeGetPixelHeight(candidate) == mode->pixels.y &&
            (!mode->refreshRate || mode->refreshRate == CGDisplayModeGetRefreshRate(candidate)) &&
            CGDisplayModeIsUsableForDesktopGUI(candidate)) {
          match = candidate;
          break;
        }
      }
      if (!match) {
        return ModeUnavailable();
      }

      originalMode = CGDisplayCopyDisplayMode(display);
      if (!originalMode || CGDisplayCapture(display) != kCGErrorSuccess) {
        if (originalMode) {
          CGDisplayModeRelease(originalMode);
          originalMode = nullptr;
        }
        return detail::PlatformError("Could not capture the display");
      }
      capturedDisplay = display;
      exclusiveOwner = this;
      switching = true;
      savedFrame = window.frame;
      savedStyle = window.styleMask;
      savedLevel = window.level;
      savedMin = window.contentMinSize;
      savedMax = window.contentMaxSize;
      if (CGDisplaySetDisplayMode(display, match, nullptr) != kCGErrorSuccess) {
        switching = false;
        RestoreMode();
        return detail::PlatformError("Core Graphics display mode change failed");
      }
      window.styleMask = NSWindowStyleMaskBorderless;
      window.contentMinSize = NSZeroSize;
      window.contentMaxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
      window.level = CGShieldingWindowLevel() + 1;
      const auto bounds = CGDisplayBounds(display);
      [window setFrame:NSMakeRect(CGRectGetMinX(bounds), DesktopTop() - CGRectGetMaxY(bounds),
                                  CGRectGetWidth(bounds), CGRectGetHeight(bounds))
               display:YES];
      [window makeFirstResponder:view];
      switching = false;
      if (!window.keyWindow) {
        RestoreMode();
        return ModeConflict();
      }
      return {};
    }
  }

  detail::Status SetDecorated(bool enabled) override {
    @autoreleasepool {
      const auto style = window.styleMask;
      if (IsExclusiveFullscreen() || view.fullscreenTransition || (style & NSWindowStyleMaskFullScreen) ||
          window.inLiveResize) {
        return std::unexpected(Error{ ErrorCode::InvalidState,
                                      "Cannot change AppKit decorations during fullscreen or live resize" });
      }
      if (enabled == static_cast<bool>(style & NSWindowStyleMaskTitled)) {
        return {};
      }

      // Changing style can rebuild the native frame. Preserve the client rect in
      // screen coordinates and restore keyboard input without activating a hidden window.
      const auto content = [window contentRectForFrameRect:window.frame];
      const auto minimum = window.contentMinSize;
      const auto maximum = window.contentMaxSize;
      NSString *title = window.title;
      const bool focused = window.firstResponder == view;
      window.styleMask = enabled ? style | decorations : style & ~decorations;
      window.title = title;
      window.contentMinSize = minimum;
      window.contentMaxSize = maximum;
      [window setFrame:[window frameRectForContentRect:content] display:YES];
      if (focused && window.firstResponder != view) {
        [window makeFirstResponder:view];
      }
      return {};
    }
  }
  detail::Status SetCursor(Cursor cursor) override {
    switch (cursor) {
    case Cursor::Arrow:
      view.cursor = NSCursor.arrowCursor;
      break;
    case Cursor::Text:
      view.cursor = NSCursor.IBeamCursor;
      break;
    case Cursor::Hand:
      view.cursor = NSCursor.pointingHandCursor;
      break;
    case Cursor::Crosshair:
      view.cursor = NSCursor.crosshairCursor;
      break;
    case Cursor::Grab:
      view.cursor = NSCursor.openHandCursor;
      break;
    case Cursor::Grabbing:
      view.cursor = NSCursor.closedHandCursor;
      break;
    case Cursor::NotAllowed:
      view.cursor = NSCursor.operationNotAllowedCursor;
      break;
    case Cursor::ResizeHorizontal:
      view.cursor = NSCursor.resizeLeftRightCursor;
      break;
    case Cursor::ResizeVertical:
      view.cursor = NSCursor.resizeUpDownCursor;
      break;
    case Cursor::ResizeNWSE:
    case Cursor::ResizeNESW:
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 150000
      if (@available(macOS 15.0, *)) {
        auto edge = cursor == Cursor::ResizeNWSE ? NSCursorFrameResizePositionTopLeft
                                                 : NSCursorFrameResizePositionTopRight;
        view.cursor = [NSCursor frameResizeCursorFromPosition:edge
                                                 inDirections:NSCursorFrameResizeDirectionsAll];
        break;
      }
#endif
      return detail::InstallShape(*this, cursor);
    case Cursor::Wait:
    case Cursor::Move:
    case Cursor::Help:
      return detail::InstallShape(*this, cursor);
    case Cursor::Hidden:
      view.cursor = [[NSCursor alloc] initWithImage:[[NSImage alloc] initWithSize:NSMakeSize(1, 1)]
                                            hotSpot:NSZeroPoint];
      break;
    }
    [window invalidateCursorRectsForView:view];
    return {};
  }
  detail::Status SetCustomCursor(std::span<const Color> pixels, Size2u size, Point2u hotspot) override {
    @autoreleasepool {
      NSImage *image = detail::MacImage(pixels, size);
      if (!image) {
        return detail::PlatformError("Custom cursor allocation failed");
      }
      NSCursor *cursor = [[NSCursor alloc] initWithImage:image hotSpot:NSMakePoint(hotspot.x, hotspot.y)];
      if (!cursor) {
        return detail::PlatformError("AppKit could not create the cursor");
      }
      view.cursor = cursor;
      [window invalidateCursorRectsForView:view];
      return {};
    }
  }

  detail::Status SetRelativeMouse(bool enabled) override {
    return Pointer(enabled, false);
  }

  detail::Status SetCursorConfined(bool enabled) override {
    return Pointer(enabled, true);
  }

  detail::Status Pointer(bool enabled, bool confine) {
    // Core Graphics association is session-wide. Never restore it for a different owner or mode.
    const bool owns = mouseOwner == this && confine == static_cast<bool>(view.confined);
    if (enabled == owns) {
      return {};
    }
    if (enabled && (!window.keyWindow || !window.visible || window.miniaturized || mouseOwner)) {
      return std::unexpected(
          Error{ ErrorCode::InvalidState, "Pointer mode requires exclusive keyboard focus" });
    }
    if (!confine && CGAssociateMouseAndMouseCursorPosition(!enabled) != kCGErrorSuccess) {
      return detail::PlatformError("Could not change mouse cursor association");
    }
    mouseOwner = enabled ? this : nullptr;
    view.confined = enabled && confine;
    view.relative = enabled && !confine;
    if (view.confined) {
      view.confinedPosition = [view bounded:[view convertPoint:window.mouseLocationOutsideOfEventStream
                                                      fromView:nil]];
      if (![view placeCursor]) {
        (void)Pointer(false, true);
        return detail::PlatformError("Cannot place the cursor inside this window");
      }
    }
    return {};
  }

  detail::Status Request(WindowAction action) override {
    switch (action) {
    case WindowAction::Focus:
      [window makeKeyAndOrderFront:nil];
      break;
    case WindowAction::Minimize:
      [window miniaturize:nil];
      break;
    case WindowAction::Maximize:
      if (!window.zoomed) {
        [window zoom:nil];
      }
      break;
    case WindowAction::Restore:
      if (window.miniaturized) {
        [window deminiaturize:nil];
      }
      if (window.zoomed) {
        [window zoom:nil];
      }
      break;
    case WindowAction::Attention:
      [NSApp requestUserAttention:NSInformationalRequest];
      break;
    }
    return {};
  }

private:
  bool RestoreMode() noexcept {
    if (!IsExclusiveFullscreen() || switching) {
      return true;
    }
    switching = true;
    const auto restored = CGDisplaySetDisplayMode(capturedDisplay, originalMode, nullptr);
    const auto released = CGDisplayRelease(capturedDisplay);
    if (released == kCGErrorSuccess || !CGDisplayIsOnline(capturedDisplay)) {
      CGDisplayModeRelease(originalMode);
      originalMode = nullptr;
      exclusiveOwner = nullptr;
    }
    window.level = savedLevel;
    window.styleMask = savedStyle;
    window.contentMinSize = savedMin;
    window.contentMaxSize = savedMax;
    [window setFrame:savedFrame display:YES];
    [window makeFirstResponder:view];
    switching = false;
    return released == kCGErrorSuccess && restored == kCGErrorSuccess;
  }

  bool switching{};
  NSRect savedFrame{};
  NSSize savedMin{}, savedMax{};
  NSWindowStyleMask savedStyle{};
  NSWindowLevel savedLevel{};
  CGDirectDisplayID capturedDisplay{};
  CGDisplayModeRef originalMode{};
  inline static AppKitPeer *mouseOwner = nullptr;
  std::shared_ptr<Observers> observers = Observe();
  DuneWindow *window;
  DuneView *view;
};
} // namespace

std::unique_ptr<detail::WindowPeer> detail::CreatePeer(const WindowConfig &config) {
  @autoreleasepool {
    Initialize();
    return std::make_unique<AppKitPeer>(config);
  }
}

void detail::PrepareWake() {
  if (!HasWindows()) {
    clipboardRevision = NSPasteboard.generalPasteboard.changeCount;
  }
  // Construct once on the main thread. The worker only posts the immutable event.
  if (!WakeMessage()) {
    throw std::runtime_error("Could not allocate the AppKit wake event");
  }
}

void detail::SignalWake() noexcept {
  @autoreleasepool {
    if (auto *event = WakeMessage()) {
      [NSApp postEvent:event atStart:YES];
    }
  }
}

void detail::Pump(bool block, Clock::time_point until) {
  @autoreleasepool {
    RequireMainThread();
    const auto revision = NSPasteboard.generalPasteboard.changeCount;
    if (revision != clipboardRevision) {
      clipboardRevision = revision;
      EmitGlobal(EventClipboardChanged{});
    }
    const bool controllers = SampleGamepads();
    const bool confining = AppKitPeer::CheckConfinement();
    // A stream of controller changes must still let the native window queue advance.
    // Wait only on the first attempt and drain any unrelated events without blocking.
    const bool wait = block && !Pending();
    const auto now = Clock::now();
    const auto interval =
        until > now ? std::min(controllers || confining ? 1.0 / 120 : 0.25, Seconds{ until - now }.count())
                    : 0.;
    NSDate *deadline =
        wait && interval > 0 ? [NSDate dateWithTimeIntervalSinceNow:interval] : NSDate.distantPast;
    for (unsigned count = 0; count < 64; ++count) {
      NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                          untilDate:deadline
                                             inMode:NSDefaultRunLoopMode
                                            dequeue:YES];
      if (!event || event == WakeMessage()) {
        break;
      }
      // Resolve before AppKit tries a menu equivalent. Command-modified releases
      // can otherwise be swallowed by NSApplication, leaving held keys behind.
      bool consumed = false;
      if ((event.type == NSEventTypeKeyDown || event.type == NSEventTypeKeyUp) &&
          [event.window.contentView isKindOfClass:DuneView.class]) {
        auto *view = (DuneView *)event.window.contentView;
        if (view.peer && event.window.firstResponder == view) {
          if (event.type == NSEventTypeKeyDown) {
            if (view.hasMarkedText && view.peer->nativeBar) {
              // NSApplication tries the bar's key equivalents before the first
              // responder. Keep the active input session in charge of this press.
              [view keyDown:event];
              consumed = true;
            } else {
              consumed = DispatchShortcut(*view.peer, KeyboardEvent(event, true));
            }
          } else if (view.peer->input.Pressed(event.keyCode) &&
                     (event.modifierFlags & NSEventModifierFlagCommand)) {
            [view keyUp:event];
            consumed = true;
          }
        }
      }
      if (!consumed) {
        [NSApp sendEvent:event];
      }
      [NSApp updateWindows];
      if (Pending()) {
        break;
      }
      deadline = NSDate.distantPast;
    }
  }
}

std::expected<std::vector<Monitor>, Error> Monitors() {
  @autoreleasepool {
    Initialize();
    std::vector<Monitor> monitors;
    for (NSScreen *screen in NSScreen.screens) {
      auto origin = Origin(screen.frame);
      auto size = Dimensions(screen.frame);
      NSNumber *number = screen.deviceDescription[@"NSScreenNumber"];
      auto mode = CGDisplayCopyDisplayMode(number.unsignedIntValue);
      auto rate = mode ? CGDisplayModeGetRefreshRate(mode) : 0;
      if (mode) {
        CGDisplayModeRelease(mode);
      }
      monitors.push_back({ Text(screen.localizedName),
                           { origin.x, origin.y, static_cast<int>(size.x), static_cast<int>(size.y) },
                           static_cast<float>(screen.backingScaleFactor),
                           rate,
                           monitors.empty(),
                           {} });
      // Transfer ownership to ARC before any vector growth that could throw.
      NSArray *modes = CFBridgingRelease(CGDisplayCopyAllDisplayModes(number.unsignedIntValue, nullptr));
      auto &choices = monitors.back().modes;
      for (id object in modes) {
        auto displayMode = (__bridge CGDisplayModeRef)object;
        const auto width = static_cast<unsigned>(CGDisplayModeGetPixelWidth(displayMode));
        const auto height = static_cast<unsigned>(CGDisplayModeGetPixelHeight(displayMode));
        const DisplayMode choice{ { width, height }, CGDisplayModeGetRefreshRate(displayMode) };
        if (width && height && std::ranges::find(choices, choice) == choices.end()) {
          choices.push_back(choice);
        }
      }
    }
    return monitors;
  }
}

std::expected<std::string, Error> ClipboardText() {
  @autoreleasepool {
    RequireMainThread();
    auto text = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
    if (!text) {
      return detail::PlatformError("Clipboard contains no text");
    }
    return Text(text);
  }
}

detail::Status SetClipboardText(std::string_view text) {
  @autoreleasepool {
    RequireMainThread();
    if (!detail::ValidText(text)) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid UTF-8 clipboard text" });
    }
    auto clipboard = NSPasteboard.generalPasteboard;
    [clipboard clearContents];
    if (![clipboard setString:String(text) forType:NSPasteboardTypeString]) {
      return detail::PlatformError("Clipboard write failed");
    }
    return {};
  }
}
} // namespace dune

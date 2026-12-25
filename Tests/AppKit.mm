#include "Check.hpp"

#import <AppKit/AppKit.h>

#include <Dune/Window.hpp>

// Exercise the responder's confined event path without claiming the desktop pointer.
@protocol TestPointerView <NSTextInputClient>
@property(nonatomic) BOOL confined;
@property(nonatomic) NSPoint confinedPosition;
@end

int main() {
  @autoreleasepool {
    dune::Window window{ dune::WindowConfig{
        .title = "Synthetic events", .size = { 400, 300 }, .visible = false, .opacity = .5f } };
    const auto handle = std::get<dune::AppKitHandle>(window.Handle());
    auto native = (__bridge NSWindow *)handle.window;
    auto view = (__bridge NSView<TestPointerView> *)handle.view;
    CHECK(native && view && view.window == native);
    CHECK(native.alphaValue == .5);
    CHECK(window.SetOpacity(1.f) && native.alphaValue == 1);

    CHECK(window.Capabilities().decorations);
    CHECK(window.Capabilities().cursorConfinement && window.Capabilities().exclusiveFullscreen);
    const auto hidden = window.SetExclusiveFullscreen(dune::DisplayMode{ { 800, 600 }, 0 });
    CHECK(!hidden && hidden.error().Code() == dune::ErrorCode::InvalidState);
    CHECK(!window.IsExclusiveFullscreen() && window.SetExclusiveFullscreen(std::nullopt));
    CHECK(window.SetSizeLimits({ 200, 150 }, dune::Size2u{ 600, 450 }));
    CHECK([native makeFirstResponder:view]);
    const auto content = [native contentRectForFrameRect:native.frame];
    const auto style = native.styleMask;
    for (bool enabled : { false, true }) {
      CHECK(window.SetDecorated(enabled));
      const auto current = std::get<dune::AppKitHandle>(window.Handle());
      CHECK(current.window == handle.window && current.view == handle.view);
      CHECK(native.contentView == view && view.window == native && native.firstResponder == view);
      CHECK(!native.visible && !native.keyWindow);
      CHECK(static_cast<bool>(native.styleMask & NSWindowStyleMaskTitled) == enabled);
      CHECK(native.styleMask & NSWindowStyleMaskResizable);
      CHECK(NSEqualRects([native contentRectForFrameRect:native.frame], content));
      CHECK(NSEqualSizes(native.contentMinSize, NSMakeSize(200, 150)));
      CHECK(NSEqualSizes(native.contentMaxSize, NSMakeSize(600, 450)));
      CHECK([native.title isEqualToString:@"Synthetic events"]);
    }
    CHECK(native.styleMask == style);

    // Simulate an interrupted transition without taking over the user's screen.
    auto entering = [NSNotification notificationWithName:NSWindowWillEnterFullScreenNotification
                                                  object:native];
    [native.delegate windowWillEnterFullScreen:entering];
    const auto blocked = window.SetDecorated(false);
    CHECK(!blocked && blocked.error().Code() == dune::ErrorCode::InvalidState);
    [native.delegate windowDidFailToEnterFullScreen:native];
    CHECK(window.SetDecorated(true));

    // Stay inside this test's own responder chain. Never inject system-wide input.
    [view setMarkedText:@"a" selectedRange:NSMakeRange(1, 0) replacementRange:NSMakeRange(NSNotFound, 0)];
    [view insertText:@"å🌊" replacementRange:NSMakeRange(NSNotFound, 0)];
    CHECK(!view.hasMarkedText);
    auto mouse = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown
                                    location:NSMakePoint(10, 250)
                               modifierFlags:0
                                   timestamp:0
                                windowNumber:native.windowNumber
                                     context:nil
                                 eventNumber:0
                                  clickCount:1
                                    pressure:1];
    CHECK(mouse);
    [view mouseDown:mouse];
    CHECK(window.Input().Pressed(dune::MouseButton::Left));
    CHECK(window.Input().MousePosition() == dune::Point2f{ 10, 50 });
    [view mouseUp:mouse];
    CHECK(!window.Input().Pressed(dune::MouseButton::Left));
    CHECK([native.delegate windowShouldClose:native] == NO);

    int step = 0;
    while (auto event = dune::PollEvent()) {
      if (event.Window() != window.Id()) {
        continue;
      }
      if (auto marked = event.GetIf<dune::EventComposition>()) {
        CHECK((step == 0 && marked->text == "a") || (step == 1 && marked->text.empty()));
        ++step;
      } else if (auto text = event.GetIf<dune::EventText>()) {
        CHECK(step == 2 && text->text == "å🌊");
        ++step;
      } else if (auto button = event.GetIf<dune::EventMouseButton>()) {
        CHECK(step == (button->pressed ? 3 : 4));
        ++step;
      } else if (event.IsType<dune::EventWindowCloseRequest>()) {
        CHECK(step == 5 && window.IsOpen());
        ++step;
      }
    }
    CHECK(step == 6);
    CHECK(!native.keyWindow && !native.visible);
    view.confinedPosition = NSMakePoint(10, 50);
    view.confined = YES;
    const auto motion = [&](NSPoint point, dune::Point2f position, dune::Vector2f delta) {
      auto event = [NSEvent mouseEventWithType:NSEventTypeMouseMoved
                                      location:NSMakePoint(point.x, 300 - point.y)
                                 modifierFlags:0
                                     timestamp:0
                                  windowNumber:native.windowNumber
                                       context:nil
                                   eventNumber:0
                                    clickCount:0
                                      pressure:0];
      CHECK(event);
      [view mouseMoved:event];
      auto next = dune::PollEvent();
      auto move = next.GetIf<dune::EventMouseMoved>();
      CHECK(move && move->position == position && move->delta == delta);
    };
    motion(NSMakePoint(12.5, 47), { 12.5f, 47 }, { 2.5f, -3 });
    motion(NSMakePoint(-10, 47), { 0, 47 }, { -12.5f, 0 });
    motion(NSMakePoint(-28, 47), { 0, 47 }, {});
    motion(NSMakePoint(1, 47), { 1, 47 }, { 1, 0 });
    view.confined = NO;
    CHECK(window.Capabilities().textInputRect && window.SetTextInputRect({ 11, 22, 2, 20 }));
    const auto expected = [native convertRectToScreen:[view convertRect:NSMakeRect(11, 22, 2, 20)
                                                                 toView:nil]];
    CHECK(NSEqualRects([view firstRectForCharacterRange:NSMakeRange(0, 0) actualRange:nullptr], expected));
    CHECK(window.SetHitTest([](dune::Point2f point) {
      return point.x < 20 ? dune::HitTest::ResizeLeft : dune::HitTest::Client;
    }));
    const auto gesture = [&](NSPoint start, NSPoint end) {
      auto send = [&](NSEventType type, NSPoint point) {
        auto event = [NSEvent mouseEventWithType:type
                                        location:point
                                   modifierFlags:0
                                       timestamp:0
                                    windowNumber:native.windowNumber
                                         context:nil
                                     eventNumber:1
                                      clickCount:1
                                        pressure:1];
        CHECK(event);
        [native sendEvent:event];
      };
      send(NSEventTypeLeftMouseDown, start);
      CHECK(!window.Input().Pressed(dune::MouseButton::Left));
      send(NSEventTypeLeftMouseDragged, end);
      send(NSEventTypeLeftMouseUp, end);
    };
    gesture(NSMakePoint(10, 250), NSMakePoint(40, 250));
    CHECK(window.Size() == dune::Size2u{ 370, 300 });
    CHECK(window.SetDecorated(false));
    CHECK(window.SetHitTest([](dune::Point2f p) {
      return p.x > 360 && p.y > 290 ? dune::HitTest::ResizeBottomRight : dune::HitTest::Client;
    }));
    gesture(NSMakePoint(366, 4), NSMakePoint(336, 44));
    CHECK(window.Size() == dune::Size2u{ 340, 260 });
    CHECK(window.SetDecorated(true));
    CHECK(window.SetHitTest({}));
    CHECK(window.SetSize({ 400, 300 }));
    while (dune::PollEvent()) {
    }

    // Synthetic transitions in this hidden view leave the system clipboard
    // and keyboard untouched. The same position can produce different keys.
    const auto transition = [&](NSEventType type, unsigned short code, NSString *symbol,
                                NSEventModifierFlags modifiers) {
      return [NSEvent keyEventWithType:type
                              location:NSZeroPoint
                         modifierFlags:modifiers
                             timestamp:0
                          windowNumber:native.windowNumber
                               context:nil
                            characters:symbol
           charactersIgnoringModifiers:symbol
                             isARepeat:NO
                               keyCode:code];
    };
    [view keyDown:transition(NSEventTypeKeyDown, 13, @"z", 0)];
    CHECK(window.Input().Pressed(dune::Key::Z) && window.Input().Pressed(dune::PhysicalKey::W));
    [view keyUp:transition(NSEventTypeKeyUp, 13, @"w", 0)];
    CHECK(!window.Input().Pressed(dune::Key::Z) && !window.Input().Pressed(dune::PhysicalKey::W));
    [view keyDown:transition(NSEventTypeKeyDown, 8, @"c", NSEventModifierFlagCommand)];
    [view keyUp:transition(NSEventTypeKeyUp, 8, @"c", NSEventModifierFlagCommand)];
    const auto copy = dune::Shortcut{ dune::Key::C, dune::Modifier::Primary };
    int shortcuts{};
    while (auto event = dune::PollEvent()) {
      if (auto key = event.GetIf<dune::EventKey>(); key && copy.Matches(*key)) {
        CHECK(key->scanCode == 8 && key->keyCode == 'c' && key->physical == dune::PhysicalKey::C);
        ++shortcuts;
      }
    }
    CHECK(shortcuts == 1);
    auto minimized = [NSNotification notificationWithName:NSWindowDidMiniaturizeNotification object:native];
    auto restored = [NSNotification notificationWithName:NSWindowDidDeminiaturizeNotification object:native];
    [native.delegate windowDidMiniaturize:minimized];
    [native.delegate windowDidMiniaturize:minimized];
    [native.delegate windowDidDeminiaturize:restored];
    [native.delegate windowDidExpose:[NSNotification notificationWithName:NSWindowDidExposeNotification
                                                                   object:native]];
    CHECK(dune::PollEvent().IsType<dune::EventWindowMinimized>());
    CHECK(dune::PollEvent().IsType<dune::EventWindowRestored>());
    CHECK(dune::PollEvent().IsType<dune::EventWindowExposed>());

    // A hidden window cannot be the key window. Inject Escape directly into
    // its local responder while the timed loop is inside AppKit dispatch.
    auto escape = transition(NSEventTypeKeyDown, 53, @"\033", 0);
    [NSTimer scheduledTimerWithTimeInterval:0.01
                                    repeats:NO
                                      block:^(NSTimer *) {
                                        [view keyDown:escape];
                                      }];
    const auto deadline = dune::Clock::now() + std::chrono::seconds{ 1 };
    for (;;) {
      const auto [status, event] = dune::WaitEventUntil(deadline);
      CHECK(status == dune::WaitStatus::Event);
      if (auto key = event.GetIf<dune::EventKey>()) {
        CHECK(key->key == dune::Key::Escape && key->physical == dune::PhysicalKey::Escape && key->pressed);
        break;
      }
    }
  }
}

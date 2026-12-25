#include "Check.hpp"

#import <AppKit/AppKit.h>

#include <Dune/Window.hpp>

int main() {
  @autoreleasepool {
    dune::Window window{ dune::WindowConfig{
        .title = "Synthetic events", .size = { 400, 300 }, .visible = false, .opacity = .5f } };
    const auto handle = std::get<dune::AppKitHandle>(window.Handle());
    auto native = (__bridge NSWindow *)handle.window;
    auto view = (__bridge NSView<NSTextInputClient> *)handle.view;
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
  }
}

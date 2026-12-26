#include "Check.hpp"

#import <AppKit/AppKit.h>

#include <Dune/GUI.hpp>

// AppKit does not expose a constructor for NSTouch. Supply the responder with one
// contact and interleave native mouse events without moving the system cursor.
@interface TestContact : NSObject
@property(nonatomic) NSPoint normalizedPosition;
@property(nonatomic) NSTouchType type;
@end

@implementation TestContact
- (NSSet *)touchesMatchingPhase:(NSTouchPhase)phase inView:(NSView *)view {
  return [NSSet setWithObject:self];
}
- (id)identity {
  return self;
}
@end

using namespace dune;
namespace {
void Trackpad(Window &window, NSView *view) {
  GUIContext ui;
  std::vector<Event> events;
  bool clicked = false;
  auto submit = [&] {
    events.clear();
    while (auto event = PollEvent()) {
      if (event.Window() == window.Id() && (event.IsType<EventMouseMoved>() ||
                                            event.IsType<EventMouseButton>() || event.IsType<EventTouch>())) {
        events.push_back(std::move(event));
      }
    }
    ui.BeginFrame(window, events);
    clicked = ui.Button("Cursor", { .bounds = Rectf{ 10, 10, 100, 40 } });
    CHECK(!ui.Button("Pad center", { .bounds = Rectf{ 160, 110, 100, 40 } }));
    return ui.EndFrame();
  };
  const auto cursor = submit().elements[0].id;
  auto mouse = [&](NSEventType type) {
    auto *event = [NSEvent mouseEventWithType:type
                                     location:[view convertPoint:NSMakePoint(35, 20) toView:nil]
                                modifierFlags:0
                                    timestamp:0
                                 windowNumber:view.window.windowNumber
                                      context:nil
                                  eventNumber:0
                                   clickCount:1
                                     pressure:0];
    CHECK(event);
    return event;
  };
  auto *contact = [TestContact new];
  contact.type = NSTouchTypeIndirect;
  contact.normalizedPosition = NSMakePoint(.5, .5);
  NSEvent *touch = (id)contact;
  [view mouseMoved:mouse(NSEventTypeMouseMoved)];
  [view touchesBeganWithEvent:touch];
  auto resting = submit();
  CHECK(events.size() == 2 && events[1].IsType<EventTouch>());
  const auto *raw = events[1].GetIf<EventTouch>();
  CHECK(raw->indirect && raw->phase == TouchPhase::Began && raw->position == Point2f{ .5f, .5f });
  CHECK(resting.elements[0].hovered && !resting.elements[1].hovered && !resting.capture);
  CHECK(!resting.consumed[1] && !clicked);
  [view mouseDown:mouse(NSEventTypeLeftMouseDown)];
  auto pressed = submit();
  CHECK(pressed.capture == cursor && pressed.elements[0].pressed &&
        window.Input().Pressed(MouseButton::Left));
  contact.normalizedPosition = NSMakePoint(.75, .25);
  [view touchesMovedWithEvent:touch];
  [view mouseUp:mouse(NSEventTypeLeftMouseUp)];
  auto released = submit();
  CHECK(clicked && !released.capture && !window.Input().Pressed(MouseButton::Left));
  CHECK(events.size() == 2 && !released.consumed[0] && released.consumed[1]);
  CHECK(released.elements[0].hovered && !released.elements[0].pressed);
  [view touchesEndedWithEvent:touch];
  auto lifted = submit();
  CHECK(events.size() == 1 && !clicked && !lifted.capture && lifted.elements[0].hovered &&
        !lifted.consumed[0]);
  contact.type = NSTouchTypeDirect;
  contact.normalizedPosition = NSMakePoint(.1, .9);
  [view touchesBeganWithEvent:touch];
  CHECK(submit().capture == cursor && !clicked);
  [view touchesEndedWithEvent:touch];
  CHECK(!submit().capture && clicked);
}

void Appearance(Window &window) {
  GUITheme theme{ .style = { .normal = Color::Green } };
  GUIContext ui{ theme };
  NSAppearance *original = NSApp.appearance;
  NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
  ui.BeginFrame(window);
  const auto light = ui.Style().background;
  ui.Label("Light");
  CHECK(!ui.EndFrame().error);

  // Change this process's appearance only. The GUI receives the ordinary application event.
  NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
  const auto deadline = Clock::now() + std::chrono::seconds(3);
  for (;;) {
    auto result = WaitEventUntil(deadline);
    CHECK(result.status == WaitStatus::Event);
    auto *change = result.event.GetIf<EventAppearanceChanged>();
    if (change && change->appearance.mode == AppearanceMode::Dark) {
      ui.BeginFrame(window, { &result.event, 1 });
      CHECK(ui.Style().background != light && ui.Style().normal == Color::Green);
      CHECK(ui.Style().background == ResolveGUITheme(theme, change->appearance).background);
      ui.Label("Dark");
      CHECK(ui.EndFrame().redraw);
      break;
    }
  }
  NSApp.appearance = original;
}
} // namespace
int main() {
  @autoreleasepool {
    Window window{ WindowConfig{ .title = "Dune accessibility", .size = { 420, 260 }, .visible = false } };
    auto *view = (__bridge NSView<NSTextInputClient> *)std::get<AppKitHandle>(window.Handle()).view;
    Appearance(window);
    Trackpad(window, view);
    GUIContext ui;
    auto bridge = GUIAccessibility::Create(window);
    CHECK(bridge);
    CHECK(!GUIAccessibility::Create(window));
    bool checked = false, show = true;
    float value = .5f;
    TextBuffer secret{ "private" };
    bool open = false;
    auto panel = [&](std::span<const Event> events = {}) {
      ui.BeginFrame(window, events);
      if (show) {
        ui.Checkbox("Visible", checked);
      }
      ui.Slider("Gain", value, 0, 1);
      ui.TextField("Passphrase", secret, GUIField::Password);
      ui.Button("Unavailable", { .disabled = true });
      if (std::exchange(open, false)) {
        ui.OpenPopup("Confirm", true);
      }
      if (ui.BeginPopup("Confirm", { 80, 60, 200, 80 })) {
        ui.Button("Apply");
        ui.EndPopup();
      }
      auto frame = ui.EndFrame();
      CHECK(bridge->Publish(frame));
      CHECK(!frame.error);
      return frame;
    };
    auto first = panel();
    CHECK(view.accessibilityChildren.count == 4);
    NSAccessibilityElement *box = view.accessibilityChildren[0];
    NSAccessibilityElement *slider = view.accessibilityChildren[1];
    NSAccessibilityElement *field = view.accessibilityChildren[2];
    NSAccessibilityElement *unavailable = view.accessibilityChildren[3];
    CHECK([box.accessibilityLabel isEqual:@"Visible"] &&
          [box.accessibilityRole isEqual:NSAccessibilityCheckBoxRole]);
    CHECK(box.accessibilityFrame.size.width == first.elements[0].bounds.width);
    CHECK([field.accessibilitySubrole isEqual:NSAccessibilitySecureTextFieldSubrole]);
    CHECK(![field.accessibilityValue isEqual:@"private"]);
    CHECK(![unavailable accessibilityPerformPress]);
    CHECK([box accessibilityPerformPress] && !checked && bridge->Dispatch(ui) == 1);
    auto second = panel();
    CHECK(checked && second.focus == second.elements[0].id && box.isAccessibilityFocused);
    CHECK([slider accessibilityPerformIncrement] && bridge->Dispatch(ui) == 1);
    panel();
    CHECK(value > .5f && slider.isAccessibilityFocused);
    field.accessibilityFocused = YES;
    CHECK(bridge->Dispatch(ui) == 1);
    auto edit = panel();
    CHECK(edit.candidate && field.isAccessibilityFocused);
    GUIFrame wrong = edit;
    wrong.window = 0;
    CHECK(!bridge->Publish(wrong));
    wrong = edit;
    wrong.scale = 0;
    CHECK(!bridge->Publish(wrong));
    GUIElement unmasked{ .role = GUIRole::Password, .value = "never publish" };
    wrong = edit;
    wrong.elements = { &unmasked, 1 };
    CHECK(!bridge->Publish(wrong));
    CHECK(view.accessibilityChildren.count == 4);

    CHECK([view.window makeFirstResponder:view] && secret.SetText(""));
    auto input = [&] {
      std::vector<Event> events;
      while (auto event = PollEvent()) {
        if (event.Window() == window.Id() &&
            (event.IsType<EventText>() || event.IsType<EventComposition>())) {
          events.push_back(std::move(event));
        }
      }
      CHECK(!events.empty());
      auto frame = panel(events);
      CHECK(frame.candidate && frame.elements[2].value.empty());
      for (auto consumed : frame.consumed) {
        CHECK(consumed);
      }
      auto r = *frame.candidate;
      auto local = [view convertRect:NSMakeRect(r.x, r.y, r.width, r.height) toView:nil];
      auto expected = [view.window convertRectToScreen:local];
      CHECK(NSEqualRects([view firstRectForCharacterRange:NSMakeRange(0, 0) actualRange:nullptr], expected));
      return r.x;
    };
    const auto start = panel().candidate.value().x;
    [view setMarkedText:@"にほん"
           selectedRange:NSMakeRange(3, 0)
        replacementRange:NSMakeRange(NSNotFound, 0)];
    auto marked = input();
    CHECK(view.hasMarkedText && secret.Text().empty() && marked > start);
    [view insertText:@"日本" replacementRange:NSMakeRange(NSNotFound, 0)];
    auto committed = input();
    CHECK(!view.hasMarkedText && secret.Text() == "日本" && committed < marked && committed > start);
    open = true;
    panel();
    CHECK(view.accessibilityChildren.count == 6);
    NSAccessibilityElement *dialog = view.accessibilityChildren[4];
    CHECK(![box accessibilityPerformPress] && [dialog accessibilityPerformCancel]);
    CHECK(bridge->Dispatch(ui) == 1 && panel().focus == edit.focus);
    CHECK(field.isAccessibilityFocused && ![dialog accessibilityPerformCancel]);
    show = false;
    panel();
    CHECK(view.accessibilityChildren.count == 3 && ![box accessibilityPerformPress]);
  }
}

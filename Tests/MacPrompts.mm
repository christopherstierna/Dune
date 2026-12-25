#include "../Source/Window/MacSelection.hpp"
#include "Check.hpp"

#import <AppKit/AppKit.h>

#include <Dune/Window.hpp>

namespace {
// Drive only this process's modal window. Never send input to another application.
NSTimer *OnPrompt(void (^action)(NSWindow *)) {
  NSTimer *timer = [NSTimer timerWithTimeInterval:0.06
                                          repeats:YES
                                            block:^(NSTimer *sender) {
                                              if (NSWindow *window = NSApp.modalWindow) {
                                                [sender invalidate];
                                                action(window);
                                              }
                                            }];
  [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
  return timer;
}

void PostKey(NSWindow *window, bool escape) {
  NSString *key = escape ? @"\x1b" : @"\r";
  auto *event = [NSEvent keyEventWithType:NSEventTypeKeyDown
                                 location:NSZeroPoint
                            modifierFlags:0
                                timestamp:NSProcessInfo.processInfo.systemUptime
                             windowNumber:window.windowNumber
                                  context:nil
                               characters:key
              charactersIgnoringModifiers:key
                                isARepeat:NO
                                  keyCode:escape ? 53 : 36];
  CHECK(event);
  [NSApp postEvent:event atStart:YES];
}

void Dismiss(bool escape = false) {
  OnPrompt(^(NSWindow *window) {
    PostKey(window, escape);
  });
}

id Find(NSView *view, Class type, NSString *title = nil) {
  if ([view isKindOfClass:type] && (!title || [[(id)view title] isEqualToString:title])) {
    return view;
  }
  for (NSView *child in view.subviews) {
    if (id found = Find(child, type, title)) {
      return found;
    }
  }
  return nil;
}

void Click(NSString *title) {
  OnPrompt(^(NSWindow *window) {
    NSButton *button = Find(window.contentView, NSButton.class, title);
    CHECK(button);
    [button performClick:nil];
  });
}

void Decisions(const dune::Window &owner) {
  using namespace dune;
  const MessageOptions prompt{ "Note", "Save changes?" };
  Dismiss(true);
  CHECK(SaveDiscardCancelDialog(owner, prompt) == std::nullopt);
  Click(@"Discard");
  CHECK(SaveDiscardCancelDialog(owner, prompt) == SaveDecision::Discard);
  Dismiss();
  CHECK(SaveDiscardCancelDialog(owner, prompt) == SaveDecision::Save);
  Dismiss(true);
  CHECK(YesNoDialog(owner, prompt) == std::nullopt);
  Dismiss();
  CHECK(YesNoDialog(owner, prompt) == false);
  Click(@"Yes");
  CHECK(YesNoDialog(owner, prompt) == true);
  ButtonDialogOptions custom{ prompt, { { 44, "First" }, { 0, "Default" }, { 99, "Back" } }, 0, 99 };
  Dismiss();
  CHECK(CustomButtonDialog(owner, custom) == 0u);
  Dismiss(true);
  CHECK(CustomButtonDialog(owner, custom) == 99u);
  Click(@"First");
  CHECK(CustomButtonDialog(owner, custom) == 44u);
  Dismiss();
  CHECK(InformationDialog(owner, prompt) == true);
  Dismiss();
  CHECK(WarningDialog(owner, prompt) == true);
  Dismiss();
  CHECK(ErrorDialog(owner, prompt) == true);
  Dismiss();
  CHECK(AboutDialog(owner, { "Note", "1.4", "Dune 東京" }) == true);
}

void Input(const dune::Window &owner) {
  using namespace dune;
  const MessageOptions prompt{ "Input", "Test the field" };
  Dismiss(true);
  CHECK(TextInputDialog(owner, prompt, "東京") == std::nullopt);
  Dismiss();
  CHECK(TextInputDialog(owner, prompt) == "");
  OnPrompt(^(NSWindow *window) {
    auto *editor = (NSTextView *)window.firstResponder;
    CHECK([editor isKindOfClass:NSTextView.class] && [editor.string isEqualToString:@"東京"]);
    [editor insertText:@"Café 🌊" replacementRange:NSMakeRange(0, 2)];
    PostKey(window, false);
  });
  CHECK(TextInputDialog(owner, prompt, "東京") == "Café 🌊");
  for (bool cancel : { true, false }) {
    OnPrompt(^(NSWindow *window) {
      NSSecureTextField *field = Find(window.contentView, NSSecureTextField.class);
      CHECK(field && field.stringValue.length == 0);
      auto *editor = (NSTextView *)window.firstResponder;
      CHECK([editor isKindOfClass:NSTextView.class]);
      [editor insertText:@"sample" replacementRange:NSMakeRange(NSNotFound, 0)];
      PostKey(window, cancel);
    });
    const auto value = PasswordInputDialog(owner, prompt);
    CHECK(value && (cancel ? !*value : *value && (**value).size() == 6));
  }
  const Color initial{ 13, 191, 225, 88 };
  auto *panel = NSColorPanel.sharedColorPanel;
  NSColor *original = panel.color;
  auto *accessory = panel.accessoryView;
  const auto alpha = panel.showsAlpha;
  Dismiss(true);
  CHECK(ColorDialog(owner, initial) == std::nullopt);
  Click(@"Cancel");
  CHECK(ColorDialog(owner, initial) == std::nullopt);
  Dismiss();
  CHECK(ColorDialog(owner, initial) == initial);
  OnPrompt(^(NSWindow *window) {
    CHECK(window == NSColorPanel.sharedColorPanel);
    NSColorPanel.sharedColorPanel.color = [NSColor colorWithSRGBRed:1 green:0 blue:0 alpha:1];
    PostKey(window, false);
  });
  CHECK(ColorDialog(owner, initial) == Color{ 255, 0, 0, 88 });
  CHECK(!panel.visible && [original isEqual:panel.color] && panel.accessoryView == accessory &&
        panel.showsAlpha == alpha);
}

void Progress(const dune::Window &owner) {
  using namespace dune;
  const MessageOptions prompt{ "Testing", "Progress" };
  Dismiss(true);
  CHECK(ProgressDialog(owner, prompt, [] { return ProgressState{}; }) == false);
  int ticks = 0;
  auto done = ProgressDialog(owner, prompt, [&] {
    NSProgressIndicator *bar = Find(NSApp.modalWindow.contentView, NSProgressIndicator.class);
    CHECK(bar);
    ++ticks;
    if (ticks == 1) {
      CHECK(OpenFileDialog(owner).error().Code() == ErrorCode::InvalidState);
      return ProgressState{};
    }
    if (ticks == 2) {
      CHECK(bar.indeterminate);
      return ProgressState{ 0.5, false };
    }
    CHECK(!bar.indeterminate && bar.doubleValue == 0.5);
    return ProgressState{ 1., true };
  });
  CHECK(done == true && ticks == 3);
  auto invalid = ProgressDialog(owner, prompt, [] { return ProgressState{ -1., false }; });
  CHECK(!invalid && invalid.error().Code() == ErrorCode::InvalidArgument);
}
} // namespace

int main() {
  @autoreleasepool {
    using namespace dune;
    Window owner{ "Dialog owner", 400, 200 };
    auto native = (__bridge NSWindow *)std::get<AppKitHandle>(owner.Handle()).window;
    Decisions(owner);
    Input(owner);
    Progress(owner);
    // Check native value conversion without requiring an installed printer.
    auto selected = detail::PrinterSelection(@"Test 東京", @3, true);
    CHECK(selected && *selected && (**selected).printer == "Test 東京" && (**selected).copies == 3 &&
          (**selected).landscape);
    CHECK(detail::PrinterSelection(@"Test", nil, false).value()->copies == 1);
    CHECK(detail::PrinterSelection(nil, @1, false).error().Code() == ErrorCode::Unsupported);
    CHECK(!detail::PrinterSelection(@"Test", @10000, false));
    // Present only a settings panel. Never initiate a print operation.
    auto *cancel = OnPrompt(^(NSWindow *) {
      [NSApp stopModalWithCode:NSModalResponseCancel];
    });
    const auto print = PrintDialog(owner);
    [cancel invalidate];
    CHECK(print == std::nullopt || (!print && print.error().Code() == ErrorCode::Unsupported));
    CHECK(!NSApp.modalWindow && owner.IsOpen() && native.visible);
    CHECK(!NSApp.active || native.keyWindow);
    auto view = (__bridge NSView<NSTextInputClient> *)std::get<AppKitHandle>(owner.Handle()).view;
    CHECK(native.firstResponder == view);
    [view insertText:@"owner ready" replacementRange:NSMakeRange(NSNotFound, 0)];
    bool ready = false;
    while (auto event = PollEvent()) {
      if (auto *text = event.GetIf<EventText>()) {
        CHECK(event.Window() == owner.Id() && text->text == "owner ready");
        ready = true;
      }
    }
    CHECK(ready);
  }
}

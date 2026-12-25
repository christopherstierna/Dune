#include "MacSelection.hpp"
#include "Prompts.hpp"

#import <AppKit/AppKit.h>

// NSColorPanel normally edits a live color. Use explicit actions for the modal transaction.
@interface DuneColorActions : NSObject
@end

@implementation DuneColorActions
- (void)finish:(NSButton *)sender {
  [NSApp stopModalWithCode:sender.tag];
}
@end

namespace dune::detail {
namespace {
NSString *String(std::string_view text) {
  return text.empty()
             ? @""
             : [[NSString alloc] initWithBytes:text.data() length:text.size() encoding:NSUTF8StringEncoding];
}

NSAlert *Alert(const MessageOptions &options, MessageKind kind = MessageKind::Information) {
  NSAlert *alert = [[NSAlert alloc] init];
  alert.alertStyle = kind == MessageKind::Error     ? NSAlertStyleCritical
                     : kind == MessageKind::Warning ? NSAlertStyleWarning
                                                    : NSAlertStyleInformational;
  alert.messageText = String(options.title.empty() ? options.message : options.title);
  if (!options.title.empty()) {
    alert.informativeText = String(options.message);
  }
  return alert;
}

// AppKit may automatically assign Escape based on a button's localized title.
// Dismiss first and let the shared layer apply the explicit cancel action.
id MonitorKeys(NSWindow *window, NSButton *accept = nil) {
  return [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                               handler:^NSEvent *(NSEvent *event) {
                                                 if (event.window != window || NSApp.modalWindow != window) {
                                                   return event;
                                                 }
                                                 if (event.keyCode == 53) {
                                                   [NSApp stopModalWithCode:NSModalResponseCancel];
                                                   return nil;
                                                 }
                                                 // A color component's field editor can otherwise consume
                                                 // Return without closing the panel.
                                                 if (accept && (event.keyCode == 36 || event.keyCode == 76) &&
                                                     [window makeFirstResponder:nil]) {
                                                   [accept performClick:nil];
                                                   return nil;
                                                 }
                                                 return event;
                                               }];
}

NSModalResponse Run(NSAlert *alert, std::size_t defaultIndex = 0) {
  [alert layout];
  for (NSButton *button in alert.buttons) {
    button.keyEquivalent = @"";
  }
  alert.buttons[defaultIndex].keyEquivalent = @"\r";
  id monitor = MonitorKeys(alert.window);
  const auto response = [alert runModal];
  if (monitor) {
    [NSEvent removeMonitor:monitor];
  }
  return response;
}

bool Cancelled(NSModalResponse response) {
  return response == NSModalResponseCancel || response == NSModalResponseAbort;
}
} // namespace

DialogSelection<std::size_t> NativeChoice(NativeHandle owner, const Choice &choice) {
  @autoreleasepool {
    DialogPresentation modal{ owner };
    if (!modal.window) {
      return CannotPresent();
    }
    NSAlert *alert = Alert(choice.options, choice.kind);
    for (const auto &button : choice.buttons) {
      [alert addButtonWithTitle:String(button.label)];
    }
    const auto response = Run(alert, choice.defaultIndex);
    if (Cancelled(response)) {
      return std::nullopt;
    }
    if (response < NSAlertFirstButtonReturn) {
      return PlatformError("AppKit alert failed");
    }
    return static_cast<std::size_t>(response - NSAlertFirstButtonReturn);
  }
}

DialogSelection<std::string> NativeInput(NativeHandle owner, const MessageOptions &options,
                                         std::string_view initial, bool password) {
  @autoreleasepool {
    DialogPresentation modal{ owner };
    if (!modal.window) {
      return CannotPresent();
    }
    NSAlert *alert = Alert(options);
    [alert addButtonWithTitle:NSLocalizedStringFromTable(@"OK", @"Dune", @"Accept the selection")];
    [alert addButtonWithTitle:NSLocalizedStringFromTable(@"Cancel", @"Dune", @"Cancel the dialog")];
    const auto frame = NSMakeRect(0, 0, 310, 24);
    NSTextField *field = password ? [[NSSecureTextField alloc] initWithFrame:frame]
                                  : [[NSTextField alloc] initWithFrame:frame];
    field.usesSingleLineMode = YES;
    field.target = alert.buttons.firstObject;
    field.action = @selector(performClick:);
    field.stringValue = String(initial);
    alert.accessoryView = field;
    alert.window.initialFirstResponder = field;
    const auto response = Run(alert);
    if (Cancelled(response) || response == NSAlertSecondButtonReturn) {
      return std::nullopt;
    }
    if (response != NSAlertFirstButtonReturn) {
      return PlatformError("AppKit input dialog failed");
    }
    return DialogText(field.stringValue, MaxInputBytes);
  }
}

DialogSelection<Color> NativeColor(NativeHandle owner, Color initial) {
  @autoreleasepool {
    DialogPresentation modal{ owner };
    if (!modal.window) {
      return CannotPresent();
    }
    NSColorPanel *panel = NSColorPanel.sharedColorPanel;
    if (!panel) {
      return Unsupported("AppKit color panel");
    }
    if (panel.visible) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "AppKit color panel already in use" });
    }
    NSView *accessory = panel.accessoryView;
    NSColor *original = panel.color;
    const BOOL alpha = panel.showsAlpha;
    panel.showsAlpha = NO;
    panel.color = [NSColor colorWithSRGBRed:initial.r / 255.0
                                      green:initial.g / 255.0
                                       blue:initial.b / 255.0
                                      alpha:1];
    __attribute__((objc_precise_lifetime)) DuneColorActions *actions = [[DuneColorActions alloc] init];
    auto *ok = [NSButton buttonWithTitle:NSLocalizedStringFromTable(@"OK", @"Dune", @"Accept the selection")
                                  target:actions
                                  action:@selector(finish:)];
    ok.tag = NSModalResponseOK;
    ok.keyEquivalent = @"\r";
    auto *cancel =
        [NSButton buttonWithTitle:NSLocalizedStringFromTable(@"Cancel", @"Dune", @"Cancel the dialog")
                           target:actions
                           action:@selector(finish:)];
    cancel.tag = NSModalResponseCancel;
    cancel.keyEquivalent = @"\x1b";
    auto *buttons = [NSStackView stackViewWithViews:@[ cancel, ok ]];
    [buttons setFrameSize:buttons.fittingSize];
    panel.accessoryView = buttons;
    auto *center = NSNotificationCenter.defaultCenter;
    id closing = [center addObserverForName:NSWindowWillCloseNotification
                                     object:panel
                                      queue:nil
                                 usingBlock:^(NSNotification *) {
                                   if (NSApp.modalWindow == panel) {
                                     [NSApp stopModalWithCode:NSModalResponseCancel];
                                   }
                                 }];
    id monitor = MonitorKeys(panel, ok);
    const auto response = [NSApp runModalForWindow:panel];
    if (monitor) {
      [NSEvent removeMonitor:monitor];
    }
    [center removeObserver:closing];
    [panel orderOut:nil];
    NSColor *picked = [panel.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    panel.accessoryView = accessory;
    panel.showsAlpha = alpha;
    panel.color = original;
    if (Cancelled(response)) {
      return std::nullopt;
    }
    if (response != NSModalResponseOK || !picked) {
      return PlatformError("Cannot read the selected AppKit color");
    }
    return Color{ ToByte(picked.redComponent), ToByte(picked.greenComponent), ToByte(picked.blueComponent),
                  initial.a };
  }
}

std::expected<bool, Error> NativeProgress(NativeHandle owner, const MessageOptions &options,
                                          const ProgressCallback &poll) {
  @autoreleasepool {
    DialogPresentation modal{ owner };
    if (!modal.window) {
      return CannotPresent();
    }
    NSAlert *alert = Alert(options);
    [alert addButtonWithTitle:NSLocalizedStringFromTable(@"Cancel", @"Dune", @"Cancel the dialog")];
    auto *bar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(0, 0, 300, 20)];
    bar.maxValue = 1;
    bar.indeterminate = YES;
    [bar startAnimation:nil];
    alert.accessoryView = bar;
    __block std::expected<bool, Error> result = false;
    const auto *callback = &poll;
    auto update = ^(NSTimer *sender) {
      if (NSApp.modalWindow != alert.window) {
        return;
      }
      const auto state = PollProgress(*callback);
      if (!state || state->finished) {
        [sender invalidate];
        if (state) {
          result = true;
        } else {
          result = std::unexpected(state.error());
        }
        [NSApp stopModalWithCode:NSModalResponseOK];
        return;
      }
      bar.indeterminate = !state->fraction;
      if (state->fraction) {
        bar.doubleValue = *state->fraction;
      } else {
        [bar startAnimation:nil];
      }
    };
    auto *timer = [NSTimer timerWithTimeInterval:0.05 repeats:YES block:update];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSModalPanelRunLoopMode];
    const auto response = Run(alert);
    [timer invalidate];
    [bar stopAnimation:nil];
    if (response != NSModalResponseOK && response != NSAlertFirstButtonReturn && !Cancelled(response)) {
      return PlatformError("AppKit progress dialog failed");
    }
    return result;
  }
}

DialogSelection<PrintSettings> NativePrint(NativeHandle owner) {
  @autoreleasepool {
    DialogPresentation modal{ owner };
    if (!modal.window) {
      return CannotPresent();
    }
    // A standalone panel edits a private copy. No print operation or preview is created.
    NSPrintInfo *info = [NSPrintInfo.sharedPrintInfo copy];
    NSPrintPanel *panel = [NSPrintPanel printPanel];
    if (!info || !panel) {
      return Unsupported("AppKit print panel");
    }
    panel.options = NSPrintPanelShowsCopies | NSPrintPanelShowsOrientation;
    [panel setDefaultButtonTitle:NSLocalizedStringFromTable(@"Select", @"Dune", @"Select printer settings")];
    const auto response = [panel runModalWithPrintInfo:info];
    if (Cancelled(response)) {
      return std::nullopt;
    }
    if (response != NSModalResponseOK) {
      return PlatformError("AppKit print panel failed");
    }
    if (![info.jobDisposition isEqualToString:NSPrintSpoolJob]) {
      return Unsupported("Selected print destination");
    }
    return PrinterSelection(info.printer.name, info.dictionary[NSPrintCopies],
                            info.orientation == NSPaperOrientationLandscape);
  }
}
} // namespace dune::detail

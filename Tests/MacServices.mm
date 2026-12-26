#include "Check.hpp"

#import <AppKit/AppKit.h>
#include <chrono>

#include <Dune/Window.hpp>

int main() {
  using namespace dune;
  using namespace std::chrono_literals;
  @autoreleasepool {
    Window window{ WindowConfig{ .title = "Appearance", .visible = false } };
    NSAppearance *original = NSApp.appearance;
    NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    const auto light = GetSystemAppearance();
    CHECK(light && light->mode == AppearanceMode::Light);
    CHECK(light->background && light->text && light->accent && light->surface);
    CHECK(light->selection && light->selectedText && light->reducedMotion && light->highContrast);

    // Override only the test process and let the ordinary wait resample the palette.
    NSApp.appearance = [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    const auto deadline = Clock::now() + 3s;
    for (;;) {
      auto result = WaitEventUntil(deadline);
      CHECK(result.status == WaitStatus::Event);
      if (auto *change = result.event.GetIf<EventAppearanceChanged>()) {
        CHECK(result.event.Window() == 0 && change->appearance.mode == AppearanceMode::Dark);
        CHECK(change->changed.Contains(AppearanceField::Mode));
        CHECK(change->changed.Contains(AppearanceField::Background));
        CHECK(change->changed.Contains(AppearanceField::Text));
        CHECK(change->appearance == *GetSystemAppearance());
        break;
      }
    }
    NSApp.appearance = original;
  }
}

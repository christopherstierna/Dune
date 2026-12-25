#include "Check.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <thread>
#include <tuple>
#include <utility>

#include <Dune/Dune.hpp>

namespace {
void CheckDialogs(const dune::Window &owner) {
  using namespace dune;
  FileDialogOptions options;
  options.title = std::string(1025, 'x');
  CHECK(OpenFileDialog(owner, options).error().Code() == ErrorCode::InvalidArgument);
  options.title = "Choose 🏜";
  options.initialDirectory = "../relative";
  CHECK(!OpenFilesDialog(owner, options));
  options.initialDirectory.clear();
  options.suggestedName = "Résumé.txt";
  CHECK(!OpenFileDialog(owner, options));
  options.suggestedName = "../name";
  CHECK(!SaveFileDialog(owner, options));
  options.suggestedName.clear();
  options.filters = { { "Documents", { "*.txt" } } };
  CHECK(!OpenFileDialog(owner, options));
  options.filters = { { "Documents", { "txt" } } };
  CHECK(!SelectDirectoryDialog(owner, options));
  options.filters.resize(17, options.filters.front());
  CHECK(!OpenFilesDialog(owner, options));
  CHECK(WarningDialog(owner, { "Warning", "\xff" }).error().Code() == ErrorCode::InvalidArgument);
  CHECK(TextInputDialog(owner, { "", "Note" }, "two\nlines").error().Code() == ErrorCode::InvalidArgument);
  CHECK(!CustomButtonDialog(owner, { { "", "Choose" }, { { 1, "A" }, { 1, "B" } }, 1, {} }));
  CHECK(!ProgressDialog(owner, { "", "Running" }, {}));
  std::thread worker([&] {
    CHECK(OpenFileDialog(owner).error().Code() == ErrorCode::InvalidState);
    CHECK(YesNoDialog(owner, { "", "Continue?" }).error().Code() == ErrorCode::InvalidState);
    CHECK(ColorDialog(owner, {}).error().Code() == ErrorCode::InvalidState);
    CHECK(PasswordInputDialog(owner, { "", "Test" }).error().Code() == ErrorCode::InvalidState);
    CHECK(PrintDialog(owner).error().Code() == ErrorCode::InvalidState);
  });
  worker.join();
  CHECK(owner.IsOpen());
}

void CheckManagement(dune::Window &window) {
  using namespace dune;
  const auto id = window.Id();
  const auto caps = window.Capabilities();
  CHECK(window.State().minimized.has_value() == caps.minimizedState);
  CHECK(!window.SetTextInputRect({ 0, 0, 0, 16 }));
  CHECK(!window.SetTextInputRect({ std::numeric_limits<float>::quiet_NaN(), 0, 1, 1 }));
  CHECK(!window.SetTextInputRect({ 32767, 0, 1, 10 }));
  const auto anchor = window.SetTextInputRect({ .5f, 1, 1, 14 });
  if (!caps.textInputRect) {
    CHECK(!anchor && anchor.error().Code() == ErrorCode::Unsupported);
  }
  CHECK(window.HitTestAt({ 2, 3 }) == HitTest::Client);
  const auto installed =
      window.SetHitTest([](Point2f p) { return p.y < 8 ? HitTest::ResizeTop : HitTest::Drag; });
  if (caps.hitTest) {
    CHECK(installed && window.HitTestAt({ 4, 6 }) == HitTest::ResizeTop);
    CHECK(window.HitTestAt({ 12, 18 }) == HitTest::Drag && window.HitTestAt({ -1, 2 }) == HitTest::Client);
    CHECK(window.SetHitTest([](Point2f) -> HitTest { throw 1; }));
    CHECK(window.HitTestAt({ 3, 6 }) == HitTest::Client);
    CHECK(window.SetHitTest([&window](Point2f point) {
      CHECK(window.SetHitTest({}).error().Code() == ErrorCode::InvalidState);
      return window.HitTestAt(point);
    }));
    CHECK(window.HitTestAt({ 3, 6 }) == HitTest::Client);
    Window fixed{ WindowConfig{ .title = "Fixed hit test", .size = { 260, 180 }, .resizable = false } };
    CHECK(fixed.SetHitTest([](Point2f p) { return p.x < 8 ? HitTest::ResizeLeft : HitTest::Drag; }));
    auto moved = std::move(fixed);
    CHECK(moved.HitTestAt({ 2, 3 }) == HitTest::Client && moved.HitTestAt({ 20, 20 }) == HitTest::Drag);
  } else {
    CHECK(!installed && installed.error().Code() == ErrorCode::Unsupported);
  }
  CHECK(window.SetHitTest({}) && window.HitTestAt({ 20, 20 }) == HitTest::Client);
  if (caps.cursor) {
    for (auto shape : { Cursor::Hand, Cursor::Grab, Cursor::Grabbing, Cursor::Move, Cursor::Wait,
                        Cursor::Help, Cursor::NotAllowed, Cursor::ResizeHorizontal, Cursor::ResizeVertical,
                        Cursor::ResizeNESW, Cursor::ResizeNWSE, Cursor::Arrow }) {
      auto result = window.SetCursor(shape);
#if defined(__APPLE__) || defined(_WIN32)
      CHECK(result);
#else
      CHECK(result || result.error().Code() == ErrorCode::Unsupported);
#endif
    }
  }
  CHECK(!window.SetAspectRatio(Size2u{ 0, 3 }));
  CHECK(!window.SetAspectRatio(Size2u{ 1, 32768 }));
  if (caps.aspectRatio) {
    CHECK(window.SetAspectRatio(Size2u{ 4, 3 }));
    CHECK(window.SetSize({ 360, 270 }));
    CHECK(window.SetSize({ 320, 240 }));
    CHECK(window.SetAspectRatio({}));
  }
  if (caps.parent) {
    {
      Window owner{ "Parent", 320, 240 };
      CHECK(!window.SetParent(&window));
      CHECK(window.SetParent(&owner));
      auto moved = std::move(owner);
      CHECK(window.Parent() == moved.Id());
      CHECK(!moved.SetParent(&window));
      CHECK(window.SetParent(nullptr) && !window.Parent());
      CHECK(window.SetParent(&moved));
    }
    CHECK(!window.Parent() && window.IsOpen());
  } else {
    CHECK(window.SetParent(nullptr).error().Code() == ErrorCode::Unsupported);
  }
  if (caps.placement) {
    const auto displays = Monitors();
    CHECK(displays);
    if (!displays->empty()) {
      const auto saved = window.Placement();
      CHECK(saved);
      CHECK(window.Center(displays->front()));
      auto changed = *saved;
      changed.scale = 0;
      CHECK(!window.RestorePlacement(changed));
      changed.scale = saved->scale * 2;
      changed.monitor = "Removed output";
      changed.position = { 1000000, -1000000 };
      CHECK(window.RestorePlacement(changed));
      CHECK(window.RestorePlacement(*saved));
      if (std::holds_alternative<AppKitHandle>(window.Handle()) ||
          std::holds_alternative<Win32Handle>(window.Handle())) {
        CHECK(window.Size() == saved->size);
        CHECK(window.Placement()->position == saved->position);
      }
    }
  } else {
    CHECK(window.Placement().error().Code() == ErrorCode::Unsupported);
  }
  CHECK(window.Id() == id);
}

void CheckPointerModes(dune::Window &window) {
  const auto caps = window.Capabilities();
  // A hidden window cannot own the desktop pointer. Never request capture on
  // a visible window, even briefly, while the tests run on a user's desktop.
  if (caps.visibility) {
    CHECK(window.SetVisible(false));
  }
  const auto check = [&](auto setter, bool supported) {
    if (caps.visibility) {
      const auto request = (window.*setter)(true);
      if (request) {
        (void)(window.*setter)(false);
      }
      const auto expected = supported ? dune::ErrorCode::InvalidState : dune::ErrorCode::Unsupported;
      CHECK(!request && request.error().Code() == expected);
    }
    const auto release = (window.*setter)(false);
    CHECK(supported ? release.has_value()
                    : !release && release.error().Code() == dune::ErrorCode::Unsupported);
  };
  check(&dune::Window::SetRelativeMouse, caps.relativeMouse);
  check(&dune::Window::SetCursorConfined, caps.cursorConfinement);
}
} // namespace

int main() {
  using namespace dune;
  const auto standalone = Monitors();
  CHECK(!PollEvent());
  {
    Window first{ WindowConfig{ .title = "Dune test", .size = { 320, 240 } } };
    Window second{ "Dune test (second)", 240, 180 };
    const auto id = first.Id();
    CHECK(id != second.Id());
    const auto secondId = second.Id();

    auto moved = std::move(first);
    // Window explicitly guarantees IsOpen() on the moved-from owner.
    // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    CHECK(!first.IsOpen() && moved.Id() == id);
    CHECK(moved.Size() == Size2u{ 320, 240 });
    CHECK(moved.FramebufferSize().x > 0 && moved.ContentScale() > 0);
    CHECK(!moved.IsExclusiveFullscreen());
    for (auto invalid : { DisplayMode{ { 0, 100 }, 60 }, DisplayMode{ { 800, 600 }, -1 },
                          DisplayMode{ { 800, 600 }, std::numeric_limits<double>::quiet_NaN() } }) {
      auto result = moved.SetExclusiveFullscreen(invalid);
      CHECK(!result && result.error().Code() == ErrorCode::InvalidArgument);
    }
    const auto release = moved.SetExclusiveFullscreen(std::nullopt);
    CHECK(moved.Capabilities().exclusiveFullscreen
              ? release.has_value()
              : (!release && release.error().Code() == ErrorCode::Unsupported));
    CHECK(!moved.SetTitle("\xff"));
    CHECK(!moved.SetSize({ 0, 1 }));
    CHECK(!moved.SetSizeLimits({ 300, 300 }, Size2u{ 200, 200 }));
    CHECK(!moved.SetOpacity(std::numeric_limits<float>::quiet_NaN()));
    CHECK(!moved.SetOpacity(-.1f) && !moved.SetOpacity(1.1f));
    CHECK(moved.SetTitle("Dune 🏜"));
    const auto capabilities = moved.Capabilities();
    if (capabilities.monitors) {
      CHECK(standalone);
      auto monitors = Monitors();
      CHECK(monitors);
      if (!std::holds_alternative<WaylandHandle>(moved.Handle()) &&
          !std::holds_alternative<X11Handle>(moved.Handle())) {
        CHECK(!monitors->empty() && !monitors->front().modes.empty());
      }
      for (const auto &monitor : *monitors) {
        CHECK(monitor.scale > 0 && !monitor.bounds.Empty());
        CHECK(std::isfinite(monitor.refreshRate) && monitor.refreshRate >= 0);
        if (std::holds_alternative<WaylandHandle>(moved.Handle())) {
          CHECK(!monitor.primary && !monitor.modes.empty());
          CHECK(monitor.modes.front().refreshRate == monitor.refreshRate);
        }
        if (std::holds_alternative<X11Handle>(moved.Handle())) {
          CHECK(monitor.scale == 1 && !monitor.modes.empty());
        }
        std::set<std::tuple<unsigned, unsigned, double>> choices;
        for (const auto &mode : monitor.modes) {
          CHECK(mode.pixels.x > 0 && mode.pixels.y > 0 && mode.refreshRate >= 0);
          CHECK(std::isfinite(mode.refreshRate));
          CHECK(choices.emplace(mode.pixels.x, mode.pixels.y, mode.refreshRate).second);
        }
      }
    } else {
      CHECK(!standalone && standalone.error().Code() == ErrorCode::Unsupported);
    }
    CheckDialogs(moved);
    CheckManagement(moved);
    CheckPointerModes(moved);
    if (capabilities.opacity) {
      CHECK(moved.SetOpacity(.5f));
      CHECK(moved.SetOpacity(1.f));
    } else {
      const auto unavailable = moved.SetOpacity(.5f);
      CHECK(!unavailable && unavailable.error().Code() == ErrorCode::Unsupported);
    }
    if (capabilities.sizeLimits) {
      CHECK(moved.SetSizeLimits({ 100, 100 }, Size2u{ 500, 500 }));
    }
    if (capabilities.decorations) {
      const auto size = moved.Size();
      const auto pixels = moved.FramebufferSize();
      for (bool enabled : { false, false, true, true }) {
        CHECK(moved.SetDecorated(enabled));
        CHECK(moved.Id() == id && moved.Size().x && moved.Size().y);
        if (std::holds_alternative<AppKitHandle>(moved.Handle()) ||
            std::holds_alternative<Win32Handle>(moved.Handle())) {
          CHECK(moved.Size() == size && moved.FramebufferSize() == pixels);
        }
      }
    } else {
      const auto unavailable = moved.SetDecorated(false);
      CHECK(!unavailable && unavailable.error().Code() == ErrorCode::Unsupported);
    }
    if (capabilities.cursor) {
      CHECK(moved.SetCursor(Cursor::Crosshair));
    }
    CHECK(!moved.SetCursor({}, { 1, 1 }, {}));
    std::array<Color, 16> pixels{};
    pixels.fill(Color{ 255, 64, 32, 128 });
    pixels[0] = Color::Transparent;
    for (auto size : { Size2u{}, Size2u{ 2, 4 }, Size2u{ 257, 1 }, Size2u{ 1, 257 } }) {
      const auto invalid = moved.SetIcon(pixels, size);
      CHECK(!invalid && invalid.error().Code() == ErrorCode::InvalidArgument);
    }
    if (capabilities.icon) {
      CHECK(moved.SetIcon(pixels, { 4, 4 }));
      CHECK(moved.SetIcon(pixels, { 8, 2 }));
      CHECK(moved.ResetIcon());
    } else {
      const auto unsupported = moved.SetIcon(pixels, { 4, 4 });
      CHECK(!unsupported && unsupported.error().Code() == ErrorCode::Unsupported);
      const auto reset = moved.ResetIcon();
      CHECK(!reset && reset.error().Code() == ErrorCode::Unsupported);
    }
    if (capabilities.customCursor) {
      CHECK(!moved.SetCursor(pixels, { 4, 4 }, { 4, 0 }));
      CHECK(moved.SetCursor(pixels, { 4, 4 }, { 1, 1 }));
      pixels.fill(Color::Red);
      CHECK(moved.SetCursor(pixels, { 4, 4 }, { 0, 3 }));
      CHECK(moved.SetCursor(Cursor::Arrow));
    } else {
      const auto unsupported = moved.SetCursor(pixels, { 4, 4 }, {});
      CHECK(!unsupported && unsupported.error().Code() == ErrorCode::Unsupported);
    }
#ifdef __APPLE__
    CHECK(std::holds_alternative<AppKitHandle>(moved.Handle()));
#endif
    const auto devices = Gamepads();
    if (devices) {
      std::set<GamepadId> ids;
      for (const auto &device : *devices) {
        CHECK(device.id != 0 && ids.insert(device.id).second);
        for (std::size_t axis = 0; axis < device.axes.size(); ++axis) {
          const float minimum = axis < static_cast<std::size_t>(GamepadAxis::LeftTrigger) ? -1.f : 0.f;
          CHECK(device.axes[axis] >= minimum && device.axes[axis] <= 1.f);
        }
      }
      CHECK(!Vibrate(0, -1, Seconds{ 0 }));
    } else {
      CHECK(std::holds_alternative<WaylandHandle>(moved.Handle()) ||
            std::holds_alternative<X11Handle>(moved.Handle()));
      CHECK(devices.error().Code() == ErrorCode::Unsupported ||
            devices.error().Code() == ErrorCode::Platform);
    }
    CHECK(moved.SetSize({ 360, 270 }));
    auto created = WaitEvent();
    CHECK(created.IsType<EventWindowCreated>() && created.Window() == id);

    bool sawSecond = false;
    while (auto event = PollEvent()) {
      if (event.IsType<EventWindowCreated>()) {
        CHECK(event.Window() == secondId);
        sawSecond = true;
      }
    }
    CHECK(sawSecond);

    if (capabilities.customCursor) {
      CHECK(moved.SetCursor(pixels, { 4, 4 }, { 0, 0 }));
    }
    second = std::move(moved);
    // Window explicitly guarantees IsOpen() on the moved-from owner.
    // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    CHECK(!moved.IsOpen() && second.Id() == id);
    CheckPointerModes(second);
    while (auto event = PollEvent()) {
      CHECK(event.Window() != secondId);
    }
  }
  CHECK(!Gamepads());
  CHECK(!WaitEvent());
  CHECK(!PollEvent());
}

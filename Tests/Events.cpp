#include "../Source/Window/GamepadEvents.hpp"
#include "../Source/Window/KeyMapping.hpp"
#include "../Source/Window/LinuxGamepad.hpp"
#include "../Source/Window/LinuxInput.hpp"
#include "../Source/Window/Peer.hpp"
#include "../Source/Window/Pixels.hpp"
#include "../Source/Window/Transfer.hpp"
#include "../Source/Window/WaylandOutput.hpp"
#include "../Source/Window/X11Mode.hpp"
#include "../Source/Window/XInputMapping.hpp"
#include "Check.hpp"
#include "Contacts.hpp"

#ifndef _WIN32
#include "../Source/Window/LinuxWake.hpp"

#include <poll.h>
#endif

#include <array>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <vector>

#include <Dune/Dune.hpp>

namespace {
void TestKeyboard() {
  using namespace dune;
  using namespace dune::detail;
  static_assert(ApplePosition(53) == PhysicalKey::Escape && AppleKey(ApplePosition(53), 0) == Key::Escape);
  static_assert(WindowsPosition(1) == PhysicalKey::Escape && CharacterKey(27) == Key::Escape);
  static_assert(XkbPosition("ESC") == PhysicalKey::Escape && XkbKey(0xff1b) == Key::Escape);
  static_assert(ApplePosition(13) == WindowsPosition(17) && XkbPosition("AD02") == PhysicalKey::W);
  static_assert(AppleKey(ApplePosition(13), 'z') == Key::Z);
  static_assert(WindowsPosition(0x11d) == PhysicalKey::RightControl);
  static_assert(ApplePosition(76) == PhysicalKey::KeypadEnter);
  static_assert(XkbKey(0xffd5) == Key::F24 && XkbPosition("FK24") == PhysicalKey::F24);
  static_assert(ApplePosition(9999) == PhysicalKey::Unknown && WindowsPosition(9999) == PhysicalKey::Unknown);
  static_assert(XkbPosition("???") == PhysicalKey::Unknown && XkbKey(0x1008ff01) == Key::Unknown);
  CHECK(KeyName(PhysicalKey::W) == "W" && KeyName(Key::Escape) == "Escape");
  CHECK(KeyName(Key::Unknown) == "Unknown" && KeyName(PhysicalKey::Unknown) == "Unknown");
  // Deliberately replay an out-of-range value from a newer keyboard recording.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  CHECK(KeyName(static_cast<PhysicalKey>(999)) == "Unknown");
  CHECK(KeyName(Key::PageDown) == "Page Down");
#ifdef __APPLE__
  static_assert(Modifier::Primary == Modifier::Super);
#else
  static_assert(Modifier::Primary == Modifier::Control);
#endif
  InputState state;
  const EventKey legacy{ 100, 'A', {}, true, false };
  CHECK(legacy.key == Key::Unknown && legacy.physical == PhysicalKey::Unknown);
  CHECK(!Shortcut{}.Matches(legacy) && !Shortcut{ PhysicalKey::Unknown }.Matches(legacy));
  state.Apply({ 7, legacy });
  CHECK(state.Pressed(100) && !state.Pressed(Key::Unknown) && !state.Pressed(PhysicalKey::Unknown));

  const auto modifiers = Flags{ Modifier::Primary } | Modifier::Shift;
  Shortcut binding{ Key::Z, modifiers };
  EventKey key{ 17, 'z', modifiers | Modifier::CapsLock, true, false, Key::Z, PhysicalKey::W };
  CHECK(binding.Matches(key) && !Shortcut{ Key::Z, Modifier::Primary }.Matches(key));
  state.Apply({ 7, key });
  CHECK(state.Pressed(17) && state.Pressed(Key::Z) && state.Pressed(PhysicalKey::W));
  key.repeated = true;
  CHECK(!binding.Matches(key));
  binding.allowRepeat = true;
  CHECK(binding.Matches(key));
  state.Apply({ 7, key });
  key.key = Key::W; // Switching layouts does not move the key or strand the earlier press.
  CHECK(!binding.Matches(key));
  binding.key = PhysicalKey::W;
  CHECK(binding.Matches(key));
  key.pressed = false;
  key.repeated = false;
  CHECK(!binding.Matches(key));
  state.Apply({ 7, key });
  CHECK(!state.Pressed(17) && !state.Pressed(Key::Z) && !state.Pressed(PhysicalKey::W));

  key.pressed = true;
  state.Apply({ 7, key });
  key.scanCode = 19;
  key.physical = PhysicalKey::R;
  state.Apply({ 7, key });
  key.pressed = false;
  state.Apply({ 7, key });
  CHECK(state.Pressed(Key::W) && state.Pressed(PhysicalKey::W) && !state.Pressed(PhysicalKey::R));
  state.Apply({ 7, EventFocus{ false } });
  CHECK(!state.Pressed(Key::W) && !state.Pressed(PhysicalKey::W) && !state.Modifiers());
}

void TestFileDrops() {
  using namespace dune::detail;
#if defined(__linux__)
  // These should return before creating a display or touching a live selection.
  const auto read = dune::ClipboardText();
  CHECK(!read && read.error().Code() == dune::ErrorCode::InvalidState);
  const auto write = dune::SetClipboardText("before any window");
  CHECK(!write && write.error().Code() == dune::ErrorCode::InvalidState);
  const auto invalid = dune::SetClipboardText(std::string_view{ "a\0b", 3 });
  CHECK(!invalid && invalid.error().Code() == dune::ErrorCode::InvalidArgument);
  const auto huge = dune::SetClipboardText(std::string(MaxTransferBytes + 1, 'a'));
  CHECK(!huge && huge.error().Code() == dune::ErrorCode::LimitExceeded);
#endif
  const auto paths = ParseFileUris("# source\r\n\r\nfile:///tmp/one%20two+three\r\n"
                                   "FiLe://LOCALHOST/tmp/%C3%85%23%3F%25\n"
                                   "file://remote/tmp/ignored\nfile:/a/%2520\nfile:///💧");
  CHECK(paths.size() == 4);
  CHECK(paths[0].u8string() == u8"/tmp/one two+three");
  CHECK(paths[1].u8string() == u8"/tmp/Å#?%");
  CHECK(paths[2].u8string() == u8"/a/%20");
  CHECK(paths[3].u8string() == u8"/💧");
  for (auto bad : { "",
                    "# comment",
                    "file:",
                    "file:relative",
                    "file://localhost",
                    "file://localhost.evil/x",
                    "file://user@localhost/x",
                    "file:////remote/path",
                    "file:///a#b",
                    "file:///a?b",
                    "file:///a b",
                    "file:///%",
                    "file:///%0",
                    "file:///%g0",
                    "file:///%00",
                    "file:///%2F",
                    "file:///%0a",
                    "file:///%ed%a0%80",
                    "file:///\xff",
                    "https://example.com/a" }) {
    CHECK(ParseFileUris(bad).empty());
  }
  CHECK(ParseFileUris(std::string_view{ "file:///a\0b", 11 }).empty());
  CHECK(ParseFileUris("file:///" + std::string(4096, 'a')).empty());
  std::string batch;
  for (std::size_t n = 0; n < MaxDroppedFiles; ++n) {
    batch += "file:///tmp/sample\r\n";
  }
  CHECK(ParseFileUris(batch).size() == MaxDroppedFiles);
  CHECK(ParseFileUris(batch + "file:///overflow").empty());
  batch.resize(MaxTransferBytes, '#');
  CHECK(ParseFileUris(batch).size() == MaxDroppedFiles);
  batch += 'x';
  CHECK(ParseFileUris(batch).empty());
}

void TestLinuxInput() {
  using namespace dune;
#ifndef _WIN32
  // Exercise the nonblocking wake path independently of Xlib and Wayland.
  auto &pipe = detail::WakePipe::Instance();
  const auto flags = fcntl(pipe.Reader(), F_GETFL);
  CHECK(flags >= 0 && (flags & O_NONBLOCK));
  pipe.Drain();
  pollfd descriptor{ pipe.Reader(), POLLIN, 0 };
  CHECK(poll(&descriptor, 1, 0) == 0);
  pipe.Signal();
  pipe.Signal();
  CHECK(poll(&descriptor, 1, 0) == 1 && (descriptor.revents & POLLIN));
  pipe.Drain();
  CHECK(poll(&descriptor, 1, 0) == 0);
#endif
  detail::Preedit edit;
  CHECK(edit.Replace(0, 0, "Å中🪐x"));
  CHECK(edit.Replace(1, 2, "文字") && edit.Text() == "Å文字x");
  CHECK(edit.Replace(3, 1, {}) && edit.Text() == "Å文字");
  CHECK(!edit.Replace(-1, 0, "a") && !edit.Replace(4, 0, "b"));
  CHECK(!edit.Replace(2, 2, "c") && !edit.Replace(0, 0, "\xff"));
  CHECK(!edit.Replace(1, 0, std::string(detail::Preedit::MaxBytes, 'x')));
  CHECK(edit.Text() == "Å文字");

  struct Receiver {
    std::vector<Event> events;
    void Emit(Event::Payload value) {
      events.emplace_back(1, std::move(value));
    }
  } window;
  detail::TextTransaction batch;
  batch.StagePreedit("ni");
  CHECK(batch.Composing() && window.events.empty());
  batch.Done(window);
  batch.StageCommit("你");
  batch.StagePreedit("h");
  batch.Done(window);
  batch.StagePreedit(nullptr);
  batch.Done(window);
  batch.Done(window);
  CHECK(window.events.size() == 5 && !batch.Composing());
  CHECK(window.events[0].GetIf<EventComposition>()->text == "ni");
  CHECK(window.events[1].GetIf<EventComposition>()->text.empty());
  CHECK(window.events[2].GetIf<EventText>()->text == "你");
  CHECK(window.events[3].GetIf<EventComposition>()->text == "h");
  CHECK(window.events[4].GetIf<EventComposition>()->text.empty());
  try {
    batch.StageCommit("\xff");
    CHECK(false);
  } catch (const std::runtime_error &) {
  }

  detail::Activation activation;
  std::vector<bool> states;
  for (bool focused : { false, true, true, false, false }) {
    activation.Update(focused, [&](EventActivation event) { states.push_back(event.active); });
  }
  CHECK(states == std::vector<bool>{ true, false });
  CHECK(detail::WaylandPixels({ 801, 602 }, 150) == Size2u{ 1001, 753 });
  CHECK(detail::WaylandPixels({ 1, 1 }, 60) == Size2u{ 1, 1 });
  CHECK(detail::WaylandPixels({ 32767, 1 }, 240) == Size2u{ 65534, 2 });
  for (unsigned scale : { 0u, ~0u }) {
    try {
      (void)detail::WaylandPixels({ 1, 1 }, scale);
      CHECK(false);
    } catch (const std::length_error &) {
    }
  }
}

void TestDisplays() {
  using namespace dune;
  static_assert(detail::X11RefreshRate(148500000, 2200, 1125, false, false) == 60);
  static_assert(detail::X11RefreshRate(148500000, 2200, 1125, true, false) == 120);
  static_assert(detail::X11RefreshRate(148500000, 2200, 1125, false, true) == 30);
  static_assert(detail::X11RefreshRate(148500000, 2200, 1125, true, true) == 60);
  static_assert(detail::X11RefreshRate(0, 2200, 1125, false, false) == 0);
  static_assert(detail::X11RefreshRate(148500000, 0, 1125, false, false) == 0);
  static_assert(detail::X11RefreshRate(148500000, 2200, 0, false, false) == 0);
  static_assert(detail::X11RefreshRate(1, 65536, 65536, false, false) == 0x1p-32);

  detail::WaylandOutput output{ "fallback" };
  output.Mode({ 1280, 720 }, 60000, false);
  output.Mode({ 1280, 720 }, 60000, false);
  CHECK(!output.Done() && !output.Current());
  output.Geometry({ -40, 20 }, true);
  output.Scale(2);
  output.Mode({ 1920, 1081 }, 59940, true);
  CHECK(!output.Current() && output.Done());
  const auto first = *output.Current();
  CHECK(first.name == "fallback" && first.scale == 2 && !first.primary);
  CHECK(first.bounds == Recti{ -40, 20, 541, 960 });
  CHECK(first.refreshRate == 59.94 && first.modes.size() == 2);
  CHECK(first.modes.front() == DisplayMode{ { 1920, 1081 }, 59.94 });
  CHECK(first.modes.back() == DisplayMode{ { 1280, 720 }, 60 });
  CHECK(!output.Done());
  // A new configure remains private until done. Repeated current-only
  // announcements cannot grow the list of supported resolutions.
  output.Name("DP-1");
  output.Geometry({ 0, 0 }, false);
  output.Mode({ 1280, 720 }, 60000, true);
  CHECK(output.Current()->bounds == first.bounds && output.Current()->name == first.name);
  CHECK(output.Done() && output.Current()->name == "DP-1");
  CHECK(output.Current()->modes.size() == 1 && output.Current()->bounds == Recti{ 0, 0, 640, 360 });
  output.Mode({ std::numeric_limits<int>::max(), 1 }, -1, true);
  CHECK(output.Done() && output.Current()->bounds.width == 1073741824);
  CHECK(output.Current()->refreshRate == 0);
  for (int bad : { -1, 0 }) {
    try {
      output.Mode({ bad, 80 }, 60, true);
      CHECK(false);
    } catch (const std::runtime_error &) {
    }
    try {
      output.Scale(bad);
      CHECK(false);
    } catch (const std::runtime_error &) {
    }
  }
  CHECK(!output.Done());

  Event change{ 0, EventMonitorsChanged{} };
  CHECK(change.Window() == 0 && change.IsType<EventMonitorsChanged>());
}

void TestGamepadSamples() {
  using namespace dune;
  static_assert(detail::LinuxStick(-32768) == -1 && detail::LinuxStick(-32767) == -1);
  static_assert(detail::LinuxStick(0) == 0 && detail::LinuxStick(32767) == 1);
  static_assert(detail::LinuxTrigger(-32768) == 0 && detail::LinuxTrigger(0) == .5f &&
                detail::LinuxTrigger(32767) == 1);
  constexpr auto axes = detail::XInputAxes(-32768, 32767, 32767, -32768, 0, 255);
  static_assert(axes == std::array{ -1.f, -1.f, 1.f, 1.f, 0.f, 1.f });
  constexpr auto buttons = detail::XInputButtons(0x1008);
  static_assert(buttons.Contains(GamepadButton::South) && buttons.Contains(GamepadButton::Right));
  static_assert(!buttons.Contains(GamepadButton::East) && !detail::XInputButtons(0x0c00));
  constexpr std::array mapping{ GamepadButton::Up,
                                GamepadButton::Down,
                                GamepadButton::Left,
                                GamepadButton::Right,
                                GamepadButton::Menu,
                                GamepadButton::Options,
                                GamepadButton::LeftStick,
                                GamepadButton::RightStick,
                                GamepadButton::LeftShoulder,
                                GamepadButton::RightShoulder,
                                GamepadButton{},
                                GamepadButton{},
                                GamepadButton::South,
                                GamepadButton::East,
                                GamepadButton::West,
                                GamepadButton::North };
  for (std::size_t bit = 0; bit < mapping.size(); ++bit) {
    CHECK(detail::XInputButtons(static_cast<std::uint16_t>(1u << bit)) == mapping[bit]);
  }
  GamepadState state{ .id = 42, .name = "pad" };
  std::vector<Event> events;
  const auto emit = [&](auto value) { events.emplace_back(0, value); };
  detail::ApplyGamepadSample(state, buttons, axes, emit);
  CHECK(events.size() == 7 && state.buttons == buttons && state.axes == axes);
  CHECK(events[0].GetIf<EventGamepadButton>()->button == GamepadButton::South);
  CHECK(events[1].GetIf<EventGamepadButton>()->button == GamepadButton::Right);
  CHECK(events[1].GetIf<EventGamepadButton>()->pressed);
  CHECK(events.back().GetIf<EventGamepadAxis>()->axis == GamepadAxis::RightTrigger);
  CHECK(events.back().GetIf<EventGamepadAxis>()->id == 42);
  events.clear();
  detail::ApplyGamepadSample(state, buttons, axes, emit);
  CHECK(events.empty());
  auto next = axes;
  next[0] = 0;
  detail::ApplyGamepadSample(state, GamepadButton::Right, next, emit);
  CHECK(events.size() == 2 && !events.front().GetIf<EventGamepadButton>()->pressed);
  CHECK(events.back().GetIf<EventGamepadAxis>()->value == 0);
  CHECK(state.id == 42 && state.name == "pad" && state.Axis(GamepadAxis::LeftX) == 0);
}
} // namespace

int main() {
  using namespace dune;
  TestKeyboard();
  TestContacts();
  TestLinuxContacts();
  TestFileDrops();
  TestDisplays();
  TestLinuxInput();
  TestGamepadSamples();
  static_assert(detail::PremultipliedArgb({ 255, 128, 1, 128 }) == 0x80804001u);
  static_assert(detail::PremultipliedArgb({ 255, 128, 1, 0 }) == 0u);
  static_assert(detail::PremultipliedArgb({ 1, 2, 3, 255 }) == 0xff010203u);
  static_assert(!std::is_copy_constructible_v<Window>);
  static_assert(std::is_nothrow_move_constructible_v<Window>);
  CHECK(!PollEvent());
  CHECK(!WaitEvent());
  WakeEventLoop();
  CHECK(WaitEventFor(Seconds{ 1 }).status == WaitStatus::Closed);
  CHECK(WaitEventUntil(Clock::time_point::max()).status == WaitStatus::Closed);

  for (const auto &config : { WindowConfig{ .opacity = -.1f }, WindowConfig{ .opacity = 1.1f },
                              WindowConfig{ .opacity = std::numeric_limits<float>::quiet_NaN() },
                              WindowConfig{ "empty", { 0, 5 } }, WindowConfig{ "oversize", { 32768, 5 } },
                              WindowConfig{ std::string("a\0b", 3) }, WindowConfig{ "\xed\xa0\x80" },
                              WindowConfig{ "\xf0\x80\x80\x80" }, WindowConfig{ "\xc2" } }) {
    try {
      Window window{ config };
      CHECK(false);
    } catch (const std::invalid_argument &) {
    }
  }

  CHECK(!Gamepads());
  CHECK(!Vibrate(0, 0, Seconds{ -1 }));
  CHECK(NormalizeAxis(0.08f) == 0.f);
  CHECK(NormalizeAxis(-1.1f) == -1.f);
  CHECK(NormalizeAxis(0.5f, { .deadZone = 0, .inverted = true }) == -0.5f);
  CHECK(NormalizeAxis(4.f, { .minimum = -4, .center = 2, .maximum = 6, .deadZone = 0 }) == 0.5f);
  CHECK(!NormalizeAxis(1.f, { .maximum = 0 }));
  CHECK(!NormalizeAxis(0.f, { .deadZone = 1 }));

  auto start = Clock::now();
  Event event{ 7, EventKey{ 123, 'A', Modifier::Shift, true, false } };
  CHECK(event.Window() == 7 && event.Timestamp() >= start);
  CHECK(event && event.IsType<EventKey>() && !event.GetIf<EventText>());
  CHECK(event.Visit([](auto &value) { return std::is_same_v<std::decay_t<decltype(value)>, EventKey>; }));

  InputState state;
  state.Apply(event);
  state.Apply(event);
  CHECK(state.Pressed(123) && state.Modifiers().Contains(Modifier::Shift));
  // Wayland compositor masks can arrive separately, including after focus entry.
  detail::WindowPeer::UpdateModifiers(state, {});
  CHECK(!state.Modifiers() && state.Pressed(123));
  detail::WindowPeer::UpdateModifiers(state, Modifier::Control);
  CHECK(state.Modifiers() == Modifier::Control && state.Pressed(123));
  state.Apply({ 7, EventKey{ 123, 'A', {}, false, false } });
  CHECK(!state.Pressed(123));
  state.Apply(event);
  state.Apply({ 7, EventMouseButton{ MouseButton::Left, true, { 23, 9 } } });
  CHECK(state.Pressed(MouseButton::Left) && state.MousePosition() == Point2f{ 23, 9 });
  state.Apply({ 7, EventFocus{ false } });
  CHECK(!state.Pressed(123) && !state.Pressed(MouseButton::Left) && !state.Modifiers());
  Event text{ 1, EventText{ "Ångström 💧" } };
  auto copy = text;
  text = {};
  CHECK(copy.GetIf<EventText>()->text == "Ångström 💧");
}

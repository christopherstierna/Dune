#include "LinuxGamepad.hpp"

#include "Peer.hpp"
#if __has_include(<linux/input.h>) && __has_include(<sys/sysmacros.h>)
#include "LinuxRumble.hpp"
#define DUNE_LINUX_RUMBLE 1
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <iterator>
#include <linux/joystick.h>
#include <optional>
#include <span>
#include <sys/ioctl.h>
#include <unistd.h>

namespace dune {
namespace {
// A missing slot or a concurrent unplug is a normal discovery result. Preserve
// errors from other slots so an empty result never masks a denied device.
struct Failure {
  int code{};

  void Record(int error) {
    if (error == EACCES || error == EPERM ||
        (!code && error != ENOENT && error != ENODEV && error != ENXIO)) {
      code = error;
    }
  }
};

// Read the kernel's button and axis maps. Device-specific event indices do
// not necessarily match the positions of the standard gamepad controls.
struct Controller {
  int descriptor;
  GamepadState state;
#ifdef DUNE_LINUX_RUMBLE
  detail::LinuxRumble rumble;
#endif
  unsigned char buttonCount{}, axisCount{};
  std::array<unsigned short, KEY_MAX - BTN_MISC + 1> buttonMap{};
  std::array<unsigned char, ABS_CNT> axisMap{};
  Flags<GamepadButton> buttons, hats;
  std::array<float, 6> axes{};
  int leftTrigger{}, rightTrigger{};

  explicit Controller(int fd) noexcept : descriptor(fd) {}
  Controller(const Controller &) = delete;
  Controller &operator=(const Controller &) = delete;
  ~Controller() {
    close(descriptor);
  }

  bool Map(Failure &failure) {
    if (ioctl(descriptor, JSIOCGBUTTONS, &buttonCount) < 0 ||
        ioctl(descriptor, JSIOCGBTNMAP, buttonMap.data()) < 0) {
      failure.Record(errno);
      return false;
    }
    if (buttonCount > buttonMap.size()) {
      failure.Record(EINVAL);
      return false;
    }
    // BTN_GAMEPAD aliases BTN_SOUTH. Exclude flight sticks, wheels and
    // unrelated devices exposed through the same joystick API.
    const auto codes = std::span{ buttonMap }.first(buttonCount);
    if (std::ranges::find(codes, BTN_GAMEPAD) == codes.end()) {
      return false;
    }
    if (ioctl(descriptor, JSIOCGAXES, &axisCount) < 0 || ioctl(descriptor, JSIOCGAXMAP, axisMap.data()) < 0) {
      failure.Record(errno);
      return false;
    }
    if (axisCount > axisMap.size()) {
      failure.Record(EINVAL);
      return false;
    }
    const auto available = std::span{ axisMap }.first(axisCount);
    const auto trigger = [&](int standard, int alternate) {
      if (std::ranges::find(available, standard) != available.end()) {
        return standard;
      }
      return std::ranges::find(available, alternate) != available.end() ? alternate : -1;
    };
    leftTrigger = trigger(ABS_HAT2Y, ABS_Z);
    rightTrigger = trigger(ABS_HAT2X, ABS_RZ);

    std::array<char, 256> label{};
    if (ioctl(descriptor, JSIOCGNAME(label.size()), label.data()) > 0) {
      state.name.assign(label.begin(), std::ranges::find(label, '\0'));
    }
    if (state.name.empty() || !detail::ValidText(state.name)) {
      state.name = "Gamepad";
    }
    return true;
  }

  void Button(int code, bool down) {
    struct Mapping {
      int code;
      GamepadButton button;
    };
    constexpr Mapping mapping[]{
      { BTN_SOUTH, GamepadButton::South },      { BTN_EAST, GamepadButton::East },
      { BTN_WEST, GamepadButton::West },        { BTN_NORTH, GamepadButton::North },
      { BTN_START, GamepadButton::Menu },       { BTN_SELECT, GamepadButton::Options },
      { BTN_THUMBL, GamepadButton::LeftStick }, { BTN_THUMBR, GamepadButton::RightStick },
      { BTN_TL, GamepadButton::LeftShoulder },  { BTN_TR, GamepadButton::RightShoulder },
      { BTN_DPAD_UP, GamepadButton::Up },       { BTN_DPAD_DOWN, GamepadButton::Down },
      { BTN_DPAD_LEFT, GamepadButton::Left },   { BTN_DPAD_RIGHT, GamepadButton::Right }
    };
    if (const auto match = std::ranges::find(mapping, code, &Mapping::code); match != std::end(mapping)) {
      buttons.Set(match->button, down);
    } else if (code == BTN_TL2 && leftTrigger < 0) {
      axes[static_cast<std::size_t>(GamepadAxis::LeftTrigger)] = down ? 1.f : 0.f;
    } else if (code == BTN_TR2 && rightTrigger < 0) {
      axes[static_cast<std::size_t>(GamepadAxis::RightTrigger)] = down ? 1.f : 0.f;
    }
  }

  void Axis(int code, std::int16_t value) {
    if (code == leftTrigger || code == rightTrigger) {
      const auto axis = code == leftTrigger ? GamepadAxis::LeftTrigger : GamepadAxis::RightTrigger;
      axes[static_cast<std::size_t>(axis)] = detail::LinuxTrigger(value);
      return;
    }
    switch (code) {
    case ABS_X:
      axes[static_cast<std::size_t>(GamepadAxis::LeftX)] = detail::LinuxStick(value);
      break;
    case ABS_Y:
      axes[static_cast<std::size_t>(GamepadAxis::LeftY)] = detail::LinuxStick(value);
      break;
    case ABS_RX:
      axes[static_cast<std::size_t>(GamepadAxis::RightX)] = detail::LinuxStick(value);
      break;
    case ABS_RY:
      axes[static_cast<std::size_t>(GamepadAxis::RightY)] = detail::LinuxStick(value);
      break;
    case ABS_HAT0X:
      hats.Set(GamepadButton::Left, value < 0).Set(GamepadButton::Right, value > 0);
      break;
    case ABS_HAT0Y:
      hats.Set(GamepadButton::Up, value < 0).Set(GamepadButton::Down, value > 0);
      break;
    case ABS_HAT1X:
      hats.Set(GamepadButton::RightShoulder, value > 0);
      break;
    case ABS_HAT1Y:
      hats.Set(GamepadButton::LeftShoulder, value > 0);
      break;
    }
  }

  bool Read(Failure &failure) {
    // A single nonblocking batch per pass bounds work even during a flood.
    // Allow room for all startup samples and the driver's pending event queue.
    std::array<js_event, 384> events;
    const auto count = read(descriptor, events.data(), sizeof(events));
    if (count < 0) {
      if (errno == EAGAIN || errno == EINTR) {
        return true;
      }
      failure.Record(errno);
      return false;
    }
    const auto bytes = static_cast<std::size_t>(count);
    if (!bytes || bytes % sizeof(js_event)) {
      failure.Record(bytes ? EIO : ENODEV);
      return false;
    }
    for (const auto &event : std::span{ events }.first(bytes / sizeof(js_event))) {
      const int type = event.type & ~JS_EVENT_INIT;
      if (type == JS_EVENT_BUTTON && event.number < buttonCount) {
        Button(buttonMap[event.number], event.value != 0);
      } else if (type == JS_EVENT_AXIS && event.number < axisCount) {
        Axis(axisMap[event.number], event.value);
      } else {
        continue;
      }
      // Drivers can expose both an analog hat and digital d-pad buttons.
      // Keep press/release pairs from a single batch in their original order.
      detail::UpdateGamepad(state, buttons | hats, axes);
    }
    return true;
  }
};

struct Devices {
  std::array<std::optional<Controller>, 32> slots;
  GamepadId next = 1;
  Clock::time_point nextProbe{};
  Failure failure;
};

Devices &Controllers() {
  static Devices devices;
  return devices;
}
} // namespace

bool detail::SampleGamepads() {
  auto &devices = Controllers();
  const auto now = Clock::now();
  const bool probe = now >= devices.nextProbe;
  // Keep the last discovery error available to Gamepads() between probes.
  auto &failure = devices.failure;
  if (probe) {
    devices.nextProbe = now + std::chrono::milliseconds{ 500 };
    failure = {};
  }
  bool active = false;
  for (std::size_t i = 0; i < devices.slots.size(); ++i) {
    auto &slot = devices.slots[i];
    if (!slot) {
      if (!probe) {
        continue;
      }
      char path[40];
      std::snprintf(path, sizeof(path), "/dev/input/js%zu", i);
      const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
      if (fd < 0) {
        failure.Record(errno);
        continue;
      }
      try {
        slot.emplace(fd);
        if (!slot->Map(failure)) {
          slot.reset();
          continue;
        }
#ifdef DUNE_LINUX_RUMBLE
        slot->state.vibration = slot->rumble.Attach(fd);
#endif
        slot->state.id = devices.next++;
        EmitGlobal(EventGamepadConnection{ slot->state.id, true });
      } catch (...) {
        slot.reset();
        throw;
      }
    }
    if (!slot->Read(failure)) {
      const auto id = slot->state.id;
      slot.reset();
      EmitGlobal(EventGamepadConnection{ id, false });
      continue;
    }
    active = true;
  }
  return active;
}

void detail::ReleaseGamepads() {
  auto &devices = Controllers();
  for (auto &slot : devices.slots) {
    slot.reset();
  }
  devices.nextProbe = {};
  devices.failure = {};
}

std::expected<std::vector<GamepadState>, Error> Gamepads() {
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Controller discovery requires the main thread and an open window" });
  }
  // Return usable controllers even if some other nodes are inaccessible.
  auto &devices = Controllers();
  if (!detail::SampleGamepads() && devices.failure.code) {
    return detail::PlatformError(devices.failure.code == EACCES || devices.failure.code == EPERM
                                     ? "Permission denied reading Linux joysticks"
                                     : "Cannot query Linux joysticks");
  }
  std::vector<GamepadState> result;
  for (const auto &slot : devices.slots) {
    if (slot) {
      result.push_back(slot->state);
    }
  }
  return result;
}

detail::Status Vibrate(GamepadId id, float intensity, Seconds duration) {
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Vibration requires the main thread and an open window" });
  }
  if (!(intensity >= 0 && intensity <= 1 && duration.count() > 0 && duration.count() <= 5)) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Vibration requires intensity [0,1] and duration (0,5] seconds" });
  }
  for (auto &slot : Controllers().slots) {
    if (slot && slot->state.id == id) {
#ifdef DUNE_LINUX_RUMBLE
      return slot->rumble.Play(intensity, duration);
#else
      return detail::Unsupported("Controller vibration");
#endif
    }
  }
  return std::unexpected(Error{ ErrorCode::DeviceLost, "Controller is not connected" });
}
} // namespace dune

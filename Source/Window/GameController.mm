#include "Peer.hpp"

#import <CoreHaptics/CoreHaptics.h>
#import <GameController/GameController.h>
#include <algorithm>

namespace dune {
namespace {
struct Controller {
  GCController *device;
  CHHapticEngine *engine = nil;
  id<CHHapticPatternPlayer> player = nil;
  GamepadState state;
};

std::vector<Controller> &Controllers() {
  static std::vector<Controller> devices;
  return devices;
}

void Sample(Controller &controller) {
  auto profile = controller.device.extendedGamepad;
  Flags<GamepadButton> buttons;
  buttons.Set(GamepadButton::South, profile.buttonA.pressed);
  buttons.Set(GamepadButton::East, profile.buttonB.pressed);
  buttons.Set(GamepadButton::West, profile.buttonX.pressed);
  buttons.Set(GamepadButton::North, profile.buttonY.pressed);
  buttons.Set(GamepadButton::Left, profile.dpad.left.pressed);
  buttons.Set(GamepadButton::Right, profile.dpad.right.pressed);
  buttons.Set(GamepadButton::Up, profile.dpad.up.pressed);
  buttons.Set(GamepadButton::Down, profile.dpad.down.pressed);
  buttons.Set(GamepadButton::LeftShoulder, profile.leftShoulder.pressed);
  buttons.Set(GamepadButton::RightShoulder, profile.rightShoulder.pressed);
  buttons.Set(GamepadButton::LeftStick, profile.leftThumbstickButton.pressed);
  buttons.Set(GamepadButton::RightStick, profile.rightThumbstickButton.pressed);
  buttons.Set(GamepadButton::Menu, profile.buttonMenu.pressed);
  buttons.Set(GamepadButton::Options, profile.buttonOptions.pressed);

  const std::array axes{ profile.leftThumbstick.xAxis.value,  -profile.leftThumbstick.yAxis.value,
                         profile.rightThumbstick.xAxis.value, -profile.rightThumbstick.yAxis.value,
                         profile.leftTrigger.value,           profile.rightTrigger.value };
  detail::UpdateGamepad(controller.state, buttons, axes);
}
} // namespace

bool detail::SampleGamepads() {
  static GamepadId next = 1;
  auto &active = Controllers();
  NSArray<GCController *> *devices = GCController.controllers;
  std::erase_if(active, [devices](const Controller &item) {
    if ([devices containsObject:item.device]) {
      return false;
    }
    EmitGlobal(EventGamepadConnection{ item.state.id, false });
    return true;
  });

  for (GCController *device in devices) {
    if (!device.extendedGamepad) {
      continue;
    }
    auto found = std::find_if(active.begin(), active.end(),
                              [device](const auto &item) { return item.device == device; });
    if (found == active.end()) {
      Controller controller{ .device = device, .state = {} };
      controller.state.id = next++;
      const char *name = device.vendorName.UTF8String;
      controller.state.name = name ? name : "Gamepad";
      controller.state.vibration = device.haptics != nil;
      active.push_back(std::move(controller));
      found = std::prev(active.end());
      EmitGlobal(EventGamepadConnection{ found->state.id, true });
    }
    Sample(*found);
  }
  return !active.empty();
}

void detail::ReleaseGamepads() {
  Controllers().clear();
}

std::expected<std::vector<GamepadState>, Error> Gamepads() {
  @autoreleasepool {
    if (!NSThread.isMainThread || !detail::HasWindows()) {
      return std::unexpected(Error{ ErrorCode::InvalidState,
                                    "Controller discovery requires the main thread and an open window" });
    }
    detail::SampleGamepads();
    std::vector<GamepadState> result;
    result.reserve(Controllers().size());
    for (const auto &controller : Controllers()) {
      result.push_back(controller.state);
    }
    return result;
  }
}

detail::Status Vibrate(GamepadId id, float intensity, Seconds duration) {
  @autoreleasepool {
    if (!NSThread.isMainThread) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Vibration requires the main thread" });
    }
    if (!(intensity >= 0 && intensity <= 1 && duration.count() > 0 && duration.count() <= 5)) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument,
                                    "Vibration requires intensity [0,1] and duration (0,5] seconds" });
    }
    auto &active = Controllers();
    auto found =
        std::find_if(active.begin(), active.end(), [id](const auto &item) { return item.state.id == id; });
    if (found == active.end()) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Controller is not connected" });
    }
    if (!found->engine) {
      found->engine = [found->device.haptics createEngineWithLocality:GCHapticsLocalityDefault];
    }
    if (!found->engine) {
      return detail::Unsupported("Controller vibration");
    }

    NSError *error = nil;
    if (![found->engine startAndReturnError:&error]) {
      return detail::PlatformError("Cannot start the controller haptic engine");
    }
    auto strength =
        [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity
                                                      value:intensity];
    auto event = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                               parameters:@[ strength ]
                                             relativeTime:0
                                                 duration:duration.count()];
    auto pattern = [[CHHapticPattern alloc] initWithEvents:@[ event ] parameters:@[] error:&error];
    auto player = pattern ? [found->engine createPlayerWithPattern:pattern error:&error] : nil;
    if (!player || ![player startAtTime:0 error:&error]) {
      return detail::PlatformError("Cannot play the requested vibration");
    }
    [found->player stopAtTime:0 error:nil];
    found->player = player;
    return {};
  }
}
} // namespace dune

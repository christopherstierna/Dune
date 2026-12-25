#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif

#include "Peer.hpp"
#include "XInputMapping.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string>
#include <windows.h>
#include <xinput.h>

namespace dune {
namespace {
// XInputSetState leaves the motors running until the next command. Use one
// lazily created timer per stable slot so a stopped UI pump cannot prolong a pulse.
class Pulse {
public:
  Pulse() = default;
  Pulse(const Pulse &) = delete;
  Pulse &operator=(const Pulse &) = delete;
  ~Pulse() {
    Release();
  }

  bool Disconnected() const noexcept {
    return state == State::Disconnected;
  }

  DWORD Play(DWORD slot, WORD power, Seconds duration) noexcept {
    if (timer) {
      Drain();
    } else if (power) {
      timer = CreateThreadpoolTimer(Expire, this, nullptr);
      if (!timer) {
        return ERROR_NOT_ENOUGH_MEMORY;
      }
    }
    if (Disconnected()) {
      return ERROR_DEVICE_NOT_CONNECTED;
    }

    index = slot;
    XINPUT_VIBRATION motors{ power, power };
    const auto status = XInputSetState(index, &motors);
    if (status != ERROR_SUCCESS) {
      // We canceled the old deadline. Do not leave an earlier pulse running.
      if (status != ERROR_DEVICE_NOT_CONNECTED) {
        Stop();
      }
      return status;
    }
    state = power ? State::Running : State::Stopped;
    if (power) {
      // Negative FILETIME means a relative delay, measured in 100 ns units.
      const auto ticks = static_cast<std::int64_t>(std::ceil(duration.count() * 10'000'000));
      const auto relative = static_cast<std::uint64_t>(-ticks);
      FILETIME due{ static_cast<DWORD>(relative), static_cast<DWORD>(relative >> 32) };
      SetThreadpoolTimer(timer, &due, 0, 0);
    }
    return ERROR_SUCCESS;
  }

  void Release(bool removed = false) noexcept {
    if (timer) {
      Drain();
      if (!removed) {
        Stop();
      }
      CloseThreadpoolTimer(timer);
      timer = nullptr;
    }
    state = State::Stopped;
  }

private:
  enum class State { Stopped, Running, Disconnected };

  // Only the UI thread arms or releases a timer. Cancel and join any queued
  // callback before reusing its context or overwriting a newer motor request.
  void Drain() noexcept {
    SetThreadpoolTimer(timer, nullptr, 0, 0);
    WaitForThreadpoolTimerCallbacks(timer, TRUE);
  }

  void Stop() noexcept {
    if (state != State::Running) {
      return;
    }
    // A one-shot deadline has no later callback to recover a transient error.
    // Retry once, preserving Running for another stop on teardown if both fail.
    XINPUT_VIBRATION off{};
    for (int attempt = 0; attempt < 2; ++attempt) {
      const auto status = XInputSetState(index, &off);
      if (status == ERROR_SUCCESS) {
        state = State::Stopped;
        return;
      }
      if (status == ERROR_DEVICE_NOT_CONNECTED) {
        state = State::Disconnected;
        return;
      }
    }
  }

  static void CALLBACK Expire(PTP_CALLBACK_INSTANCE, void *data, PTP_TIMER) noexcept {
    // The timer never touches the event queue or the controller snapshot.
    static_cast<Pulse *>(data)->Stop();
  }

  DWORD index{};
  PTP_TIMER timer{};
  std::atomic<State> state{ State::Stopped };
};

struct Controller {
  GamepadState state;
  Clock::time_point nextProbe{};
  Pulse pulse;
};

auto &Controllers() {
  static std::array<Controller, XUSER_MAX_COUNT> controllers;
  return controllers;
}

void Disconnect(Controller &controller) {
  controller.pulse.Release(true);
  const auto id = controller.state.id;
  controller.state = {};
  controller.nextProbe = Clock::now() + std::chrono::milliseconds{ 250 };
  detail::EmitGlobal(EventGamepadConnection{ id, false });
}

struct Scan {
  bool connected{};
  bool failed{};
};

Scan Sample() {
  static GamepadId next = 1;
  Scan scan;
  const auto now = Clock::now();
  for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
    auto &controller = Controllers()[slot];
    auto &state = controller.state;
    if (!state.id && now < controller.nextProbe) {
      continue;
    }
    if (controller.pulse.Disconnected()) {
      Disconnect(controller);
      continue;
    }

    XINPUT_STATE sample{};
    DWORD status = XInputGetState(slot, &sample);
    if (!state.id && status == ERROR_SUCCESS) {
      XINPUT_CAPABILITIES caps{};
      status = XInputGetCapabilities(slot, 0, &caps);
      if (status == ERROR_SUCCESS) {
        state.name = "XInput Controller " + std::to_string(slot + 1);
        state.vibration = caps.Vibration.wLeftMotorSpeed || caps.Vibration.wRightMotorSpeed;
        state.id = next++;
        detail::EmitGlobal(EventGamepadConnection{ state.id, true });
      }
    }
    if (status != ERROR_SUCCESS) {
      if (status != ERROR_DEVICE_NOT_CONNECTED) {
        scan.failed = true;
      } else if (state.id) {
        Disconnect(controller);
      }
      if (!state.id) {
        controller.nextProbe = now + std::chrono::milliseconds{ 250 };
      }
    } else {
      const auto &pad = sample.Gamepad;
      detail::UpdateGamepad(state, detail::XInputButtons(pad.wButtons),
                            detail::XInputAxes(pad.sThumbLX, pad.sThumbLY, pad.sThumbRX, pad.sThumbRY,
                                               pad.bLeftTrigger, pad.bRightTrigger));
    }
    scan.connected |= state.id != 0;
  }
  return scan;
}
} // namespace

bool detail::SampleGamepads() {
  // A transient controller error must not interrupt window message dispatch.
  return Sample().connected;
}

void detail::ReleaseGamepads() {
  for (auto &controller : Controllers()) {
    controller.pulse.Release();
    controller.state = {};
    controller.nextProbe = {};
  }
}

std::expected<std::vector<GamepadState>, Error> Gamepads() {
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Controller discovery requires the main thread and an open window" });
  }
  if (Sample().failed) {
    return detail::PlatformError("Cannot query XInput controllers");
  }
  std::vector<GamepadState> result;
  for (const auto &controller : Controllers()) {
    if (controller.state.id) {
      result.push_back(controller.state);
    }
  }
  return result;
}

detail::Status Vibrate(GamepadId id, float intensity, Seconds duration) {
  if (!(intensity >= 0 && intensity <= 1 && duration.count() > 0 && duration.count() <= 5)) {
    return std::unexpected(
        Error{ ErrorCode::InvalidArgument, "Vibration requires intensity [0,1] and duration (0,5] seconds" });
  }
  if (!detail::IsWindowThread()) {
    return std::unexpected(
        Error{ ErrorCode::InvalidState, "Vibration requires the main thread and an open window" });
  }
  for (DWORD slot = 0; slot < XUSER_MAX_COUNT; ++slot) {
    auto &controller = Controllers()[slot];
    if (!id || controller.state.id != id) {
      continue;
    }
    if (!controller.state.vibration) {
      return detail::Unsupported("Controller vibration");
    }
    const auto power = static_cast<WORD>(std::round(intensity * 65535.f));
    const auto status = controller.pulse.Play(slot, power, duration);
    if (status == ERROR_SUCCESS) {
      return {};
    }
    if (status != ERROR_DEVICE_NOT_CONNECTED) {
      return detail::PlatformError("Cannot schedule XInput vibration");
    }
    Disconnect(controller);
    break;
  }
  return std::unexpected(Error{ ErrorCode::DeviceLost, "Controller is not connected" });
}
} // namespace dune

#pragma once

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <memory>
#include <string_view>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace dune::detail {
// joydev reports controls but cannot play an effect. Find a writable evdev
// sibling through sysfs, never by assuming matching jsN/eventN suffixes.
class LinuxRumble {
public:
  LinuxRumble() = default;
  LinuxRumble(const LinuxRumble &) = delete;
  LinuxRumble &operator=(const LinuxRumble &) = delete;

  ~LinuxRumble() {
    if (device >= 0) {
      Stop();
      close(device);
    }
  }

  bool Attach(int joystick) {
    struct stat status{};
    if (fstat(joystick, &status) || !S_ISCHR(status.st_mode)) {
      return false;
    }
    char path[96];
    std::snprintf(path, sizeof(path), "/sys/dev/char/%u:%u/device", major(status.st_rdev),
                  minor(status.st_rdev));
    std::unique_ptr<DIR, decltype(&closedir)> siblings{ opendir(path), closedir };
    struct stat parent{};
    if (!siblings || fstat(dirfd(siblings.get()), &parent)) {
      return false;
    }

    while (auto *entry = readdir(siblings.get())) {
      const std::string_view name = entry->d_name;
      if (!name.starts_with("event") || name.size() <= 5 || name.size() > 15 ||
          name.find_first_not_of("0123456789", 5) != std::string_view::npos) {
        continue;
      }
      std::snprintf(path, sizeof(path), "/dev/input/%.*s", static_cast<int>(name.size()), name.data());
      const int fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
      if (fd < 0) {
        continue;
      }
      if (Matches(fd, parent)) {
        device = fd;
        return true;
      }
      close(fd);
    }
    return false;
  }

  Status Play(float intensity, Seconds duration) {
    if (device < 0) {
      return Unsupported("Controller vibration");
    }
    if (!Stop()) {
      return PlatformError("Cannot stop the previous evdev rumble effect");
    }
    if (!intensity) {
      return {};
    }
    ff_effect pulse{};
    pulse.type = FF_RUMBLE;
    pulse.id = -1;
    pulse.replay.length = static_cast<std::uint16_t>(std::ceil(duration.count() * 1000.0));
    const auto magnitude = static_cast<std::uint16_t>(std::lround(65535.f * intensity));
    pulse.u.rumble.strong_magnitude = magnitude;
    pulse.u.rumble.weak_magnitude = magnitude;
    if (ioctl(device, EVIOCSFF, &pulse) < 0) {
      return PlatformError("Failed to upload evdev rumble");
    }
    effect = pulse.id;
    input_event event{};
    event.type = EV_FF;
    event.code = static_cast<std::uint16_t>(effect);
    event.value = 1;
    if (write(device, &event, sizeof(event)) != static_cast<ssize_t>(sizeof(event))) {
      Stop();
      return PlatformError("Failed to start evdev rumble");
    }
    return {};
  }

private:
  static bool Matches(int fd, const struct stat &parent) {
    struct stat node{}, sibling{};
    if (fstat(fd, &node) || !S_ISCHR(node.st_mode)) {
      return false;
    }
    char path[96];
    std::snprintf(path, sizeof(path), "/sys/dev/char/%u:%u/device", major(node.st_rdev), minor(node.st_rdev));
    if (stat(path, &sibling) || parent.st_dev != sibling.st_dev || parent.st_ino != sibling.st_ino) {
      return false;
    }
    constexpr auto bits = 8 * sizeof(unsigned long);
    std::array<unsigned long, FF_MAX / bits + 1> flags{};
    return ioctl(fd, EVIOCGBIT(EV_FF, sizeof(flags)), flags.data()) >= 0 &&
           (flags[FF_RUMBLE / bits] & (1ul << (FF_RUMBLE % bits)));
  }

  bool Stop() noexcept {
    // Removing an uploaded effect also stops playback. Closing the fd is
    // the kernel's final backstop on unplug or an interrupted ioctl.
    if (effect >= 0 && ioctl(device, EVIOCRMFF, effect) < 0 && errno != EINVAL) {
      return false;
    }
    effect = -1;
    return true;
  }

  int device{ -1 };
  int effect{ -1 };
};
} // namespace dune::detail

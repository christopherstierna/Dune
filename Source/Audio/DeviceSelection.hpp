#pragma once

#include <algorithm>
#include <string_view>

#include <Dune/Audio/Output.hpp>

namespace dune::detail {
template <class Config> bool ValidSelector(const Config &config) {
  const auto valid = [](const std::optional<std::string> &value) {
    return !value || (!value->empty() && value->size() <= 65536 && !value->contains('\0'));
  };
  return !(config.device && config.deviceId) && valid(config.device) && valid(config.deviceId);
}

template <class Endpoint, class Config>
std::expected<Endpoint, Error> SelectEndpoint(std::expected<std::vector<Endpoint>, Error> endpoints,
                                              const Config &config) {
  if (!endpoints) {
    return std::unexpected(endpoints.error());
  }
  const Endpoint *match = nullptr;
  for (const auto &current : *endpoints) {
    if (config.deviceId ? current.info.id == *config.deviceId
        : config.device ? current.info.name == *config.device
                        : current.info.isDefault) {
      if (match) {
        return std::unexpected(Error{ ErrorCode::InvalidArgument, "Ambiguous audio device selector" });
      }
      match = &current;
    }
  }
  if (!match) {
    return std::unexpected(Error{ ErrorCode::DeviceLost, "Requested audio device is unavailable" });
  }
  return *match;
}

// An explicit name is a convenience at open. Never silently replace the
// endpoint with different hardware that happens to inherit its label.
template <class Config> void PinEndpoint(Config &config, const AudioDeviceInfo &info) {
  if (config.device) {
    config.device.reset();
    config.deviceId = info.id;
  }
}

// Input and output lists are compared separately. Normalize native order and
// duplicates before comparing so repeated notifications produce no extra events.
inline void NormalizeDevices(std::vector<AudioDeviceInfo> &devices) {
  std::ranges::sort(devices, {}, &AudioDeviceInfo::id);
  devices.erase(std::ranges::unique(devices, {}, &AudioDeviceInfo::id).begin(), devices.end());
  for (auto &device : devices) {
    std::ranges::sort(device.formats, [](const auto &a, const auto &b) {
      if (a.channels != b.channels) {
        return a.channels < b.channels;
      }
      if (a.minimumRate != b.minimumRate) {
        return a.minimumRate < b.minimumRate;
      }
      return a.maximumRate < b.maximumRate;
    });
    device.formats.erase(std::ranges::unique(device.formats).begin(), device.formats.end());
  }
}

inline void CompareDevices(std::span<const AudioDeviceInfo> before, std::span<const AudioDeviceInfo> after,
                           bool input, std::vector<AudioDeviceChange> &changes) {
  using enum AudioDeviceChangeKind;
  while (!before.empty() || !after.empty()) {
    if (after.empty() || (!before.empty() && before.front().id < after.front().id)) {
      changes.push_back({ Disconnected, input, before.front() });
      before = before.subspan(1);
    } else if (before.empty() || after.front().id < before.front().id) {
      changes.push_back({ Connected, input, after.front() });
      after = after.subspan(1);
    } else {
      const auto &old = before.front();
      const auto &current = after.front();
      if (old.isDefault != current.isDefault) {
        changes.push_back({ DefaultChanged, input, current });
      }
      if (old.name != current.name || old.formats != current.formats ||
          old.sampleRate != current.sampleRate) {
        changes.push_back({ CapabilitiesChanged, input, current });
      }
      before = before.subspan(1);
      after = after.subspan(1);
    }
  }
}
} // namespace dune::detail

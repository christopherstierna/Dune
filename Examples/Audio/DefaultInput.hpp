#pragma once

#include <algorithm>
#include <cmath>

#include <Dune/Audio/Input.hpp>

namespace example {
// Core Audio captures at the device's current rate. Leave system settings alone.
inline std::expected<dune::AudioInput, dune::Error> OpenInput(std::string_view id = {}) {
  auto list = dune::AudioInputDevices();
  if (!list) {
    return std::unexpected(list.error());
  }
  const auto found = std::ranges::find_if(
      *list, [&](const auto &info) { return id.empty() ? info.isDefault : info.id == id; });
  dune::AudioInputConfig config;
  config.queueFrames = 32768;
  if (!id.empty()) {
    config.deviceId = id;
  }
  if (found != list->end() && found->sampleRate >= 8000 && found->sampleRate <= 384000) {
    config.sampleRate = static_cast<unsigned>(std::round(found->sampleRate));
  }
  return dune::AudioInput::Open(config);
}
} // namespace example

#pragma once

#include <algorithm>
#include <cmath>
#include <tuple>

#include <Dune/Renderer/Devices.hpp>

namespace dune::detail {
using CameraChanges = std::expected<std::vector<CameraDeviceChange>, Error>;

// Key snapshots by opaque identifier. Driver enumeration order and repeated mode rows are irrelevant.
template <class Probe>
CameraChanges RefreshCameras(std::vector<CameraDeviceSnapshot> &devices,
                             std::expected<std::vector<CameraDeviceInfo>, Error> list, bool probeModes,
                             Probe probe) {
  if (!list) {
    return std::unexpected(std::move(list.error()));
  }
  std::ranges::sort(*list, {}, &CameraDeviceInfo::id);
  std::vector<CameraDeviceSnapshot> next;
  for (auto &device : *list) {
    if (device.id.empty() || device.id.size() > 4096 || device.id.find('\0') != std::string::npos) {
      return std::unexpected(
          Error{ ErrorCode::InvalidData, "Invalid camera identifier in discovery result" });
    }
    if (!next.empty() && next.back().device.id == device.id) {
      continue;
    }
    CameraDeviceSnapshot snapshot{ std::move(device), {}, {} };
    if (probeModes) {
      auto modes = probe(snapshot.device.id);
      if (modes) {
        auto &values = snapshot.modes;
        values = std::move(*modes);
        if (!std::ranges::all_of(values, [](const CameraMode &m) {
              return std::isfinite(m.frameRate) && std::isfinite(m.minimumFrameRate);
            })) {
          return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid camera rate during discovery" });
        }
        std::ranges::sort(values, {}, [](const CameraMode &m) {
          return std::tuple{ m.size.x, m.size.y, m.format, m.frameRate, m.minimumFrameRate };
        });
        values.erase(std::unique(values.begin(), values.end()), values.end());
      } else {
        snapshot.modeError = std::move(modes.error());
      }
    }
    next.push_back(std::move(snapshot));
  }
  std::vector<CameraDeviceChange> changes;
  auto old = devices.begin();
  const auto errorCode = [](const auto &camera) -> std::optional<ErrorCode> {
    if (camera.modeError) {
      return camera.modeError->Code();
    }
    return {};
  };
  using enum CameraDeviceChangeKind;
  for (const auto &camera : next) {
    while (old != devices.end() && old->device.id < camera.device.id) {
      changes.push_back({ Disconnected, *old++ });
    }
    if (old == devices.end() || old->device.id != camera.device.id) {
      changes.push_back({ Connected, camera });
    } else {
      if (old->device.name != camera.device.name || old->modes != camera.modes ||
          errorCode(*old) != errorCode(camera)) {
        changes.push_back({ CapabilitiesChanged, camera });
      }
      ++old;
    }
  }
  for (; old != devices.end(); ++old) {
    changes.push_back({ Disconnected, *old });
  }
  devices = std::move(next);
  return changes;
}
} // namespace dune::detail

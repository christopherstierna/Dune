#pragma once

#include <span>

#include <Dune/Renderer/Camera.hpp>

namespace dune {
/// @addtogroup Renderer
/// @{

/// Snapshot of a connected camera. Mode probing is opt-in and can require permission.
struct CameraDeviceSnapshot {
  CameraDeviceInfo device;        ///< Opaque id and label at the time of discovery.
  std::vector<CameraMode> modes;  ///< Unique advertised modes, empty when unprobed or unavailable.
  std::optional<Error> modeError; ///< A failed probe does not imply disconnection.
};

/// Differences between two successful camera polls.
enum class CameraDeviceChangeKind {
  Connected,          ///< New identifier.
  Disconnected,       ///< Identifier disappeared.
  CapabilitiesChanged ///< Name, advertised modes or mode probe error category changed.
};

/// One change with the latest snapshot, or the last known one on removal.
struct CameraDeviceChange {
  CameraDeviceChangeKind kind{};
  CameraDeviceSnapshot camera;
};

/// Headless camera monitor. Poll on one control thread outside the capture path.
/// No subscriptions or device switching. Short-lived changes between polls can be missed.
class DUNE_RENDERER_API CameraDeviceMonitor {
public:
  /// Pass true to query each device's modes on every refresh. Probing can temporarily open a
  /// device, request permission or fail while it is in use. The default only enumerates devices.
  explicit CameraDeviceMonitor(bool probeModes = false) noexcept : probeModes(probeModes) {}
  /// Report all initial connections, then only differences. An enumeration failure preserves
  /// the previous snapshot. Check individual modeError fields separately when probing.
  [[nodiscard]] std::expected<std::vector<CameraDeviceChange>, Error> Refresh();
  /// Borrow the devices from the last successful refresh until the next successful refresh.
  [[nodiscard]] std::span<const CameraDeviceSnapshot> Devices() const noexcept {
    return devices;
  }

private:
  bool probeModes;
  std::vector<CameraDeviceSnapshot> devices;
};
/// @}
} // namespace dune

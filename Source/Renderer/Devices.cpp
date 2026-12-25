#include "DeviceChanges.hpp"

namespace dune {
std::expected<std::vector<CameraDeviceChange>, Error> CameraDeviceMonitor::Refresh() {
  return detail::RefreshCameras(devices, CameraDevices(), probeModes, CameraModes);
}
} // namespace dune

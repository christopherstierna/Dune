#include "../Source/Renderer/DeviceChanges.hpp"
#include "Check.hpp"

int main() {
  using namespace dune;
  using enum CameraDeviceChangeKind;
  CameraDeviceMonitor monitor;
  CHECK(monitor.Devices().empty());
  std::vector<CameraDeviceSnapshot> devices;
  const CameraDeviceInfo a{ "a", "Same name" }, b{ "b", "Same name" };
  const CameraMode small{ { 320, 240 }, 30, CameraPixelFormat::Bgra },
      large{ { 1280, 720 }, 60, CameraPixelFormat::Nv12 };
  std::vector modes{ small, large, small };
  bool busy{};
  unsigned calls{};
  auto probe = [&](std::string_view id) -> std::expected<std::vector<CameraMode>, Error> {
    ++calls;
    if (id == "b" && busy) {
      return std::unexpected(Error{ ErrorCode::Platform, "busy" });
    }
    return modes;
  };
  const auto refresh = [&](std::vector<CameraDeviceInfo> list) {
    return detail::RefreshCameras(devices, std::move(list), true, probe).value();
  };
  auto changes = refresh({ b, a, a });
  CHECK(changes.size() == 2 && calls == 2 && changes.front().kind == Connected &&
        devices[0].modes.size() == 2);
  modes = { large, small };
  CHECK(refresh({ a, b }).empty());
  busy = true;
  changes = refresh({ b, a });
  CHECK(changes.size() == 1 && changes[0].kind == CapabilitiesChanged && changes[0].camera.modeError);
  CHECK(refresh({ b, a }).empty());
  busy = false;
  modes.pop_back();
  CHECK(refresh({ a, b }).size() == 2);
  const auto error =
      detail::RefreshCameras(devices, std::unexpected(Error{ ErrorCode::DeviceLost, "lost" }), true, probe);
  CHECK(!error && devices.size() == 2 && refresh({ b, a }).empty());
  changes = refresh({ a });
  CHECK(changes.size() == 1 && changes[0].kind == Disconnected && changes[0].camera.device.id == "b");
  CHECK(refresh({ a }).empty());
  changes = refresh({ { "c", "Same name" }, a });
  CHECK(changes.size() == 1 && changes[0].kind == Connected && changes[0].camera.device.id == "c");
  CHECK(!detail::RefreshCameras(devices, std::vector{ CameraDeviceInfo{ "", "Invalid" } }, true, probe));
  const auto previous = calls;
  CHECK(detail::RefreshCameras(devices, std::vector{ a }, false, probe) && calls == previous);
}

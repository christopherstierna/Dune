#pragma once

#include <chrono>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <Dune/Renderer/Image.hpp>

namespace dune {
namespace detail {
struct CameraStream;
}

/// @addtogroup Renderer
/// @{

/// Snapshot of one video capture device.
struct CameraDeviceInfo {
  std::string id;   ///< Opaque identifier for Camera::Open. May change after reconnection.
  std::string name; ///< Device label. Multiple devices can have the same label.
};

/// Enumerate video inputs without starting capture. An empty list means no devices were found.
/// Discovery does not guarantee permission, availability or a supported stream format.
[[nodiscard]] DUNE_RENDERER_API std::expected<std::vector<CameraDeviceInfo>, Error> CameraDevices();

/// A move-only webcam stream. Open, use and destroy on a single control thread.
/// Opening and stopping can block. No Renderer, window or audio device is needed.
/// Frames are top-down, opaque RGBA8 images that remain valid after the camera closes.
/// The native stream can drop frames if the application cannot keep up.
class DUNE_RENDERER_API Camera {
public:
  /// Begin video capture. Use an id from CameraDevices(), or leave it empty for the
  /// system default (first enumerated device on Windows and Linux). An explicit id
  /// never falls back to another device. Ids are limited to 4096 bytes without NULs.
  /// On macOS, supply NSCameraUsageDescription. Opening may request user permission.
  /// Returns an error if permission, device access or format negotiation fails.
  [[nodiscard]] static std::expected<Camera, Error> Open(std::string_view id = {});

  /// Transfer capture. The source can only be destroyed or assigned to.
  Camera(Camera &&) noexcept;
  /// Stop any current stream and transfer the other camera's stream.
  Camera &operator=(Camera &&) noexcept;
  /// Stop capture and release the device.
  ~Camera();

  /// Selected device. The reference expires on assignment or destruction.
  [[nodiscard]] const CameraDeviceInfo &Info() const noexcept;

  /// Consume an available frame without waiting for another one to arrive.
  /// An empty optional means no new sample. Conversion runs on the calling thread.
  /// Destroy and reopen the camera after device loss.
  [[nodiscard]] std::expected<std::optional<Image>, Error> TryCaptureFrame();

  /// Wait for one frame, then convert it to an owning image. The timeout bounds
  /// the wait for data, excluding native calls and conversion. Valid range is
  /// 0 to 60 seconds inclusive. Timeout returns InvalidState and allows retry.
  [[nodiscard]] std::expected<Image, Error>
  CaptureFrame(std::chrono::milliseconds timeout = std::chrono::seconds{ 5 });

private:
  explicit Camera(std::unique_ptr<detail::CameraStream> stream);
  std::unique_ptr<detail::CameraStream> stream;
};

/// @}
} // namespace dune

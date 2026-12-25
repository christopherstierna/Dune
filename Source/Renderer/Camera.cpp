#include "CameraCapture.hpp"

namespace dune {
Camera::Camera(std::unique_ptr<detail::CameraStream> stream) : stream(std::move(stream)) {}
Camera::Camera(Camera &&) noexcept = default;
Camera &Camera::operator=(Camera &&) noexcept = default;
Camera::~Camera() = default;

std::expected<std::vector<CameraMode>, Error> CameraModes(std::string_view id) {
  if (!detail::ValidCameraId(id)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid camera id" });
  }
  return detail::ProbeCamera(id);
}

std::expected<Camera, Error> Camera::Open(std::string_view id) {
  return Open(id, {});
}

namespace {
std::expected<std::unique_ptr<detail::CameraStream>, Error> ConfiguredStream(std::string_view id,
                                                                             const CameraConfig &config) {
  if (!detail::ValidCameraId(id) || !detail::ValidCameraConfig(config)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid camera id or preferences" });
  }
  auto stream = detail::OpenCamera(id, config);
  if (!stream) {
    return std::unexpected(std::move(stream.error()));
  }
  if (config.exact && !detail::CameraMatches(config, (*stream)->mode)) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Camera substituted a different mode" });
  }
  (*stream)->config = config;
  return stream;
}
} // namespace

std::expected<Camera, Error> Camera::Open(std::string_view id, const CameraConfig &config) {
  auto stream = ConfiguredStream(id, config);
  if (!stream) {
    return std::unexpected(std::move(stream.error()));
  }
  return Camera{ std::move(*stream) };
}
std::expected<void, Error> Camera::Reopen() {
  return detail::ReopenCamera(stream, ConfiguredStream);
}

const CameraDeviceInfo &Camera::Info() const noexcept {
  return stream->info;
}

CameraMode Camera::Mode() const noexcept {
  return stream->mode;
}
unsigned Camera::QueueFrames() const noexcept {
  return stream->queueFrames;
}
std::uint64_t Camera::DroppedFrames() const noexcept {
  return stream->Dropped();
}

std::expected<CameraControlInfo, Error> Camera::Control(CameraControl control) const {
  return stream->Query(control);
}
std::expected<void, Error> Camera::SetControl(CameraControl control, double value) {
  return stream->Set(control, value);
}

std::expected<std::optional<CameraSample>, Error> Camera::TryCaptureSample() {
  auto frame = TryCaptureFrame();
  if (!frame) {
    return std::unexpected(std::move(frame.error()));
  }
  if (!*frame) {
    return std::nullopt;
  }
  return CameraSample{ std::move(**frame), stream->stamp };
}

std::expected<CameraSample, Error> Camera::CaptureSample(std::chrono::milliseconds timeout) {
  auto frame = CaptureFrame(timeout);
  if (!frame) {
    return std::unexpected(std::move(frame.error()));
  }
  return CameraSample{ std::move(*frame), stream->stamp };
}

std::expected<std::optional<Image>, Error> Camera::TryCaptureFrame() {
  return stream->Next();
}

std::expected<Image, Error> Camera::CaptureFrame(std::chrono::milliseconds timeout) {
  return detail::WaitForFrame(*stream, timeout);
}
} // namespace dune

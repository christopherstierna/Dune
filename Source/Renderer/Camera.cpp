#include "CameraCapture.hpp"

namespace dune {
Camera::Camera(std::unique_ptr<detail::CameraStream> stream) : stream(std::move(stream)) {}
Camera::Camera(Camera &&) noexcept = default;
Camera &Camera::operator=(Camera &&) noexcept = default;
Camera::~Camera() = default;

std::expected<Camera, Error> Camera::Open(std::string_view id) {
  if (id.size() > 4096 || id.find('\0') != std::string_view::npos) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid camera id" });
  }
  auto stream = detail::OpenCamera(id);
  if (!stream) {
    return std::unexpected(std::move(stream.error()));
  }
  return Camera{ std::move(*stream) };
}

const CameraDeviceInfo &Camera::Info() const noexcept {
  return stream->info;
}

std::expected<std::optional<Image>, Error> Camera::TryCaptureFrame() {
  return stream->Poll();
}

std::expected<Image, Error> Camera::CaptureFrame(std::chrono::milliseconds timeout) {
  return detail::WaitForFrame(*stream, timeout);
}
} // namespace dune

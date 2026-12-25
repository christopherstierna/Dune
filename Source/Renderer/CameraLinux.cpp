#include "CameraCapture.hpp"

#if __has_include(<linux/videodev2.h>)
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dune {
namespace {
constexpr auto bufferType = V4L2_BUF_TYPE_VIDEO_CAPTURE;

bool Control(int fd, unsigned long request, void *argument) {
  int result;
  do {
    result = ioctl(fd, request, argument);
  } while (result == -1 && errno == EINTR);
  return result != -1;
}

bool IsCameraPath(std::string_view path) {
  constexpr std::string_view prefix = "/dev/video";
  return path.starts_with(prefix) && path.size() > prefix.size() &&
         path.find_first_not_of("0123456789", prefix.size()) == std::string_view::npos;
}

Error CameraError(int code, const char *fallback) {
  switch (code) {
  case ENOENT:
  case ENODEV:
  case ENXIO:
    return { ErrorCode::DeviceLost, "Camera disconnected or unavailable" };
  case EACCES:
  case EPERM:
    return { ErrorCode::Platform, "Camera access denied. Check /dev/video* permissions" };
  case EBUSY:
    return { ErrorCode::Platform, "Camera busy. Close other applications using it and retry" };
  default:
    return { ErrorCode::Platform, fallback };
  }
}

struct VideoFile {
  int fd = -1;
  VideoFile() = default;
  VideoFile(const VideoFile &) = delete;
  VideoFile &operator=(const VideoFile &) = delete;
  ~VideoFile() {
    if (fd >= 0) {
      close(fd);
    }
  }

  std::expected<CameraDeviceInfo, int> Open(std::string path) {
    fd = open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    struct stat status{};
    if (fd < 0 || fstat(fd, &status) != 0) {
      return std::unexpected(errno);
    }
    if (!S_ISCHR(status.st_mode)) {
      return std::unexpected(ENODEV);
    }
    v4l2_capability caps{};
    if (!Control(fd, VIDIOC_QUERYCAP, &caps)) {
      return std::unexpected(errno);
    }
    const auto flags = (caps.capabilities & V4L2_CAP_DEVICE_CAPS) ? caps.device_caps : caps.capabilities;
    if (!(flags & V4L2_CAP_VIDEO_CAPTURE) || !(flags & V4L2_CAP_STREAMING)) {
      return std::unexpected(ENOTSUP);
    }
    const auto *name = reinterpret_cast<const char *>(caps.card);
    return CameraDeviceInfo{ std::move(path), std::string(name, strnlen(name, sizeof(caps.card))) };
  }
};

struct Mapping {
  void *address = MAP_FAILED;
  std::size_t length{};
  Mapping() = default;
  Mapping(const Mapping &) = delete;
  Mapping &operator=(const Mapping &) = delete;
  ~Mapping() {
    if (address != MAP_FAILED) {
      munmap(address, length);
    }
  }
};

struct LinuxCamera final : detail::CameraStream {
  VideoFile file;
  std::array<Mapping, 4> buffers;
  Size2u size;
  std::size_t stride{};
  detail::CameraFormat format{};
  bool jpeg = false;
  bool running = false;

  ~LinuxCamera() override {
    if (running) {
      auto type = bufferType;
      Control(file.fd, VIDIOC_STREAMOFF, &type);
    }
  }

  std::expected<void, Error> Configure() {
    // The driver can substitute a different size or encoding. Accept only
    // formats for which this adapter can bound and interpret every row.
    for (auto encoding : { V4L2_PIX_FMT_YUYV, V4L2_PIX_FMT_MJPEG }) {
      v4l2_format request{};
      request.type = bufferType;
      auto &pixels = request.fmt.pix;
      pixels.width = 640;
      pixels.height = 480;
      pixels.pixelformat = encoding;
      pixels.field = V4L2_FIELD_NONE;
      if (!Control(file.fd, VIDIOC_S_FMT, &request)) {
        if (errno == EINVAL) {
          continue;
        }
        return std::unexpected(CameraError(errno, "Could not set V4L2 capture format"));
      }
      if (pixels.pixelformat != encoding || pixels.field != V4L2_FIELD_NONE) {
        continue;
      }

      if (!detail::CameraSizeFits(pixels.width, pixels.height) ||
          pixels.sizeimage > ImageLimits{}.encodedBytes) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "Camera frame exceeds size limits" });
      }
      size = { pixels.width, pixels.height };
      jpeg = encoding == V4L2_PIX_FMT_MJPEG;
      if (jpeg) {
        return {};
      }

      if (size.x % 2 || pixels.bytesperline < 2 * size.x ||
          pixels.quantization == V4L2_QUANTIZATION_FULL_RANGE ||
          (pixels.quantization == V4L2_QUANTIZATION_DEFAULT && pixels.colorspace == V4L2_COLORSPACE_JPEG)) {
        continue;
      }
      stride = pixels.bytesperline;
      auto matrix = pixels.ycbcr_enc;
      if (matrix == V4L2_YCBCR_ENC_DEFAULT) {
        matrix = V4L2_MAP_YCBCR_ENC_DEFAULT(pixels.colorspace);
      }
      if (matrix == V4L2_YCBCR_ENC_601 || matrix == V4L2_YCBCR_ENC_709) {
        format = matrix == V4L2_YCBCR_ENC_709 ? detail::CameraFormat::Yuyv709 : detail::CameraFormat::Yuyv601;
        return {};
      }
    }
    return std::unexpected(Error{ ErrorCode::Unsupported, "Camera must offer progressive YUYV or MJPEG" });
  }

  std::expected<void, Error> Start() {
    v4l2_requestbuffers request{};
    request.count = static_cast<unsigned>(buffers.size());
    request.type = bufferType;
    request.memory = V4L2_MEMORY_MMAP;
    if (!Control(file.fd, VIDIOC_REQBUFS, &request) || !request.count || request.count > buffers.size()) {
      return std::unexpected(Error{ ErrorCode::Platform, "Could not allocate V4L2 capture buffers" });
    }

    for (unsigned index = 0; index < request.count; ++index) {
      v4l2_buffer buffer{};
      buffer.index = index;
      buffer.type = bufferType;
      buffer.memory = V4L2_MEMORY_MMAP;
      if (!Control(file.fd, VIDIOC_QUERYBUF, &buffer) || !buffer.length ||
          buffer.length > ImageLimits{}.encodedBytes) {
        return std::unexpected(Error{ ErrorCode::Platform, "Invalid V4L2 capture buffer" });
      }
      auto &mapping = buffers[index];
      mapping.length = buffer.length;
      mapping.address =
          mmap(nullptr, buffer.length, PROT_READ | PROT_WRITE, MAP_SHARED, file.fd, buffer.m.offset);
      if (mapping.address == MAP_FAILED || !Control(file.fd, VIDIOC_QBUF, &buffer)) {
        return std::unexpected(Error{ ErrorCode::Platform, "Could not map or queue V4L2 capture buffer" });
      }
    }
    auto type = bufferType;
    running = Control(file.fd, VIDIOC_STREAMON, &type);
    if (!running) {
      return std::unexpected(Error{ ErrorCode::Platform, "Could not start camera capture" });
    }
    return {};
  }

  detail::CameraResult Convert(const v4l2_buffer &buffer) const {
    if (buffer.index >= buffers.size() || buffer.bytesused > buffers[buffer.index].length ||
        !buffer.bytesused || (buffer.flags & V4L2_BUF_FLAG_ERROR)) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid V4L2 frame" });
    }
    const auto *pixels = static_cast<const std::uint8_t *>(buffers[buffer.index].address);
    std::span data{ pixels, buffer.bytesused };
    if (!jpeg) {
      return detail::CameraPixels(size, data, stride, format);
    }

    if (data.size() < 2 || data[0] != 0xff || data[1] != 0xd8) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Expected JPEG camera frame" });
    }
    const ImageLimits limits{ .dimension = std::max(size.x, size.y), .pixels = size.x * size.y };
    auto image = ImportImage(std::as_bytes(data), limits);
    if (!image) {
      return std::unexpected(std::move(image.error()));
    }
    if (image->Size() != size) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Unexpected JPEG camera frame size" });
    }
    return std::move(*image);
  }

  detail::CameraResult Poll() override {
    v4l2_buffer buffer{};
    buffer.type = bufferType;
    buffer.memory = V4L2_MEMORY_MMAP;
    if (!Control(file.fd, VIDIOC_DQBUF, &buffer)) {
      if (errno == EAGAIN) {
        return std::nullopt;
      }
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Camera disconnected or stopped" });
    }

    auto frame = Convert(buffer);
    if (!Control(file.fd, VIDIOC_QBUF, &buffer)) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Could not return V4L2 capture buffer" });
    }
    return frame;
  }
};
} // namespace

std::expected<std::vector<CameraDeviceInfo>, Error> CameraDevices() {
  std::vector<CameraDeviceInfo> result;
  int unavailable = 0;
  std::error_code error;
  std::filesystem::directory_iterator it{ "/dev", error };
  for (; !error && it != std::filesystem::directory_iterator{}; it.increment(error)) {
    const auto &path = it->path().native();
    if (!IsCameraPath(path)) {
      continue;
    }

    VideoFile file;
    auto device = file.Open(path);
    if (device) {
      result.push_back(std::move(*device));
    } else if (device.error() == EACCES || device.error() == EPERM || device.error() == EBUSY) {
      unavailable = device.error();
    }
  }
  if (error) {
    return std::unexpected(Error{ ErrorCode::Io, "Could not enumerate video devices in /dev" });
  }
  if (result.empty() && unavailable) {
    return std::unexpected(CameraError(unavailable, "Camera unavailable"));
  }
  std::ranges::sort(result, [](const auto &a, const auto &b) {
    return a.id.size() == b.id.size() ? a.id < b.id : a.id.size() < b.id.size();
  });
  return result;
}

std::expected<std::unique_ptr<detail::CameraStream>, Error> detail::OpenCamera(std::string_view id) {
  std::string path;
  if (id.empty()) {
    auto devices = CameraDevices();
    if (!devices) {
      return std::unexpected(std::move(devices.error()));
    }
    if (devices->empty()) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "No camera was found" });
    }
    path = std::move(devices->front().id);
  } else {
    if (!IsCameraPath(id)) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid V4L2 camera id" });
    }
    path = id;
  }

  auto camera = std::make_unique<LinuxCamera>();
  auto device = camera->file.Open(std::move(path));
  if (!device) {
    if (device.error() == ENOTSUP || device.error() == ENOTTY) {
      return std::unexpected(
          Error{ ErrorCode::Unsupported, "Camera must support single-plane V4L2 streaming" });
    }
    return std::unexpected(CameraError(device.error(), "Could not open V4L2 camera"));
  }
  camera->info = std::move(*device);
  if (auto result = camera->Configure(); !result) {
    return std::unexpected(std::move(result.error()));
  }
  if (auto result = camera->Start(); !result) {
    return std::unexpected(std::move(result.error()));
  }
  return camera;
}
} // namespace dune
#else
namespace dune {
std::expected<std::vector<CameraDeviceInfo>, Error> CameraDevices() {
  return std::unexpected(Error{ ErrorCode::Unsupported, "Camera capture requires Linux V4L2 headers" });
}
std::expected<std::unique_ptr<detail::CameraStream>, Error> detail::OpenCamera(std::string_view) {
  return std::unexpected(Error{ ErrorCode::Unsupported, "Camera capture requires Linux V4L2 headers" });
}
} // namespace dune
#endif

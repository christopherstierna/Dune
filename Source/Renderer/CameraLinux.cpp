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

CameraPixelFormat Encoding(unsigned code) {
  return code == V4L2_PIX_FMT_MJPEG ? CameraPixelFormat::Mjpeg : CameraPixelFormat::Yuyv;
}

double Rate(v4l2_fract interval) {
  return interval.numerator ? static_cast<double>(interval.denominator) / interval.numerator : 0.;
}

std::expected<std::vector<CameraMode>, Error> Modes(int fd, const CameraConfig &config) {
  std::vector<CameraMode> result;
  // Bound ioctl counts too, including devices that return malformed entries forever.
  unsigned budget = 8192;
  for (auto encoding : { V4L2_PIX_FMT_YUYV, V4L2_PIX_FMT_MJPEG }) {
    for (unsigned index = 0; budget; ++index) {
      --budget;
      v4l2_frmsizeenum dimensions{};
      dimensions.index = index;
      dimensions.pixel_format = encoding;
      if (!Control(fd, VIDIOC_ENUM_FRAMESIZES, &dimensions)) {
        if (errno != EINVAL && errno != ENOTTY) {
          return std::unexpected(CameraError(errno, "Could not enumerate camera resolutions"));
        }
        break;
      }
      const bool single = dimensions.type == V4L2_FRMSIZE_TYPE_DISCRETE;
      std::array<Size2u, 3> sizes{};
      if (single) {
        sizes[0] = { dimensions.discrete.width, dimensions.discrete.height };
      } else {
        const auto &s = dimensions.stepwise;
        if (s.min_width > s.max_width || s.min_height > s.max_height) {
          return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid camera size range" });
        }
        const auto nearest = [](unsigned value, unsigned low, unsigned high, unsigned step) {
          step = std::max(step, 1u);
          const auto offset = std::clamp(value, low, high) - low;
          const auto base = low + (offset / step) * step;
          return offset % step > step / 2 && high - base >= step ? base + step : base;
        };
        const auto target = config.size.x ? config.size : Size2u{ 640, 480 };
        sizes = { Size2u{ nearest(target.x, s.min_width, s.max_width, s.step_width),
                          nearest(target.y, s.min_height, s.max_height, s.step_height) },
                  Size2u{ s.min_width, s.min_height }, Size2u{ s.max_width, s.max_height } };
      }
      for (const auto size : sizes) {
        if (!detail::CameraSizeFits(size.x, size.y)) {
          continue;
        }
        for (unsigned interval = 0; budget; ++interval) {
          --budget;
          v4l2_frmivalenum rates{};
          rates.index = interval;
          rates.pixel_format = encoding;
          rates.width = size.x;
          rates.height = size.y;
          if (!Control(fd, VIDIOC_ENUM_FRAMEINTERVALS, &rates)) {
            if (errno != EINVAL && errno != ENOTTY) {
              return std::unexpected(CameraError(errno, "Could not enumerate frame rates"));
            }
            if (!interval) {
              result.push_back({ size, 0., Encoding(encoding) });
            }
            break;
          }
          if (rates.type == V4L2_FRMIVAL_TYPE_DISCRETE) {
            result.push_back({ size, Rate(rates.discrete), Encoding(encoding) });
            continue;
          }
          const auto fastest = Rate(rates.stepwise.min);
          const auto slowest = Rate(rates.stepwise.max);
          if (rates.type == V4L2_FRMIVAL_TYPE_CONTINUOUS) {
            result.push_back({ size, fastest, Encoding(encoding), slowest });
          } else {
            // Stepwise rates increment the frame interval, not frames per second.
            result.push_back({ size, fastest, Encoding(encoding) });
            result.push_back({ size, slowest, Encoding(encoding) });
            const auto step = Rate(rates.stepwise.step);
            if (config.frameRate && fastest >= slowest && slowest > 0 && step > 0) {
              const auto nearest = std::round((1. / config.frameRate - 1. / fastest) * step);
              const auto duration = std::clamp(1. / fastest + nearest / step, 1. / fastest, 1. / slowest);
              result.push_back({ size, 1. / duration, Encoding(encoding) });
            }
          }
          break;
        }
      }
      if (!single) {
        break;
      }
    }
  }
  if (!budget) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many V4L2 modes" });
  }
  return result;
}

struct LinuxControl {
  unsigned id;
  unsigned automatic{};
  const char *unit{ "device" };
};

LinuxControl Property(CameraControl control) {
  switch (control) {
  case CameraControl::AutoFocus:
    return { V4L2_CID_FOCUS_AUTO, 0, "switch" };
  case CameraControl::Focus:
    return { V4L2_CID_FOCUS_ABSOLUTE, V4L2_CID_FOCUS_AUTO };
  case CameraControl::AutoExposure:
    return { V4L2_CID_EXPOSURE_AUTO, 0, "switch" };
  case CameraControl::Exposure:
    return { V4L2_CID_EXPOSURE_ABSOLUTE, V4L2_CID_EXPOSURE_AUTO, "100 us" };
  case CameraControl::AutoWhiteBalance:
    return { V4L2_CID_AUTO_WHITE_BALANCE, 0, "switch" };
  case CameraControl::WhiteBalance:
    return { V4L2_CID_WHITE_BALANCE_TEMPERATURE, V4L2_CID_AUTO_WHITE_BALANCE, "K" };
  case CameraControl::Brightness:
    return { V4L2_CID_BRIGHTNESS };
  case CameraControl::Contrast:
    return { V4L2_CID_CONTRAST };
  case CameraControl::Saturation:
    return { V4L2_CID_SATURATION };
  case CameraControl::Zoom:
    return { V4L2_CID_ZOOM_ABSOLUTE };
  }
  return {};
}

bool AutoEnabled(unsigned id, int value) {
  return id == V4L2_CID_EXPOSURE_AUTO
             ? value == V4L2_EXPOSURE_AUTO || value == V4L2_EXPOSURE_APERTURE_PRIORITY
             : value != 0;
}

struct LinuxCamera final : detail::CameraStream {
  VideoFile file;
  std::array<Mapping, 8> buffers;
  Size2u size;
  std::size_t stride{};
  detail::CameraFormat format{};
  bool jpeg = false;
  bool running = false;

  std::uint64_t dropped{}, sequence{};
  std::optional<std::uint32_t> last;

  std::uint64_t Dropped() const noexcept override {
    return dropped;
  }

  std::expected<CameraControlInfo, Error> Query(CameraControl control) const override {
    const auto property = Property(control);
    v4l2_queryctrl bounds{};
    bounds.id = property.id;
    if (!bounds.id) {
      return detail::UnsupportedControl();
    }
    if (!Control(file.fd, VIDIOC_QUERYCTRL, &bounds)) {
      if (errno == EINVAL) {
        return detail::UnsupportedControl();
      }
      return std::unexpected(CameraError(errno, "Could not query camera control"));
    }
    if (bounds.flags & (V4L2_CTRL_FLAG_DISABLED | V4L2_CTRL_FLAG_WRITE_ONLY)) {
      return detail::UnsupportedControl();
    }
    v4l2_control current{ property.id, 0 };
    if (!Control(file.fd, VIDIOC_G_CTRL, &current)) {
      return std::unexpected(CameraError(errno, "Could not read camera control"));
    }
    const bool writable =
        !(bounds.flags & (V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_INACTIVE | V4L2_CTRL_FLAG_GRABBED));
    if (control == CameraControl::AutoExposure) {
      return CameraControlInfo{
        0, 1, 1, AutoEnabled(property.id, current.value) ? 1. : 0., property.unit, writable
      };
    }
    v4l2_control owner{ property.automatic, 0 };
    bool automatic{};
    if (owner.id) {
      if (Control(file.fd, VIDIOC_G_CTRL, &owner)) {
        automatic = AutoEnabled(owner.id, owner.value);
      } else if (errno != EINVAL) {
        return std::unexpected(CameraError(errno, "Could not query automatic camera mode"));
      }
    }
    return CameraControlInfo{ static_cast<double>(bounds.minimum),
                              static_cast<double>(bounds.maximum),
                              static_cast<double>(bounds.step),
                              static_cast<double>(current.value),
                              property.unit,
                              writable && !automatic,
                              automatic };
  }

  std::expected<void, Error> Write(CameraControl control, double value) override {
    v4l2_control setting{ Property(control).id, static_cast<int>(value) };
    if (control == CameraControl::AutoExposure) {
      setting.value = value ? V4L2_EXPOSURE_AUTO : V4L2_EXPOSURE_MANUAL;
      if (value) {
        v4l2_querymenu mode{};
        mode.id = setting.id;
        mode.index = V4L2_EXPOSURE_AUTO;
        if (!Control(file.fd, VIDIOC_QUERYMENU, &mode) && errno == EINVAL) {
          setting.value = V4L2_EXPOSURE_APERTURE_PRIORITY;
        }
      }
    }
    if (!Control(file.fd, VIDIOC_S_CTRL, &setting)) {
      if (errno == EINVAL) {
        return detail::UnsupportedControl();
      }
      return std::unexpected(CameraError(errno, "Camera rejected control"));
    }
    return {};
  }

  std::expected<void, Error> SetRate(double rate) {
    v4l2_streamparm parameters{};
    parameters.type = bufferType;
    if (!Control(file.fd, VIDIOC_G_PARM, &parameters)) {
      if (errno == EINVAL || errno == ENOTTY) {
        return {};
      }
      return std::unexpected(CameraError(errno, "Could not read camera frame rate"));
    }
    auto &capture = parameters.parm.capture;
    mode.frameRate = Rate(capture.timeperframe);
    if (rate && (capture.capability & V4L2_CAP_TIMEPERFRAME)) {
      capture.timeperframe = { 1000000, static_cast<unsigned>(std::round(rate * 1000000)) };
      if (!Control(file.fd, VIDIOC_S_PARM, &parameters)) {
        if (errno == EINVAL || errno == ENOTTY) {
          return {};
        }
        return std::unexpected(CameraError(errno, "Could not set camera frame rate"));
      }
      mode.frameRate = Rate(capture.timeperframe);
    }
    return {};
  }

  ~LinuxCamera() override {
    if (running) {
      auto type = bufferType;
      Control(file.fd, VIDIOC_STREAMOFF, &type);
    }
  }

  std::expected<void, Error> Configure(const CameraConfig &config) {
    queueFrames = config.queueFrames ? config.queueFrames : 4;
    CameraMode requested{ config.size.x ? config.size : Size2u{ 640, 480 }, config.frameRate, config.format };
    if (detail::HasCameraPreference(config)) {
      auto modes = Modes(file.fd, config);
      if (!modes) {
        return std::unexpected(modes.error());
      }
      // Some drivers expose S_FMT and S_PARM without frame-size or interval lists.
      // Let the driver try an exact request, then verify the negotiated result.
      auto choice = detail::ChooseCameraMode(config, *modes);
      if (choice) {
        requested = choice->selected;
        if (!requested.frameRate) {
          requested.frameRate = config.frameRate;
        }
      }
    }
    std::array encodings{ V4L2_PIX_FMT_YUYV, V4L2_PIX_FMT_MJPEG };
    if (requested.format == CameraPixelFormat::Mjpeg) {
      std::ranges::reverse(encodings);
    }
    // The driver can substitute a different size or encoding. Accept only
    // formats for which this adapter can bound and interpret every row.
    for (auto encoding : encodings) {
      if (config.exact && config.format != CameraPixelFormat::Any && config.format != Encoding(encoding)) {
        continue;
      }
      v4l2_format request{};
      request.type = bufferType;
      auto &pixels = request.fmt.pix;
      pixels.width = requested.size.x;
      pixels.height = requested.size.y;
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
      mode = { size, 0., Encoding(encoding) };
      if (config.exact && config.size.x && size != config.size) {
        continue;
      }
      jpeg = encoding == V4L2_PIX_FMT_MJPEG;
      if (jpeg) {
        return SetRate(config.frameRate ? requested.frameRate : 0.);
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
        return SetRate(config.frameRate ? requested.frameRate : 0.);
      }
    }
    return std::unexpected(Error{ ErrorCode::Unsupported, "Camera must offer progressive YUYV or MJPEG" });
  }

  std::expected<void, Error> Start() {
    v4l2_requestbuffers request{};
    request.count = queueFrames;
    request.type = bufferType;
    request.memory = V4L2_MEMORY_MMAP;
    if (!Control(file.fd, VIDIOC_REQBUFS, &request) || !request.count || request.count > buffers.size()) {
      return std::unexpected(Error{ ErrorCode::Platform, "Could not allocate V4L2 capture buffers" });
    }

    queueFrames = request.count;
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

    stamp = { Clock::now() };
    if (last) {
      const auto delta = static_cast<std::uint32_t>(buffer.sequence - *last);
      if (delta && delta <= 0x7fffffffu) {
        dropped += delta - 1;
        sequence += delta - 1;
      } else {
        stamp.discontinuity = true;
      }
    }
    last = buffer.sequence;
    stamp.sequence = sequence++;
    if ((buffer.flags & V4L2_BUF_FLAG_TIMESTAMP_MASK) == V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC) {
      timespec now{};
      if (clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
        const auto age = (double(now.tv_sec) - double(buffer.timestamp.tv_sec)) + now.tv_nsec * 1e-9 -
                         buffer.timestamp.tv_usec * 1e-6;
        if (age >= 0. && age <= 60.) {
          stamp.time -= std::chrono::duration_cast<Clock::duration>(Seconds{ age });
          stamp.estimated = false;
        }
      }
    }
    auto frame = Convert(buffer);
    if (!frame) {
      ++dropped;
    }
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

namespace {
std::expected<CameraDeviceInfo, Error> OpenDevice(VideoFile &file, std::string_view id) {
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

  auto device = file.Open(std::move(path));
  if (!device) {
    if (device.error() == ENOTSUP || device.error() == ENOTTY) {
      return std::unexpected(
          Error{ ErrorCode::Unsupported, "Camera must support single-plane V4L2 streaming" });
    }
    return std::unexpected(CameraError(device.error(), "Could not open V4L2 camera"));
  }
  return std::move(*device);
}
} // namespace

std::expected<std::vector<CameraMode>, Error> detail::ProbeCamera(std::string_view id) {
  VideoFile file;
  if (auto device = OpenDevice(file, id); !device) {
    return std::unexpected(device.error());
  }
  return Modes(file.fd, {});
}

std::expected<std::unique_ptr<detail::CameraStream>, Error> detail::OpenCamera(std::string_view id,
                                                                               const CameraConfig &config) {
  auto camera = std::make_unique<LinuxCamera>();
  auto device = OpenDevice(camera->file, id);
  if (!device) {
    return std::unexpected(device.error());
  }
  camera->info = std::move(*device);
  if (auto result = camera->Configure(config); !result) {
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
std::expected<std::vector<CameraMode>, Error> detail::ProbeCamera(std::string_view) {
  return std::unexpected(Error{ ErrorCode::Unsupported, "Camera capture requires Linux V4L2 headers" });
}
std::expected<std::unique_ptr<detail::CameraStream>, Error> detail::OpenCamera(std::string_view,
                                                                               const CameraConfig &) {
  return std::unexpected(Error{ ErrorCode::Unsupported, "Camera capture requires Linux V4L2 headers" });
}
} // namespace dune
#endif

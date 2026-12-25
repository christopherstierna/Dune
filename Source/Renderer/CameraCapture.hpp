#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <span>
#include <thread>
#include <tuple>
#include <utility>

#include <Dune/Renderer/Camera.hpp>

namespace dune::detail {
using CameraResult = std::expected<std::optional<Image>, Error>;

inline bool CameraSizeFits(std::size_t width, std::size_t height) {
  constexpr ImageLimits limits;
  return width && height && width <= limits.dimension && height <= limits.dimension &&
         height <= limits.pixels / width;
}

inline bool ValidCameraId(std::string_view id) {
  return id.size() <= 4096 && id.find('\0') == std::string_view::npos;
}

inline bool ValidCameraConfig(const CameraConfig &config) {
  return (config.size == Size2u{} || CameraSizeFits(config.size.x, config.size.y)) &&
         (!config.frameRate || (config.frameRate >= .01 && config.frameRate <= 1000)) &&
         config.format >= CameraPixelFormat::Any && config.format <= CameraPixelFormat::Other &&
         config.queueFrames <= 8;
}

inline bool HasCameraPreference(const CameraConfig &config) {
  return config.size.x || config.frameRate || config.format != CameraPixelFormat::Any;
}

inline bool CameraMatches(const CameraConfig &config, const CameraMode &mode) {
  return (!config.size.x || mode.size == config.size) &&
         (config.format == CameraPixelFormat::Any || mode.format == config.format) &&
         (!config.frameRate || std::abs(mode.frameRate - config.frameRate) <= 2e-6 * config.frameRate);
}

struct CameraChoice {
  std::size_t index;
  CameraMode selected;
};

// A range is continuous. Backends enumerate discrete frame rates as separate entries.
inline std::expected<CameraChoice, Error> ChooseCameraMode(const CameraConfig &config,
                                                           std::span<const CameraMode> modes) {
  if (!ValidCameraConfig(config)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid camera preferences" });
  }
  std::optional<CameraChoice> result;
  std::tuple<bool, double, double> best{};
  for (std::size_t i = 0; i < modes.size(); ++i) {
    auto mode = modes[i];
    if (!CameraSizeFits(mode.size.x, mode.size.y) || !(mode.frameRate >= 0 && mode.frameRate <= 1000) ||
        !(mode.minimumFrameRate >= 0 && mode.minimumFrameRate <= mode.frameRate)) {
      continue;
    }
    if (config.frameRate && mode.minimumFrameRate) {
      mode.frameRate = std::clamp(config.frameRate, mode.minimumFrameRate, mode.frameRate);
    }
    mode.minimumFrameRate = 0;
    if (config.exact && !CameraMatches(config, mode)) {
      continue;
    }
    const auto distance = config.size.x ? std::abs(double(mode.size.x) / config.size.x - 1) +
                                              std::abs(double(mode.size.y) / config.size.y - 1)
                                        : 0.;
    const auto rate = !config.frameRate ? 0.
                      : mode.frameRate  ? std::abs(mode.frameRate - config.frameRate)
                                        : 1001.;
    const auto score =
        std::tuple{ config.format != CameraPixelFormat::Any && config.format != mode.format, distance, rate };
    if (!result || score < best) {
      best = score;
      result = CameraChoice{ i, mode };
    }
  }
  if (!result) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No matching camera mode" });
  }
  return *result;
}

inline std::unexpected<Error> UnsupportedControl() {
  return std::unexpected(Error{ ErrorCode::Unsupported, "Camera control unavailable" });
}

// Callers serialize access. Native samples stay in their own reference-counted handles.
template <class Frame> struct CameraQueue {
  struct Entry {
    Frame frame{};
    CaptureStamp stamp{};
  };
  std::array<Entry, 8> entries{};
  unsigned capacity{ 1 }, first{}, count{};
  std::uint64_t next{}, dropped{};

  void Skip() {
    ++next;
    ++dropped;
  }
  void Push(Frame frame, CaptureStamp stamp) {
    if (count == capacity) {
      ++dropped;
      first = (first + 1) % capacity;
      --count;
    }
    stamp.sequence = next++;
    entries[(first + count) % capacity] = { std::move(frame), stamp };
    ++count;
  }
  Entry Pop() {
    if (!count) {
      return {};
    }
    auto result = std::move(entries[first]);
    --count;
    first = (first + 1) % capacity;
    return result;
  }
};

struct CameraStream {
  CameraDeviceInfo info;
  CameraMode mode;
  CameraConfig config;
  unsigned queueFrames{ 1 };
  CaptureStamp stamp;
  std::optional<CaptureStamp> previous;
  virtual ~CameraStream() = default;
  virtual CameraResult Poll() = 0;
  virtual std::uint64_t Dropped() const noexcept {
    return 0;
  }
  virtual std::expected<CameraControlInfo, Error> Query(CameraControl) const {
    return UnsupportedControl();
  }
  virtual std::expected<void, Error> Write(CameraControl, double) {
    return UnsupportedControl();
  }

  std::expected<void, Error> Set(CameraControl control, double value) {
    if (!std::isfinite(value)) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Nonfinite camera control value" });
    }
    auto range = Query(control);
    if (!range) {
      return std::unexpected(range.error());
    }
    if (range->automatic) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Disable the automatic mode first" });
    }
    if (!range->writable) {
      return UnsupportedControl();
    }
    const auto steps = range->step > 0 ? (value - range->minimum) / range->step : 0.;
    if (value < range->minimum || value > range->maximum || std::abs(std::round(steps) - steps) > 1e-8) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Camera value outside range or step" });
    }
    return Write(control, value);
  }

  CameraResult Next() {
    auto frame = Poll();
    if (frame && *frame) {
      stamp.discontinuity = stamp.discontinuity || !previous || previous->sequence + 1 != stamp.sequence ||
                            previous->time >= stamp.time || previous->estimated != stamp.estimated;
      previous = stamp;
    }
    return frame;
  }
};

std::expected<std::unique_ptr<CameraStream>, Error> OpenCamera(std::string_view id,
                                                               const CameraConfig &config);
std::expected<std::vector<CameraMode>, Error> ProbeCamera(std::string_view id);

// Keep the old stream alive until all checks on the replacement succeed.
template <class Open>
std::expected<void, Error> ReopenCamera(std::unique_ptr<CameraStream> &previous, Open open) {
  const auto &id = previous->info.id;
  if (id.empty() || !ValidCameraId(id)) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "The camera has no reusable identifier" });
  }
  auto next = open(id, previous->config);
  if (!next) {
    return std::unexpected(next.error());
  }
  if ((*next)->info.id != id) {
    return std::unexpected(Error{ ErrorCode::DeviceLost, "The original camera is unavailable" });
  }
  previous = std::move(*next);
  return {};
}

inline std::expected<Image, Error> WaitForFrame(CameraStream &stream, std::chrono::milliseconds timeout) {
  using namespace std::chrono;
  if (timeout < milliseconds::zero() || timeout > seconds{ 60 }) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Camera timeout must be 0 to 60000 ms" });
  }

  const auto deadline = steady_clock::now() + timeout;
  for (;;) {
    auto frame = stream.Next();
    if (!frame) {
      return std::unexpected(std::move(frame.error()));
    }
    if (*frame) {
      return std::move(**frame);
    }

    const auto now = steady_clock::now();
    if (now >= deadline) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Timed out waiting for a camera frame" });
    }
    std::this_thread::sleep_until(std::min(deadline, now + milliseconds{ 2 }));
  }
}

enum class CameraFormat { Bgrx, Yuyv601, Yuyv709 };

// Convert studio-range Y'CbCr using fixed-point coefficients. Two adjacent
// pixels share chroma in YUYV. Clamp before narrowing to an unsigned byte.
inline Color CameraColor(int y, int cb, int cr, bool hd) {
  const int luma = (y - 16) * 298 + 128;
  cb -= 128;
  cr -= 128;
  const auto byte = [](int channel) { return static_cast<std::uint8_t>(std::clamp(channel >> 8, 0, 255)); };
  return { byte(luma + (hd ? 459 : 409) * cr), byte(luma - (hd ? 55 : 100) * cb - (hd ? 136 : 208) * cr),
           byte(luma + (hd ? 541 : 516) * cb), 255 };
}

inline CameraResult CameraPixels(Size2u size, std::span<const std::uint8_t> bytes, std::size_t stride,
                                 CameraFormat format = CameraFormat::Bgrx, bool bottomUp = false) {
  if (!CameraSizeFits(size.x, size.y)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Camera frame exceeds image dimensions" });
  }
  const bool yuyv = format != CameraFormat::Bgrx;
  const std::size_t row = size.x * (yuyv ? 2 : 4);
  if ((yuyv && size.x % 2) || stride < row || bytes.size() < row ||
      size.y - 1 > (bytes.size() - row) / stride) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid camera row stride or buffer length" });
  }

  Image image{ size };
  auto *output = image.Pixels().data();
  for (unsigned y = 0; y < size.y; ++y) {
    const auto *input = bytes.data() + (bottomUp ? size.y - y - 1 : y) * stride;
    if (yuyv) {
      const bool hd = format == CameraFormat::Yuyv709;
      for (unsigned x = 0; x < size.x; x += 2, input += 4) {
        *output++ = CameraColor(input[0], input[1], input[3], hd);
        *output++ = CameraColor(input[2], input[1], input[3], hd);
      }
    } else {
      for (unsigned x = 0; x < size.x; ++x, input += 4) {
        *output++ = { input[2], input[1], input[0], 255 };
      }
    }
  }
  return image;
}
} // namespace dune::detail

#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <span>
#include <thread>
#include <utility>

#include <Dune/Renderer/Camera.hpp>

namespace dune::detail {
using CameraResult = std::expected<std::optional<Image>, Error>;

struct CameraStream {
  CameraDeviceInfo info;
  virtual ~CameraStream() = default;
  virtual CameraResult Poll() = 0;
};

std::expected<std::unique_ptr<CameraStream>, Error> OpenCamera(std::string_view id);

inline std::expected<Image, Error> WaitForFrame(CameraStream &stream, std::chrono::milliseconds timeout) {
  using namespace std::chrono;
  if (timeout < milliseconds::zero() || timeout > seconds{ 60 }) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Camera timeout must be 0 to 60000 ms" });
  }

  const auto deadline = steady_clock::now() + timeout;
  for (;;) {
    auto frame = stream.Poll();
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

inline bool CameraSizeFits(std::size_t width, std::size_t height) {
  constexpr ImageLimits limits;
  return width && height && width <= limits.dimension && height <= limits.dimension &&
         height <= limits.pixels / width;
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

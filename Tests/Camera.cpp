#include "../Source/Renderer/CameraCapture.hpp"
#include "Check.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <limits>
#include <type_traits>

#include <Dune/Renderer.hpp>

namespace {
using namespace dune;
using namespace std::chrono_literals;

static_assert(std::is_nothrow_move_constructible_v<Camera>);
static_assert(std::is_nothrow_move_assignable_v<Camera>);
static_assert(!std::is_copy_constructible_v<Camera> && !std::is_copy_assignable_v<Camera>);

void TestPixels() {
  using detail::CameraFormat;
  using detail::CameraPixels;

  // Native buffers can have undefined alpha, padding and reversed row order.
  std::array<std::uint8_t, 10> data{ 3, 2, 1, 0, 77, 88, 9, 8, 7, 42 };
  auto frame = CameraPixels({ 1, 2 }, data, 6);
  CHECK(frame && *frame && (**frame).Size() == Size2u{ 1, 2 });
  CHECK((**frame).At({ 0, 0 }) == Color{ 1, 2, 3 });
  CHECK((**frame).At({ 0, 1 }) == Color{ 7, 8, 9 });

  auto upsideDown = CameraPixels({ 1, 2 }, data, 6, CameraFormat::Bgrx, true);
  CHECK(upsideDown && *upsideDown);
  data.fill(0);
  CHECK((**upsideDown).At({ 0, 0 }) == Color{ 7, 8, 9 });
  CHECK((**upsideDown).At({ 0, 1 }) == Color{ 1, 2, 3 });

  // The driver buffer has been reused. Export the owned frame and verify
  // both orientation and color after a lossless round trip.
  const auto path =
      std::filesystem::temp_directory_path() /
      ("DuneCamera-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".qoi");
  CHECK(SaveQoi(**frame, path));
  const auto saved = ImportImage(path);
  CHECK(std::filesystem::remove(path));
  CHECK(saved && saved->Size() == Size2u{ 1, 2 });
  CHECK(saved->At({ 0, 0 }) == Color{ 1, 2, 3 });
  CHECK(saved->At({ 0, 1 }) == Color{ 7, 8, 9 });
  CHECK(std::ranges::equal(saved->Pixels(), (**frame).Pixels()));

  constexpr std::array<std::uint8_t, 8> yuyv{ 16, 128, 235, 128, 81, 90, 81, 240 };
  for (auto format : { CameraFormat::Yuyv601, CameraFormat::Yuyv709 }) {
    auto pair = CameraPixels({ 2, 2 }, yuyv, 4, format);
    CHECK(pair && *pair);
    CHECK((**pair).At({ 0, 0 }) == Color::Black);
    CHECK((**pair).At({ 1, 0 }) == Color::White);
    auto red = (**pair).At({ 0, 1 });
    CHECK(red == (**pair).At({ 1, 1 }));
    CHECK(red == (format == CameraFormat::Yuyv601 ? Color{ 255, 0, 0 } : Color{ 255, 24, 0 }));
    CHECK(!CameraPixels({ 1, 2 }, yuyv, 4, format));
  }

  CHECK(!CameraPixels({ 1, 2 }, data, 0));
  CHECK(!CameraPixels({ 1, 2 }, data, 3));
  CHECK(!CameraPixels({ 1, 2 }, data, 7));
  CHECK(!CameraPixels({ 1, 2 }, data, std::numeric_limits<std::size_t>::max()));
  CHECK(!CameraPixels({ 0, 2 }, data, 4));
  CHECK(!CameraPixels({ 2, 0 }, data, 4));
  CHECK(!CameraPixels({ 1, 1 }, {}, 4));
  CHECK(!CameraPixels({ 16385, 1 }, {}, 65540));
  CHECK(!CameraPixels({ 8192, 8192 }, {}, 32768));
}

struct TestStream final : detail::CameraStream {
  int calls = 0;
  detail::CameraResult Poll() override {
    switch (++calls) {
    case 1:
    case 2:
      return std::nullopt;
    case 3:
      return Image{ { 2, 1 }, Color::Red };
    default:
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Disconnected" });
    }
  }
};

void TestCapture() {
  const auto invalid = Camera::Open(std::string_view{ "a\0b", 3 });
  CHECK(!invalid && invalid.error().Code() == ErrorCode::InvalidArgument);
  const auto oversized = Camera::Open(std::string(4097, 'x'));
  CHECK(!oversized && oversized.error().Code() == ErrorCode::InvalidArgument);
#if defined(__linux__) && __has_include(<linux/videodev2.h>)
  for (auto id : { "video0", "/dev/video", "/dev/video-1", "/dev/video0/../null", "/dev/video1a" }) {
    const auto malformed = Camera::Open(id);
    CHECK(!malformed && malformed.error().Code() == ErrorCode::InvalidArgument);
  }
#endif

  TestStream stream;
  CHECK(!detail::WaitForFrame(stream, -1ms));
  CHECK(!detail::WaitForFrame(stream, 60001ms));
  CHECK(stream.calls == 0);
  const auto timeout = detail::WaitForFrame(stream, 0ms);
  CHECK(!timeout && timeout.error().Code() == ErrorCode::InvalidState && stream.calls == 1);
  const auto image = detail::WaitForFrame(stream, 1s);
  CHECK(image && image->Size() == Size2u{ 2, 1 } && stream.calls == 3);
  const auto lost = detail::WaitForFrame(stream, 0ms);
  CHECK(!lost && lost.error().Code() == ErrorCode::DeviceLost && stream.calls == 4);
  CHECK(image->At({ 1, 0 }) == Color::Red);
}
} // namespace

int main() {
  TestPixels();
  TestCapture();
}

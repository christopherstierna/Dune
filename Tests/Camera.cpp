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

void TestModes() {
  using enum CameraPixelFormat;
  constexpr std::array modes{
    CameraMode{ { 640, 480 }, 30, Yuyv },      CameraMode{ { 1280, 720 }, 30, Mjpeg },
    CameraMode{ { 1280, 720 }, 60, Nv12, 24 }, CameraMode{ { 1280, 720 }, 60, Mjpeg },
    CameraMode{ { 16384, 16384 }, 30, Bgra },  CameraMode{ { 1280, 720 }, 0, Yuyv }
  };
  CameraConfig request{ { 1280, 720 }, 50, Nv12, true, 2 };
  auto selected = detail::ChooseCameraMode(request, modes);
  CHECK(selected && selected->index == 2 && selected->selected.frameRate == 50);
  request.frameRate = 70;
  CHECK(detail::ChooseCameraMode(request, modes).error().Code() == ErrorCode::Unsupported);
  request.exact = false;
  CHECK(detail::ChooseCameraMode(request, modes)->selected.frameRate == 60);
  request.format = Mjpeg;
  CHECK(detail::ChooseCameraMode(request, modes)->index == 3);
  request.size = { 600, 480 };
  request.format = Any;
  CHECK(detail::ChooseCameraMode(request, modes)->index == 0);
  request.format = Bgra;
  CHECK(detail::ChooseCameraMode(request, modes)->index == 0);
  CHECK(!detail::ChooseCameraMode(request, {}));
  CHECK(!CameraModes(std::string(4097, 'x')));
  CHECK(!CameraModes(std::string_view{ "x\0y", 3 }));
  for (auto invalid :
       { CameraConfig{ { 1, 0 } }, CameraConfig{ { 8192, 8192 } }, CameraConfig{ {}, -1 },
         CameraConfig{ {}, std::numeric_limits<double>::quiet_NaN() }, CameraConfig{ {}, 1001 },
         CameraConfig{ .format = static_cast<CameraPixelFormat>(99) }, CameraConfig{ .queueFrames = 9 } }) {
    CHECK(Camera::Open("", invalid).error().Code() == ErrorCode::InvalidArgument);
  }
  CHECK(!detail::CameraMatches({ .frameRate = 30 }, { { 640, 480 }, 29.97, Yuyv }));
  CHECK(detail::CameraMatches({ .frameRate = 29.97 }, { { 640, 480 }, 30000. / 1001, Yuyv }));
}

struct SimulatedCamera final : detail::CameraStream {
  bool connected{ true };
  bool automatic{ true };
  int writes{};
  double focus{ 20 };
  detail::CameraQueue<int> frames;

  detail::CameraResult Poll() override {
    auto entry = frames.Pop();
    if (!entry.frame) {
      return std::nullopt;
    }
    stamp = entry.stamp;
    return Image{ { 1, 1 }, Color::Blue };
  }
  std::expected<CameraControlInfo, Error> Query(CameraControl control) const override {
    if (!connected) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Unplugged" });
    }
    if (control == CameraControl::AutoFocus) {
      return CameraControlInfo{ 0, 1, 1, automatic ? 1. : 0., "switch", true };
    }
    if (control == CameraControl::Focus) {
      return CameraControlInfo{ 10, 50, 5, focus, "device", !automatic, automatic };
    }
    if (control == CameraControl::Brightness) {
      return CameraControlInfo{ -10, 10, 1, 0, "device", false };
    }
    return detail::UnsupportedControl();
  }
  std::expected<void, Error> Write(CameraControl control, double value) override {
    ++writes;
    if (control == CameraControl::AutoFocus) {
      automatic = value != 0;
    } else {
      focus = value;
    }
    return {};
  }
};

void TestControls() {
  using enum CameraControl;
  SimulatedCamera camera;
  CHECK(camera.Set(Zoom, 1).error().Code() == ErrorCode::Unsupported);
  CHECK(camera.Set(Brightness, 2).error().Code() == ErrorCode::Unsupported);
  CHECK(camera.Set(Focus, 25).error().Code() == ErrorCode::InvalidState);
  CHECK(camera.writes == 0 && camera.Set(AutoFocus, 0));
  const auto original = camera.Query(Focus)->value;
  for (double bad : { 0., 51., 21., std::numeric_limits<double>::infinity() }) {
    CHECK(camera.Set(Focus, bad).error().Code() == ErrorCode::InvalidArgument);
  }
  CHECK(camera.writes == 1 && camera.Set(Focus, 50));
  CHECK(camera.Query(Focus)->value == 50 && camera.Set(Focus, original));
  CHECK(camera.Query(Focus)->value == original);
  camera.connected = false;
  CHECK(camera.Set(Focus, 35).error().Code() == ErrorCode::DeviceLost);
  CHECK(camera.writes == 3);
}

void TestTimingAndRecovery() {
  SimulatedCamera camera;
  auto &frames = camera.frames;
  frames.capacity = 2;
  const auto start = Clock::time_point{};
  frames.Push(1, { start });
  frames.Push(2, { start + 10ms });
  frames.Push(3, { start + 20ms });
  CHECK(frames.dropped == 1 && camera.Next()->has_value());
  CHECK(camera.stamp.discontinuity && camera.stamp.sequence == 1 && camera.stamp.time == start + 10ms);
  CHECK(camera.Next()->has_value() && !camera.stamp.discontinuity && camera.stamp.sequence == 2);
  CHECK(!*camera.Next());
  frames.Skip();
  frames.Push(5, { start + 40ms });
  CHECK(camera.Next()->has_value() && camera.stamp.discontinuity);
  CHECK(camera.stamp.sequence == 4 && frames.dropped == 2);
  frames.Push(6, { start });
  CHECK(camera.Next()->has_value() && camera.stamp.discontinuity);

  std::unique_ptr<detail::CameraStream> stream = std::make_unique<SimulatedCamera>();
  stream->info.id = "pinned";
  stream->config.frameRate = 25;
  stream->previous = camera.stamp;
  const auto *old = stream.get();
  const auto replacement = [](std::string_view id) {
    auto camera = std::make_unique<SimulatedCamera>();
    camera->info.id = id;
    return camera;
  };
  auto retry = [&](std::string_view available) {
    return detail::ReopenCamera(stream,
                                [&](std::string_view id, const CameraConfig &config)
                                    -> std::expected<std::unique_ptr<detail::CameraStream>, Error> {
                                  CHECK(id == "pinned" && config.frameRate == 25);
                                  if (available.empty()) {
                                    return std::unexpected(Error{ ErrorCode::DeviceLost, "Disconnected" });
                                  }
                                  auto next = replacement(available);
                                  next->config = config;
                                  return next;
                                });
  };
  CHECK(!retry("") && !retry("other") && stream.get() == old);
  CHECK(stream->previous && retry("pinned"));
  CHECK(stream->info.id == "pinned" && !stream->previous);
}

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
  TestModes();
  TestControls();
  TestTimingAndRecovery();
}

#include "Check.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <utility>

#include <Dune/Renderer/Image.hpp>

namespace {
using namespace dune;

void Geometry() {
  const Color a = Color::Red, b = Color::Green, c = Color::Blue;
  const Color d = Color::Black, e{ 3, 5, 7, 0 }, f{ 120, 21, 58, 68 };
  const std::array original{ a, b, c, d, e, f };
  Image source{ { 3, 2 } };
  std::ranges::copy(original, source.Pixels().begin());
  const auto matches = [](const std::expected<Image, Error> &image, Size2u size, auto expected) {
    CHECK(image && image->Size() == size && std::ranges::equal(image->Pixels(), expected));
  };
  matches(source.Cropped({ 1, 0, 2, 2 }), { 2, 2 }, std::array{ b, c, e, f });
  matches(source.Flipped(FlipAxis::Horizontal), { 3, 2 }, std::array{ c, b, a, f, e, d });
  matches(source.Flipped(FlipAxis::Vertical), { 3, 2 }, std::array{ d, e, f, a, b, c });
  matches(source.Rotated(0), { 3, 2 }, original);
  matches(source.Rotated(std::numbers::pi_v<float> / 2), { 2, 3 }, std::array{ d, a, e, b, f, c });
  matches(source.Rotated(-std::numbers::pi / 2), { 2, 3 }, std::array{ c, f, b, e, a, d });
  matches(source.Rotated(std::numbers::pi), { 3, 2 }, std::array{ f, e, d, c, b, a });
  matches(source.Resized(source.Size()), { 3, 2 }, original);
  auto independent = source.Cropped({ 2, 1, 1, 1 });
  CHECK(independent && independent->At({ 0, 0 }) == f);
  independent->At({ 0, 0 }) = a;
  CHECK(std::ranges::equal(source.Pixels(), original));
}

void Sampling() {
  Image line{ { 2, 1 }, Color::Black };
  line.At({ 1, 0 }) = Color::White;
  const auto down = line.Resized({ 1, 1 });
  CHECK(down && down->At({ 0, 0 }) == Color{ 188, 188, 188 });
  const auto up = line.Resized({ 4, 3 }, ImageFilter::Nearest);
  CHECK(up && up->At({ 1, 2 }) == Color::Black && up->At({ 2, 0 }) == Color::White);

  line.At({ 0, 0 }) = Color::Red;
  line.At({ 1, 0 }) = { 0, 0, 255, 0 };
  const auto blend = line.Resized({ 3, 3 });
  CHECK(blend && blend->At({ 0, 0 }) == Color::Red && blend->At({ 1, 2 }) == Color{ 255, 0, 0, 128 });
  CHECK(blend->At({ 2, 2 }).a == 0);
  const auto single = Image{ { 1, 1 }, { 42, 137, 252, 1 } }.Resized({ 3, 5 });
  CHECK(single &&
        std::ranges::all_of(single->Pixels(), [](Color c) { return c == Color{ 42, 137, 252, 1 }; }));

  const Image square{ { 3, 3 }, Color::Red };
  const auto diagonal = square.Rotated(std::numbers::pi / 4);
  CHECK(diagonal && diagonal->Size() == Size2u{ 5, 5 });
  CHECK(diagonal->At({ 2, 2 }) == Color::Red && diagonal->At({ 0, 0 }) == Color::Transparent);
  const auto edge = diagonal->At({ 2, 0 });
  CHECK(edge.r == 255 && edge.g == 0 && edge.b == 0 && edge.a > 0 && edge.a < 255);
  const auto nearest = square.Rotated(std::numbers::pi / 4, ImageFilter::Nearest);
  CHECK(nearest && nearest->At({ 2, 0 }) == Color::Red && nearest->At({ 0, 0 }) == Color::Transparent);
}

void Colors() {
  Image source{ { 3, 1 } };
  source.At({ 0, 0 }) = { 255, 0, 0, 0 };
  source.At({ 1, 0 }) = { 0, 255, 0, 127 };
  source.At({ 2, 0 }) = Color::Blue;
  const auto histogram = source.Histogram();
  CHECK(histogram.red[0] == 2 && histogram.red[255] == 1 && histogram.green[255] == 1);
  CHECK(histogram.blue[0] == 2 && histogram.alpha[0] == 1 && histogram.alpha[127] == 1);
  CHECK(std::accumulate(histogram.alpha.begin(), histogram.alpha.end(), 0u) == 3);
  const auto gray = source.Grayscale();
  CHECK(gray && gray->At({ 0, 0 }) == Color{ 127, 127, 127, 0 });
  CHECK(gray->At({ 1, 0 }) == Color{ 220, 220, 220, 127 });
  CHECK(gray->At({ 2, 0 }) == Color{ 76, 76, 76 });

  Image sample{ { 1, 1 }, { 0, 64, 255, 38 } };
  const auto bright = sample.Adjusted({ .brightness = .2f });
  CHECK(bright && bright->Pixels().front() == Color{ 51, 115, 255, 38 });
  const auto dark = sample.Adjusted({ .brightness = -.2f });
  CHECK(dark && dark->Pixels().front() == Color{ 0, 13, 204, 38 });
  const auto flat = sample.Adjusted({ .contrast = 0 });
  CHECK(flat && flat->Pixels().front() == Color{ 128, 128, 128, 38 });
  const auto lift = sample.Adjusted({ .gamma = 2 });
  CHECK(lift && lift->Pixels().front() == Color{ 0, 128, 255, 38 });
  const auto combined = sample.Adjusted({ .brightness = -.25f, .contrast = 0, .gamma = 2 });
  CHECK(combined && combined->Pixels().front() == Color{ 128, 128, 128, 38 });
  const auto same = sample.Adjusted({});
  CHECK(same && same->Pixels().front() == sample.Pixels().front());
}

void Kernels() {
  Image source{ { 3, 1 }, Color::Black };
  source.At({ 1, 0 }) = Color::White;
  // A true convolution reverses an asymmetric kernel. The last tap clamps at the edge.
  constexpr std::array shift{ 1.f, 0.f, 0.f };
  auto left = source.Convolved(shift, { 3, 1 });
  CHECK(left && left->At({ 0, 0 }) == Color::White && left->At({ 1, 0 }) == Color::Black);
  CHECK(left->At({ 2, 0 }) == Color::Black);
  auto vertical = source.Convolved(shift, { 1, 3 });
  CHECK(vertical && std::ranges::equal(vertical->Pixels(), source.Pixels()));
  constexpr std::array average{ .25f, .5f, .25f };
  const auto soft = source.Convolved(average, { 3, 1 });
  CHECK(soft && soft->At({ 0, 0 }) == Color{ 137, 137, 137 });
  CHECK(soft->At({ 1, 0 }) == Color{ 188, 188, 188 });

  source.At({ 1, 0 }) = { 128, 128, 128, 29 };
  const auto sharp = source.Sharpened();
  CHECK(sharp && sharp->At({ 1, 0 }) == Color{ 210, 210, 210, 29 });
  CHECK(sharp->At({ 0, 0 }) == Color::Black);
  source.At({ 1, 0 }) = { 255, 0, 0, 0 };
  const auto edge = source.Convolved(average, { 3, 1 });
  CHECK(edge && edge->At({ 0, 0 }) == Color::Black && edge->At({ 1, 0 }).a == 0);
  const auto identity = source.Sharpened(0);
  CHECK(identity && std::ranges::equal(identity->Pixels(), source.Pixels()));

  const Image point{ { 1, 1 }, { 25, 50, 75, 120 } };
  std::array<float, 225> kernel{};
  kernel[0] = 1;
  const auto copy = point.Convolved(kernel, { 15, 15 });
  CHECK(copy && copy->Pixels().front() == point.Pixels().front());
  kernel.fill(std::numeric_limits<float>::max());
  const auto saturated = point.Convolved(kernel, { 15, 15 });
  CHECK(saturated && saturated->Pixels().front() == Color{ 255, 255, 255, 120 });
}

void InvalidInputs() {
  Image source{ { 2, 1 }, Color::Red };
  constexpr auto huge = std::numeric_limits<unsigned>::max();
  CHECK(!source.Cropped({ 0, 0, 0, 1 }));
  CHECK(!source.Cropped({ 1, 0, 2, 1 }));
  CHECK(!source.Cropped({ huge, 0, 3, 1 }));
  CHECK(!source.Cropped({ 1, 0, huge, 1 }));
  CHECK(!source.Resized({ 0, 1 }));
  CHECK(source.Resized({ huge, huge }).error().Code() == ErrorCode::LimitExceeded);
  CHECK(source.Resized({ 8192, 4097 }).error().Code() == ErrorCode::LimitExceeded);
  CHECK(Image{ { 10000, 1 } }.Rotated(std::numbers::pi / 4).error().Code() == ErrorCode::LimitExceeded);
  CHECK(Image{ { 16385, 1 } }.Flipped(FlipAxis::Vertical).error().Code() == ErrorCode::LimitExceeded);
  // Deliberately pass unknown enum values at the public API boundary.
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  constexpr auto unknown = static_cast<ImageFilter>(7);
  CHECK(!source.Resized({ 2, 1 }, unknown));
  CHECK(!source.Rotated(0, unknown));
  // NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange)
  CHECK(!source.Flipped(static_cast<FlipAxis>(7)));
  CHECK(!source.Sharpened(-1) && !source.Sharpened(9));
  CHECK(!source.Adjusted({ .brightness = 1.1f }));
  CHECK(!source.Adjusted({ .contrast = -1 }));
  CHECK(!source.Adjusted({ .gamma = 0 }));
  CHECK(!source.Convolved({}, { 0, 0 }));
  CHECK(!source.Convolved(std::array{ 1.f, 2.f }, { 2, 1 }));
  CHECK(!source.Convolved(std::array{ 1.f }, { 3, 1 }));
  CHECK(!source.Convolved(std::array<float, 17>{}, { 17, 1 }));
  CHECK(!source.Convolved({}, { huge, huge }));
  for (const auto invalid :
       { std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() }) {
    CHECK(!source.Rotated(invalid));
    CHECK(!source.Sharpened(invalid));
    CHECK(!source.Convolved(std::array{ invalid }, { 1, 1 }));
    CHECK(!source.Adjusted({ .brightness = invalid }));
    CHECK(!source.Adjusted({ .contrast = invalid }));
    CHECK(!source.Adjusted({ .gamma = invalid }));
  }
  auto moved = std::move(source);
  CHECK(moved.At({ 1, 0 }) == Color::Red);
  // A moved-from Image represents an empty input.
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  CHECK(!source.Resized({ 1, 1 }) && !source.Grayscale());
  CHECK(source.Histogram().alpha[255] == 0);
}
} // namespace

int main() {
  Geometry();
  Sampling();
  Colors();
  Kernels();
  InvalidInputs();
}

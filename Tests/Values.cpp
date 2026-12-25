#include "Check.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <type_traits>
#include <utility>

#include <Dune/Core/Animation.hpp>

namespace {
using namespace dune;
using namespace std::chrono_literals;

static_assert(Scalar<float> && Scalar<int> && !Scalar<bool>);
static_assert(std::is_trivially_copyable_v<Vector2f>);
static_assert(Vector2i{ 1, 2 } + Vector2i{ 3, -1 } == Vector2i{ 4, 1 });
static_assert(Dot(Vector<int, 5>{ 1, 2, 3, 4, 5 }, Vector<int, 5>{ -1, 0, 1, 1, 2 }) == 16);
static_assert(Cross(Vector2i{ 1, 0 }, Vector2i{ 0, 1 }) == 1);
static_assert(Cross(Vector3f{ 0, 1, 0 }, Vector3f{ 0, 0, 1 }) == Vector3f{ 1, 0, 0 });
static_assert((Vector4i{ 1, 2, 3, 4 } * 2 - Vector4i{ 0, 0, 0, 1 }).w == 7);
static_assert(Color::FromRGBA(0x10203040) == Color{ 16, 32, 48, 64 });
static_assert(Color::Transparent.ToRGBA() == 0);
static_assert(Color::White.ToRGBA() == 0xffffffff);
static_assert(Lerp(Vector2d{ 2, 4 }, Vector2d{ 4, 0 }, 1.5) == Vector2d{ 5, -2 });
static_assert(LerpClamped(Rectf{ 1, 2, 3, 4 }, Rectf{}, -1.0f) == Rectf{ 1, 2, 3, 4 });
static_assert(InverseLerp(2., -2., 1.) == 0.25);
static_assert(!InverseLerp(5., 5., 1.));

template <class Function> void ExpectInvalid(Function operation) {
  try {
    operation();
    CHECK(false);
  } catch (const std::invalid_argument &) {
  }
}

void TestVectors() {
  CHECK(Length(Vector2i{ 3, -4 }) == 5);
  CHECK(Distance(Vector2u{ 0, 8 }, Vector2u{ 3, 4 }) == 5);
  CHECK(Distance(Vector2i{ std::numeric_limits<int>::min(), 0 },
                 Vector2i{ std::numeric_limits<int>::max(), 0 }) ==
        static_cast<double>(std::numeric_limits<unsigned>::max()));
  CHECK(!Normalize(Vector3f{}));
  CHECK(!Normalize(Vector3f{ 1, std::numeric_limits<float>::quiet_NaN(), 0 }));
  CHECK(!Normalize(Vector3d{ 0, 0, std::numeric_limits<double>::infinity() }));

  for (const double scale : { std::numeric_limits<double>::max(), std::numeric_limits<double>::min() }) {
    const auto unit = Normalize(Vector2d{ scale, scale });
    CHECK(unit && std::abs(Length(*unit) - 1) < 1e-14);
  }
}

void TestRegions() {
  constexpr Recti rect{ -2, 3, 10, 8 };
  static_assert(rect.Contains({ -2, 3 }));
  static_assert(!rect.Contains({ 8, 3 }));
  static_assert(!rect.Contains({ 2, 11 }));
  static_assert(Recti{ 0, 0, -1, 4 }.Empty());
  static_assert(Intersection(rect, Recti{ 3, 0, 8, 7 }) == Recti{ 3, 3, 5, 4 });
  static_assert(!Intersection(rect, Recti{ 8, 3, 4, 2 }));

  constexpr int high = std::numeric_limits<int>::max();
  constexpr int low = std::numeric_limits<int>::lowest();
  static_assert(Recti{ high - 1, 0, 3, 1 }.Contains({ high, 0 }));
  static_assert(!Recti{ low, 0, high, 1 }.Contains({ high, 0 }));
  static_assert(!Recti{ low, 0, high, 1 }.Contains({ -1, 0 }));
  static_assert(Intersection(Recti{ high - 2, 0, 8, 1 }, Recti{ high, 0, 3, 1 }) == Recti{ high, 0, 3, 1 });
  static_assert(!Rectu{ 0, 5, 8, 8 }.Contains({ 0, 4 }));
}

void TestColor() {
  for (unsigned i = 0; i < 256; ++i) {
    auto byte = static_cast<std::uint8_t>(i);
    const Color color{ byte, byte, byte, byte };
    CHECK(ToSRGB(ToLinear(color)) == color);
    CHECK(Color::FromRGBA(color.ToRGBA()) == color);
  }
  CHECK(ToSRGB({ -1, 2, std::numeric_limits<float>::quiet_NaN(), 0.5f }) == Color{ 0, 255, 0, 128 });
  CHECK(Lerp(Color::Black, Color::White, 0.5f) == Color{ 128, 128, 128 });
  CHECK(LerpLinear(Color::Black, Color::White, 0.5f) == Color{ 188, 188, 188 });
  CHECK(Lerp(Color::Transparent, Color::Blue, 3.0f) == Color::Blue);
}

void TestTransforms() {
  constexpr auto offset = Transform2D::Translation({ 10, 5 });
  constexpr auto scale = Transform2D::Scaling({ 2, -3 });
  static_assert((offset * scale).TransformPoint({ 1, 1 }) == Vector2f{ 12, 2 });
  static_assert((offset * scale).TransformVector({ 1, 1 }) == Vector2f{ 2, -3 });
  static_assert(Lerp(Transform2D{}, offset, 0.5f).TransformPoint({}) == Vector2f{ 5, 2.5f });

  const auto transform = offset * Transform2D::Rotation(ToRadians(90.f)) * scale;
  const auto inverse = transform.Inverse();
  const Vector2f point{ 3, -2 };
  CHECK(Distance(transform.TransformPoint(point), Vector2f{ 4, 11 }) < 0.00001f);
  CHECK(inverse && Distance(inverse->TransformPoint(transform.TransformPoint(point)), point) < 0.00001f);
  CHECK(!Transform2D::Scaling({ 0, 1 }).Inverse());
  CHECK(!Transform2D::Translation({ 0, std::numeric_limits<float>::infinity() }).Inverse());
  CHECK(Transform2D::Scaling({ 1e-30f, 1e-30f }).Inverse());
  CHECK(std::abs(ToDegrees(ToRadians(90.0)) - 90.0) < 1e-13);
}

void TestRandomValues() {
  std::mt19937 engine{ 4096 };
  constexpr int high = std::numeric_limits<int>::max();
  std::uniform_int_distribution<int> coordinate{ std::numeric_limits<int>::min(), high };
  std::uniform_int_distribution<int> extent{ 0, high };
  const auto region = [&] {
    return Recti{ coordinate(engine), coordinate(engine), extent(engine), extent(engine) };
  };
  std::uniform_real_distribution<float> real{ -1, 1 };
  for (int i = 0; i < 4096; ++i) {
    const auto a = region();
    const auto b = region();
    const auto result = Intersection(a, b);
    CHECK(Intersection(b, a) == result);
    const int left = std::max(a.x, b.x);
    const int top = std::max(a.y, b.y);
    const auto right = std::min(std::int64_t{ a.x } + a.width, std::int64_t{ b.x } + b.width);
    const auto bottom = std::min(std::int64_t{ a.y } + a.height, std::int64_t{ b.y } + b.height);
    CHECK(result.has_value() == (left < right && top < bottom));
    if (result) {
      CHECK(result->x == left && result->y == top);
      CHECK(result->width == right - left && result->height == bottom - top);
      CHECK(a.Contains({ left, top }) && b.Contains({ left, top }));
    }

    const auto packed = static_cast<std::uint32_t>(engine());
    CHECK(ToSRGB(ToLinear(Color::FromRGBA(packed))).ToRGBA() == packed);
    const Vector2f point{ real(engine) * 50, real(engine) * 50 };
    const auto transform = Transform2D::Translation({ 10, 5 }) * Transform2D::Rotation(real(engine) * 3.14f) *
                           Transform2D::Scaling({ 1.5f + real(engine), -1.5f + real(engine) });
    const auto inverse = transform.Inverse();
    CHECK(inverse && Distance(inverse->TransformPoint(transform.TransformPoint(point)), point) < 0.001f);
  }
}

void TestAnimation() {
  constexpr double largest = std::numeric_limits<double>::max();
  static_assert(InverseLerp(-largest, largest, 0.) == 0.5);
  static_assert(InverseLerp(-largest, -largest / 2, largest) == 4);
  static_assert(Smoothstep(0.5) == 0.5 && Smootherstep(0.5) == 0.5);
  CHECK(Ease(Easing::CubicIn, -1) == 0 && Ease(Easing::CubicOut, 1.2) == 1);
  CHECK(Ease(Easing::QuadraticOut, 0.5) == 0.75);

  const CubicBezierEasing bezier{ { 0.25, 0.1 }, { 0.25, 1.0 } };
  CHECK(std::abs(bezier(0.5) - 0.802403387584857) < 1e-12);
  CHECK(bezier(0) == 0 && bezier(1) == 1);
  ExpectInvalid([] { CubicBezierEasing curve{ { 1.1, 0 }, { 1, 1 } }; });

  const Tween<Vector2f> tween{ { 0, 1 }, { 4, 5 }, 2s, Easing::QuadraticIn };
  CHECK(tween.Sample(1s) == Vector2f{ 1, 2 });
  CHECK(tween.Sample(-500ms) == Vector2f{ 0, 1 });
  CHECK(tween.Sample(3s) == Vector2f{ 4, 5 });
  ExpectInvalid([] { Tween<float> invalid{ 0, 1, 0s }; });

  Timeline<float> timeline{ { { 0s, 0, Easing::QuadraticIn }, { 1s, 4 }, { 3s, 8 } } };
  timeline.Advance(500ms);
  CHECK(timeline.Value() == 1);
  timeline.Seek(1s);
  CHECK(timeline.Value() == 4);
  timeline.Advance(1s);
  CHECK(timeline.Value() == 6);
  timeline.Advance(30s);
  CHECK(timeline.Value() == 8 && timeline.Finished());
  timeline.Seek(-1s);
  CHECK(timeline.Value() == 0 && !timeline.Finished());

  Timeline<float> loop{ { { 0s, 0 }, { 1s, 10 } }, true };
  loop.Advance(-250ms);
  CHECK(loop.Value() == 7.5f);
  loop.Advance(4250ms);
  CHECK(loop.Position() == 0s && !loop.Finished());
  auto moved = std::move(loop);
  CHECK(moved.Value() == 0);
  ExpectInvalid([&] { moved.Seek(AnimationTime{ std::numeric_limits<double>::quiet_NaN() }); });
  ExpectInvalid([] { Timeline<float> invalid{ { { 0s, 0 }, { 0s, 1 } } }; });
  ExpectInvalid([] { Timeline<float> invalid{ { { 1s, 0 }, { 2s, 1 } } }; });
  ExpectInvalid([] { Timeline<float> invalid{ { { 0s, 0 }, { 2s, 1 }, { 1s, 2 } } }; });
}
} // namespace

int main() {
  TestVectors();
  TestRegions();
  TestColor();
  TestTransforms();
  TestAnimation();
  TestRandomValues();
}

#include "../Source/Window/Dialogs.hpp"
#include "../Source/Window/Placement.hpp"
#include "../Source/Window/Pointer.hpp"
#include "Check.hpp"

#include <array>
#include <limits>

int main() {
  using namespace dune;
  using namespace dune::detail;
  CHECK(!WindowBackendName().empty());
  for (const double scale : { 1., 1.5, 2., 3. }) {
    const Size2<double> bounds{ 300, 240 };
    // System coordinates already include pointer acceleration. Never scale their displacement.
    const auto a = ConfinedPoint({ 11.25, 8 }, bounds, scale);
    const auto b = ConfinedPoint({ 13.75, 4 }, bounds, scale);
    CHECK(b - a == Point2<double>{ 2.5, -4 });
    CHECK(ConfinedPoint({ -5, -12 }, bounds, scale) == Point2<double>{});
    const auto edge = ConfinedPoint({ 450, 241 }, bounds, scale);
    CHECK(edge == Point2<double>{ 300 - 1 / scale, 240 - 1 / scale });
    CHECK(ConfinedPoint(edge, bounds, scale) == edge);
    CHECK(ConfinedPoint({ 298, 235 }, bounds, scale) == Point2<double>{ 298, 235 });
  }
  constexpr Rect<double> frame{ 30, 40, 300, 200 };
  const auto resize = [&](HitTest edge) {
    return ResizeFrame(frame, edge, { 10, 20 }, { 100, 100 }, { 500, 500 }, {});
  };
  CHECK(resize(HitTest::ResizeTopLeft) == Rect<double>{ 40, 60, 290, 180 });
  CHECK(resize(HitTest::ResizeTop) == Rect<double>{ 30, 60, 300, 180 });
  CHECK(resize(HitTest::ResizeTopRight) == Rect<double>{ 30, 60, 310, 180 });
  CHECK(resize(HitTest::ResizeRight) == Rect<double>{ 30, 40, 310, 200 });
  CHECK(resize(HitTest::ResizeBottomRight) == Rect<double>{ 30, 40, 310, 220 });
  CHECK(resize(HitTest::ResizeBottom) == Rect<double>{ 30, 40, 300, 220 });
  CHECK(resize(HitTest::ResizeBottomLeft) == Rect<double>{ 40, 40, 290, 220 });
  CHECK(resize(HitTest::ResizeLeft) == Rect<double>{ 40, 40, 290, 200 });
  CHECK(ResizeFrame(frame, HitTest::ResizeTopLeft, { 500, 500 }, { 120, 80 }, { 600, 400 }, { 3, 2 }) ==
        Rect<double>{ 210, 160, 120, 80 });
  constexpr auto limit = std::numeric_limits<int>::max();
  CHECK(!ValidDesktop({ 0, 0, 0, 2 }));
  CHECK(!ValidDesktop({ limit, 0, 2, 1 }));
  const std::array monitors{ Monitor{ "Left", { -1200, 0, 1200, 900 }, 1, 60, false, {} },
                             Monitor{ "Main", { 0, 0, 1600, 900 }, 2, 60, true, {} } };
  CHECK(FindMonitor(monitors, { -80, 100, 100, 100 }) == &monitors.front());
  CHECK(FindMonitor(monitors, { 2000, 0, 100, 100 }) == &monitors.back());
  CHECK(!FindMonitor({}, {}));
  WindowPlacement saved{ { -600, 450 }, { 400, 200 }, "Left", monitors[0].bounds, 1, false };
  CHECK(FitOrigin(monitors[1].bounds, { 0, 0, 400, 200 }, &saved) == Point2i{ 800, 450 });
  saved.position = { limit, -limit };
  CHECK(FitOrigin({ limit, 0, 1, 1 }, {}, &saved) == Point2i{ limit, 0 });
  CHECK(FitOrigin(monitors[0].bounds, { 0, 0, 400, 200 }, &saved) == Point2i{ -400, 0 });
  CHECK(FitOrigin(monitors[1].bounds, { 0, 0, 400, 200 }) == Point2i{ 600, 350 });
  CHECK(FitOrigin(monitors[1].bounds, { 600, 350, 800, 400 }) == Point2i{ 400, 250 });
  CHECK(FitOrigin(monitors[0].bounds, { 0, 0, 1400, 1200 }) == Point2i{ -1200, 0 });

  Selection selected;
  CHECK(!selected.Add({}));
  const std::filesystem::path first{ u8"C:/Desktop/Résumé.txt" };
#ifdef _WIN32
  const auto path = first;
#else
  const auto path = "/" / first;
#endif
  auto native = path.native();
  CHECK(selected.Add(native));
  native[0] = 0;
  CHECK(!selected.Add(native));
  CHECK(selected.paths.front() == path);
  const std::filesystem::path::string_type oversized(32768, 'x');
  CHECK(selected.Add(oversized).error().Code() == ErrorCode::LimitExceeded);
  for (std::size_t i = 1; i < MaxDroppedFiles; ++i) {
    CHECK(selected.Add(path.native()));
  }
  CHECK(selected.Add(path.native()).error().Code() == ErrorCode::LimitExceeded);
  Selection many;
  auto large = path.native();
  large.resize(32767, 'x');
  const auto count = MaxTransferBytes / (large.size() * sizeof(std::filesystem::path::value_type));
  for (std::size_t i = 0; i < count; ++i) {
    CHECK(many.Add(large));
  }
  CHECK(many.Add(large).error().Code() == ErrorCode::LimitExceeded);
}

#include "../Examples/Media/Timeline.hpp"
#include "Check.hpp"

int main() {
  using namespace std::chrono_literals;
  using namespace dune;
  const Clock::time_point start{};
  example::Timeline timeline;
  CHECK(!timeline.Locate({ start, 0 }));
  // A 12 ms offset, 30 fps video, 100 ppm audio drift and alternating delivery jitter.
  unsigned next{};
  for (unsigned i = 0; i < 300; ++i) {
    const auto video = start + 12ms + i * 33333us + (i % 2 ? 200us : -200us);
    const auto index = (video - start) / 10001us;
    while (next <= index) {
      timeline.Add({ 480, { start + next * 10001us, 480ull * next, false, next == 0 } }, 48000);
      ++next;
    }
    auto match = timeline.Locate({ video, i, false, i == 0 });
    CHECK(match && match->block == 480ull * index && !match->estimated && match->reset == (i == 0));
    CHECK(match->offset < 480 &&
          std::abs(match->skew.count() - match->offset / 48000.) < 1. / 48000 + .0000001);
    if (!i) {
      CHECK(match->block == 480 && match->offset == 86);
    }
  }
  CHECK(!timeline.Locate({ start, 0 }));
  timeline.Add({ 480, { start + 11s, 528000, true, true } }, 48000);
  CHECK(!timeline.Locate({ start + 10999ms, 300 }));
  auto reset = timeline.Locate({ start + 11002ms, 301, false, false });
  CHECK(reset && reset->estimated && reset->reset && reset->offset == 96);
  CHECK(!timeline.Locate({ start + 11010ms, 302 }));
  timeline.Add({ 480, { start + 11010ms, 528480, false, false } }, 48000);
  CHECK(!timeline.Locate({ start + 11014ms, 302, false, false })->reset);
  CHECK(timeline.Locate({ start + 11015ms, 304, false, false })->reset);
  timeline.Add({ 441, { start + 12s, 0, false, true } }, 44100);
  CHECK(!timeline.Locate({ start + 11015ms, 305 }));
  CHECK(timeline.Locate({ start + 12s, 0, false, true })->block == 0);
  timeline.Add({ 441, { start + 12030ms, 1323, false, false } }, 44100);
  CHECK(!timeline.Locate({ start + 12005ms, 1 }));
  CHECK(timeline.Locate({ start + 12031ms, 1 })->reset);
  timeline.Clear();
  CHECK(!timeline.Locate({ start + 12031ms, 1 }));
}

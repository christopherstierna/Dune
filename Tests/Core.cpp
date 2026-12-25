#include "Check.hpp"

#include <atomic>
#include <thread>
#include <vector>

#include <Dune/Core.hpp>

int main() {
  using namespace dune;
  using namespace std::chrono_literals;
  static_assert(VersionMajor == 1 && VersionMinor == 0 && VersionPatch == 0 && Version == "1.0.0");
  static_assert(!Platform.empty());

  enum class Access { Read = 1, Write = 2 };
  constexpr auto all = Flags{ Access::Read } | Access::Write;
  static_assert(all.Contains(Access::Write));
  auto read = all;
  read.Set(Access::Write, false);
  CHECK(read.Contains(Access::Read) && !read.Contains(Access::Write));

  Logger logger;
  std::atomic<int> calls{};
  logger.SetCallback([&](Severity severity, std::string_view text) {
    CHECK(severity == Severity::Warning);
    CHECK(text == "status");
    ++calls;
  });
  logger.Write(Severity::Debug, "filtered");
  {
    std::vector<std::jthread> writers;
    for (int i = 0; i < 4; ++i) {
      writers.emplace_back([&] {
        for (int n = 0; n < 1000; ++n) {
          logger.Write(Severity::Warning, "status");
        }
      });
    }
  }
  CHECK(calls == 4000);

  logger.SetCallback([&](Severity, std::string_view) {
    logger.SetCallback({});
    ++calls;
  });
  logger.Write(Severity::Info, "replace callback");
  logger.Write(Severity::Info, "no sink");
  CHECK(calls == 4001);

  Stopwatch stopwatch;
  FrameTimer timer{ 500 };
  CHECK(timer.FramesPerSecond() == 0);
  CHECK(timer.Tick() >= 2ms);
  CHECK(timer.FramesPerSecond() > 0 && timer.FramesPerSecond() <= 500);
  CHECK(stopwatch.Restart() >= timer.Delta());
  timer.SetLimit(0);
  CHECK(timer.Tick() >= 0s);
}

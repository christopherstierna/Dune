#include "../Examples/Audio/Take.hpp"
#include "Check.hpp"

#include <Dune/Core/Time.hpp>

int main() {
  using namespace dune;
  recorder::Take take{ .rate = 8000, .samples = {} };
  take.Append(std::array{ .1f, -.75f }, true);
  CHECK(!take.gap && take.peaks.front() == .75f);
  take.Append(std::vector<float>(take.Limit(), .25f), true);
  CHECK(take.gap && take.samples.size() == 40000);
  CHECK(take.peaks.front() == .75f && take.peaks.back() == .25f);
  const auto path = std::filesystem::temp_directory_path() /
                    ("DuneTake-" + std::to_string(Clock::now().time_since_epoch().count()) + ".wav");
  CHECK(take.Save(path));
  {
    auto stream = AudioStream::Open(path);
    CHECK(stream && stream->Channels() == 1 && stream->SampleRate() == take.rate);
    std::array<float, 2> samples{};
    CHECK(stream->ReadInterleaved(samples) == 2 && samples[1] == -.75f);
  }
  CHECK(std::filesystem::remove(path));
}

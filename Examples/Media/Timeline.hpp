#pragma once

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>

#include <Dune/Audio/Input.hpp>
#include <Dune/Renderer/Camera.hpp>

namespace example {
struct Match {
  std::uint64_t block; // First audio frame in the matching block.
  std::size_t offset;  // Audio frame containing the video instant.
  dune::Seconds skew;  // Video time minus the first audio frame time.
  bool estimated;
  bool reset;
};

// Keep timestamps on the control thread, with no samples or pictures retained.
// If device clocks drift, each block supplies its own fresh anchor.
class Timeline {
public:
  void Add(dune::AudioInputBlock block, unsigned rate) {
    if (!block.frames) {
      return;
    }
    if (rate < 8000 || rate > 384000 || block.frames > 1048576 ||
        block.stamp.sequence > std::numeric_limits<std::uint64_t>::max() - block.frames) {
      Clear();
      return;
    }
    if (block.stamp.discontinuity || rate != sampleRate ||
        (!audio.empty() && (audio.back().stamp.sequence + audio.back().frames != block.stamp.sequence ||
                            block.stamp.time <= audio.back().stamp.time))) {
      Clear();
    }
    sampleRate = rate;
    if (audio.size() == 256) {
      audio.pop_front();
    }
    audio.push_back(block);
  }

  // Return no match across a gap, before the first block or while waiting for more audio.
  std::optional<Match> Locate(const dune::CaptureStamp &video) {
    for (auto it = audio.rbegin(); it != audio.rend(); ++it) {
      if (it->stamp.time > video.time) {
        continue;
      }
      const dune::Seconds skew = video.time - it->stamp.time;
      const double position = skew.count() * sampleRate;
      if (position >= it->frames) {
        return {};
      }
      const auto offset = static_cast<std::size_t>(position);
      const bool reset =
          !last || video.discontinuity || last->sequence + 1 != video.sequence || video.time <= last->time;
      last = video;
      return Match{ it->stamp.sequence, offset, skew, video.estimated || it->stamp.estimated, reset };
    }
    return {};
  }

  void Clear() {
    audio.clear();
    last.reset();
  }

private:
  std::deque<dune::AudioInputBlock> audio;
  unsigned sampleRate{};
  std::optional<dune::CaptureStamp> last;
};
} // namespace example

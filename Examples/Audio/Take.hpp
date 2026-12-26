#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

#include <Dune/Audio/Writer.hpp>

namespace recorder {
// Five seconds of mono PCM. Only the control thread touches the take.
struct Take {
  unsigned rate{};
  std::vector<float> samples;
  std::array<float, 200> peaks{};
  bool gap{};

  std::size_t Limit() const {
    return 5u * rate;
  }

  void Append(std::span<const float> block, bool discontinuity) {
    gap |= discontinuity && !samples.empty();
    for (float sample : block.first(std::min(block.size(), Limit() - samples.size()))) {
      auto &peak = peaks[samples.size() * peaks.size() / Limit()];
      peak = std::max(peak, std::abs(sample));
      samples.push_back(sample);
    }
  }

  std::expected<void, dune::Error> Save(const std::filesystem::path &path) const {
    auto writer = dune::AudioWriter::Open(path, { rate, 1, dune::WaveEncoding::Pcm24 });
    if (!writer) {
      return std::unexpected(writer.error());
    }
    if (auto result = writer->WriteInterleaved(samples); !result) {
      return result;
    }
    return writer->Finalize();
  }
};
} // namespace recorder

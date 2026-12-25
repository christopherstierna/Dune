#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

#include <Dune/Audio/Mixer.hpp>

namespace dune {
// A per-voice, normalized polyphase FIR. All transcendental work is done
// when the caller changes rate, never in the render loop.
struct Sound::Filter {
  static constexpr std::size_t Radius = 16;
  static constexpr unsigned Phases = 128;
  std::array<std::array<float, 2 * Radius>, Phases + 1> weights{};
  std::array<StereoFrame, Radius - 1> previous{};
  std::size_t count{};
  double cutoff{};

  void Configure(double step) noexcept {
    const double limit = 1.0 / std::max(1.0, step);
    if (limit == cutoff) {
      return;
    }
    cutoff = limit;
    for (unsigned phase = 0; phase <= Phases; ++phase) {
      auto &row = weights[phase];
      double sum{};
      for (std::size_t tap = 0; tap < row.size(); ++tap) {
        const double x = static_cast<double>(tap) - (Radius - 1) - static_cast<double>(phase) / Phases;
        const double angle = std::numbers::pi * x;
        const double window = 0.42 + 0.5 * std::cos(angle / Radius) + 0.08 * std::cos(2 * angle / Radius);
        const double sinc =
            x == 0 ? cutoff : (cutoff == 1 && std::trunc(x) == x ? 0 : std::sin(angle * cutoff) / angle);
        const double coefficient = window * sinc;
        row[tap] = static_cast<float>(coefficient);
        sum += coefficient;
      }
      for (auto &value : row) {
        value = static_cast<float>(value / sum);
      }
    }
  }

  StereoFrame Sample(float fraction, const auto &ahead) const noexcept {
    const auto phase = fraction * Phases;
    const auto row = std::min(static_cast<unsigned>(phase), Phases - 1);
    const auto mix = phase - static_cast<float>(row);
    const auto first = count ? previous[previous.size() - count] : ahead(0);
    double left{}, right{};
    for (std::size_t i = 0; i < 2 * Radius; ++i) {
      const auto frame = i < previous.size() ? (i < previous.size() - count ? first : previous[i])
                                             : ahead(i - previous.size());
      const double weight = weights[row][i] + mix * (weights[row + 1][i] - weights[row][i]);
      left += frame.left * weight;
      right += frame.right * weight;
    }
    constexpr double max = std::numeric_limits<float>::max();
    return { static_cast<float>(std::clamp(left, -max, max)),
             static_cast<float>(std::clamp(right, -max, max)) };
  }

  void Advance(std::size_t consumed, const auto &ahead) noexcept {
    if (!consumed) {
      return;
    }
    const auto keep = std::min(consumed, previous.size());
    const auto retained = std::min(count, previous.size() - keep);
    for (std::size_t i = 0; i < retained; ++i) {
      previous[previous.size() - retained - keep + i] = previous[previous.size() - retained + i];
    }
    for (std::size_t i = 0; i < keep; ++i) {
      previous[previous.size() - keep + i] = ahead(consumed - keep + i);
    }
    count = retained + keep;
  }
};
} // namespace dune

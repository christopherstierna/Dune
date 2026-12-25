#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

#include <Dune/Audio/Channels.hpp>

namespace dune {
std::span<const AudioChannel> StandardChannelLayout(unsigned channels) noexcept {
  using enum AudioChannel;
  static constexpr std::array<AudioChannel, 1> mono{ Center };
  static constexpr std::array quad{ FrontLeft, FrontRight, BackLeft, BackRight };
  static constexpr std::array five{ FrontLeft, FrontRight, Center, BackLeft, BackRight };
  static constexpr std::array seven{ FrontLeft,  FrontRight, Center,   LowFrequency,
                                     BackCenter, SideLeft,   SideRight };
  static constexpr std::array eight{ FrontLeft, FrontRight, Center,   LowFrequency,
                                     BackLeft,  BackRight,  SideLeft, SideRight };
  switch (channels) {
  case 1:
    return mono;
  case 2:
  case 3:
  case 6:
  case 8:
    return std::span{ eight }.first(channels);
  case 4:
    return quad;
  case 5:
    return five;
  case 7:
    return seven;
  default:
    return {};
  }
}

StereoFrame DownmixFrame(std::span<const float> samples, std::span<const AudioChannel> layout) noexcept {
  if (samples.size() != layout.size() || samples.size() > 8) {
    return {};
  }
  if (samples.size() == 1) {
    return { samples.front(), samples.front() };
  }
  using enum AudioChannel;
  if (layout.size() == 2 && layout[0] == FrontLeft && layout[1] == FrontRight) {
    return { samples[0], samples[1] };
  }
  constexpr auto scale = std::numbers::sqrt2 / 2;
  double left{}, right{};
  for (std::size_t i = 0; i < layout.size(); ++i) {
    switch (layout[i]) {
    case FrontLeft:
      left += samples[i];
      break;
    case FrontRight:
      right += samples[i];
      break;
    case Center:
      left += samples[i] * scale;
      right += samples[i] * scale;
      break;
    case BackCenter:
      left += samples[i] * 0.5;
      right += samples[i] * 0.5;
      break;
    case SideLeft:
    case BackLeft:
      left += samples[i] * scale;
      break;
    case SideRight:
    case BackRight:
      right += samples[i] * scale;
      break;
    case LowFrequency:
      break;
    default:
      return {};
    }
  }
  constexpr double max = std::numeric_limits<float>::max();
  return { static_cast<float>(std::clamp(left, -max, max)),
           static_cast<float>(std::clamp(right, -max, max)) };
}
} // namespace dune

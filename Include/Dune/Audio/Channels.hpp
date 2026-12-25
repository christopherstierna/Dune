#pragma once

#include <span>

#include <Dune/Audio/Effects.hpp>

namespace dune {
/// @addtogroup Audio
/// @{

/// Speaker position of an interleaved PCM channel. A lone center represents mono.
enum class AudioChannel {
  FrontLeft,
  FrontRight,
  Center,
  LowFrequency,
  BackLeft,
  BackRight,
  BackCenter,
  SideLeft,
  SideRight
};

/// Conventional PCM order for one through eight channels. Borrowed static
/// storage. Unsupported counts return an empty span. Use AudioStream::Layout()
/// for a specific file, whose order can depend on the container.
[[nodiscard]] DUNE_AUDIO_API std::span<const AudioChannel> StandardChannelLayout(unsigned channels) noexcept;

/// Convert one frame to stereo without clipping. Mono duplicates, front left
/// and right pass through, center and surrounds mix at −3 dB, back center at
/// −6 dB, and LFE is omitted. Mismatched or unsupported sizes give silence.
[[nodiscard]] DUNE_AUDIO_API StereoFrame DownmixFrame(std::span<const float> samples,
                                                      std::span<const AudioChannel> layout) noexcept;
/// @}
} // namespace dune

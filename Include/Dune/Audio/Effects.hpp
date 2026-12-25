#pragma once

#include <cstddef>
#include <span>
#include <variant>
#include <vector>

#include <Dune/Audio/Export.hpp>

namespace dune {
/// @ingroup Audio
/// One instant of PCM. Nominal full scale is ±1, internal processing allows headroom.
struct StereoFrame {
  float left{};  ///< Left channel.
  float right{}; ///< Right channel.
};

/// @addtogroup Audio
/// @{

/// Echo with feedback. Values are validated when the chain is compiled.
struct AudioDelay {
  float seconds{ 0.25f }; ///< Delay in (0,5].
  float feedback{ 0.4f }; ///< Recirculation factor strictly between -1 and 1.
};

/// Four parallel comb filters with asymmetric right-channel delays.
struct AudioReverb {
  float roomSize{ 1 };     ///< Delay multiplier in [0.25,4].
  float feedback{ 0.72f }; ///< Recirculation factor in [0,1).
};

/// Variable delay. Use a short delay and increased feedback for a flanger.
struct AudioChorus {
  float seconds{ 0.02f };  ///< Nominal delay in (0,0.1].
  float depth{ 0.004f };   ///< Variation in seconds. Minimum delay must remain ≥1 frame.
  float frequency{ 0.7f }; ///< Oscillator frequency in (0,30] Hz.
  float feedback{};        ///< Recirculation factor strictly between -1 and 1.
};

/// Periodic volume modulation.
struct AudioTremolo {
  float frequency{ 5 }; ///< Oscillator frequency in (0,30] Hz.
  float depth{ 1 };     ///< Maximum amplitude reduction in [0,1].
};

/// Soft saturation.
struct AudioDistortion {
  float drive{ 3 }; ///< Input gain in (0,100].
};

/// Biquad response.
enum class FilterType {
  LowPass,  ///< Attenuate high frequencies.
  HighPass, ///< Attenuate low frequencies.
  BandPass, ///< Preserve a band around the center.
  Peak      ///< Parametric equalizer band.
};

/// Second-order filter applied independently to each channel.
struct AudioFilter {
  FilterType type{ FilterType::LowPass }; ///< Frequency response.
  float frequency{ 1000 };                ///< Cutoff or center in Hz, at least 1 and below Nyquist.
  float quality{ 0.7071f };               ///< Q in [0.1,100].
  float decibels{};                       ///< Peaking gain in [-48,48] dB.
};

/// Stereo-linked peak compressor.
struct AudioCompressor {
  float threshold{ 0.5f }; ///< Linear threshold in (0,1].
  float ratio{ 4 };        ///< Input to output dB ratio in [1,100].
  float attack{ 0.005f };  ///< Gain attack in seconds, [0,10].
  float release{ 0.08f };  ///< Gain recovery in seconds, [0,10].
};

/// Hard clipping at a symmetric ceiling.
struct AudioLimiter {
  float ceiling{ 1 }; ///< Linear absolute limit in (0,1].
};

/// Editable effect settings separate from mutable processing history.
struct AudioEffect {
  std::variant<AudioDelay, AudioReverb, AudioChorus, AudioTremolo, AudioDistortion, AudioFilter,
               AudioCompressor, AudioLimiter>
      settings;   ///< One processor.
  float wet{ 1 }; ///< Processed fraction in [0,1].
  bool bypass{};  ///< Pass dry signal and freeze this processor.
};

/// Acoustic starting points for EnvironmentEffects().
enum class AudioEnvironment {
  SmallRoom,  ///< Short reflections.
  LargeHall,  ///< Spacious reverberation.
  Cave,       ///< Damped, distinct returns.
  Cathedral,  ///< Long reverberation.
  Outdoor,    ///< Subtle distant echo.
  Underwater, ///< Muffled high frequencies.
  Tunnel      ///< Repeating reflections.
};

/// Returns editable parameters. Append each to an EffectChain after customization.
[[nodiscard]] DUNE_AUDIO_API std::vector<AudioEffect> EnvironmentEffects(AudioEnvironment environment);

/// Stateful, single-threaded serial effects. Allocate delay storage during setup.
/// Process never resizes the chain. Use a separate chain for each independent signal.
class DUNE_AUDIO_API EffectChain {
public:
  /// @throws std::invalid_argument unless sampleRate is in [8000,384000] Hz.
  explicit EffectChain(unsigned sampleRate);
  ~EffectChain();
  EffectChain(const EffectChain &) = delete;
  EffectChain &operator=(const EffectChain &) = delete;

  /// Append a processor. Invalid parameters throw std::invalid_argument before mutation.
  void Append(const AudioEffect &effect);
  /// Set the wet fraction and bypass flag. Throws for invalid index or fraction.
  void SetMix(std::size_t index, float wet, bool bypass = false);
  /// Zero history and oscillator phases while retaining settings and storage.
  /// Linear in the size of all delay lines.
  void Reset() noexcept;
  /// Release all processors and their histories.
  void Clear() noexcept;
  /// Process one stereo frame in order.
  [[nodiscard]] StereoFrame Process(StereoFrame input) noexcept;
  /// In-place block processing at the configured sample rate.
  void Process(std::span<StereoFrame> frames) noexcept;

private:
  struct Processor;
  unsigned sampleRate;
  std::vector<Processor> processors;
};
/// @}
} // namespace dune

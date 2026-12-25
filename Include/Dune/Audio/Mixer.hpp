#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <Dune/Audio/Effects.hpp>
#include <Dune/Audio/Spatial.hpp>
#include <Dune/Core/Error.hpp>

namespace dune {
class AudioStream;

/// @addtogroup Audio
/// @{

/// Sampling algorithm for source-rate and playback-speed changes.
enum class ResamplingMode {
  Linear,      ///< Two adjacent frames. Default for real-time voices.
  WindowedSinc ///< 32-tap low-pass interpolation with 16 frames of lookahead.
};

/// Immutable shared stereo PCM. Copies share sample ownership with active sounds.
class DUNE_AUDIO_API AudioBuffer {
public:
  /// Take ownership of nonempty finite PCM at 8–384 kHz or throw std::invalid_argument.
  AudioBuffer(unsigned sampleRate, std::vector<StereoFrame> frames);
  /// Frequency in Hz.
  [[nodiscard]] unsigned SampleRate() const noexcept {
    return sampleRate;
  }
  /// Borrowed for the lifetime of a retaining buffer or sound. Empty after move.
  [[nodiscard]] std::span<const StereoFrame> Frames() const noexcept;
  /// Convert to a new rate with ceil(source frames × new rate / source rate)
  /// output frames. Invalid rates or modes throw std::invalid_argument and
  /// exceeding maxFrames throws std::length_error. Same-rate output shares PCM.
  [[nodiscard]] AudioBuffer Resampled(unsigned newRate, ResamplingMode mode = ResamplingMode::WindowedSinc,
                                      std::size_t maxFrames = 16 * 1024 * 1024) const;
  /// Absolute channel peaks in successive groups. Throws for zero frames per bin.
  [[nodiscard]] std::vector<StereoFrame> PeakEnvelope(std::size_t framesPerBin) const;

private:
  unsigned sampleRate;
  std::shared_ptr<const std::vector<StereoFrame>> frames;
};

/// Half-open source-frame interval. Samples before begin are heard on the first pass.
struct LoopRegion {
  std::size_t begin{}; ///< First frame of the loop.
  std::size_t end{};   ///< First excluded frame.
};

/// One playback cursor and effect chain owned by an AudioBus.
/// Configure and query on the mixer's thread, between Render calls.
class DUNE_AUDIO_API Sound {
public:
  ~Sound();
  /// Reserve one additional block the size of the stream queue and start
  /// a dedicated decoder. Refill then polls and transfers data without waiting.
  /// Only valid for an open stream. Repeated starts are idempotent.
  [[nodiscard]] std::expected<void, Error> StartBackgroundDecoding();
  /// Cancel pending work, join the worker and return to synchronous refills
  /// at the current cursor. May wait for a codec read. Never call in a callback.
  void StopBackgroundDecoding() noexcept;
  /// Whether this voice currently uses a decoder worker.
  [[nodiscard]] bool BackgroundDecoding() const noexcept;
  /// Estimated output frames playable at current speed without a refill.
  /// Zero while stopped or starved. Cached loops return the maximum size_t.
  [[nodiscard]] std::size_t ReadyFrames() const noexcept;
  /// Cumulative silent output frames due to starvation, excluding pause and EOF.
  [[nodiscard]] std::uint64_t UnderrunFrames() const noexcept {
    return underruns;
  }
  /// Fill a stream's preallocated PCM queue, including any pending seek.
  /// Call on the mixer thread between blocks, never in a real-time callback.
  /// Returns queued source frames, including interpolation lookahead. Resident
  /// sounds return their full frame count. On decoder failure remove and reopen.
  /// Without enough input, Render silences and freezes this voice until refilled.
  [[nodiscard]] std::expected<std::size_t, Error> Refill();
  /// Start or resume. After natural completion this restarts from zero.
  void Play() noexcept;
  /// Freeze cursor, gain ramp and effect state.
  void Pause() noexcept;
  /// Rewind, cancel any gain ramp and reset per-sound effects. Bus effects are independent.
  void Stop() noexcept;
  /// Whether playback is active, including streams waiting for input.
  [[nodiscard]] bool Playing() const noexcept {
    return playing;
  }
  /// Consume a notification of natural completion. Explicit Stop does not trigger it.
  [[nodiscard]] bool TakeCompletion() noexcept;
  /// Current fractional source frame. At completion this equals the frame count.
  [[nodiscard]] double Position() const noexcept {
    return static_cast<double>(cursor) + phase / outputRate;
  }
  /// Reposition in source frames. Throws outside known bounds or the active loop.
  /// Streams discard prefetched data. Refill reports decoder seek errors.
  void Seek(std::size_t frame);
  /// Enable a nonempty repeating region or pass nullopt to disable. Rewinds to
  /// loop start if already past the region. Throws for invalid known bounds.
  /// Refill streams after changing the region. A premature EOF fails Refill.
  void SetLoop(std::optional<LoopRegion> region);
  /// Linear gain in [0,16]. Cancels any fade. Throws for invalid gain.
  void SetGain(float gain);
  /// Ramp from the current gain over output frames, zero for an immediate step.
  void FadeTo(float targetGain, std::uint64_t outputFrames);
  /// Current linear gain before spatial attenuation.
  [[nodiscard]] float Gain() const noexcept {
    return gain;
  }
  /// Balance from -1 (left) to +1 (right), centered at 0. Throws outside that range.
  void SetPan(float pan);
  /// Select interpolation between render blocks. WindowedSinc allocates a
  /// coefficient table and requires stream capacity of at least 17 frames.
  /// Throws std::invalid_argument for insufficient capacity or unknown modes.
  void SetResampling(ResamplingMode mode);
  /// Coupled speed/pitch multiplier in [1/64,64], throwing outside that range.
  void SetSpeed(float speed);
  /// Set speed via equal-tempered semitones in [-72,72]. One octave doubles the rate.
  void SetPitch(float semitones);
  /// Replace distance, balance and Doppler adjustments. See Spatialize().
  void SetSpatialization(SpatialMix mix);
  /// Insert effects before the sound's gain and pan.
  [[nodiscard]] EffectChain &Effects() noexcept {
    return effects;
  }

private:
  friend class AudioBus;
  Sound(AudioBuffer audio, unsigned outputRate);
  Sound(AudioStream audio, unsigned outputRate, std::size_t capacity);
  struct Streaming;
  struct Filter;
  [[nodiscard]] std::uint64_t End() const noexcept;
  void SetPosition(std::uint64_t frame) noexcept;
  void Complete() noexcept;
  StereoFrame Next() noexcept;
  void UpdateStep() noexcept;

  std::optional<AudioBuffer> buffer;
  std::unique_ptr<Streaming> stream;
  std::unique_ptr<Filter> filter;
  EffectChain effects;
  unsigned sourceRate;
  unsigned outputRate;
  std::uint64_t cursor{};
  // One source frame spans outputRate ticks. At unity speed each output
  // frame advances exactly sourceRate ticks, even for ratios such as 147/160.
  double phase{};
  double phaseStep;
  float speed{ 1 };
  float pan{};
  float gain{ 1 };
  double gainStep{};
  double rampGain{};
  float targetGain{};
  std::uint64_t remaining{};
  std::uint64_t underruns{};
  SpatialMix spatial;
  std::optional<LoopRegion> loop;
  bool playing{};
  bool draining{};
  bool completed{};
};

/// Fade out one sound and start another at zero, fading it to its configured gain.
/// The outgoing cursor continues running. Requires distinct sounds on the same clock.
DUNE_AUDIO_API void Crossfade(Sound &outgoing, Sound &incoming, std::uint64_t outputFrames);

/// Group of sounds with gain, shared inserts and a post-fader send.
/// Owned by AudioMixer. Adding a sound preserves references to other sounds.
class DUNE_AUDIO_API AudioBus {
public:
  /// Allocate a stopped sound. The bus retains the samples. Empty buffers throw.
  [[nodiscard]] Sound &AddSound(AudioBuffer audio);
  /// Take ownership of a decoder and create a stopped voice at frame zero.
  /// Preallocates capacity source frames, throwing std::invalid_argument unless
  /// in [2,2^22]. Call Sound::Refill between render blocks, including before
  /// the first one. Removal closes the decoder and invalidates the reference.
  [[nodiscard]] Sound &AddStream(AudioStream audio, std::size_t capacity = 4096);
  /// Destroy a sound belonging to this bus, invalidating that reference.
  [[nodiscard]] bool RemoveSound(Sound &sound) noexcept;
  /// Linear post-effect gain in [0,16]. Throws outside this range.
  void SetGain(float gain);
  /// Post-fader contribution to AudioMixer::SendEffects(), in [0,1]. Defaults to zero.
  void SetSend(float amount);
  /// Inserts process the sum of all sounds in the group.
  [[nodiscard]] EffectChain &Effects() noexcept {
    return effects;
  }

private:
  friend class AudioMixer;
  explicit AudioBus(unsigned rate);
  StereoFrame Next() noexcept;

  unsigned rate;
  float gain{ 1 };
  float send{};
  EffectChain effects;
  std::vector<std::unique_ptr<Sound>> sounds;
};

/// Single-threaded stereo mixer. Owns stable bus and voice objects. Mutate the
/// graph only between render calls. No device, decoder, locks or allocation in Render.
class DUNE_AUDIO_API AudioMixer {
public:
  /// Output rate in Hz. Throws unless in [8000,384000].
  explicit AudioMixer(unsigned sampleRate = 48000);
  /// Rate used for all effects, fades and output.
  [[nodiscard]] unsigned SampleRate() const noexcept {
    return sampleRate;
  }
  /// Create a new independent group. Bus references survive other insertions.
  [[nodiscard]] AudioBus &CreateBus();
  /// Destroy a bus and its sounds if owned by this mixer. Invalidates their references.
  [[nodiscard]] bool RemoveBus(AudioBus &bus) noexcept;
  /// Process the sum of all post-fader sends, added back at unity before master effects.
  [[nodiscard]] EffectChain &SendEffects() noexcept {
    return sendEffects;
  }
  /// Last insert chain, before master gain.
  [[nodiscard]] EffectChain &Effects() noexcept {
    return effects;
  }
  /// Master linear gain in [0,16]. Defaults to unity. Invalid gains throw.
  void SetGain(float gain);
  /// Silence output while continuing to advance playback.
  void SetMuted(bool muted) noexcept {
    this->muted = muted;
  }
  /// Overwrite output, advancing the mixer by its length. No implicit clipping.
  void Render(std::span<StereoFrame> output) noexcept;
  /// Like Render with a prefilled input track at the mixer rate, e.g. from AudioStream.
  /// Master effects and gain apply to the sum.
  void MixInto(std::span<StereoFrame> track) noexcept;

private:
  unsigned sampleRate;
  float gain{ 1 };
  bool muted{};
  EffectChain sendEffects;
  EffectChain effects;
  std::vector<std::unique_ptr<AudioBus>> buses;
};
/// @}
} // namespace dune

# Mixer · Dune Audio

[API index](../README.md) · [Audio guide](../../Modules/Audio.md) · [Audio/OfflineMix example](../../../Examples/Audio/OfflineMix.cpp)

Link `Dune::Audio` and include [`<Dune/Audio/Mixer.hpp>`](../../../Include/Dune/Audio/Mixer.hpp). Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback.

## ResamplingMode

```cpp
enum class ResamplingMode
```

Sampling algorithm for source-rate and playback-speed changes.

| Enumerator | Contract |
| --- | --- |
| `Linear` | Two adjacent frames. Default for real-time voices. |
| `WindowedSinc` | 32-tap low-pass interpolation with 16 frames of lookahead. |

## AudioBuffer

```cpp
class AudioBuffer
```

Immutable shared stereo PCM. Copies share sample ownership with active sounds.

| Member | Contract |
| --- | --- |
| `AudioBuffer(unsigned sampleRate, std::vector<StereoFrame> frames)` | Take ownership of nonempty finite PCM at 8–384 kHz or throw std::invalid_argument. |
| `unsigned SampleRate() const noexcept` | Frequency in Hz. |
| `std::span<const StereoFrame> Frames() const noexcept` | Borrowed for the lifetime of a retaining buffer or sound. Empty after move. |
| `AudioBuffer Resampled(unsigned newRate, ResamplingMode mode = ResamplingMode::WindowedSinc, std::size_t maxFrames = 16 * 1024 * 1024) const` | Convert to a new rate with ceil(source frames × new rate / source rate) output frames. Invalid rates or modes throw std::invalid_argument and exceeding maxFrames throws std::length_error. Same-rate output shares PCM. |
| `std::vector<StereoFrame> PeakEnvelope(std::size_t framesPerBin) const` | Absolute channel peaks in successive groups. Throws for zero frames per bin. |

## LoopRegion

```cpp
struct LoopRegion
```

Half-open source-frame interval. Samples before begin are heard on the first pass.

| Member | Contract |
| --- | --- |
| `std::size_t begin{}` | First frame of the loop. |
| `std::size_t end{}` | First excluded frame. |

## Sound

```cpp
class Sound
```

One playback cursor and effect chain owned by an AudioBus. Configure and query on the mixer's thread, between Render calls.

| Member | Contract |
| --- | --- |
| `~Sound()` | Release owned resources. |
| `std::expected<void, Error> StartBackgroundDecoding()` | Reserve one additional block the size of the stream queue and start a dedicated decoder. Refill then polls and transfers data without waiting. Only valid for an open stream. Repeated starts are idempotent. |
| `void StopBackgroundDecoding() noexcept` | Cancel pending work, join the worker and return to synchronous refills at the current cursor. May wait for a codec read. Never call in a callback. |
| `bool BackgroundDecoding() const noexcept` | Whether this voice currently uses a decoder worker. |
| `std::size_t ReadyFrames() const noexcept` | Estimated output frames playable at current speed without a refill. Zero while stopped or starved. Cached loops return the maximum size_t. |
| `std::uint64_t UnderrunFrames() const noexcept` | Cumulative silent output frames due to starvation, excluding pause and EOF. |
| `std::expected<std::size_t, Error> Refill()` | Fill a stream's preallocated PCM queue, including any pending seek. Call on the mixer thread between blocks, never in a real-time callback. Returns queued source frames, including interpolation lookahead. Resident sounds return their full frame count. On decoder failure remove and reopen. Without enough input, Render silences and freezes this voice until refilled. |
| `void Play() noexcept` | Start or resume. After natural completion this restarts from zero. |
| `void Pause() noexcept` | Freeze cursor, gain ramp and effect state. |
| `void Stop() noexcept` | Rewind, cancel any gain ramp and reset per-sound effects. Bus effects are independent. |
| `bool Playing() const noexcept` | Whether playback is active, including streams waiting for input. |
| `bool TakeCompletion() noexcept` | Consume a notification of natural completion. Explicit Stop does not trigger it. |
| `double Position() const noexcept` | Current fractional source frame. At completion this equals the frame count. |
| `void Seek(std::size_t frame)` | Reposition in source frames. Throws outside known bounds or the active loop. Streams discard prefetched data. Refill reports decoder seek errors. |
| `void SetLoop(std::optional<LoopRegion> region)` | Enable a nonempty repeating region or pass nullopt to disable. Rewinds to loop start if already past the region. Throws for invalid known bounds. Refill streams after changing the region. A premature EOF fails Refill. |
| `void SetGain(float gain)` | Linear gain in [0,16]. Cancels any fade. Throws for invalid gain. |
| `void FadeTo(float targetGain, std::uint64_t outputFrames)` | Ramp from the current gain over output frames, zero for an immediate step. |
| `float Gain() const noexcept` | Current linear gain before spatial attenuation. |
| `void SetPan(float pan)` | Balance from -1 (left) to +1 (right), centered at 0. Throws outside that range. |
| `void SetResampling(ResamplingMode mode)` | Select interpolation between render blocks. WindowedSinc allocates a coefficient table and requires stream capacity of at least 17 frames. Throws std::invalid_argument for insufficient capacity or unknown modes. |
| `void SetSpeed(float speed)` | Coupled speed/pitch multiplier in [1/64,64], throwing outside that range. |
| `void SetPitch(float semitones)` | Set speed via equal-tempered semitones in [-72,72]. One octave doubles the rate. |
| `void SetSpatialization(SpatialMix mix)` | Replace distance, balance and Doppler adjustments. See Spatialize(). |
| `EffectChain &Effects() noexcept` | Insert effects before the sound's gain and pan. |

## Crossfade

```cpp
void Crossfade(Sound &outgoing, Sound &incoming, std::uint64_t outputFrames)
```

Fade out one sound and start another at zero, fading it to its configured gain. The outgoing cursor continues running. Requires distinct sounds on the same clock.

## AudioBus

```cpp
class AudioBus
```

Group of sounds with gain, shared inserts and a post-fader send. Owned by AudioMixer. Adding a sound preserves references to other sounds.

| Member | Contract |
| --- | --- |
| `Sound &AddSound(AudioBuffer audio)` | Allocate a stopped sound. The bus retains the samples. Empty buffers throw. |
| `Sound &AddStream(AudioStream audio, std::size_t capacity = 4096)` | Take ownership of a decoder and create a stopped voice at frame zero. Preallocates capacity source frames, throwing std::invalid_argument unless in [2,2^22]. Call Sound::Refill between render blocks, including before the first one. Removal closes the decoder and invalidates the reference. |
| `bool RemoveSound(Sound &sound) noexcept` | Destroy a sound belonging to this bus, invalidating that reference. |
| `void SetGain(float gain)` | Linear post-effect gain in [0,16]. Throws outside this range. |
| `void SetSend(float amount)` | Post-fader contribution to AudioMixer::SendEffects(), in [0,1]. Defaults to zero. |
| `EffectChain &Effects() noexcept` | Inserts process the sum of all sounds in the group. |

## AudioMixer

```cpp
class AudioMixer
```

Single-threaded stereo mixer. Owns stable bus and voice objects. Mutate the graph only between render calls. No device, decoder, locks or allocation in Render.

| Member | Contract |
| --- | --- |
| `explicit AudioMixer(unsigned sampleRate = 48000)` | Output rate in Hz. Throws unless in [8000,384000]. |
| `unsigned SampleRate() const noexcept` | Rate used for all effects, fades and output. |
| `AudioBus &CreateBus()` | Create a new independent group. Bus references survive other insertions. |
| `bool RemoveBus(AudioBus &bus) noexcept` | Destroy a bus and its sounds if owned by this mixer. Invalidates their references. |
| `EffectChain &SendEffects() noexcept` | Process the sum of all post-fader sends, added back at unity before master effects. |
| `EffectChain &Effects() noexcept` | Last insert chain, before master gain. |
| `void SetGain(float gain)` | Master linear gain in [0,16]. Defaults to unity. Invalid gains throw. |
| `void SetMuted(bool muted) noexcept` | Silence output while continuing to advance playback. |
| `void Render(std::span<StereoFrame> output) noexcept` | Overwrite output, advancing the mixer by its length. No implicit clipping. |
| `void MixInto(std::span<StereoFrame> track) noexcept` | Like Render with a prefilled input track at the mixer rate, e.g. from AudioStream. Master effects and gain apply to the sum. |

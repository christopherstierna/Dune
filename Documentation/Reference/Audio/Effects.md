# Effects · Dune Audio

[API index](../README.md) · [Audio guide](../../Modules/Audio.md) · [Audio/OfflineMix example](../../../Examples/Audio/OfflineMix.cpp)

Link `Dune::Audio` and include [`<Dune/Audio/Effects.hpp>`](../../../Include/Dune/Audio/Effects.hpp). Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback.

## StereoFrame

```cpp
struct StereoFrame
```

One instant of PCM. Nominal full scale is ±1, internal processing allows headroom.

| Member | Contract |
| --- | --- |
| `float left{}` | Left channel. |
| `float right{}` | Right channel. |

## AudioDelay

```cpp
struct AudioDelay
```

Echo with feedback. Values are validated when the chain is compiled.

| Member | Contract |
| --- | --- |
| `float seconds{ 0.25f }` | Delay in (0,5]. |
| `float feedback{ 0.4f }` | Recirculation factor strictly between -1 and 1. |

## AudioReverb

```cpp
struct AudioReverb
```

Four parallel comb filters with asymmetric right-channel delays.

| Member | Contract |
| --- | --- |
| `float roomSize{ 1 }` | Delay multiplier in [0.25,4]. |
| `float feedback{ 0.72f }` | Recirculation factor in [0,1). |

## AudioChorus

```cpp
struct AudioChorus
```

Variable delay. Use a short delay and increased feedback for a flanger.

| Member | Contract |
| --- | --- |
| `float seconds{ 0.02f }` | Nominal delay in (0,0.1]. |
| `float depth{ 0.004f }` | Variation in seconds. Minimum delay must remain ≥1 frame. |
| `float frequency{ 0.7f }` | Oscillator frequency in (0,30] Hz. |
| `float feedback{}` | Recirculation factor strictly between -1 and 1. |

## AudioTremolo

```cpp
struct AudioTremolo
```

Periodic volume modulation.

| Member | Contract |
| --- | --- |
| `float frequency{ 5 }` | Oscillator frequency in (0,30] Hz. |
| `float depth{ 1 }` | Maximum amplitude reduction in [0,1]. |

## AudioDistortion

```cpp
struct AudioDistortion
```

Soft saturation.

| Member | Contract |
| --- | --- |
| `float drive{ 3 }` | Input gain in (0,100]. |

## FilterType

```cpp
enum class FilterType
```

Biquad response.

| Enumerator | Contract |
| --- | --- |
| `LowPass` | Attenuate high frequencies. |
| `HighPass` | Attenuate low frequencies. |
| `BandPass` | Preserve a band around the center. |
| `Peak` | Parametric equalizer band. |

## AudioFilter

```cpp
struct AudioFilter
```

Second-order filter applied independently to each channel.

| Member | Contract |
| --- | --- |
| `FilterType type{ FilterType::LowPass }` | Frequency response. |
| `float frequency{ 1000 }` | Cutoff or center in Hz, at least 1 and below Nyquist. |
| `float quality{ 0.7071f }` | Q in [0.1,100]. |
| `float decibels{}` | Peaking gain in [-48,48] dB. |

## AudioCompressor

```cpp
struct AudioCompressor
```

Stereo-linked peak compressor.

| Member | Contract |
| --- | --- |
| `float threshold{ 0.5f }` | Linear threshold in (0,1]. |
| `float ratio{ 4 }` | Input to output dB ratio in [1,100]. |
| `float attack{ 0.005f }` | Gain attack in seconds, [0,10]. |
| `float release{ 0.08f }` | Gain recovery in seconds, [0,10]. |

## AudioLimiter

```cpp
struct AudioLimiter
```

Hard clipping at a symmetric ceiling.

| Member | Contract |
| --- | --- |
| `float ceiling{ 1 }` | Linear absolute limit in (0,1]. |

## AudioEffect

```cpp
struct AudioEffect
```

Editable effect settings separate from mutable processing history.

| Member | Contract |
| --- | --- |
| `std::variant<AudioDelay, AudioReverb, AudioChorus, AudioTremolo, AudioDistortion, AudioFilter, AudioCompressor, AudioLimiter> settings` | One processor. |
| `float wet{ 1 }` | Processed fraction in [0,1]. |
| `bool bypass{}` | Pass dry signal and freeze this processor. |

## AudioEnvironment

```cpp
enum class AudioEnvironment
```

Acoustic starting points for EnvironmentEffects().

| Enumerator | Contract |
| --- | --- |
| `SmallRoom` | Short reflections. |
| `LargeHall` | Spacious reverberation. |
| `Cave` | Damped, distinct returns. |
| `Cathedral` | Long reverberation. |
| `Outdoor` | Subtle distant echo. |
| `Underwater` | Muffled high frequencies. |
| `Tunnel` | Repeating reflections. |

## EnvironmentEffects

```cpp
std::vector<AudioEffect> EnvironmentEffects(AudioEnvironment environment)
```

Returns editable parameters. Append each to an EffectChain after customization.

## EffectChain

```cpp
class EffectChain
```

Stateful, single-threaded serial effects. Allocate delay storage during setup. Process never resizes the chain. Use a separate chain for each independent signal.

| Member | Contract |
| --- | --- |
| `explicit EffectChain(unsigned sampleRate)` | Throws std::invalid_argument unless sampleRate is in [8000,384000] Hz. |
| `~EffectChain()` | Release owned resources. |
| `EffectChain(const EffectChain &) = delete` | Deleted overload. |
| `EffectChain &operator=(const EffectChain &) = delete` | Deleted overload. |
| `void Append(const AudioEffect &effect)` | Append a processor. Invalid parameters throw std::invalid_argument before mutation. |
| `void SetMix(std::size_t index, float wet, bool bypass = false)` | Set the wet fraction and bypass flag. Throws for invalid index or fraction. |
| `void Reset() noexcept` | Zero history and oscillator phases while retaining settings and storage. Linear in the size of all delay lines. |
| `void Clear() noexcept` | Release all processors and their histories. |
| `StereoFrame Process(StereoFrame input) noexcept` | Process one stereo frame in order. |
| `void Process(std::span<StereoFrame> frames) noexcept` | In-place block processing at the configured sample rate. |

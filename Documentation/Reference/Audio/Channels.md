# Channels · Dune Audio

[API index](../README.md) · [Audio guide](../../Modules/Audio.md) · [Audio/StreamPlayback example](../../../Examples/Audio/StreamPlayback.cpp)

Link `Dune::Audio` and include [`<Dune/Audio/Channels.hpp>`](../../../Include/Dune/Audio/Channels.hpp). Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback.

## AudioChannel

```cpp
enum class AudioChannel
```

Speaker position of an interleaved PCM channel. A lone center represents mono.

`FrontLeft` · `FrontRight` · `Center` · `LowFrequency` · `BackLeft` · `BackRight` · `BackCenter` · `SideLeft` · `SideRight`

## StandardChannelLayout

```cpp
std::span<const AudioChannel> StandardChannelLayout(unsigned channels) noexcept
```

Conventional PCM order for one through eight channels. Borrowed static storage. Unsupported counts return an empty span. Use AudioStream::Layout() for a specific file, whose order can depend on the container.

## DownmixFrame

```cpp
StereoFrame DownmixFrame(std::span<const float> samples, std::span<const AudioChannel> layout) noexcept
```

Convert one frame to stereo without clipping. Mono duplicates, front left and right pass through, center and surrounds mix at −3 dB, back center at −6 dB, and LFE is omitted. Mismatched or unsupported sizes give silence.

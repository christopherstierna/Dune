# Writer · Dune Audio

[API index](../README.md) · [AudioWriter guide](../../Modules/AudioWriter.md) · [Audio/Export example](../../../Examples/Audio/Export.cpp)

Link `Dune::Audio` and include [`<Dune/Audio/Writer.hpp>`](../../../Include/Dune/Audio/Writer.hpp). Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback.

## WaveEncoding

```cpp
enum class WaveEncoding
```

Little-endian WAVE representation. Integer encoders saturate at the ends of the signed range.

| Enumerator | Contract |
| --- | --- |
| `Pcm16` | Signed 16-bit PCM. |
| `Pcm24` | Packed signed 24-bit PCM. |
| `Float32` | IEEE 32-bit samples. Finite values outside ±1 retain their headroom. |

## AudioWriterConfig

```cpp
struct AudioWriterConfig
```

Parameters of a streaming WAVE file, independent of any capture device.

| Member | Contract |
| --- | --- |
| `unsigned sampleRate{ 48000 }` | Frames per second in [8000,384000]. |
| `unsigned channels{ 2 }` | Interleaved channels in StandardChannelLayout order, 1–8. |
| `WaveEncoding encoding{ WaveEncoding::Pcm16 }` | Sample encoding on disk. |

## AudioWriter

See [stream a WAVE file](../../Modules/AudioWriter.md#stream-a-wave-file) and [the recorder](../../../Examples/Audio/Recorder.cpp).

```cpp
class AudioWriter
```

Single-thread streaming WAVE writer. All calls perform synchronous file I/O outside audio callbacks. Call Finalize to complete the file. Destruction or reassignment closes an unfinished file without fixing the header. After a move only assignment or destruction is valid.

| Member | Contract |
| --- | --- |
| `static std::expected<AudioWriter, Error> Open(const std::filesystem::path &path, AudioWriterConfig config = {})` | Create or truncate a seekable file after validating the path and configuration. Partial output can remain after an I/O failure. The writer cannot resume after such a failure. |
| `AudioWriter(AudioWriter &&) noexcept` | Transfer ownership from the source. |
| `AudioWriter &operator=(AudioWriter &&) noexcept` | Transfer ownership from the source. |
| `~AudioWriter()` | Release owned resources. |
| `std::expected<void, Error> Write(std::span<const StereoFrame> frames)` | Append complete stereo frames to a two-channel file. Rejects nonfinite samples. |
| `std::expected<void, Error> WriteInterleaved(std::span<const float> samples)` | Append complete frames. Invalid alignment or nonfinite data returns InvalidArgument. Exceeding the 32-bit RIFF size returns LimitExceeded. These rejections write nothing. |
| `std::uint64_t FrameCount() const noexcept` | Number of frames accepted by successful writes. |
| `std::expected<void, Error> Finalize()` | Pad the last chunk, update sizes and close. Reports write, seek and close failures. Empty, failed and already finalized writers return InvalidState. An empty writer stays open. |

## SaveWav

```cpp
std::expected<void, Error> SaveWav(const AudioBuffer &buffer, const std::filesystem::path &path, WaveEncoding encoding = WaveEncoding::Pcm16)
```

Save an entire stereo clip as WAVE. Replaces an existing file. Same I/O guarantees as AudioWriter.

## SupportsAudioEncoding

```cpp
bool SupportsAudioEncoding(AudioFormat format) noexcept
```

Whether this build has a writer for the container, independently of installed decoders. A particular sample rate, frame count or path can still be rejected.

## SaveAudio

```cpp
std::expected<void, Error> SaveAudio(const AudioBuffer &buffer, const std::filesystem::path &path, AudioFormat format)
```

Save a stereo clip using the selected container. WAVE and FLAC use signed 16-bit samples. FLAC rates above 65535 Hz must be multiples of 10 Hz. Optional Ogg Opus requires 48000 Hz. Optional Ogg Vorbis uses the source rate when accepted by the encoder. All clamp to ±1. Returns Unsupported before opening the path for unavailable encoders. May replace an existing file.

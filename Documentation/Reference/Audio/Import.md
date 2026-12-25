# Import · Dune Audio

[API index](../README.md) · [Audio guide](../../Modules/Audio.md) · [Audio/StreamPlayback example](../../../Examples/Audio/StreamPlayback.cpp)

Link `Dune::Audio` and include [`<Dune/Audio/Import.hpp>`](../../../Include/Dune/Audio/Import.hpp). Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback.

## AudioFormat

```cpp
enum class AudioFormat
```

Encoded format determined from the container, independent of the file extension.

`Wave` · `Flac` · `Mp3` · `Vorbis` · `Opus`

## AudioDecodeLimits

```cpp
struct AudioDecodeLimits
```

Bounds checked both at open and while decoding. At 48 kHz the default frame budget permits about 5.8 minutes (128 MiB of stereo PCM).

| Member | Contract |
| --- | --- |
| `std::size_t maxEncodedBytes{ 64 * 1024 * 1024 }` | Input size ceiling. |
| `std::uint64_t maxFrames{ 16 * 1024 * 1024 }` | Maximum decoded stereo frames. |
| `std::size_t maxMetadataBytes{ 8 * 1024 * 1024 }` | WAVE ancillary payloads and format bytes beyond the first 16, FLAC metadata blocks including headers, the complete leading MP3 ID3 tag, or all Ogg identification, comment and codec setup packet payloads. |

## ImportAudio

```cpp
std::expected<AudioBuffer, Error> ImportAudio(std::span<const std::byte> bytes, AudioDecodeLimits limits = {})
```

Import from memory. Encoded storage may be released immediately after return.

```cpp
std::expected<AudioBuffer, Error> ImportAudio(const std::filesystem::path &path, AudioDecodeLimits limits = {})
```

Import from disk. For long tracks prefer AudioStream. An empty path or an embedded NUL returns ErrorCode::InvalidArgument.

```cpp
std::expected<AudioBuffer, Error> ImportAudio(std::istream &input, AudioDecodeLimits limits = {})
```

Consume a stream from its current position up to EOF, reading at most one byte beyond maxEncodedBytes. Supports nonseekable custom stream buffers.

## AudioStream

```cpp
class AudioStream
```

Move-only, synchronous decoder. Disk and codec work must stay outside the playback callback. Read/Seek are single-threaded. Destroy to close the file. After move, only destruction or assignment is valid.

| Member | Contract |
| --- | --- |
| `static std::expected<AudioStream, Error> Open(const std::filesystem::path &path, AudioDecodeLimits limits = { 1u << 30, 1ull << 31 })` | Open a one- to eight-channel file at its original sample rate. The default streaming limit allows 1 GiB encoded and 2^31 frames. No complete PCM buffer is allocated. An empty path or an embedded NUL returns ErrorCode::InvalidArgument. |
| `AudioStream(AudioStream &&) noexcept` | Transfer ownership from the source. |
| `AudioStream &operator=(AudioStream &&) noexcept` | Transfer ownership from the source. |
| `~AudioStream()` | Release owned resources. |
| `AudioFormat Format() const noexcept` | The original container format. |
| `std::uint64_t FrameCount() const noexcept` | Best frame count available at open. Zero means unknown. Compressed sizes may include decoder padding. Always use Read to establish actual EOF. |
| `unsigned SampleRate() const noexcept` | Source sample rate in Hz. Ogg Opus always decodes at 48 kHz. |
| `unsigned Channels() const noexcept` | Original channels. Mono is duplicated into both output channels. |
| `std::span<const AudioChannel> Layout() const noexcept` | Original interleaving order, valid until the decoder is destroyed. |
| `std::expected<std::size_t, Error> ReadInterleaved(std::span<float> destination)` | Decode whole frames without downmixing. Samples follow Layout(). The destination length must be a multiple of Channels(). Returns frames, sharing the cursor and EOF/error semantics with Read. |
| `std::uint64_t Position() const noexcept` | Next source frame to decode. |
| `std::expected<std::size_t, Error> Read(std::span<StereoFrame> destination)` | Read up to destination.size() stereo frames using DownmixFrame. Zero indicates EOF or an empty request. After failure, discard the destination and reopen before continuing. |
| `std::expected<void, Error> Seek(std::uint64_t frame)` | Seek to a source frame. Compressed formats may seek approximately. |

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <istream>
#include <memory>
#include <span>

#include <Dune/Audio/Channels.hpp>
#include <Dune/Audio/Mixer.hpp>
#include <Dune/Core/Error.hpp>

namespace dune {
/// @addtogroup Audio
/// @{

/// Encoded format determined from the container, independent of the file extension.
enum class AudioFormat { Wave, Flac, Mp3, Vorbis, Opus };

/// Bounds checked both at open and while decoding. At 48 kHz the default frame
/// budget permits about 5.8 minutes (128 MiB of stereo PCM).
struct AudioDecodeLimits {
  std::size_t maxEncodedBytes{ 64 * 1024 * 1024 }; ///< Input size ceiling.
  std::uint64_t maxFrames{ 16 * 1024 * 1024 };     ///< Maximum decoded stereo frames.
  /// WAVE ancillary payloads and format bytes beyond the first 16, FLAC
  /// metadata blocks including headers, the complete leading MP3 ID3 tag,
  /// or all Ogg identification, comment and codec setup packet payloads.
  std::size_t maxMetadataBytes{ 8 * 1024 * 1024 };
};

/// Import from memory. Encoded storage may be released immediately after return.
[[nodiscard]] DUNE_AUDIO_API std::expected<AudioBuffer, Error> ImportAudio(std::span<const std::byte> bytes,
                                                                           AudioDecodeLimits limits = {});
/// Import from disk. For long tracks prefer AudioStream.
/// An empty path or an embedded NUL returns ErrorCode::InvalidArgument.
[[nodiscard]] DUNE_AUDIO_API std::expected<AudioBuffer, Error> ImportAudio(const std::filesystem::path &path,
                                                                           AudioDecodeLimits limits = {});
/// Consume a stream from its current position up to EOF, reading at most one
/// byte beyond maxEncodedBytes. Supports nonseekable custom stream buffers.
[[nodiscard]] DUNE_AUDIO_API std::expected<AudioBuffer, Error> ImportAudio(std::istream &input,
                                                                           AudioDecodeLimits limits = {});

/// Move-only, synchronous decoder. Disk and codec work must stay outside the
/// playback callback. Read/Seek are single-threaded. Destroy to close the file.
/// After move, only destruction or assignment is valid.
class DUNE_AUDIO_API AudioStream {
public:
  /// Open a one- to eight-channel file at its original sample rate. The default streaming
  /// limit allows 1 GiB encoded and 2^31 frames. No complete PCM buffer is allocated.
  /// An empty path or an embedded NUL returns ErrorCode::InvalidArgument.
  [[nodiscard]] static std::expected<AudioStream, Error>
  Open(const std::filesystem::path &path, AudioDecodeLimits limits = { 1u << 30, 1ull << 31 });
  AudioStream(AudioStream &&) noexcept;
  AudioStream &operator=(AudioStream &&) noexcept;
  ~AudioStream();

  /// The original container format.
  [[nodiscard]] AudioFormat Format() const noexcept;
  /// Best frame count available at open. Zero means unknown. Compressed sizes
  /// may include decoder padding. Always use Read to establish actual EOF.
  [[nodiscard]] std::uint64_t FrameCount() const noexcept;
  /// Source sample rate in Hz. Ogg Opus always decodes at 48 kHz.
  [[nodiscard]] unsigned SampleRate() const noexcept;
  /// Original channels. Mono is duplicated into both output channels.
  [[nodiscard]] unsigned Channels() const noexcept;
  /// Original interleaving order, valid until the decoder is destroyed.
  [[nodiscard]] std::span<const AudioChannel> Layout() const noexcept;
  /// Decode whole frames without downmixing. Samples follow Layout(). The
  /// destination length must be a multiple of Channels(). Returns frames,
  /// sharing the cursor and EOF/error semantics with Read.
  [[nodiscard]] std::expected<std::size_t, Error> ReadInterleaved(std::span<float> destination);
  /// Next source frame to decode.
  [[nodiscard]] std::uint64_t Position() const noexcept;
  /// Read up to destination.size() stereo frames using DownmixFrame. Zero indicates EOF or an empty request.
  /// After failure, discard the destination and reopen before continuing.
  [[nodiscard]] std::expected<std::size_t, Error> Read(std::span<StereoFrame> destination);
  /// Seek to a source frame. Compressed formats may seek approximately.
  [[nodiscard]] std::expected<void, Error> Seek(std::uint64_t frame);

private:
  friend std::expected<AudioBuffer, Error> ImportAudio(std::span<const std::byte>, AudioDecodeLimits);
  friend class Sound;
  [[nodiscard]] std::uint64_t ExactFrames() const noexcept;
  struct Decoder;
  explicit AudioStream(std::unique_ptr<Decoder> decoder);
  static std::expected<AudioStream, Error>
  OpenSource(const std::filesystem::path *path, std::span<const std::byte> bytes, AudioDecodeLimits limits);
  std::unique_ptr<Decoder> decoder;
};
/// @}
} // namespace dune

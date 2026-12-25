#pragma once

#include <Dune/Audio/Import.hpp>

namespace dune {
/// @addtogroup Audio
/// @{

/// Little-endian WAVE representation. Integer encoders saturate at the ends of the signed range.
enum class WaveEncoding {
  Pcm16,  ///< Signed 16-bit PCM.
  Pcm24,  ///< Packed signed 24-bit PCM.
  Float32 ///< IEEE 32-bit samples. Finite values outside ±1 retain their headroom.
};

/// Parameters of a streaming WAVE file, independent of any capture device.
struct AudioWriterConfig {
  unsigned sampleRate{ 48000 };                 ///< Frames per second in [8000,384000].
  unsigned channels{ 2 };                       ///< Interleaved channels in StandardChannelLayout order, 1–8.
  WaveEncoding encoding{ WaveEncoding::Pcm16 }; ///< Sample encoding on disk.
};

/// Single-thread streaming WAVE writer. All calls perform synchronous file I/O outside audio callbacks.
/// Call Finalize to complete the file. Destruction or reassignment closes an unfinished file without
/// fixing the header. After a move only assignment or destruction is valid.
class DUNE_AUDIO_API AudioWriter {
public:
  /// Create or truncate a seekable file after validating the path and configuration.
  /// Partial output can remain after an I/O failure. The writer cannot resume after such a failure.
  [[nodiscard]] static std::expected<AudioWriter, Error> Open(const std::filesystem::path &path,
                                                              AudioWriterConfig config = {});
  AudioWriter(AudioWriter &&) noexcept;
  AudioWriter &operator=(AudioWriter &&) noexcept;
  ~AudioWriter();

  /// Append complete stereo frames to a two-channel file. Rejects nonfinite samples.
  [[nodiscard]] std::expected<void, Error> Write(std::span<const StereoFrame> frames);
  /// Append complete frames. Invalid alignment or nonfinite data returns InvalidArgument.
  /// Exceeding the 32-bit RIFF size returns LimitExceeded. These rejections write nothing.
  [[nodiscard]] std::expected<void, Error> WriteInterleaved(std::span<const float> samples);
  /// Number of frames accepted by successful writes.
  [[nodiscard]] std::uint64_t FrameCount() const noexcept;
  /// Pad the last chunk, update sizes and close. Reports write, seek and close failures.
  /// Empty, failed and already finalized writers return InvalidState. An empty writer stays open.
  [[nodiscard]] std::expected<void, Error> Finalize();

private:
  struct State;
  explicit AudioWriter(std::unique_ptr<State> state);
  std::unique_ptr<State> state;
};

/// Save an entire stereo clip as WAVE. Replaces an existing file. Same I/O guarantees as AudioWriter.
[[nodiscard]] DUNE_AUDIO_API std::expected<void, Error> SaveWav(const AudioBuffer &buffer,
                                                                const std::filesystem::path &path,
                                                                WaveEncoding encoding = WaveEncoding::Pcm16);

/// Whether this build has a writer for the container, independently of installed decoders.
/// A particular sample rate, frame count or path can still be rejected.
[[nodiscard]] DUNE_AUDIO_API bool SupportsAudioEncoding(AudioFormat format) noexcept;

/// Save a stereo clip using the selected container. WAVE and FLAC use signed 16-bit samples.
/// FLAC rates above 65535 Hz must be multiples of 10 Hz. Optional Ogg Opus requires 48000 Hz.
/// Optional Ogg Vorbis uses the source rate when accepted by the encoder. All clamp to ±1.
/// Returns Unsupported before opening the path for unavailable encoders. May replace an existing file.
[[nodiscard]] DUNE_AUDIO_API std::expected<void, Error>
SaveAudio(const AudioBuffer &buffer, const std::filesystem::path &path, AudioFormat format);
/// @}
} // namespace dune

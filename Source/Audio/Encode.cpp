#include "WaveWriter.hpp"

#include <fstream>

namespace dune {
namespace audio_detail {
#if defined(DUNE_AUDIO_VORBISENC) || defined(DUNE_AUDIO_OPUSENC)
WriteStatus SaveOgg(const AudioBuffer &buffer, const std::filesystem::path &path, AudioFormat format);
#endif
namespace {
constexpr unsigned blockSize = 4096;

template <class T, unsigned polynomial> T Checksum(std::span<const unsigned char> bytes) {
  constexpr unsigned bits = sizeof(T) * 8;
  T value{};
  for (auto byte : bytes) {
    value ^= static_cast<unsigned>(byte) << (bits - 8);
    for (unsigned i = 0; i < 8; ++i) {
      value = static_cast<T>((value << 1) ^ ((value >> (bits - 1)) ? polynomial : 0));
    }
  }
  return value;
}

// RFC 9639 fixed-block frames. The frame number is a variable-length coded integer.
void FrameNumber(unsigned char *&out, unsigned number) {
  if (number < 128) {
    *out++ = static_cast<unsigned char>(number);
    return;
  }
  const unsigned length = number < 0x800 ? 2 : number < 0x10000 ? 3 : number < 0x200000 ? 4 : 5;
  *out++ = static_cast<unsigned char>((0xffu << (8 - length)) | (number >> (6 * (length - 1))));
  for (unsigned n = length - 1; n > 0; --n) {
    *out++ = static_cast<unsigned char>(0x80 | ((number >> (6 * (n - 1))) & 63));
  }
}

// Bounded, lossless 16-bit FLAC. Constant channels use one sample, other channels use verbatim
// subframes. No external encoder or whole-track scratch buffer is needed.
WriteStatus SaveFlac(const AudioBuffer &buffer, const std::filesystem::path &path) {
  auto frames = buffer.Frames();
  if (frames.size() >= (1ull << 36)) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "FLAC frame count exceeds 36 bits" });
  }
  const auto rate = buffer.SampleRate();
  if (rate > 65535 && rate % 10 != 0) {
    return std::unexpected(
        Error{ ErrorCode::Unsupported, "FLAC rates above 65535 Hz must be multiples of 10 Hz" });
  }
  std::ofstream file(path, std::ios::binary);
  if (!file) {
    return std::unexpected(Error{ ErrorCode::Io, "Cannot open FLAC output" });
  }
  // STREAMINFO, two channels, 16 bits, unknown frame byte sizes and no optional digest.
  std::array<unsigned char, 42> metadata{ 'f', 'L', 'a', 'C', 0x80, 0, 0, 34 };
  metadata[8] = metadata[10] = static_cast<unsigned char>(blockSize >> 8);
  metadata[9] = metadata[11] = static_cast<unsigned char>(blockSize);
  const auto properties =
      (std::uint64_t{ buffer.SampleRate() } << 44) | (1ull << 41) | (15ull << 36) | frames.size();
  for (unsigned i = 0; i < 8; ++i) {
    metadata[18 + i] = static_cast<unsigned char>(properties >> (56 - i * 8));
  }
  file.write(reinterpret_cast<const char *>(metadata.data()), metadata.size());
  unsigned number{};
  while (!frames.empty() && file) {
    const auto block = frames.first(std::min<std::size_t>(blockSize, frames.size()));
    std::array<unsigned char, blockSize * 4 + 32> bytes;
    auto *out = bytes.data();
    const auto word = [&](unsigned value) {
      *out++ = static_cast<unsigned char>(value >> 8);
      *out++ = static_cast<unsigned char>(value);
    };
    word(0xfff8);
    const bool full = block.size() == blockSize;
    // The macOS decoder needs a rate in the frame even with a valid STREAMINFO rate.
    const unsigned rateCode = rate == 44100 ? 9 : rate == 48000 ? 10 : rate <= 65535 ? 13 : 14;
    word((full ? 0xc018 : 0x7018) | (rateCode << 8));
    FrameNumber(out, number++);
    if (!full) {
      word(static_cast<unsigned>(block.size() - 1));
    }
    if (rateCode >= 13) {
      word(rateCode == 13 ? rate : rate / 10);
    }
    const auto headerCheck = Checksum<std::uint8_t, 0x07>({ bytes.data(), out });
    *out++ = headerCheck;
    for (auto channel : { &StereoFrame::left, &StereoFrame::right }) {
      const auto constant = std::ranges::all_of(
          block, [&](const auto &frame) { return frame.*channel == block.front().*channel; });
      *out++ = constant ? 0 : 2;
      for (const auto &frame : constant ? block.first(1) : block) {
        word(Encode(frame.*channel, WaveEncoding::Pcm16));
      }
    }
    word(Checksum<std::uint16_t, 0x8005>({ bytes.data(), out }));
    file.write(reinterpret_cast<const char *>(bytes.data()), out - bytes.data());
    frames = frames.subspan(block.size());
  }
  file.close();
  if (!file) {
    return std::unexpected(Error{ ErrorCode::Io, "Could not finish FLAC output" });
  }
  return {};
}
} // namespace
} // namespace audio_detail

bool SupportsAudioEncoding(AudioFormat format) noexcept {
  switch (format) {
  case AudioFormat::Wave:
  case AudioFormat::Flac:
#ifdef DUNE_AUDIO_VORBISENC
  case AudioFormat::Vorbis:
#endif
#ifdef DUNE_AUDIO_OPUSENC
  case AudioFormat::Opus:
#endif
    return true;
  default:
    return false;
  }
}

std::expected<void, Error> SaveAudio(const AudioBuffer &buffer, const std::filesystem::path &path,
                                     AudioFormat format) {
  if (!audio_detail::ValidPath(path) || buffer.Frames().empty()) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid audio path or empty clip" });
  }
  if (!SupportsAudioEncoding(format)) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No encoder for selected audio format" });
  }
  if (format == AudioFormat::Wave) {
    return SaveWav(buffer, path);
  }
#if defined(DUNE_AUDIO_VORBISENC) || defined(DUNE_AUDIO_OPUSENC)
  if (format == AudioFormat::Opus || format == AudioFormat::Vorbis) {
    return audio_detail::SaveOgg(buffer, path, format);
  }
#endif
  return audio_detail::SaveFlac(buffer, path);
}
} // namespace dune

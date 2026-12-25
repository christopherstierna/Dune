#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <string_view>

#include <Dune/Audio/Writer.hpp>

namespace dune::audio_detail {
using WriteStatus = std::expected<void, Error>;

inline bool Valid(const AudioWriterConfig &config) {
  return config.sampleRate >= 8000 && config.sampleRate <= 384000 && config.channels >= 1 &&
         config.channels <= 8 && config.encoding >= WaveEncoding::Pcm16 &&
         config.encoding <= WaveEncoding::Float32;
}

inline bool ValidPath(const std::filesystem::path &path) {
  using Path = std::filesystem::path;
  return !path.empty() && path.native().find(Path::value_type{}) == Path::string_type::npos;
}

inline std::uint32_t SampleBytes(WaveEncoding encoding) {
  return encoding == WaveEncoding::Pcm16 ? 2 : encoding == WaveEncoding::Pcm24 ? 3 : 4;
}

inline std::uint32_t HeaderSize(AudioWriterConfig config) {
  return 44u + (config.channels > 2 ? 24u : 0u) + (config.encoding == WaveEncoding::Float32 ? 12u : 0u);
}

inline std::uint64_t FrameLimit(AudioWriterConfig config) {
  // RIFF size excludes its leading eight bytes and includes the final even-byte pad.
  const auto available = std::numeric_limits<std::uint32_t>::max() - (HeaderSize(config) - 8);
  return (available & ~1u) / (config.channels * SampleBytes(config.encoding));
}

inline void Put(unsigned char *out, std::uint32_t value, unsigned bytes) {
  for (unsigned i = 0; i < bytes; ++i) {
    *out++ = static_cast<unsigned char>(value);
    value >>= 8;
  }
}

inline std::uint32_t Encode(float sample, WaveEncoding encoding) {
  if (encoding == WaveEncoding::Float32) {
    return std::bit_cast<std::uint32_t>(sample);
  }
  const long scale = encoding == WaveEncoding::Pcm16 ? 32768 : 8388608;
  const auto value = std::lround(std::clamp(sample, -1.f, 1.f) * static_cast<float>(scale));
  return static_cast<std::uint32_t>(std::min(scale - 1, value));
}

// Parameterizing the sink lets tests exercise short writes and finalization errors deterministically.
template <class Sink> class WaveWriter {
public:
  WaveWriter(Sink sink, AudioWriterConfig config) : sink(std::move(sink)), config(config) {}

  WriteStatus Header() {
    std::array<unsigned char, 80> header{};
    auto *out = header.data();
    const auto tag = [&](std::string_view text) { out = std::copy(text.begin(), text.end(), out); };
    const auto put = [&](std::uint32_t value, unsigned size = 4) {
      Put(out, value, size);
      out += size;
    };
    const auto align = config.channels * SampleBytes(config.encoding);
    const auto bytes = static_cast<std::uint32_t>(frames * align);
    const bool extended = config.channels > 2;
    const unsigned format = config.encoding == WaveEncoding::Float32 ? 3 : 1;
    tag("RIFF");
    put(HeaderSize(config) - 8 + bytes + (bytes & 1));
    tag("WAVEfmt ");
    put(extended ? 40 : 16);
    put(extended ? 0xfffe : format, 2);
    put(config.channels, 2);
    put(config.sampleRate);
    put(config.sampleRate * align);
    put(align, 2);
    const auto bits = SampleBytes(config.encoding) * 8;
    put(bits, 2);
    if (extended) {
      // Increasing WAVE speaker bits reproduce StandardChannelLayout for each channel count.
      constexpr unsigned masks[]{ 0, 4, 3, 7, 0x33, 0x37, 0x3f, 0x70f, 0x63f };
      put(22, 2);
      put(bits, 2);
      put(masks[config.channels]);
      put(format);
      put(0x00100000);
      put(0xaa000080);
      put(0x719b3800);
    }
    if (format == 3) {
      tag("fact");
      put(4);
      put(static_cast<std::uint32_t>(frames));
    }
    tag("data");
    put(bytes);
    return Send({ header.data(), HeaderSize(config) });
  }

  template <class Sample> WriteStatus Append(std::size_t count, Sample sample) {
    if (closed) {
      return Closed();
    }
    if (count > FrameLimit(config) - frames) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "WAVE output exceeds RIFF size limit" });
    }
    const auto samples = count * config.channels;
    for (std::size_t i = 0; i < samples; ++i) {
      if (!std::isfinite(sample(i))) {
        return std::unexpected(Error{ ErrorCode::InvalidArgument, "Nonfinite audio sample" });
      }
    }
    std::array<unsigned char, 12288> block;
    const auto width = SampleBytes(config.encoding);
    for (std::size_t i = 0; i < samples;) {
      const auto n = std::min(samples - i, block.size() / width);
      for (std::size_t j = 0; j < n; ++j) {
        Put(block.data() + j * width, Encode(sample(i + j), config.encoding), width);
      }
      if (auto result = Send({ block.data(), n * width }); !result) {
        return result;
      }
      i += n;
    }
    frames += count;
    return {};
  }

  WriteStatus Finalize() {
    if (closed) {
      return Closed();
    }
    if (!frames) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Cannot finalize empty audio" });
    }
    if ((frames * config.channels * SampleBytes(config.encoding)) & 1) {
      constexpr unsigned char pad{};
      if (auto result = Send({ &pad, 1 }); !result) {
        return result;
      }
    }
    if (!sink.Rewind()) {
      return Fail("Cannot seek to WAVE header");
    }
    if (auto result = Header(); !result) {
      return result;
    }
    closed = true;
    if (!sink.Close()) {
      return std::unexpected(Error{ ErrorCode::Io, "Cannot close WAVE file" });
    }
    return {};
  }

  unsigned Channels() const noexcept {
    return config.channels;
  }
  std::uint64_t Count() const noexcept {
    return frames;
  }

private:
  static WriteStatus Closed() {
    return std::unexpected(Error{ ErrorCode::InvalidState, "WAVE writer is closed" });
  }
  WriteStatus Fail(const char *message) {
    closed = true;
    (void)sink.Close();
    return std::unexpected(Error{ ErrorCode::Io, message });
  }
  WriteStatus Send(std::span<const unsigned char> data) {
    if (sink.Write(data) != data.size()) {
      return Fail("Incomplete WAVE write");
    }
    return {};
  }
  Sink sink;
  AudioWriterConfig config;
  std::uint64_t frames{};
  bool closed{};
};
} // namespace dune::audio_detail

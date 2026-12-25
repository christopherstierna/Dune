#include "Ogg.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string_view>
#include <vector>

#ifdef DUNE_AUDIO_VORBIS
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>
#endif
#ifdef DUNE_AUDIO_OPUS
#include <opus/opusfile.h>
#endif

namespace dune::audio_detail {
namespace {
using Bytes = std::span<const std::byte>;
constexpr std::size_t MaxPacket = 16 * 1024 * 1024;

std::unexpected<Error> Invalid(const char *message) {
  return std::unexpected(Error{ ErrorCode::InvalidData, message });
}

bool StartsWith(Bytes bytes, std::string_view text) {
  return bytes.size() >= text.size() && std::memcmp(bytes.data(), text.data(), text.size()) == 0;
}

std::uint32_t Little32(Bytes bytes) {
  std::uint32_t result{};
  for (unsigned i = 0; i < 4; ++i) {
    result |= std::to_integer<std::uint32_t>(bytes[i]) << (8 * i);
  }
  return result;
}

std::expected<OggInfo, Error> Identify(Bytes bytes) {
  OggInfo info;
  if (StartsWith(bytes, "OpusHead")) {
    if (bytes.size() < 19 || std::to_integer<unsigned>(bytes[8]) >= 16) {
      return Invalid("Invalid Opus identification header");
    }
    info = { AudioFormat::Opus, 48000, std::to_integer<unsigned>(bytes[9]) };
    const auto family = std::to_integer<unsigned>(bytes[18]);
    if ((family == 0 && info.channels > 2) || (family != 0 && bytes.size() < 21 + info.channels)) {
      return Invalid("Invalid Opus channel mapping");
    }
    if (family > 1) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Unsupported Opus mapping family" });
    }
  } else if (StartsWith(bytes, "\x01vorbis")) {
    if (bytes.size() != 30 || Little32(bytes.subspan(7)) != 0 || bytes[29] != std::byte{ 1 }) {
      return Invalid("Invalid Vorbis identification header");
    }
    info = { AudioFormat::Vorbis, Little32(bytes.subspan(12)), std::to_integer<unsigned>(bytes[11]) };
  } else {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Expected Ogg Vorbis or Ogg Opus" });
  }
  if (!info.channels || info.channels > 8 || info.rate < 8000 || info.rate > 384000) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Expected 1–8 Ogg channels at 8–384 kHz" });
  }
  return info;
}

bool ValidTags(Bytes tags, AudioFormat format) {
  const bool opus = format == AudioFormat::Opus;
  const std::string_view prefix = opus ? "OpusTags" : "\x03vorbis";
  if (!StartsWith(tags, prefix)) {
    return false;
  }
  tags = tags.subspan(prefix.size());
  const auto skipString = [&]() {
    if (tags.size() < 4) {
      return false;
    }
    const auto length = Little32(tags);
    if (length > tags.size() - 4) {
      return false;
    }
    tags = tags.subspan(4 + length);
    return true;
  };
  if (!skipString() || tags.size() < 4) {
    return false;
  }
  const auto count = Little32(tags);
  tags = tags.subspan(4);
  if (count > 4096 || count > tags.size() / 4) {
    return false;
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!skipString()) {
      return false;
    }
  }
  // OpusTags permits trailing padding. Vorbis requires a framing bit.
  return opus || (!tags.empty() && (tags.front() & std::byte{ 1 }) != std::byte{});
}
} // namespace

std::expected<OggInfo, Error> InspectOgg(EncodedSource &input, std::size_t metadataLimit) {
  // Read page headers and lacing, skipping compressed samples. Enforce one
  // logical stream so a later link cannot change channel count or add tags.
  std::size_t offset{}, packetBytes{}, packets{};
  std::size_t headers = 2;
  std::uint32_t serial{}, sequence{};
  bool eos{};
  OggInfo info{};
  std::vector<std::byte> packet;
  while (offset < input.length) {
    std::array<std::byte, 27> page;
    if (eos || !input.ReadAt(offset, page) || !StartsWith(page, "OggS") || page[4] != std::byte{}) {
      return Invalid("Invalid or chained Ogg page");
    }
    if (sequence == 1024 * 1024) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many Ogg pages" });
    }
    const auto flags = std::to_integer<unsigned>(page[5]);
    const auto id = Little32(Bytes{ page }.subspan(14));
    if (sequence == 0) {
      serial = id;
    }
    if (flags > 7 || ((flags & 1u) != 0) != (packetBytes != 0) || ((flags & 2u) != 0) != (sequence == 0) ||
        serial != id || Little32(Bytes{ page }.subspan(18)) != sequence) {
      return Invalid("Discontinuous or multiplexed Ogg stream");
    }
    ++sequence;
    eos = (flags & 4u) != 0;
    offset += page.size();
    std::array<std::byte, 255> lengths;
    const auto count = std::to_integer<unsigned>(page[26]);
    if (!input.ReadAt(offset, std::span{ lengths }.first(count))) {
      return Invalid("Truncated Ogg segment table");
    }
    offset += count;
    for (unsigned i = 0; i < count;) {
      std::size_t size{};
      unsigned last{};
      do {
        last = std::to_integer<unsigned>(lengths[i++]);
        size += last;
      } while (last == 255 && i < count);
      if (size > input.length - offset) {
        return Invalid("Ogg segment extends beyond input");
      }
      if (size > MaxPacket - packetBytes) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "Oversized Ogg packet" });
      }
      if (packets < headers) {
        if (size > metadataLimit) {
          return std::unexpected(Error{ ErrorCode::LimitExceeded, "Ogg metadata exceeds byte limit" });
        }
        metadataLimit -= size;
        packet.resize(packetBytes + size);
        if (!input.ReadAt(offset, std::span{ packet }.subspan(packetBytes))) {
          return Invalid("Cannot read Ogg headers");
        }
      }
      offset += size;
      packetBytes += size;
      if (last == 255) {
        continue;
      }
      if (packets == 0) {
        auto result = Identify(packet);
        if (!result) {
          return std::unexpected(result.error());
        }
        info = *result;
        headers = info.format == AudioFormat::Vorbis ? 3 : 2;
      } else if (packets == 1 && !ValidTags(packet, info.format)) {
        return Invalid("Invalid Ogg comment lengths or count");
      } else if (packets == 2 && headers == 3 && !StartsWith(packet, "\x05vorbis")) {
        return Invalid("Missing Vorbis setup header");
      }
      ++packets;
      packetBytes = 0;
    }
  }
  if (!eos || packetBytes || packets <= headers) {
    return Invalid("Incomplete Ogg stream");
  }
  return info;
}

namespace {
#if defined(DUNE_AUDIO_VORBIS) || defined(DUNE_AUDIO_OPUS)
struct Cursor {
  EncodedSource &input;
  std::size_t offset{};
  bool failed{};

  bool Copy(void *destination, std::size_t count) noexcept {
    if (!input.ReadAt(offset, { static_cast<std::byte *>(destination), count })) {
      failed = true;
      return false;
    }
    offset += count;
    return true;
  }

  static int Seek(void *context, std::int64_t delta, int origin) noexcept {
    auto &cursor = *static_cast<Cursor *>(context);
    if (origin != SEEK_CUR && origin != SEEK_END && origin != SEEK_SET) {
      return -1;
    }
    const auto base = origin == SEEK_CUR ? cursor.offset : (origin == SEEK_END ? cursor.input.length : 0);
    if (delta < -static_cast<std::int64_t>(base) ||
        delta > static_cast<std::int64_t>(cursor.input.length - base)) {
      return -1;
    }
    cursor.offset = static_cast<std::size_t>(static_cast<std::int64_t>(base) + delta);
    return 0;
  }
};
#endif

#ifdef DUNE_AUDIO_VORBIS
struct VorbisReader final : OggDecoder {
  Cursor cursor;
  OggVorbis_File file{};
  bool opened{};
  unsigned channels{};

  explicit VorbisReader(EncodedSource &input) : cursor{ input } {}
  ~VorbisReader() override {
    if (opened) {
      ov_clear(&file);
    }
  }

  static std::size_t ReadBytes(void *data, std::size_t size, std::size_t count, void *context) noexcept {
    auto &source = *static_cast<Cursor *>(context);
    if (!size) {
      return 0;
    }
    count = std::min(count, (source.input.length - source.offset) / size);
    return source.Copy(data, count * size) ? count : 0;
  }

  std::expected<void, Error> Open(OggInfo info) {
    if (cursor.input.length > static_cast<std::size_t>(std::numeric_limits<long>::max())) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Input exceeds vorbisfile seek range" });
    }
    const ov_callbacks callbacks{
      ReadBytes,
      [](void *context, ogg_int64_t delta, int origin) { return Cursor::Seek(context, delta, origin); },
      nullptr, [](void *context) { return static_cast<long>(static_cast<Cursor *>(context)->offset); }
    };
    if (ov_open_callbacks(&cursor, &file, nullptr, 0, callbacks) != 0) {
      return Invalid("Cannot open Ogg Vorbis stream");
    }
    opened = true;
    const auto *format = ov_info(&file, 0);
    const auto frames = ov_pcm_total(&file, -1);
    if (cursor.failed || ov_streams(&file) != 1 || !format ||
        format->channels != static_cast<int>(info.channels) || format->rate != static_cast<long>(info.rate) ||
        frames < 0) {
      return Invalid("Inconsistent Ogg Vorbis header");
    }
    channels = info.channels;
    total = static_cast<std::uint64_t>(frames);
    return {};
  }

  std::expected<std::size_t, Error> Read(float *target, std::size_t frames) override {
    float **planes{};
    int link{};
    const auto count = ov_read_float(&file, &planes, static_cast<int>(frames), &link);
    if (cursor.failed || count < 0 || static_cast<std::size_t>(count) > frames || link != 0 ||
        (count && !planes)) {
      return Invalid("Cannot decode Ogg Vorbis samples");
    }
    for (long i = 0; i < count; ++i) {
      for (unsigned c = 0; c < channels; ++c) {
        *target++ = planes[c][i];
      }
    }
    return static_cast<std::size_t>(count);
  }
  bool Seek(std::uint64_t frame) override {
    return ov_pcm_seek(&file, static_cast<ogg_int64_t>(frame)) == 0 && !cursor.failed;
  }
};
#endif

#ifdef DUNE_AUDIO_OPUS
struct OpusReader final : OggDecoder {
  Cursor cursor;
  std::unique_ptr<OggOpusFile, decltype(&op_free)> file{ nullptr, op_free };
  unsigned channels{};

  explicit OpusReader(EncodedSource &input) : cursor{ input } {}
  static int ReadBytes(void *context, unsigned char *data, int count) noexcept {
    auto &source = *static_cast<Cursor *>(context);
    if (count < 0) {
      return -1;
    }
    const auto size = std::min(static_cast<std::size_t>(count), source.input.length - source.offset);
    return source.Copy(data, size) ? static_cast<int>(size) : -1;
  }
  std::expected<void, Error> Open(OggInfo info) {
    const OpusFileCallbacks callbacks{
      ReadBytes,
      [](void *context, opus_int64 delta, int origin) { return Cursor::Seek(context, delta, origin); },
      [](void *context) { return static_cast<opus_int64>(static_cast<Cursor *>(context)->offset); }, nullptr
    };
    file.reset(op_open_callbacks(&cursor, &callbacks, nullptr, 0, nullptr));
    if (!file || cursor.failed || op_link_count(file.get()) != 1 ||
        op_channel_count(file.get(), 0) != static_cast<int>(info.channels)) {
      return Invalid("Cannot open Ogg Opus stream");
    }
    const auto frames = op_pcm_total(file.get(), -1);
    if (frames < 0) {
      return Invalid("Invalid Ogg Opus frame count");
    }
    channels = info.channels;
    total = static_cast<std::uint64_t>(frames);
    return {};
  }
  std::expected<std::size_t, Error> Read(float *target, std::size_t frames) override {
    int link{};
    const auto count = op_read_float(file.get(), target, static_cast<int>(frames * channels), &link);
    if (cursor.failed || count < 0 || link != 0) {
      return Invalid("Cannot decode Ogg Opus samples");
    }
    return static_cast<std::size_t>(count);
  }
  bool Seek(std::uint64_t frame) override {
    // opusfile 0.12 can retain the previous packet's unread samples after
    // a short forward seek. Reset the packet buffer before sample preroll.
    return op_raw_seek(file.get(), 0) == 0 && op_pcm_seek(file.get(), static_cast<ogg_int64_t>(frame)) == 0 &&
           !cursor.failed;
  }
};
#endif
} // namespace

std::expected<std::unique_ptr<OggDecoder>, Error> OpenOgg([[maybe_unused]] EncodedSource &input,
                                                          [[maybe_unused]] OggInfo info) {
#ifdef DUNE_AUDIO_VORBIS
  if (info.format == AudioFormat::Vorbis) {
    auto reader = std::make_unique<VorbisReader>(input);
    if (auto result = reader->Open(info); !result) {
      return std::unexpected(result.error());
    }
    return reader;
  }
#endif
#ifdef DUNE_AUDIO_OPUS
  if (info.format == AudioFormat::Opus) {
    auto reader = std::make_unique<OpusReader>(input);
    if (auto result = reader->Open(info); !result) {
      return std::unexpected(result.error());
    }
    return reader;
  }
#endif
  return nullptr;
}
} // namespace dune::audio_detail

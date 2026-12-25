#include "Ogg.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
#include <AudioToolbox/AudioToolbox.h>
#elif defined(DUNE_AUDIO_MINIAUDIO)
#include <miniaudio.h>
#endif

#include <Dune/Audio/Import.hpp>

namespace dune {
namespace {
std::unexpected<Error> SizeError() {
  return std::unexpected(Error{ ErrorCode::LimitExceeded, "Encoded audio exceeds byte limit" });
}

std::unexpected<Error> FrameError() {
  return std::unexpected(Error{ ErrorCode::LimitExceeded, "Decoded audio exceeds frame limit" });
}

std::expected<AudioBuffer, Error> ReadAll(std::expected<AudioStream, Error> stream) {
  if (!stream) {
    return std::unexpected(stream.error());
  }

  std::vector<StereoFrame> frames;
  std::array<StereoFrame, 2048> block;
  for (;;) {
    const auto count = stream->Read(block);
    if (!count) {
      return std::unexpected(count.error());
    }
    if (!*count) {
      break;
    }
    if (*count > frames.max_size() - frames.size()) {
      return FrameError();
    }
    frames.insert(frames.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(*count));
  }
  if (frames.empty()) {
    return std::unexpected(Error{ ErrorCode::InvalidData, "Empty audio stream" });
  }
  return AudioBuffer{ stream->SampleRate(), std::move(frames) };
}

unsigned ReadLittleEndian16(const std::byte *bytes) {
  return std::to_integer<unsigned>(bytes[0]) | (std::to_integer<unsigned>(bytes[1]) << 8);
}

std::uint32_t ReadLittleEndian32(const std::byte *bytes) {
  std::uint32_t value{};
  for (int i = 0; i < 4; ++i) {
    value |= std::to_integer<std::uint32_t>(bytes[i]) << (8 * i);
  }
  return value;
}
} // namespace

bool audio_detail::EncodedSource::ReadAt(std::size_t offset, std::span<std::byte> data) noexcept {
  if (offset > length || data.size() > length - offset) {
    return false;
  }
  if (data.empty()) {
    return true;
  }
  if (!memory.empty()) {
    std::memcpy(data.data(), memory.data() + offset, data.size());
    return true;
  }

  try {
    file.clear();
    file.seekg(static_cast<std::streamoff>(offset));
    file.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(file);
  } catch (...) {
    return false;
  }
}

struct AudioStream::Decoder : audio_detail::EncodedSource {
  AudioFormat encoding{ AudioFormat::Wave };
  std::unique_ptr<audio_detail::OggDecoder> ogg;
  std::uint64_t frame{};
  std::uint64_t limit{};
  std::uint64_t declaredFrames{};
  bool exact{};
  unsigned rate{};
  unsigned channels{};
  unsigned waveChannels{};
  std::uint32_t speakerMask{};
  std::array<AudioChannel, 8> layout{};

  std::expected<void, Error> SetLayout() {
    using enum AudioChannel;
    if (waveChannels && channels != waveChannels) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Inconsistent WAVE channel count" });
    }
    const auto standard = StandardChannelLayout(channels);
    if (standard.empty()) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Unknown speaker layout" });
    }
    std::ranges::copy(standard, layout.begin());
    if (speakerMask) {
      // WAVEFORMATEXTENSIBLE orders channels by increasing speaker bit.
      constexpr std::array labels{ FrontLeft, FrontRight, Center,     LowFrequency, BackLeft, BackRight,
                                   Center,    Center,     BackCenter, SideLeft,     SideRight };
      unsigned index{};
      for (unsigned bit = 0; bit < labels.size(); ++bit) {
        if (speakerMask & (1u << bit)) {
          layout[index++] = labels[bit];
        }
      }
    } else if (ogg) {
      // Vorbis and Opus mapping family 1 put the center channel between
      // front left and right, and the LFE at the end.
      switch (channels) {
      case 3:
        layout = { FrontLeft, Center, FrontRight };
        break;
      case 5:
        layout = { FrontLeft, Center, FrontRight, BackLeft, BackRight };
        break;
      case 6:
        layout = { FrontLeft, Center, FrontRight, BackLeft, BackRight, LowFrequency };
        break;
      case 7:
        layout = { FrontLeft, Center, FrontRight, SideLeft, SideRight, BackCenter, LowFrequency };
        break;
      case 8:
        layout = { FrontLeft, Center, FrontRight, SideLeft, SideRight, BackLeft, BackRight, LowFrequency };
        break;
      default:
        break;
      }
    }
    return {};
  }

  // AudioToolbox may reserve storage using an unchecked FLAC comment count
  // before reporting format metadata. Only walk length prefixes here. Tags and
  // samples remain the native decoder's responsibility.
  bool ValidComments(std::size_t offset, std::size_t end) {
    const auto readLength = [&](std::uint32_t &value) {
      std::array<std::byte, 4> bytes;
      if (end - offset < bytes.size() || !ReadAt(offset, bytes)) {
        return false;
      }
      value = ReadLittleEndian32(bytes.data());
      offset += bytes.size();
      return true;
    };

    std::uint32_t size{};
    if (!readLength(size) || size > end - offset) {
      return false;
    }
    offset += size; // Vendor string.

    std::uint32_t count{};
    if (!readLength(count) || count > 4096 || count > (end - offset) / 4) {
      return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      if (!readLength(size) || size > end - offset) {
        return false;
      }
      offset += size;
    }
    return offset == end;
  }

  std::expected<void, Error> ValidateFlac(std::size_t metadataLimit) {
    std::size_t offset = 4;
    for (unsigned block = 0; block < 4096; ++block) {
      std::array<std::byte, 4> bytes;
      if (!ReadAt(offset, bytes)) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Truncated FLAC metadata" });
      }
      offset += bytes.size();
      const auto type = std::to_integer<unsigned>(bytes[0]) & 0x7f;
      const auto size = (std::to_integer<unsigned>(bytes[1]) << 16) |
                        (std::to_integer<unsigned>(bytes[2]) << 8) | std::to_integer<unsigned>(bytes[3]);
      if (size > length - offset || (block == 0 && (type != 0 || size != 34))) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid FLAC metadata bounds" });
      }
      if (offset + size - 4 > metadataLimit) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "FLAC metadata exceeds byte limit" });
      }
      if (type == 4 && !ValidComments(offset, offset + size)) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid or excessive FLAC comments" });
      }
      offset += size;
      if ((bytes[0] & std::byte{ 0x80 }) != std::byte{}) {
        if (offset == length) {
          return std::unexpected(Error{ ErrorCode::InvalidData, "Missing FLAC frames" });
        }
        return {};
      }
    }
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many FLAC metadata blocks" });
  }

  // A zero decoder estimate means unknown. Keep any count established by the container.
  std::expected<void, Error> SetFrameCount(std::uint64_t count) {
    if (!count) {
      return {};
    }
    if (declaredFrames && declaredFrames != count) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Decoder disagrees with WAVE frame count" });
    }
    if (count > limit) {
      return FrameError();
    }
    declaredFrames = count;
    return {};
  }

  // Some decoders silently clamp a truncated data chunk to the available bytes.
  // Walk top-level RIFF chunks without loading the audio or ancillary payloads.
  std::expected<void, Error> ValidateWave(std::size_t riffSize, std::size_t metadataRemaining) {
    if (riffSize < 4 || riffSize > length - 8) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Truncated WAVE container" });
    }
    // Restrict decoder callbacks to the same RIFF extent we validate.
    length = riffSize + 8;
    std::size_t offset = 12;
    std::array<std::byte, 16> format;
    std::array<std::byte, 24> extension{};
    bool hasFormat{};
    std::size_t dataBytes{};
    for (unsigned chunk = 0; offset < length; ++chunk) {
      if (chunk == 4096) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many WAVE chunks" });
      }
      std::array<std::byte, 8> header;
      if (!ReadAt(offset, header)) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Truncated WAVE chunk header" });
      }
      offset += header.size();
      const auto size = ReadLittleEndian32(header.data() + 4);
      if (size > length - offset) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "WAVE chunk exceeds RIFF bounds" });
      }

      std::size_t metadata = size;
      if (std::memcmp(header.data(), "fmt ", 4) == 0) {
        if (hasFormat || size < format.size() || !ReadAt(offset, format)) {
          return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid or duplicate WAVE format" });
        }
        if (ReadLittleEndian16(format.data()) == 0xfffe) {
          if (size < 40 || !ReadAt(offset + 16, extension) || ReadLittleEndian16(extension.data()) < 22 ||
              ReadLittleEndian16(extension.data()) > size - 18) {
            return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid WAVE format extension" });
          }
        }
        hasFormat = true;
        metadata -= format.size();
      } else if (std::memcmp(header.data(), "data", 4) == 0) {
        if (!hasFormat || dataBytes || !size) {
          return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid or duplicate WAVE data chunk" });
        }
        dataBytes = size;
        metadata = 0;
      }
      if (metadata > metadataRemaining) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "WAVE metadata exceeds byte limit" });
      }
      metadataRemaining -= metadata;

      offset += size;
      // Some writers omit the terminal pad. Between chunks it is mandatory.
      if (offset < length && size % 2) {
        ++offset;
      }
    }

    if (!dataBytes) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Missing WAVE data" });
    }
    const auto channelCount = ReadLittleEndian16(format.data() + 2);
    const auto sampleRate = ReadLittleEndian32(format.data() + 4);
    if (!channelCount || channelCount > 8 || sampleRate < 8000 || sampleRate > 384000) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Expected 1–8 channels at 8–384 kHz" });
    }

    waveChannels = channelCount;
    auto tag = ReadLittleEndian16(format.data());
    if (tag == 0xfffe) {
      speakerMask = ReadLittleEndian32(extension.data() + 4);
      if (speakerMask && std::popcount(speakerMask) != static_cast<int>(channelCount)) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "WAVE speaker count disagrees with format" });
      }
      if (speakerMask & ~0x73fu) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Unsupported WAVE speaker layout" });
      }
      constexpr unsigned char baseGuid[]{ 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 };
      tag = ReadLittleEndian32(extension.data() + 8);
      if ((tag != 1 && tag != 3) || std::memcmp(extension.data() + 12, baseGuid, sizeof(baseGuid))) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Expected extensible PCM or IEEE float" });
      }
      if (ReadLittleEndian16(extension.data() + 2) > ReadLittleEndian16(format.data() + 14)) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid WAVE sample precision" });
      }
    }
    if (tag == 1 || tag == 3) {
      const auto stride = ReadLittleEndian16(format.data() + 12);
      const auto bits = ReadLittleEndian16(format.data() + 14);
      if (!stride || !bits || stride != channelCount * ((bits + 7) / 8) || dataBytes % stride) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid WAVE PCM frame boundaries" });
      }
      exact = true;
      return SetFrameCount(dataBytes / stride);
    }
    return {};
  }

  std::expected<void, Error> ValidateContainer(std::size_t metadataLimit) {
    std::array<std::byte, 12> header;
    if (!ReadAt(0, header)) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Truncated audio container" });
    }
    if (std::memcmp(header.data(), "fLaC", 4) == 0) {
      encoding = AudioFormat::Flac;
      return ValidateFlac(metadataLimit);
    }
    if (std::memcmp(header.data(), "RIFF", 4) == 0 && std::memcmp(header.data() + 8, "WAVE", 4) == 0) {
      return ValidateWave(ReadLittleEndian32(header.data() + 4), metadataLimit);
    }

    if (std::memcmp(header.data(), "OggS", 4) == 0) {
      auto info = audio_detail::InspectOgg(*this, metadataLimit);
      if (!info) {
        return std::unexpected(info.error());
      }
      encoding = info->format;
      rate = info->rate;
      channels = info->channels;
      auto reader = audio_detail::OpenOgg(*this, *info);
      if (!reader) {
        return std::unexpected(reader.error());
      }
      ogg = std::move(*reader);
      if (ogg) {
        return SetFrameCount(ogg->total);
      }
      // AudioToolbox can accept Vorbis while silently dropping initial
      // packets. Require vorbisfile for a consistent sample timeline.
      if (channels > 2 && encoding == AudioFormat::Opus) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Multichannel Opus requires opusfile" });
      }
      if (encoding == AudioFormat::Vorbis) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Ogg Vorbis decoding requires vorbisfile" });
      }
#if defined(DUNE_AUDIO_MINIAUDIO) || !defined(__APPLE__)
      return std::unexpected(Error{ ErrorCode::Unsupported, "Ogg Opus decoding requires opusfile" });
#else
      return {};
#endif
    }

    // Only send recognized MPEG Layer III streams to a decoder. A leading
    // ID3 tag may precede other formats and cannot by itself identify MP3.
    if (std::memcmp(header.data(), "ID3", 3) == 0) {
      std::size_t size{};
      for (unsigned i = 6; i < 10; ++i) {
        if (header[i] >= std::byte{ 128 }) {
          return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid ID3 tag length" });
        }
        size = size * 128 + std::to_integer<unsigned>(header[i]);
      }

      const bool footer = header[3] == std::byte{ 4 } && (header[5] & std::byte{ 16 }) != std::byte{};
      size += footer ? 20 : 10;
      if (size > metadataLimit) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "ID3 metadata exceeds byte limit" });
      }
      if (!ReadAt(size, header)) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Truncated MP3 stream" });
      }
    }
    if (header[0] == std::byte{ 0xff } && (header[1] & std::byte{ 0xe6 }) == std::byte{ 0xe2 }) {
      encoding = AudioFormat::Mp3;
      return {};
    }
    return std::unexpected(
        Error{ ErrorCode::Unsupported, "Expected WAVE, native FLAC, MP3, Ogg Vorbis or Opus" });
  }

#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
  AudioFileID audioFile{};
  ExtAudioFileRef extended{};

  ~Decoder() {
    if (extended) {
      ExtAudioFileDispose(extended);
    }
    if (audioFile) {
      AudioFileClose(audioFile);
    }
  }

  static OSStatus ReadBytes(void *context, SInt64 offset, UInt32 requested, void *data,
                            UInt32 *count) noexcept {
    auto &source = *static_cast<Decoder *>(context);
    *count = 0;
    if (offset < 0) {
      return kAudioFilePositionError;
    }
    if (static_cast<std::uint64_t>(offset) >= source.length) {
      return noErr;
    }

    const auto bytes = std::min<std::size_t>(source.length - static_cast<std::size_t>(offset), requested);
    if (!source.ReadAt(static_cast<std::size_t>(offset), { static_cast<std::byte *>(data), bytes })) {
      return kAudioFileUnspecifiedError;
    }
    *count = static_cast<UInt32>(bytes);
    return noErr;
  }

  static SInt64 GetSize(void *context) noexcept {
    return static_cast<SInt64>(static_cast<Decoder *>(context)->length);
  }

  std::expected<void, Error> Initialize() {
    const bool nativeOgg = encoding == AudioFormat::Opus;
    if (AudioFileOpenWithCallbacks(this, ReadBytes, nullptr, GetSize, nullptr, 0, &audioFile) != noErr) {
      if (nativeOgg) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "No system Ogg decoder available" });
      }
      return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid or unrecognized audio container" });
    }

    AudioStreamBasicDescription format{};
    UInt32 size = sizeof(format);
    if (AudioFileGetProperty(audioFile, kAudioFilePropertyDataFormat, &size, &format) != noErr) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid audio format" });
    }
    if (!format.mChannelsPerFrame || format.mChannelsPerFrame > 8 ||
        !(format.mSampleRate >= 8000 && format.mSampleRate <= 384000) ||
        std::trunc(format.mSampleRate) != format.mSampleRate) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Expected 1–8 channels at integer 8–384 kHz" });
    }
    if (nativeOgg && (channels != format.mChannelsPerFrame || rate != format.mSampleRate)) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Inconsistent Ogg stream format" });
    }
    channels = format.mChannelsPerFrame;
    rate = static_cast<unsigned>(format.mSampleRate);

    UInt64 audioBytes{};
    SInt64 offset{};
    size = sizeof(audioBytes);
    if (AudioFileGetProperty(audioFile, kAudioFilePropertyAudioDataByteCount, &size, &audioBytes) != noErr ||
        AudioFileGetProperty(audioFile, kAudioFilePropertyDataOffset, &size, &offset) != noErr ||
        offset < 0 || static_cast<std::uint64_t>(offset) > length || !audioBytes ||
        audioBytes > length - static_cast<std::size_t>(offset)) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Audio data outside file bounds" });
    }

    if (ExtAudioFileWrapAudioFileID(audioFile, false, &extended) != noErr) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "AudioToolbox cannot decode this file" });
    }
    SInt64 frames{};
    size = sizeof(frames);
    if (ExtAudioFileGetProperty(extended, kExtAudioFileProperty_FileLengthFrames, &size, &frames) != noErr ||
        frames < 0) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid audio frame count" });
    }
    auto count = static_cast<std::uint64_t>(frames);
    if (format.mFormatID == kAudioFormatLinearPCM) {
      // A wrapped PCM file can report zero length before the first read.
      // Independently bound it using validated data and frame sizes.
      if (!format.mBytesPerFrame || audioBytes % format.mBytesPerFrame ||
          (count && count != audioBytes / format.mBytesPerFrame)) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid PCM frame boundaries" });
      }
      count = audioBytes / format.mBytesPerFrame;
      exact = true;
    }
    if (auto result = SetFrameCount(count); !result) {
      return result;
    }

    AudioStreamBasicDescription client{};
    client.mFormatID = kAudioFormatLinearPCM;
    client.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    client.mSampleRate = rate;
    client.mFramesPerPacket = 1;
    client.mChannelsPerFrame = channels;
    client.mBitsPerChannel = 32;
    client.mBytesPerPacket = client.mBytesPerFrame = channels * sizeof(float);
    if (ExtAudioFileSetProperty(extended, kExtAudioFileProperty_ClientDataFormat, sizeof(client), &client) !=
        noErr) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Cannot convert audio to floating-point PCM" });
    }
    return {};
  }

  std::expected<std::size_t, Error> Decode(float *output, std::size_t frames) {
    UInt32 count = static_cast<UInt32>(frames);
    AudioBufferList list{};
    list.mNumberBuffers = 1;
    list.mBuffers[0] = { channels, static_cast<UInt32>(count * channels * sizeof(float)), output };
    if (ExtAudioFileRead(extended, &count, &list) != noErr) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "AudioToolbox failed to decode samples" });
    }
    return count;
  }

#elif defined(DUNE_AUDIO_MINIAUDIO)
  ma_decoder native{};
  bool initialized{};
  std::size_t offset{};

  ~Decoder() {
    if (initialized) {
      ma_decoder_uninit(&native);
    }
  }

  static ma_result ReadBytes(ma_decoder *decoder, void *destination, size_t requested,
                             size_t *count) noexcept {
    auto &source = *static_cast<Decoder *>(decoder->pUserData);
    const auto bytes = std::min(source.length - source.offset, requested);
    if (!source.ReadAt(source.offset, { static_cast<std::byte *>(destination), bytes })) {
      return MA_IO_ERROR;
    }
    if (count) {
      *count = bytes;
    }
    source.offset += bytes;
    return bytes || !requested ? MA_SUCCESS : MA_AT_END;
  }

  static ma_result SeekBytes(ma_decoder *decoder, ma_int64 displacement, ma_seek_origin origin) noexcept {
    auto &source = *static_cast<Decoder *>(decoder->pUserData);
    const auto base = origin == ma_seek_origin_current ? source.offset : 0;
    if (displacement < -static_cast<ma_int64>(base) ||
        displacement > static_cast<ma_int64>(source.length - base)) {
      return MA_BAD_SEEK;
    }
    source.offset = static_cast<std::size_t>(static_cast<ma_int64>(base) + displacement);
    return MA_SUCCESS;
  }

  std::expected<void, Error> Initialize() {
    const auto config = ma_decoder_config_init(ma_format_f32, 0, 0);
    if (ma_decoder_init(ReadBytes, SeekBytes, this, &config, &native) != MA_SUCCESS) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Unknown or invalid audio container" });
    }
    initialized = true;
    channels = native.outputChannels;
    rate = native.outputSampleRate;
    if (!channels || channels > 8 || rate < 8000 || rate > 384000) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Expected 1–8 channels at 8–384 kHz" });
    }
    ma_uint64 frames{};
    if (ma_decoder_get_length_in_pcm_frames(&native, &frames) == MA_SUCCESS) {
      return SetFrameCount(frames);
    }
    return {};
  }

  std::expected<std::size_t, Error> Decode(float *output, std::size_t frames) {
    ma_uint64 count{};
    const auto result = ma_decoder_read_pcm_frames(&native, output, frames, &count);
    if (result != MA_SUCCESS && result != MA_AT_END) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "miniaudio failed to decode samples" });
    }
    return static_cast<std::size_t>(count);
  }
#else
  std::expected<void, Error> Initialize() {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No audio decoder configured" });
  }
#endif
};

AudioStream::AudioStream(std::unique_ptr<Decoder> decoder) : decoder(std::move(decoder)) {}
AudioStream::AudioStream(AudioStream &&) noexcept = default;
AudioStream &AudioStream::operator=(AudioStream &&) noexcept = default;
AudioStream::~AudioStream() = default;

std::expected<AudioStream, Error> AudioStream::OpenSource(const std::filesystem::path *path,
                                                          std::span<const std::byte> bytes,
                                                          AudioDecodeLimits limits) {
  auto source = std::make_unique<Decoder>();
  if (path) {
    if (path->empty() || path->native().find(std::filesystem::path::value_type{}) !=
                             std::filesystem::path::string_type::npos) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid audio path" });
    }
    std::error_code error;
    const auto size = std::filesystem::file_size(*path, error);
    if (error) {
      return std::unexpected(Error{ ErrorCode::Io, "Cannot determine audio file size: " + error.message() });
    }
    if (size > limits.maxEncodedBytes || size > std::numeric_limits<std::int64_t>::max()) {
      return SizeError();
    }
    source->length = static_cast<std::size_t>(size);
    source->file.open(*path, std::ios::binary);
    if (!source->file) {
      return std::unexpected(Error{ ErrorCode::Io, "Cannot open audio file" });
    }
  } else {
    if (bytes.size() > limits.maxEncodedBytes || bytes.size() > std::numeric_limits<std::int64_t>::max()) {
      return SizeError();
    }
    source->length = bytes.size();
    source->memory = bytes;
  }

  source->limit = limits.maxFrames;
  if (auto result = source->ValidateContainer(limits.maxMetadataBytes); !result) {
    return std::unexpected(result.error());
  }
  if (!source->ogg) {
    if (auto result = source->Initialize(); !result) {
      return std::unexpected(result.error());
    }
  }
  if (auto result = source->SetLayout(); !result) {
    return std::unexpected(result.error());
  }
  return AudioStream{ std::move(source) };
}

std::expected<AudioStream, Error> AudioStream::Open(const std::filesystem::path &path,
                                                    AudioDecodeLimits limits) {
  return OpenSource(&path, {}, limits);
}

AudioFormat AudioStream::Format() const noexcept {
  return decoder->encoding;
}
std::uint64_t AudioStream::FrameCount() const noexcept {
  return decoder->declaredFrames;
}
unsigned AudioStream::SampleRate() const noexcept {
  return decoder->rate;
}
unsigned AudioStream::Channels() const noexcept {
  return decoder->channels;
}
std::uint64_t AudioStream::Position() const noexcept {
  return decoder->frame;
}

std::uint64_t AudioStream::ExactFrames() const noexcept {
  return decoder->exact ? decoder->declaredFrames : 0;
}

std::span<const AudioChannel> AudioStream::Layout() const noexcept {
  return std::span{ decoder->layout }.first(Channels());
}

std::expected<std::size_t, Error> AudioStream::Read(std::span<StereoFrame> destination) {
  std::array<float, 2048> samples;
  std::size_t total{};
  const auto layout = Layout();
  while (!destination.empty()) {
    const auto requested = std::min(destination.size(), samples.size() / layout.size());
    const auto decoded = ReadInterleaved(std::span{ samples }.first(requested * layout.size()));
    if (!decoded) {
      return std::unexpected(decoded.error());
    }
    for (std::size_t i = 0; i < *decoded; ++i) {
      destination[i] = DownmixFrame(std::span{ samples }.subspan(i * layout.size(), layout.size()), layout);
    }
    total += *decoded;
    if (*decoded < requested) {
      break;
    }
    destination = destination.subspan(*decoded);
  }
  return total;
}

std::expected<std::size_t, Error> AudioStream::ReadInterleaved(std::span<float> destination) {
#if defined(__APPLE__) || defined(DUNE_AUDIO_MINIAUDIO)
  if (destination.size() % Channels() != 0) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Expected whole interleaved audio frames" });
  }
  std::size_t total{};
  while (!destination.empty()) {
    const auto requested = std::min<std::size_t>(destination.size() / Channels(), 2048);
    const auto decoded = decoder->ogg ? decoder->ogg->Read(destination.data(), requested)
                                      : decoder->Decode(destination.data(), requested);
    if (!decoded) {
      return std::unexpected(decoded.error());
    }
    if (*decoded > requested || (decoder->exact && *decoded > decoder->declaredFrames - decoder->frame)) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Unexpected PCM length" });
    }
    if (!*decoded) {
      if (decoder->exact && decoder->frame != decoder->declaredFrames) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Truncated PCM data" });
      }
      break;
    }
    if (*decoded > decoder->limit - decoder->frame) {
      return FrameError();
    }

    const auto samples = destination.first(*decoded * Channels());
    if (!std::ranges::all_of(samples, [](float value) { return std::isfinite(value); })) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Nonfinite PCM sample" });
    }
    destination = destination.subspan(samples.size());
    decoder->frame += *decoded;
    total += *decoded;
  }
  return total;
#else
  (void)destination;
  return std::unexpected(Error{ ErrorCode::Unsupported, "No audio decoder configured" });
#endif
}

std::expected<void, Error> AudioStream::Seek(std::uint64_t frame) {
  if (frame >= decoder->limit || frame > std::numeric_limits<std::int64_t>::max() ||
      (decoder->declaredFrames && frame >= decoder->declaredFrames)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Seek beyond audio stream" });
  }
  if (decoder->ogg) {
    if (!decoder->ogg->Seek(frame)) {
      return std::unexpected(Error{ ErrorCode::Io, "Ogg seek failed" });
    }
  } else {
#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
    if (ExtAudioFileSeek(decoder->extended, static_cast<SInt64>(frame)) != noErr) {
      return std::unexpected(Error{ ErrorCode::Io, "AudioToolbox seek failed" });
    }
#elif defined(DUNE_AUDIO_MINIAUDIO)
    if (ma_decoder_seek_to_pcm_frame(&decoder->native, frame) != MA_SUCCESS) {
      return std::unexpected(Error{ ErrorCode::Io, "miniaudio seek failed" });
    }
#else
    return std::unexpected(Error{ ErrorCode::Unsupported, "No audio decoder configured" });
#endif
  }
  decoder->frame = frame;
  return {};
}

std::expected<AudioBuffer, Error> ImportAudio(std::span<const std::byte> bytes, AudioDecodeLimits limits) {
  return ReadAll(AudioStream::OpenSource(nullptr, bytes, limits));
}

std::expected<AudioBuffer, Error> ImportAudio(const std::filesystem::path &path, AudioDecodeLimits limits) {
  return ReadAll(AudioStream::Open(path, limits));
}

std::expected<AudioBuffer, Error> ImportAudio(std::istream &input, AudioDecodeLimits limits) {
  std::vector<std::byte> bytes;
  std::array<std::byte, 8192> block;
  for (;;) {
    const auto remaining = limits.maxEncodedBytes - bytes.size();
    const auto requested = remaining < block.size() ? remaining + 1 : block.size();

    try {
      input.read(reinterpret_cast<char *>(block.data()), static_cast<std::streamsize>(requested));
    } catch (const std::ios_base::failure &) {
      if (!input.eof() || input.bad()) {
        return std::unexpected(Error{ ErrorCode::Io, "Audio stream read failed" });
      }
    }
    const auto count = static_cast<std::size_t>(input.gcount());
    if (count > remaining || count > bytes.max_size() - bytes.size()) {
      return SizeError();
    }
    bytes.insert(bytes.end(), block.begin(), block.begin() + static_cast<std::ptrdiff_t>(count));

    if (input.bad() || (input.fail() && !input.eof())) {
      return std::unexpected(Error{ ErrorCode::Io, "Audio stream read failed" });
    }
    if (input.eof()) {
      return ImportAudio(bytes, limits);
    }
  }
}
} // namespace dune

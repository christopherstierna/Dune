#include "WaveWriter.hpp"

#if defined(DUNE_AUDIO_VORBISENC) || defined(DUNE_AUDIO_OPUSENC)
#include <atomic>
#include <fstream>
#include <memory>
#include <ogg/ogg.h>
#ifdef DUNE_AUDIO_VORBISENC
#include <vorbis/vorbisenc.h>
#endif
#ifdef DUNE_AUDIO_OPUSENC
#if __has_include(<opus/opus.h>)
#include <opus/opus.h>
#else
#include <opus.h>
#endif
#endif

namespace dune::audio_detail {
namespace {
std::unexpected<Error> CodecFailure(const char *message) {
  return std::unexpected(Error{ ErrorCode::Platform, message });
}

// Drain pages after each packet, keeping codec and container scratch independent of clip length.
class OggFile {
public:
  ~OggFile() {
    ogg_stream_clear(&stream);
  }

  WriteStatus Open(const std::filesystem::path &path) {
    static std::atomic<int> serial{ 1 };
    if (ogg_stream_init(&stream, serial.fetch_add(1, std::memory_order_relaxed)) != 0) {
      return CodecFailure("Cannot initialize Ogg stream");
    }
    file.open(path, std::ios::binary);
    if (!file) {
      return std::unexpected(Error{ ErrorCode::Io, "Cannot open Ogg output" });
    }
    return {};
  }

  WriteStatus Packet(ogg_packet &packet, bool flush = false) {
    if (ogg_stream_packetin(&stream, &packet) != 0) {
      return CodecFailure("Cannot submit Ogg packet");
    }
    ogg_page page{};
    for (;;) {
      const auto status =
          flush || packet.e_o_s ? ogg_stream_flush(&stream, &page) : ogg_stream_pageout(&stream, &page);
      if (status == 0) {
        return {};
      }
      if (status < 0) {
        return CodecFailure("Cannot produce Ogg page");
      }
      file.write(reinterpret_cast<const char *>(page.header), page.header_len);
      file.write(reinterpret_cast<const char *>(page.body), page.body_len);
      if (!file) {
        return std::unexpected(Error{ ErrorCode::Io, "Incomplete Ogg page write" });
      }
      ended = ogg_page_eos(&page) != 0;
    }
  }

  WriteStatus Finish() {
    file.close();
    if (!file) {
      return std::unexpected(Error{ ErrorCode::Io, "Cannot close Ogg output" });
    }
    if (!ended) {
      return CodecFailure("Encoder produced no final Ogg page");
    }
    return {};
  }

private:
  ogg_stream_state stream{};
  std::ofstream file;
  bool ended{};
};

#ifdef DUNE_AUDIO_VORBISENC
struct VorbisState {
  vorbis_info info{};
  vorbis_comment comments{};
  vorbis_dsp_state dsp{};
  vorbis_block block{};

  VorbisState() {
    vorbis_info_init(&info);
    vorbis_comment_init(&comments);
  }
  ~VorbisState() {
    vorbis_block_clear(&block);
    vorbis_dsp_clear(&dsp);
    vorbis_comment_clear(&comments);
    vorbis_info_clear(&info);
  }
};

WriteStatus Vorbis(const AudioBuffer &buffer, const std::filesystem::path &path) {
  VorbisState state;
  if (vorbis_encode_init_vbr(&state.info, 2, buffer.SampleRate(), .4f) != 0) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Vorbis encoder rejected the sample rate" });
  }
  if (vorbis_analysis_init(&state.dsp, &state.info) != 0 ||
      vorbis_block_init(&state.dsp, &state.block) != 0) {
    return CodecFailure("Cannot initialize Vorbis analysis");
  }
  ogg_packet introduction{}, comments{}, setup{};
  if (vorbis_analysis_headerout(&state.dsp, &state.comments, &introduction, &comments, &setup) != 0) {
    return CodecFailure("Cannot produce Vorbis headers");
  }

  OggFile output;
  if (auto result = output.Open(path); !result) {
    return result;
  }
  for (auto *header : { &introduction, &comments, &setup }) {
    if (auto result = output.Packet(*header, header != &comments); !result) {
      return result;
    }
  }
  auto frames = buffer.Frames();
  for (;;) {
    const auto block = frames.first(std::min<std::size_t>(frames.size(), 1024));
    const auto count = static_cast<int>(block.size());
    if (count) {
      auto **channels = vorbis_analysis_buffer(&state.dsp, count);
      if (!channels) {
        return CodecFailure("Cannot acquire Vorbis sample buffer");
      }
      for (int i = 0; i < count; ++i) {
        channels[0][i] = std::clamp(block[i].left, -1.f, 1.f);
        channels[1][i] = std::clamp(block[i].right, -1.f, 1.f);
      }
    }
    // A final zero-length submission releases the remaining overlap and sets the EOS flag.
    if (vorbis_analysis_wrote(&state.dsp, count) != 0) {
      return CodecFailure("Cannot submit Vorbis samples");
    }
    while (const auto ready = vorbis_analysis_blockout(&state.dsp, &state.block)) {
      if (ready < 0 || vorbis_analysis(&state.block, nullptr) != 0 ||
          vorbis_bitrate_addblock(&state.block) != 0) {
        return CodecFailure("Cannot analyze Vorbis block");
      }
      ogg_packet packet{};
      while (const auto encoded = vorbis_bitrate_flushpacket(&state.dsp, &packet)) {
        if (encoded < 0) {
          return CodecFailure("Cannot produce Vorbis packet");
        }
        if (auto result = output.Packet(packet); !result) {
          return result;
        }
      }
    }
    if (!count) {
      return output.Finish();
    }
    frames = frames.subspan(block.size());
  }
}
#endif

#ifdef DUNE_AUDIO_OPUSENC
WriteStatus Opus(const AudioBuffer &buffer, const std::filesystem::path &path) {
  if (buffer.SampleRate() != 48000) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "Opus output requires 48000 Hz audio" });
  }
  int status{};
  std::unique_ptr<OpusEncoder, decltype(&opus_encoder_destroy)> encoder{
    opus_encoder_create(48000, 2, OPUS_APPLICATION_AUDIO, &status), opus_encoder_destroy
  };
  opus_int32 delay{};
  if (!encoder || status != OPUS_OK ||
      opus_encoder_ctl(encoder.get(), OPUS_GET_LOOKAHEAD(&delay)) != OPUS_OK || delay < 0 || delay > 65535) {
    return CodecFailure("Cannot initialize Opus encoder or determine its delay");
  }
  OggFile output;
  if (auto result = output.Open(path); !result) {
    return result;
  }
  ogg_int64_t number{};
  const auto emit = [&](std::span<unsigned char> bytes, ogg_int64_t position, bool last) {
    ogg_packet packet{};
    packet.packet = bytes.data();
    packet.bytes = static_cast<long>(bytes.size());
    packet.b_o_s = number == 0;
    packet.e_o_s = last;
    packet.granulepos = position;
    packet.packetno = number++;
    return output.Packet(packet, position == 0);
  };

  // RFC 7845 section 5. Family 0 stereo, zero gain, vendor "Dune", zero comments.
  std::array<unsigned char, 19> head{ 'O', 'p', 'u', 's', 'H', 'e', 'a', 'd', 1, 2 };
  Put(head.data() + 10, static_cast<unsigned>(delay), 2);
  Put(head.data() + 12, 48000, 4);
  std::array<unsigned char, 20> tags{
    'O', 'p', 'u', 's', 'T', 'a', 'g', 's', 4, 0, 0, 0, 'D', 'u', 'n', 'e'
  };
  if (auto result = emit(head, 0, false); !result) {
    return result;
  }
  if (auto result = emit(tags, 0, false); !result) {
    return result;
  }

  // Supply enough 20 ms frames to drain the encoder delay. The last granule includes
  // pre-skip but excludes any extra zero padding, even for clips shorter than one packet.
  constexpr int packetFrames = 960;
  auto frames = buffer.Frames();
  const auto end = static_cast<ogg_int64_t>(frames.size()) + delay;
  ogg_int64_t position{};
  while (position < end) {
    std::array<float, packetFrames * 2> pcm{};
    const auto block = frames.first(std::min<std::size_t>(frames.size(), packetFrames));
    for (std::size_t i = 0; i < block.size(); ++i) {
      pcm[2 * i] = std::clamp(block[i].left, -1.f, 1.f);
      pcm[2 * i + 1] = std::clamp(block[i].right, -1.f, 1.f);
    }
    frames = frames.subspan(block.size());
    std::array<unsigned char, 4000> bytes;
    const auto length = opus_encode_float(encoder.get(), pcm.data(), packetFrames, bytes.data(),
                                          static_cast<opus_int32>(bytes.size()));
    if (length <= 0) {
      return CodecFailure("Cannot encode Opus packet");
    }
    position = std::min(position + packetFrames, end);
    if (auto result =
            emit(std::span{ bytes }.first(static_cast<std::size_t>(length)), position, position == end);
        !result) {
      return result;
    }
  }
  return output.Finish();
}
#endif
} // namespace

WriteStatus SaveOgg(const AudioBuffer &buffer, const std::filesystem::path &path, AudioFormat format) {
#ifdef DUNE_AUDIO_VORBISENC
  if (format == AudioFormat::Vorbis) {
    return Vorbis(buffer, path);
  }
#endif
#ifdef DUNE_AUDIO_OPUSENC
  if (format == AudioFormat::Opus) {
    return Opus(buffer, path);
  }
#endif
  return std::unexpected(Error{ ErrorCode::Unsupported, "Requested Ogg encoder unavailable" });
}
} // namespace dune::audio_detail
#endif

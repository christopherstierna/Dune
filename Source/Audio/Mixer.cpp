#include "DecoderWorker.hpp"
#include "Resampling.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <Dune/Audio/Import.hpp>
#include <Dune/Audio/Mixer.hpp>

namespace dune {
namespace {
StereoFrame Interpolate(StereoFrame first, StereoFrame second, float fraction) noexcept {
  return { std::lerp(first.left, second.left, fraction), std::lerp(first.right, second.right, fraction) };
}

void ValidateGain(float gain) {
  if (!(gain >= 0 && gain <= 16)) {
    throw std::invalid_argument("Gain must be in [0,16]");
  }
}

template <class T> bool RemoveOwned(std::vector<std::unique_ptr<T>> &objects, T &object) noexcept {
  const auto found = std::ranges::find(objects, &object, &std::unique_ptr<T>::get);
  if (found == objects.end()) {
    return false;
  }
  objects.erase(found);
  return true;
}
} // namespace

AudioBuffer::AudioBuffer(unsigned sampleRate, std::vector<StereoFrame> frames) : sampleRate(sampleRate) {
  if (sampleRate < 8000 || sampleRate > 384000 || frames.empty()) {
    throw std::invalid_argument("Expected nonempty audio at 8–384 kHz");
  }
  if (!std::ranges::all_of(frames, [](StereoFrame frame) {
        return std::isfinite(frame.left) && std::isfinite(frame.right);
      })) {
    throw std::invalid_argument("PCM samples must be finite");
  }
  this->frames = std::make_shared<const std::vector<StereoFrame>>(std::move(frames));
}

std::span<const StereoFrame> AudioBuffer::Frames() const noexcept {
  if (!frames) {
    return {};
  }
  return *frames;
}

AudioBuffer AudioBuffer::Resampled(unsigned newRate, ResamplingMode mode, std::size_t maxFrames) const {
  if (newRate < 8000 || newRate > 384000 || Frames().empty() ||
      (mode != ResamplingMode::Linear && mode != ResamplingMode::WindowedSinc)) {
    throw std::invalid_argument("Invalid sample rate, buffer or resampling mode");
  }
  const auto seconds = Frames().size() / sampleRate;
  const auto tail =
      (static_cast<std::uint64_t>(Frames().size() % sampleRate) * newRate + sampleRate - 1) / sampleRate;
  const auto bound = std::min(maxFrames, std::vector<StereoFrame>{}.max_size());
  if (seconds > bound / newRate || tail > bound - seconds * newRate) {
    throw std::length_error("Resampled buffer exceeds frame budget");
  }
  if (sampleRate == newRate) {
    return *this;
  }
  AudioMixer mixer(newRate);
  auto &voice = mixer.CreateBus().AddSound(*this);
  voice.SetResampling(mode);
  voice.Play();
  std::vector<StereoFrame> result(seconds * newRate + static_cast<std::size_t>(tail));
  mixer.Render(result);
  return AudioBuffer{ newRate, std::move(result) };
}

std::vector<StereoFrame> AudioBuffer::PeakEnvelope(std::size_t framesPerBin) const {
  if (!framesPerBin) {
    throw std::invalid_argument("Expected a positive bin size");
  }

  auto source = Frames();
  std::vector<StereoFrame> peaks;
  peaks.reserve(source.empty() ? 0 : 1 + (source.size() - 1) / framesPerBin);
  while (!source.empty()) {
    const auto bin = source.first(std::min(source.size(), framesPerBin));
    StereoFrame peak;
    for (const auto sample : bin) {
      peak.left = std::max(peak.left, std::abs(sample.left));
      peak.right = std::max(peak.right, std::abs(sample.right));
    }
    peaks.push_back(peak);
    source = source.subspan(bin.size());
  }
  return peaks;
}

// Either Fill or the dedicated worker owns decoder access. Render consumes frames in
// playback order, so interpolation works across both queue and loop seams.
struct Sound::Streaming {
  AudioStream decoder;
  std::vector<StereoFrame> frames;
  std::size_t head{};
  std::size_t count{};
  std::uint64_t end;
  bool reposition{ true };
  bool cachedLoop{};
  bool eof{};
  bool failed{};
  std::size_t transferred{};
  // Declared after decoder so the worker is joined before its input dies.
  std::unique_ptr<audio_detail::DecoderWorker> worker;

  Streaming(AudioStream audio, std::size_t capacity) : decoder(std::move(audio)), end(decoder.ExactFrames()) {
    if (capacity < 2 || capacity > (1u << 22)) {
      throw std::invalid_argument("Expected a stream queue of 2 to 4194304 frames");
    }
    if (!end) {
      // Compressed length estimates may include encoder padding. Discover
      // the actual end by reading. The cursor must address individual frames.
      end = 1ull << 53;
    }
    frames.resize(capacity);
  }

  void Discard(bool seek = true) noexcept {
    if (worker) {
      worker->Invalidate();
    }
    transferred = 0;
    head = count = 0;
    reposition = seek;
    cachedLoop = eof = false;
  }

  // Only the control thread publishes decoded PCM to the render ring. Keep
  // any unread suffix in the worker's immutable block until there is room.
  std::expected<void, Error> Poll(std::uint64_t position, std::optional<LoopRegion> loop) {
    if (cachedLoop || eof || worker->Busy()) {
      return {};
    }
    if (const auto *block = worker->Published()) {
      if (block->error) {
        return std::unexpected(*block->error);
      }
      // Keep explicit seeks pending until the worker has confirmed them.
      // Switching back to synchronous decoding can cancel a request in flight.
      reposition = false;
      const auto pending = block->samples.subspan(transferred);
      const auto copy = std::min(pending.size(), frames.size() - count);
      const auto tail = (head + count) % frames.size();
      const auto first = std::min(copy, frames.size() - tail);
      std::ranges::copy(pending.first(first), std::span{ frames }.subspan(tail).begin());
      std::ranges::copy(pending.subspan(first, copy - first), frames.begin());
      transferred += copy;
      count += copy;
      if (transferred < block->samples.size()) {
        return {};
      }
      if (block->eof) {
        eof = true;
        end = block->next;
        return {};
      }
      if (loop && block->next == loop->end && count >= loop->end - loop->begin) {
        cachedLoop = true;
        return {};
      }
    }

    auto start = position + count;
    if (loop && start >= loop->end) {
      start = loop->begin + (start - loop->end) % (loop->end - loop->begin);
    }
    transferred = 0;
    worker->Request(start, loop ? loop->end : end, loop.has_value(), reposition);
    return {};
  }

  std::expected<void, Error> Fill(std::uint64_t position, std::optional<LoopRegion> loop) {
    if (failed) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Reopen the failed audio stream" });
    }
    if (position == end) {
      return {};
    }
    if (worker) {
      return Poll(position, loop);
    }
    const bool requireInput = reposition;
    if (reposition || (!count && decoder.Position() > position)) {
      if (decoder.Position() != position) {
        if (auto result = decoder.Seek(position); !result) {
          return result;
        }
      }
      reposition = false;
    }

    // At high playback rates a single step can exceed the queue. Decode
    // skipped frames sequentially to distinguish true EOF from an invalid seek.
    while (!loop && !eof && decoder.Position() < position) {
      std::array<StereoFrame, 1024> scratch;
      const auto skip = std::min<std::uint64_t>(position - decoder.Position(), scratch.size());
      const auto read = decoder.Read(std::span{ scratch }.first(skip));
      if (!read) {
        return std::unexpected(read.error());
      }
      if (*read < skip) {
        end = decoder.Position();
        eof = true;
      }
    }

    while (!eof && !cachedLoop && count < frames.size()) {
      if (loop && decoder.Position() == loop->end) {
        if (auto result = decoder.Seek(loop->begin); !result) {
          return result;
        }
      }
      const auto tail = (head + count) % frames.size();
      auto length = std::min(frames.size() - tail, frames.size() - count);
      if (loop) {
        length = std::min<std::uint64_t>(length, loop->end - decoder.Position());
      }
      const auto read = decoder.Read(std::span{ frames }.subspan(tail, length));
      if (!read) {
        return std::unexpected(read.error());
      }
      count += *read;
      if (*read < length) {
        if (loop || (requireInput && !count)) {
          return std::unexpected(Error{ ErrorCode::InvalidData, "Audio ended before the requested region" });
        }
        end = decoder.Position();
        eof = true;
      } else if (loop) {
        // Keep the entire loop in the ring, even for one-frame loops.
        cachedLoop = decoder.Position() == loop->end && count >= loop->end - loop->begin;
      } else {
        eof = decoder.Position() == end;
      }
    }
    return {};
  }

  StereoFrame Ahead(std::size_t offset, std::optional<LoopRegion> loop) const noexcept {
    if (offset < count) {
      return frames[(head + offset) % frames.size()];
    }
    if (!cachedLoop) {
      return frames[(head + count - 1) % frames.size()];
    }
    const auto length = loop->end - loop->begin;
    const auto start = head + count + frames.size() - length;
    return frames[(start + (offset - count) % length) % frames.size()];
  }

  void Advance(std::size_t consumed, std::size_t position, std::optional<LoopRegion> loop) noexcept {
    if (cachedLoop) {
      // The tail stays fixed at loop end. Rewind the head on wraparound.
      const auto remaining = loop->end - position;
      head = (head + count + frames.size() - remaining) % frames.size();
      count = remaining;
    } else if (consumed > count) {
      Discard(loop.has_value());
    } else {
      head = (head + consumed) % frames.size();
      count -= consumed;
    }
  }
};

Sound::~Sound() = default;

Sound::Sound(AudioBuffer audio, unsigned outputRate)
    : buffer(std::move(audio)), effects(outputRate), sourceRate(buffer->SampleRate()), outputRate(outputRate),
      phaseStep(sourceRate) {
  if (buffer->Frames().empty()) {
    throw std::invalid_argument("Cannot play an empty buffer");
  }
}

Sound::Sound(AudioStream audio, unsigned outputRate, std::size_t capacity)
    : stream(std::make_unique<Streaming>(std::move(audio), capacity)), effects(outputRate),
      sourceRate(stream->decoder.SampleRate()), outputRate(outputRate), phaseStep(sourceRate) {}

std::uint64_t Sound::End() const noexcept {
  return stream ? stream->end : buffer->Frames().size();
}

void Sound::SetPosition(std::uint64_t frame) noexcept {
  cursor = frame;
  phase = 0;
}

void Sound::Complete() noexcept {
  SetPosition(End());
  playing = false;
  draining = true;
  completed = true;
}

std::expected<void, Error> Sound::StartBackgroundDecoding() {
  if (!stream || stream->failed) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Expected an open audio stream" });
  }
  if (stream->worker) {
    return {};
  }
  try {
    stream->worker = std::make_unique<audio_detail::DecoderWorker>(stream->decoder, stream->frames.size());
  } catch (const std::system_error &error) {
    return std::unexpected(Error{ ErrorCode::Platform, error.what() });
  }
  // A fast step can overrun the queue and the unknown length of a compressed
  // stream. Keep sequential EOF discovery active across decoder handoffs.
  stream->Discard(stream->reposition || loop.has_value());
  return stream->Fill(cursor, loop);
}

void Sound::StopBackgroundDecoding() noexcept {
  if (stream && stream->worker) {
    stream->worker.reset();
    stream->Discard(stream->reposition || loop.has_value());
  }
}

bool Sound::BackgroundDecoding() const noexcept {
  return stream && stream->worker;
}

std::size_t Sound::ReadyFrames() const noexcept {
  if (!playing || cursor >= End()) {
    return 0;
  }
  constexpr auto unlimited = std::numeric_limits<std::size_t>::max();
  if (loop && (!stream || stream->cachedLoop)) {
    return unlimited;
  }
  auto frames = End() - cursor;
  if (stream && !stream->eof) {
    const auto lookahead = filter ? Filter::Radius : 1;
    if (stream->count <= lookahead) {
      return 0;
    }
    frames = stream->count - lookahead;
  }
  const double available = static_cast<double>(frames) * outputRate - phase;
  // Fractional speed or Doppler can introduce rounding when adding ticks.
  // Bound each addition conservatively so a refill never comes too late.
  const double rounding = phase == std::floor(phase) && phaseStep == std::floor(phaseStep)
                              ? 0.0
                              : 2 * std::numeric_limits<double>::epsilon() * (outputRate + phaseStep);
  const auto ready = std::ceil(available / (phaseStep + rounding));
  return ready >= static_cast<double>(unlimited) ? unlimited : static_cast<std::size_t>(ready);
}

std::expected<std::size_t, Error> Sound::Refill() {
  if (!stream) {
    return buffer->Frames().size();
  }
  if (auto result = stream->Fill(cursor, loop); !result) {
    stream->failed = true;
    Pause();
    return std::unexpected(result.error());
  }
  if (playing && stream->eof && !stream->count) {
    Complete();
  }
  return stream->count;
}

void Sound::Play() noexcept {
  if (cursor >= End()) {
    SetPosition(0);
    if (filter) {
      filter->count = 0;
    }
    if (stream) {
      stream->Discard();
    }
  }
  playing = !stream || !stream->failed;
  draining = false;
}

void Sound::Pause() noexcept {
  playing = false;
  draining = false;
}

void Sound::Stop() noexcept {
  effects.Reset();
  if (filter) {
    filter->count = 0;
  }
  if (stream) {
    stream->Discard();
  }
  SetPosition(0);
  remaining = 0;
  playing = false;
  draining = false;
}

bool Sound::TakeCompletion() noexcept {
  return std::exchange(completed, false);
}

void Sound::Seek(std::size_t frame) {
  if (frame >= (loop ? loop->end : End())) {
    throw std::invalid_argument("Seek exceeds sound or loop region");
  }
  SetPosition(frame);
  if (filter) {
    filter->count = 0;
  }
  if (stream) {
    stream->Discard();
  }
}

void Sound::SetLoop(std::optional<LoopRegion> region) {
  if (region) {
    if (region->begin >= region->end || region->end > End()) {
      throw std::invalid_argument("Expected nonempty loop inside sound");
    }
    if (cursor >= region->end) {
      SetPosition(region->begin);
    }
  }
  loop = region;
  if (filter) {
    filter->count = 0;
  }
  if (stream) {
    stream->Discard();
  }
}

void Sound::SetGain(float gain) {
  ValidateGain(gain);
  this->gain = gain;
  remaining = 0;
}

void Sound::FadeTo(float targetGain, std::uint64_t outputFrames) {
  if (!outputFrames) {
    SetGain(targetGain);
    return;
  }
  ValidateGain(targetGain);
  this->targetGain = targetGain;
  rampGain = gain;
  remaining = outputFrames;
  gainStep = (targetGain - rampGain) / static_cast<double>(outputFrames);
}

void Sound::SetPan(float pan) {
  if (!(pan >= -1 && pan <= 1)) {
    throw std::invalid_argument("Pan must be in [-1,1]");
  }
  this->pan = pan;
}

void Sound::SetResampling(ResamplingMode mode) {
  if (mode == ResamplingMode::Linear) {
    filter.reset();
    return;
  }
  if (mode != ResamplingMode::WindowedSinc || (stream && stream->frames.size() <= Filter::Radius)) {
    throw std::invalid_argument("Expected a valid sampling mode and at least 17 frames for windowed sinc");
  }
  if (!filter) {
    filter = std::make_unique<Filter>();
    filter->Configure(phaseStep / outputRate);
  }
}

void Sound::SetSpeed(float speed) {
  if (!(speed >= 1.0f / 64 && speed <= 64)) {
    throw std::invalid_argument("Speed must be in [1/64,64]");
  }
  this->speed = speed;
  UpdateStep();
}

void Sound::SetPitch(float semitones) {
  if (!(semitones >= -72 && semitones <= 72)) {
    throw std::invalid_argument("Pitch must be in [-72,72] semitones");
  }
  SetSpeed(std::exp2(semitones / 12));
}

void Sound::SetSpatialization(SpatialMix mix) {
  if (!(mix.gain >= 0 && mix.gain <= 1 && mix.pan >= -1 && mix.pan <= 1 && mix.doppler > 0 &&
        mix.doppler <= 20)) {
    throw std::invalid_argument("Invalid spatial mix");
  }
  spatial = mix;
  UpdateStep();
}

void Sound::UpdateStep() noexcept {
  phaseStep = static_cast<double>(sourceRate) * speed * spatial.doppler;
  if (filter) {
    filter->Configure(phaseStep / outputRate);
  }
}

StereoFrame Sound::Next() noexcept {
  if (!playing && !draining) {
    return {};
  }

  StereoFrame sample;
  if (playing) {
    const auto end = loop ? loop->end : End();
    const auto position = cursor;
    const auto fraction = static_cast<float>(phase / outputRate);
    if (stream && (!stream->count ||
                   (!stream->eof && !stream->cachedLoop && stream->count <= (filter ? Filter::Radius : 1)))) {
      ++underruns;
      return {};
    }
    const auto ahead = [&](std::size_t offset) noexcept {
      if (stream) {
        return stream->Ahead(offset, loop);
      }
      const auto index = position + offset;
      if (index < end) {
        return buffer->Frames()[index];
      }
      const auto wrapped = loop ? loop->begin + (index - end) % (loop->end - loop->begin) : end - 1;
      return buffer->Frames()[wrapped];
    };
    sample = filter ? filter->Sample(fraction, ahead) : Interpolate(ahead(0), ahead(1), fraction);

    phase += phaseStep;
    const auto consumed = static_cast<std::size_t>(phase / outputRate);
    phase -= static_cast<double>(consumed) * outputRate;
    cursor += consumed;
    if (filter) {
      if (stream && consumed > stream->count && !stream->cachedLoop) {
        filter->count = 0;
      } else {
        filter->Advance(consumed, ahead);
      }
    }
    if (cursor >= end) {
      if (loop) {
        cursor = loop->begin + (cursor - end) % (end - loop->begin);
      } else {
        Complete();
      }
    }
    if (stream) {
      stream->Advance(consumed, static_cast<std::size_t>(cursor), loop);
    }
  }

  // A finished voice still drains delay and reverb tails. Pausing freezes them.
  sample = effects.Process(sample);
  const float balance = std::clamp(pan + spatial.pan, -1.0f, 1.0f);
  const float volume = gain * spatial.gain;
  sample.left *= volume * (1 - std::max(0.0f, balance));
  sample.right *= volume * (1 + std::min(0.0f, balance));

  if (remaining > 0) {
    rampGain += gainStep;
    gain = --remaining == 0 ? targetGain : static_cast<float>(rampGain);
  }
  return sample;
}

void Crossfade(Sound &outgoing, Sound &incoming, std::uint64_t outputFrames) {
  if (&outgoing == &incoming) {
    throw std::invalid_argument("Crossfade needs two sounds");
  }
  const auto target = incoming.Gain();
  outgoing.FadeTo(0, outputFrames);
  incoming.SetGain(0);
  incoming.FadeTo(target, outputFrames);
  incoming.Play();
}

AudioBus::AudioBus(unsigned rate) : rate(rate), effects(rate) {}

Sound &AudioBus::AddSound(AudioBuffer audio) {
  // Private construction keeps the graph's sample rate consistent.
  sounds.push_back(std::unique_ptr<Sound>(new Sound(std::move(audio), rate)));
  return *sounds.back();
}

Sound &AudioBus::AddStream(AudioStream audio, std::size_t capacity) {
  sounds.push_back(std::unique_ptr<Sound>(new Sound(std::move(audio), rate, capacity)));
  return *sounds.back();
}

bool AudioBus::RemoveSound(Sound &sound) noexcept {
  return RemoveOwned(sounds, sound);
}

void AudioBus::SetGain(float gain) {
  ValidateGain(gain);
  this->gain = gain;
}

void AudioBus::SetSend(float amount) {
  if (!(amount >= 0 && amount <= 1)) {
    throw std::invalid_argument("Bus send must be in [0,1]");
  }
  send = amount;
}

StereoFrame AudioBus::Next() noexcept {
  StereoFrame sum;
  for (auto &sound : sounds) {
    const auto frame = sound->Next();
    sum.left += frame.left;
    sum.right += frame.right;
  }
  const auto output = effects.Process(sum);
  return { gain * output.left, gain * output.right };
}

AudioMixer::AudioMixer(unsigned sampleRate)
    : sampleRate(sampleRate), sendEffects(sampleRate), effects(sampleRate) {}

AudioBus &AudioMixer::CreateBus() {
  buses.push_back(std::unique_ptr<AudioBus>(new AudioBus(sampleRate)));
  return *buses.back();
}

bool AudioMixer::RemoveBus(AudioBus &bus) noexcept {
  return RemoveOwned(buses, bus);
}

void AudioMixer::SetGain(float gain) {
  ValidateGain(gain);
  this->gain = gain;
}

void AudioMixer::Render(std::span<StereoFrame> output) noexcept {
  std::ranges::fill(output, StereoFrame{});
  MixInto(output);
}

void AudioMixer::MixInto(std::span<StereoFrame> track) noexcept {
  for (auto &frame : track) {
    StereoFrame auxiliary;
    for (auto &bus : buses) {
      const auto sample = bus->Next();
      frame.left += sample.left;
      frame.right += sample.right;
      auxiliary.left += sample.left * bus->send;
      auxiliary.right += sample.right * bus->send;
    }

    const auto returns = sendEffects.Process(auxiliary);
    const auto master = effects.Process({ frame.left + returns.left, frame.right + returns.right });
    frame = muted ? StereoFrame{} : StereoFrame{ gain * master.left, gain * master.right };
  }
}
} // namespace dune

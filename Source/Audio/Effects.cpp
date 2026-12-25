#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

#include <Dune/Audio/Effects.hpp>

namespace dune {
namespace {
void Require(bool condition) {
  if (!condition) {
    throw std::invalid_argument("Invalid effect parameters for this sample rate");
  }
}

struct DelayLine {
  std::vector<float> samples;
  std::size_t next{};

  void Resize(double frames) {
    samples.resize(std::max<std::size_t>(1, static_cast<std::size_t>(std::round(frames))));
  }

  void Reset() noexcept {
    std::ranges::fill(samples, 0.0f);
    next = 0;
  }

  float Tick(float input, float feedback) noexcept {
    const float delayed = samples[next];
    samples[next] = input + delayed * feedback;
    if (++next == samples.size()) {
      next = 0;
    }
    return delayed;
  }

  // Read a fractional distance behind the write head. The depth validator and
  // two extra slots in the chorus ensure both interpolation endpoints exist.
  float Modulate(float input, float feedback, double delay) noexcept {
    const auto integral = static_cast<std::size_t>(delay);
    const auto current = next >= integral ? next - integral : samples.size() + next - integral;
    const auto previous = current == 0 ? samples.size() - 1 : current - 1;
    const float delayed =
        std::lerp(samples[current], samples[previous], static_cast<float>(delay - integral));

    samples[next] = input + delayed * feedback;
    if (++next == samples.size()) {
      next = 0;
    }
    return delayed;
  }
};

struct Echo {
  DelayLine left;
  DelayLine right;
  float feedback;

  Echo(const AudioDelay &parameters, unsigned rate) : feedback(parameters.feedback) {
    Require(parameters.seconds > 0 && parameters.seconds <= 5 && std::abs(feedback) < 1);
    left.Resize(parameters.seconds * static_cast<double>(rate));
    right.Resize(parameters.seconds * static_cast<double>(rate));
  }

  void Reset() noexcept {
    left.Reset();
    right.Reset();
  }

  StereoFrame Process(StereoFrame input) noexcept {
    return { left.Tick(input.left, feedback), right.Tick(input.right, feedback) };
  }
};

struct Reverb {
  std::array<DelayLine, 4> left;
  std::array<DelayLine, 4> right;
  float feedback;

  Reverb(const AudioReverb &parameters, unsigned rate) : feedback(parameters.feedback) {
    Require(parameters.roomSize >= 0.25f && parameters.roomSize <= 4 && feedback >= 0 && feedback < 1);

    constexpr std::array delays{ 0.0297, 0.0371, 0.0411, 0.0437 };
    for (std::size_t i = 0; i < delays.size(); ++i) {
      left[i].Resize(delays[i] * rate * parameters.roomSize);
      right[i].Resize((delays[i] + 0.0007) * rate * parameters.roomSize);
    }
  }

  void Reset() noexcept {
    for (std::size_t i = 0; i < left.size(); ++i) {
      left[i].Reset();
      right[i].Reset();
    }
  }

  StereoFrame Process(StereoFrame input) noexcept {
    StereoFrame result;
    for (std::size_t i = 0; i < left.size(); ++i) {
      result.left += left[i].Tick(input.left, feedback) * 0.25f;
      result.right += right[i].Tick(input.right, feedback) * 0.25f;
    }
    return result;
  }
};

struct Oscillator {
  double phase{};
  double step;

  Oscillator(float frequency, unsigned rate) : step(2 * std::numbers::pi * frequency / rate) {
    Require(frequency > 0 && frequency <= 30);
  }

  double Next() noexcept {
    const double value = std::sin(phase);
    phase += step;
    if (phase >= 2 * std::numbers::pi) {
      phase -= 2 * std::numbers::pi;
    }
    return value;
  }
};

struct Chorus {
  DelayLine left;
  DelayLine right;
  Oscillator oscillator;
  double delay;
  double depth;
  float feedback;

  Chorus(const AudioChorus &parameters, unsigned rate)
      : oscillator(parameters.frequency, rate), delay(parameters.seconds * static_cast<double>(rate)),
        depth(parameters.depth * static_cast<double>(rate)), feedback(parameters.feedback) {
    Require(parameters.seconds <= 0.1f && depth >= 0 && delay - depth >= 1 && std::abs(feedback) < 1);
    left.Resize(delay + depth + 2);
    right.Resize(delay + depth + 2);
  }

  void Reset() noexcept {
    left.Reset();
    right.Reset();
    oscillator.phase = 0;
  }

  StereoFrame Process(StereoFrame input) noexcept {
    const double offset = depth * oscillator.Next();
    return { left.Modulate(input.left, feedback, delay + offset),
             right.Modulate(input.right, feedback, delay - offset) };
  }
};

struct Tremolo {
  Oscillator oscillator;
  float depth;

  Tremolo(const AudioTremolo &parameters, unsigned rate)
      : oscillator(parameters.frequency, rate), depth(parameters.depth) {
    Require(depth >= 0 && depth <= 1);
  }

  void Reset() noexcept {
    oscillator.phase = 0;
  }

  StereoFrame Process(StereoFrame input) noexcept {
    const auto gain = static_cast<float>(1 - depth * 0.5 * (1 + oscillator.Next()));
    return { input.left * gain, input.right * gain };
  }
};

struct Distortion {
  float drive;

  explicit Distortion(const AudioDistortion &parameters) : drive(parameters.drive) {
    Require(drive > 0 && drive <= 100);
  }

  StereoFrame Process(StereoFrame input) const noexcept {
    return { std::tanh(input.left * drive), std::tanh(input.right * drive) };
  }
};

struct Biquad {
  struct State {
    double first{};
    double second{};
  };
  State left;
  State right;
  double a1{}, a2{}, b0{}, b1{}, b2{};

  Biquad(const AudioFilter &parameters, unsigned rate) {
    Require(parameters.frequency >= 1 && parameters.frequency < rate * 0.5 && parameters.quality >= 0.1f &&
            parameters.quality <= 100 && std::abs(parameters.decibels) <= 48);

    const double omega = 2 * std::numbers::pi * parameters.frequency / rate;
    const double cosine = std::cos(omega);
    const double alpha = std::sin(omega) / (2 * parameters.quality);
    const double amplitude =
        parameters.type == FilterType::Peak ? std::pow(10.0, parameters.decibels / 40.0) : 1;
    const double a0 = 1 + alpha / amplitude;
    a1 = -2 * cosine / a0;
    a2 = (1 - alpha / amplitude) / a0;

    switch (parameters.type) {
    case FilterType::LowPass:
      b0 = b2 = (1 - cosine) / (2 * a0);
      b1 = 2 * b0;
      break;
    case FilterType::HighPass:
      b0 = b2 = (1 + cosine) / (2 * a0);
      b1 = -2 * b0;
      break;
    case FilterType::BandPass:
      b0 = alpha / a0;
      b2 = -b0;
      break;
    case FilterType::Peak:
      b0 = (1 + alpha * amplitude) / a0;
      b1 = a1;
      b2 = (1 - alpha * amplitude) / a0;
      break;
    default:
      throw std::invalid_argument("Invalid audio filter type");
    }
  }

  // Transposed direct form II. Double precision protects low cutoffs at high sample rates.
  float Tick(float input, State &state) const noexcept {
    const auto output = input * b0 + state.first;
    state.first = input * b1 - a1 * output + state.second;
    state.second = input * b2 - a2 * output;
    return static_cast<float>(output);
  }

  void Reset() noexcept {
    left = {};
    right = {};
  }

  StereoFrame Process(StereoFrame input) noexcept {
    return { Tick(input.left, left), Tick(input.right, right) };
  }
};

struct Compressor {
  float threshold;
  float exponent;
  float attack;
  float release;
  float gain{ 1 };

  Compressor(const AudioCompressor &parameters, unsigned rate) : threshold(parameters.threshold) {
    Require(threshold > 0 && threshold <= 1 && parameters.ratio >= 1 && parameters.ratio <= 100);

    const auto coefficient = [rate](float seconds) {
      Require(seconds >= 0 && seconds <= 10);
      return seconds == 0 ? 0.0f : static_cast<float>(std::exp(-1.0 / (static_cast<double>(seconds) * rate)));
    };
    attack = coefficient(parameters.attack);
    release = coefficient(parameters.release);
    exponent = 1 / parameters.ratio - 1;
  }

  void Reset() noexcept {
    gain = 1;
  }

  StereoFrame Process(StereoFrame input) noexcept {
    const float peak = std::max(std::abs(input.left), std::abs(input.right));
    const float target = peak <= threshold ? 1 : std::pow(peak / threshold, exponent);
    gain = std::lerp(target, gain, target < gain ? attack : release);
    return { input.left * gain, input.right * gain };
  }
};

struct Limiter {
  float ceiling;

  explicit Limiter(const AudioLimiter &parameters) : ceiling(parameters.ceiling) {
    Require(ceiling > 0 && ceiling <= 1);
  }

  StereoFrame Process(StereoFrame input) const noexcept {
    return { std::clamp(input.left, -ceiling, ceiling), std::clamp(input.right, -ceiling, ceiling) };
  }
};

using ProcessingState = std::variant<Echo, Reverb, Chorus, Tremolo, Distortion, Biquad, Compressor, Limiter>;

struct Prepare {
  unsigned rate;
  ProcessingState operator()(AudioDelay parameters) const {
    return Echo(parameters, rate);
  }
  ProcessingState operator()(AudioReverb parameters) const {
    return Reverb(parameters, rate);
  }
  ProcessingState operator()(AudioChorus parameters) const {
    return Chorus(parameters, rate);
  }
  ProcessingState operator()(AudioTremolo parameters) const {
    return Tremolo(parameters, rate);
  }
  ProcessingState operator()(AudioDistortion parameters) const {
    return Distortion(parameters);
  }
  ProcessingState operator()(AudioFilter parameters) const {
    return Biquad(parameters, rate);
  }
  ProcessingState operator()(AudioCompressor parameters) const {
    return Compressor(parameters, rate);
  }
  ProcessingState operator()(AudioLimiter parameters) const {
    return Limiter(parameters);
  }
};
} // namespace

struct EffectChain::Processor {
  ProcessingState state;
  float wet;
  bool bypass;
};

EffectChain::EffectChain(unsigned sampleRate) : sampleRate(sampleRate) {
  Require(sampleRate >= 8000 && sampleRate <= 384000);
}
EffectChain::~EffectChain() = default;

void EffectChain::Append(const AudioEffect &effect) {
  Require(effect.wet >= 0 && effect.wet <= 1);
  processors.push_back({ std::visit(Prepare{ sampleRate }, effect.settings), effect.wet, effect.bypass });
}

void EffectChain::SetMix(std::size_t index, float wet, bool bypass) {
  Require(wet >= 0 && wet <= 1);
  auto &processor = processors.at(index);
  processor.wet = wet;
  processor.bypass = bypass;
}

void EffectChain::Reset() noexcept {
  for (auto &processor : processors) {
    std::visit(
        [](auto &state) {
          if constexpr (requires { state.Reset(); }) {
            state.Reset();
          }
        },
        processor.state);
  }
}

void EffectChain::Clear() noexcept {
  processors.clear();
}

StereoFrame EffectChain::Process(StereoFrame input) noexcept {
  for (auto &processor : processors) {
    if (processor.bypass) {
      continue;
    }
    const auto output = std::visit([&](auto &state) { return state.Process(input); }, processor.state);
    input.left = std::lerp(input.left, output.left, processor.wet);
    input.right = std::lerp(input.right, output.right, processor.wet);
  }
  return input;
}

void EffectChain::Process(std::span<StereoFrame> frames) noexcept {
  for (auto &frame : frames) {
    frame = Process(frame);
  }
}

std::vector<AudioEffect> EnvironmentEffects(AudioEnvironment environment) {
  switch (environment) {
  case AudioEnvironment::SmallRoom:
    return { { AudioReverb{ 0.35f, 0.4f }, 0.18f } };
  case AudioEnvironment::LargeHall:
    return { { AudioReverb{ 1.7f, 0.78f }, 0.35f } };
  case AudioEnvironment::Cave:
    return { { AudioDelay{ 0.22f, 0.48f }, 0.3f },
             { AudioReverb{ 1.4f, 0.8f }, 0.4f },
             { AudioFilter{ FilterType::LowPass, 3200 }, 0.6f } };
  case AudioEnvironment::Cathedral:
    return { { AudioReverb{ 2.4f, 0.91f }, 0.42f } };
  case AudioEnvironment::Outdoor:
    return { { AudioDelay{ 0.36f, 0.12f }, 0.1f } };
  case AudioEnvironment::Underwater:
    return { { AudioFilter{ FilterType::LowPass, 520 } }, { AudioChorus{}, 0.3f } };
  case AudioEnvironment::Tunnel:
    return { { AudioDelay{ 0.14f, 0.68f }, 0.4f }, { AudioReverb{ 0.4f, 0.6f }, 0.3f } };
  }
  throw std::invalid_argument("Invalid audio environment");
}
} // namespace dune

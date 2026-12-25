#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <type_traits>
#include <utility>

#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#elif defined(DUNE_AUDIO_MINIAUDIO)
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#endif

#include <Dune/Audio/Output.hpp>

namespace dune {
namespace {
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);

bool ValidCapacity(std::size_t capacity) {
  return std::has_single_bit(capacity) && capacity <= (1u << 22);
}

#if defined(__APPLE__) || defined(DUNE_AUDIO_MINIAUDIO)
std::unexpected<Error> DeviceError() {
  return std::unexpected(Error{ ErrorCode::DeviceLost, "Audio output disconnected or stopped" });
}

struct Endpoint {
  AudioDeviceInfo info;
#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
  AudioDeviceID id{};
#else
  ma_device_id id{};
#endif
};

std::expected<Endpoint, Error> Select(std::expected<std::vector<Endpoint>, Error> endpoints,
                                      const AudioOutputConfig &config) {
  if (!endpoints) {
    return std::unexpected(endpoints.error());
  }

  const Endpoint *match = nullptr;
  for (const auto &current : *endpoints) {
    if (config.device ? current.info.name == *config.device : current.info.isDefault) {
      if (match) {
        return std::unexpected(Error{ ErrorCode::InvalidArgument, "Ambiguous output device name" });
      }
      match = &current;
    }
  }
  if (!match) {
    return std::unexpected(Error{ ErrorCode::Platform, "Requested audio device is unavailable" });
  }
  return *match;
}
#endif

#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
template <class T> bool Property(AudioObjectID object, AudioObjectPropertySelector key, T &value) {
  const AudioObjectPropertyAddress address{ key, kAudioObjectPropertyScopeGlobal,
                                            kAudioObjectPropertyElementMain };
  UInt32 size = sizeof(T);
  return AudioObjectGetPropertyData(object, &address, 0, nullptr, &size, &value) == noErr &&
         size == sizeof(T);
}

bool Alive(AudioDeviceID id) {
  UInt32 alive{};
  return Property(id, kAudioDevicePropertyDeviceIsAlive, alive) && alive;
}

std::string DeviceName(AudioDeviceID id) {
  CFStringRef name{};
  if (!Property(id, kAudioObjectPropertyName, name) || !name) {
    return {};
  }
  const std::unique_ptr<std::remove_pointer_t<CFStringRef>, decltype(&CFRelease)> owner(name, CFRelease);
  const auto size = CFStringGetMaximumSizeForEncoding(CFStringGetLength(name), kCFStringEncodingUTF8);
  if (size <= 0 || size > 65536) {
    return {};
  }

  std::string result(static_cast<std::size_t>(size) + 1, '\0');
  if (!CFStringGetCString(name, result.data(), size + 1, kCFStringEncodingUTF8)) {
    return {};
  }
  result.resize(result.find('\0'));
  return result;
}

std::expected<std::vector<Endpoint>, Error> Enumerate() {
  constexpr auto system = kAudioObjectSystemObject;
  const AudioObjectPropertyAddress devices{ kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal,
                                            kAudioObjectPropertyElementMain };
  UInt32 size{};
  if (AudioObjectGetPropertyDataSize(system, &devices, 0, nullptr, &size) != noErr ||
      size % sizeof(AudioDeviceID) != 0) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot query Core Audio devices" });
  }

  std::vector<AudioDeviceID> ids(size / sizeof(AudioDeviceID));
  if (size && AudioObjectGetPropertyData(system, &devices, 0, nullptr, &size, ids.data()) != noErr) {
    return std::unexpected(Error{ ErrorCode::Platform, "Core Audio device list changed" });
  }
  ids.resize(size / sizeof(AudioDeviceID));
  AudioDeviceID defaultDevice{};
  Property(system, kAudioHardwarePropertyDefaultOutputDevice, defaultDevice);

  const AudioObjectPropertyAddress streams{ kAudioDevicePropertyStreams, kAudioDevicePropertyScopeOutput,
                                            kAudioObjectPropertyElementMain };
  std::vector<Endpoint> result;
  for (const auto id : ids) {
    if (AudioObjectGetPropertyDataSize(id, &streams, 0, nullptr, &size) != noErr || !size || !Alive(id)) {
      continue;
    }
    auto name = DeviceName(id);
    if (!name.empty()) {
      result.push_back({ { std::move(name), id == defaultDevice }, id });
    }
  }
  return result;
}
#elif defined(DUNE_AUDIO_MINIAUDIO)
struct DeviceContext {
  ma_context native{};
  bool ready{ ma_context_init(nullptr, 0, nullptr, &native) == MA_SUCCESS };

  ~DeviceContext() {
    if (ready) {
      ma_context_uninit(&native);
    }
  }
};

std::expected<std::vector<Endpoint>, Error> Enumerate(DeviceContext &context) {
  ma_device_info *devices{};
  ma_uint32 count{};
  if (!context.ready ||
      ma_context_get_devices(&context.native, &devices, &count, nullptr, nullptr) != MA_SUCCESS) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot enumerate miniaudio devices" });
  }

  std::vector<Endpoint> result;
  for (ma_uint32 i = 0; i < count; ++i) {
    const auto &device = devices[i];
    result.push_back({ { device.name, device.isDefault != 0 }, device.id });
  }
  return result;
}
#endif
} // namespace

AudioBackend GetAudioBackend() noexcept {
#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
  return AudioBackend::CoreAudio;
#elif defined(DUNE_AUDIO_MINIAUDIO)
  return AudioBackend::Miniaudio;
#else
  return AudioBackend::Offline;
#endif
}

AudioFifo::AudioFifo(std::size_t capacity) : AudioFifo(capacity, 2) {}

AudioFifo::AudioFifo(std::size_t capacity, unsigned channels) : capacity(capacity), channels(channels) {
  if (!ValidCapacity(capacity) || StandardChannelLayout(channels).empty()) {
    throw std::invalid_argument("Invalid audio queue size or channel count");
  }
  samples.resize(capacity * channels);
}

std::size_t AudioFifo::Available() const noexcept {
  const auto count = written.load(std::memory_order_relaxed) - read.load(std::memory_order_acquire);
  return capacity - static_cast<std::size_t>(count);
}

std::size_t AudioFifo::Write(std::span<const StereoFrame> input) noexcept {
  const auto count = std::min(input.size(), Available());
  const auto start = written.load(std::memory_order_relaxed);
  for (std::size_t i = 0; i < count; ++i) {
    auto *frame = samples.data() + ((start + i) & (capacity - 1)) * channels;
    if (channels == 1) {
      frame[0] = 0.5f * input[i].left + 0.5f * input[i].right;
    } else {
      frame[0] = input[i].left;
      frame[1] = input[i].right;
      std::fill_n(frame + 2, channels - 2, 0.0f);
    }
  }
  // Release publishes completed samples. The consumer's release in Read
  // symmetrically publishes reusable slots without touching producer state.
  written.store(start + count, std::memory_order_release);
  return count;
}

std::size_t AudioFifo::WriteInterleaved(std::span<const float> input) noexcept {
  if (input.size() % channels) {
    return 0;
  }
  const auto count = std::min(input.size() / channels, Available());
  const auto start = written.load(std::memory_order_relaxed);
  const auto offset = static_cast<std::size_t>(start) & (capacity - 1);
  const auto first = std::min(count, capacity - offset) * channels;
  std::ranges::copy(input.first(first), samples.begin() + static_cast<std::ptrdiff_t>(offset * channels));
  std::ranges::copy(input.subspan(first, count * channels - first), samples.begin());
  written.store(start + count, std::memory_order_release);
  return count;
}

std::size_t AudioFifo::Read(std::span<StereoFrame> output) noexcept {
  const auto start = read.load(std::memory_order_relaxed);
  const auto pending = written.load(std::memory_order_acquire) - start;
  const auto count = std::min(output.size(), static_cast<std::size_t>(pending));
  const auto layout = StandardChannelLayout(channels);
  for (std::size_t i = 0; i < count; ++i) {
    output[i] = DownmixFrame(
        std::span{ samples }.subspan(((start + i) & (capacity - 1)) * channels, channels), layout);
  }
  read.store(start + count, std::memory_order_release);
  std::ranges::fill(output.subspan(count), StereoFrame{});
  return count;
}

std::size_t AudioFifo::ReadInterleaved(std::span<float> output) noexcept {
  if (output.size() % channels) {
    std::ranges::fill(output, 0.0f);
    return 0;
  }
  const auto start = read.load(std::memory_order_relaxed);
  const auto pending = written.load(std::memory_order_acquire) - start;
  const auto count = std::min(output.size() / channels, static_cast<std::size_t>(pending));
  const auto offset = static_cast<std::size_t>(start) & (capacity - 1);
  const auto first = std::min(count, capacity - offset) * channels;
  std::ranges::copy(std::span{ samples }.subspan(offset * channels, first), output.begin());
  std::ranges::copy(std::span{ samples }.first(count * channels - first), output.subspan(first).begin());
  read.store(start + count, std::memory_order_release);
  std::ranges::fill(output.subspan(count * channels), 0.0f);
  return count;
}

std::expected<std::vector<AudioDeviceInfo>, Error> AudioDevices() {
#if defined(__APPLE__) || defined(DUNE_AUDIO_MINIAUDIO)
#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
  auto endpoints = Enumerate();
#else
  DeviceContext context;
  auto endpoints = Enumerate(context);
#endif
  if (!endpoints) {
    return std::unexpected(endpoints.error());
  }

  std::vector<AudioDeviceInfo> result;
  for (auto &endpoint : *endpoints) {
    result.push_back(std::move(endpoint.info));
  }
  return result;
#else
  return std::unexpected(Error{ ErrorCode::Unsupported, "No audio output backend configured" });
#endif
}

struct AudioOutput::Device {
  AudioOutputConfig config;
  AudioDeviceInfo info;
  AudioFifo queue;
  unsigned channels;
  std::atomic<std::uint64_t> silent{};
  std::atomic<bool> failed{};

  explicit Device(const AudioOutputConfig &config)
      : config(config), queue(config.queueFrames, config.channels), channels(config.channels) {}

  void Render(float *destination, std::size_t frames) noexcept {
    const std::span samples{ destination, frames * channels };
    const auto actual = queue.ReadInterleaved(samples);
    if (actual < frames) {
      silent.fetch_add(frames - actual, std::memory_order_relaxed);
    }
    for (auto &value : samples.first(actual * channels)) {
      value = std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
    }
  }

#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
  AudioDeviceID id{};
  AudioUnit unit{};
  bool initialized{};
  bool started{};

  ~Device() {
    if (started) {
      AudioOutputUnitStop(unit);
    }
    if (initialized) {
      AudioUnitUninitialize(unit);
    }
    if (unit) {
      AudioComponentInstanceDispose(unit);
    }
  }

  static OSStatus Callback(void *context, AudioUnitRenderActionFlags *, const AudioTimeStamp *, UInt32,
                           UInt32 frames, AudioBufferList *output) noexcept {
    auto &device = *static_cast<Device *>(context);
    if (!output || output->mNumberBuffers != 1 || !output->mBuffers[0].mData ||
        output->mBuffers[0].mNumberChannels != device.channels ||
        output->mBuffers[0].mDataByteSize / sizeof(float) / device.channels < frames) {
      device.failed.store(true, std::memory_order_relaxed);
      return kAudio_ParamError;
    }
    device.Render(static_cast<float *>(output->mBuffers[0].mData), frames);
    return noErr;
  }

  std::expected<void, Error> Start(const AudioOutputConfig &config) {
    const auto endpoint = Select(Enumerate(), config);
    if (!endpoint) {
      return std::unexpected(endpoint.error());
    }
    info = endpoint->info;
    id = endpoint->id;
    const AudioComponentDescription description{ kAudioUnitType_Output, kAudioUnitSubType_HALOutput,
                                                 kAudioUnitManufacturer_Apple, 0, 0 };
    const auto component = AudioComponentFindNext(nullptr, &description);
    if (!component || AudioComponentInstanceNew(component, &unit) != noErr ||
        AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &id,
                             sizeof(id)) != noErr) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot bind Core Audio device" });
    }

    AudioStreamBasicDescription format{};
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    format.mSampleRate = config.sampleRate;
    format.mChannelsPerFrame = channels;
    format.mFramesPerPacket = 1;
    format.mBitsPerChannel = 32;
    format.mBytesPerFrame = format.mBytesPerPacket = channels * sizeof(float);
    if (AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &format,
                             sizeof(format)) != noErr) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Core Audio rejected output format" });
    }

    if (channels > 2) {
      AudioChannelLayout layout{};
      layout.mChannelLayoutTag = channels == 4 ? kAudioChannelLayoutTag_WAVE_4_0_B
                                               : (channels == 6 ? kAudioChannelLayoutTag_WAVE_5_1_B
                                                                : kAudioChannelLayoutTag_WAVE_7_1);
      if (AudioUnitSetProperty(unit, kAudioUnitProperty_AudioChannelLayout, kAudioUnitScope_Input, 0, &layout,
                               offsetof(AudioChannelLayout, mChannelDescriptions)) != noErr) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Core Audio rejected speaker layout" });
      }
    }
    AURenderCallbackStruct callback{ Callback, this };
    if (AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &callback,
                             sizeof(callback)) != noErr ||
        AudioUnitInitialize(unit) != noErr) {
      return std::unexpected(Error{ ErrorCode::Platform, "Core Audio output initialization failed" });
    }
    initialized = true;
    if (AudioOutputUnitStart(unit) != noErr) {
      return std::unexpected(Error{ ErrorCode::Platform, "Core Audio could not start playback" });
    }
    started = true;
    return {};
  }

  std::expected<void, Error> Check() const {
    UInt32 running{};
    UInt32 size = sizeof(running);
    if (failed.load(std::memory_order_relaxed) || !Alive(id) ||
        AudioUnitGetProperty(unit, kAudioOutputUnitProperty_IsRunning, kAudioUnitScope_Global, 0, &running,
                             &size) != noErr ||
        !running) {
      return DeviceError();
    }
    return {};
  }

#elif defined(DUNE_AUDIO_MINIAUDIO)
  DeviceContext context;
  ma_device native{};
  bool initialized{};

  ~Device() {
    if (initialized) {
      ma_device_uninit(&native);
    }
  }

  static void Callback(ma_device *native, void *output, const void *, ma_uint32 frames) noexcept {
    auto &device = *static_cast<Device *>(native->pUserData);
    if (!output) {
      device.failed.store(true, std::memory_order_relaxed);
      return;
    }
    device.Render(static_cast<float *>(output), frames);
  }

  static void Notify(const ma_device_notification *notification) noexcept {
    const auto type = notification->type;
    if (type == ma_device_notification_type_stopped || type == ma_device_notification_type_rerouted ||
        type == ma_device_notification_type_interruption_began) {
      auto &self = *static_cast<Device *>(notification->pDevice->pUserData);
      self.failed.store(true, std::memory_order_relaxed);
    }
  }

  std::expected<void, Error> Start(const AudioOutputConfig &config) {
    const auto endpoint = Select(Enumerate(context), config);
    if (!endpoint) {
      return std::unexpected(endpoint.error());
    }
    info = endpoint->info;
    auto settings = ma_device_config_init(ma_device_type_playback);
    std::array<ma_channel, 8> speakers{ MA_CHANNEL_FRONT_LEFT,   MA_CHANNEL_FRONT_RIGHT,
                                        MA_CHANNEL_FRONT_CENTER, MA_CHANNEL_LFE,
                                        MA_CHANNEL_BACK_LEFT,    MA_CHANNEL_BACK_RIGHT,
                                        MA_CHANNEL_SIDE_LEFT,    MA_CHANNEL_SIDE_RIGHT };
    if (channels == 4) {
      speakers[2] = MA_CHANNEL_BACK_LEFT;
      speakers[3] = MA_CHANNEL_BACK_RIGHT;
    }
    if (channels > 2) {
      settings.playback.pChannelMap = speakers.data();
    }
    settings.notificationCallback = Notify;
    settings.playback.pDeviceID = &endpoint->id;
    settings.playback.format = ma_format_f32;
    settings.playback.channels = channels;
    settings.sampleRate = config.sampleRate;
    settings.dataCallback = Callback;
    settings.pUserData = this;
    if (ma_device_init(&context.native, &settings, &native) != MA_SUCCESS) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot initialize miniaudio output" });
    }
    initialized = true;
    if (ma_device_start(&native) != MA_SUCCESS) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot start miniaudio output" });
    }
    return {};
  }

  std::expected<void, Error> Check() const {
    if (failed.load(std::memory_order_relaxed) || !ma_device_is_started(&native)) {
      return DeviceError();
    }
    return {};
  }
#else
  std::expected<void, Error> Start(const AudioOutputConfig &) {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No audio output backend configured" });
  }
  std::expected<void, Error> Check() const {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No audio output backend configured" });
  }
#endif
};

AudioOutput::AudioOutput(std::unique_ptr<Device> device) : device(std::move(device)) {}
AudioOutput::AudioOutput(AudioOutput &&) noexcept = default;
AudioOutput &AudioOutput::operator=(AudioOutput &&) noexcept = default;
AudioOutput::~AudioOutput() = default;

std::expected<AudioOutput, Error> AudioOutput::Open(const AudioOutputConfig &config) {
  const auto channels = config.channels;
  if (config.sampleRate < 8000 || config.sampleRate > 384000 ||
      (channels != 1 && channels != 2 && channels != 4 && channels != 6 && channels != 8) ||
      !ValidCapacity(config.queueFrames)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid audio output configuration" });
  }

  auto device = std::make_unique<Device>(config);
  if (auto result = device->Start(config); !result) {
    return std::unexpected(result.error());
  }
  return AudioOutput{ std::move(device) };
}

std::size_t AudioOutput::Available() const noexcept {
  return device->queue.Available();
}

std::size_t AudioOutput::Write(std::span<const StereoFrame> frames) noexcept {
  return device->queue.Write(frames);
}

std::size_t AudioOutput::WriteInterleaved(std::span<const float> samples) noexcept {
  return device->queue.WriteInterleaved(samples);
}
const AudioDeviceInfo &AudioOutput::Info() const noexcept {
  return device->info;
}
std::expected<void, Error> AudioOutput::Reopen() {
  return Reopen(device->config);
}
std::expected<void, Error> AudioOutput::Reopen(const AudioOutputConfig &config) {
  auto replacement = Open(config);
  if (!replacement) {
    return std::unexpected(replacement.error());
  }
  device.swap(replacement->device);
  return {};
}

std::uint64_t AudioOutput::SilentFrames() const noexcept {
  return device->silent.load(std::memory_order_relaxed);
}

std::expected<void, Error> AudioOutput::Check() const {
  return device->Check();
}
} // namespace dune

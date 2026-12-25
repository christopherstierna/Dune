#include "AudioEndpoints.hpp"
#include "CaptureQueue.hpp"
#include "DeviceSelection.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <utility>

#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
#include <CoreAudio/HostTime.h>
#endif

namespace dune {
namespace {
std::unexpected<Error> LostInput() {
  return std::unexpected(Error{ ErrorCode::DeviceLost, "Audio input disconnected or stopped" });
}
} // namespace

struct AudioInput::Device {
  AudioInputConfig config;
  AudioDeviceInfo info;
  detail::CaptureQueue queue;

  explicit Device(const AudioInputConfig &parameters) : config(parameters), queue(parameters) {}

#if defined(__APPLE__) && !defined(DUNE_AUDIO_MINIAUDIO)
  AudioDeviceID id{};
  AudioUnit unit{};
  bool initialized{};
  bool started{};
  std::vector<float> scratch;
  double nextSample{};
  bool haveSample{};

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

  static OSStatus Callback(void *context, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *stamp,
                           UInt32, UInt32 frames, AudioBufferList *) noexcept {
    auto &device = *static_cast<Device *>(context);
    if (!frames) {
      return noErr;
    }
    const auto channels = device.config.channels;
    if (!stamp || frames > device.scratch.size() / channels) {
      device.queue.Fail();
      return kAudio_ParamError;
    }
    const auto bytes = static_cast<UInt32>(frames * channels * sizeof(float));
    AudioBufferList buffers{ 1, { { channels, bytes, device.scratch.data() } } };
    const auto status = AudioUnitRender(device.unit, flags, stamp, 1, frames, &buffers);
    if (status != noErr || buffers.mNumberBuffers != 1 || buffers.mBuffers[0].mDataByteSize < bytes ||
        !buffers.mBuffers[0].mData || buffers.mBuffers[0].mNumberChannels != channels) {
      device.queue.Fail();
      return status != noErr ? status : kAudio_ParamError;
    }

    // Map host ticks to Core's monotonic clock using an adjacent sample of both
    // clocks. They need not have the same epoch. Reject implausible host times.
    const auto host = AudioGetCurrentHostTime();
    const auto now = Clock::now();
    auto first = now - detail::FrameTime(frames, device.config.sampleRate);
    bool estimated = true;
    if ((stamp->mFlags & kAudioTimeStampHostTimeValid) && stamp->mHostTime <= host) {
      const auto age = AudioConvertHostTimeToNanos(host - stamp->mHostTime);
      if (age <= 10000000000ULL) {
        first = now - std::chrono::nanoseconds{ static_cast<std::int64_t>(age) };
        estimated = false;
      }
    }
    const bool sampleTime =
        (stamp->mFlags & kAudioTimeStampSampleTimeValid) && std::isfinite(stamp->mSampleTime);
    const double gap = sampleTime && device.haveSample ? stamp->mSampleTime - device.nextSample : 0.;
    const bool reset = std::abs(gap) > .5;
    // A short positive jump gives a usable gap count. A large clock jump
    // might be a reset, so flag it without inventing a duration.
    const auto skipped =
        gap > .5 && gap <= device.config.sampleRate ? static_cast<std::uint64_t>(gap + .5) : 0;
    device.haveSample = sampleTime;
    if (sampleTime) {
      device.nextSample = stamp->mSampleTime + frames;
    }
    device.queue.Publish({ static_cast<const float *>(buffers.mBuffers[0].mData), frames * channels }, first,
                         estimated, reset, skipped);
    return noErr;
  }

  std::expected<void, Error> Start() {
    auto endpoint = detail::SelectEndpoint(detail::EnumerateAudio(true), config);
    if (!endpoint) {
      return std::unexpected(endpoint.error());
    }
    if (auto permission = detail::AuthorizeMicrophone(); !permission) {
      return permission;
    }
    // A permission prompt can outlive the selected endpoint. Resolve its UID
    // again to guard against a stale HAL object ID being reused during the wait.
    auto pinned = config;
    pinned.device.reset();
    pinned.deviceId = endpoint->info.id;
    endpoint = detail::SelectEndpoint(detail::EnumerateAudio(true), pinned);
    if (!endpoint) {
      return std::unexpected(endpoint.error());
    }
    info = std::move(endpoint->info);
    id = endpoint->id;
    const AudioComponentDescription description{ kAudioUnitType_Output, kAudioUnitSubType_HALOutput,
                                                 kAudioUnitManufacturer_Apple, 0, 0 };
    const auto component = AudioComponentFindNext(nullptr, &description);
    UInt32 enabled = 1, disabled = 0;
    if (!component || AudioComponentInstanceNew(component, &unit) != noErr ||
        AudioUnitSetProperty(unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, &enabled,
                             sizeof(enabled)) != noErr ||
        AudioUnitSetProperty(unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &disabled,
                             sizeof(disabled)) != noErr ||
        AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0, &id,
                             sizeof(id)) != noErr) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot bind Core Audio input" });
    }

    // AUHAL requires the device rate on input. Never change system-wide device settings.
    AudioStreamBasicDescription hardware{};
    UInt32 size = sizeof(hardware);
    if (AudioUnitGetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 1, &hardware,
                             &size) != noErr) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot read Core Audio input format" });
    }
    if (hardware.mSampleRate != config.sampleRate) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Core Audio input requires its current rate of " +
                                                                std::to_string(hardware.mSampleRate) +
                                                                " Hz" });
    }
    const auto channels = config.channels;
    if (hardware.mChannelsPerFrame < channels) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Core Audio input has too few channels" });
    }
    AudioStreamBasicDescription format{};
    format.mFormatID = kAudioFormatLinearPCM;
    format.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    format.mSampleRate = config.sampleRate;
    format.mChannelsPerFrame = channels;
    format.mFramesPerPacket = 1;
    format.mBitsPerChannel = 32;
    format.mBytesPerFrame = format.mBytesPerPacket = channels * sizeof(float);
    if (AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, &format,
                             sizeof(format)) != noErr) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Core Audio rejected input format" });
    }
    if (channels < hardware.mChannelsPerFrame) {
      // Capture the first N hardware inputs. In particular, mono uses input 1.
      const SInt32 map[]{ 0, 1, 2, 3, 4, 5, 6, 7 };
      if (AudioUnitSetProperty(unit, kAudioOutputUnitProperty_ChannelMap, kAudioUnitScope_Output, 1, map,
                               channels * sizeof(SInt32)) != noErr) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Core Audio rejected input channel mapping" });
      }
    }
    if (channels > 2) {
      AudioChannelLayout layout{};
      layout.mChannelLayoutTag = channels == 4 ? kAudioChannelLayoutTag_WAVE_4_0_B
                                               : (channels == 6 ? kAudioChannelLayoutTag_WAVE_5_1_B
                                                                : kAudioChannelLayoutTag_WAVE_7_1);
      if (AudioUnitSetProperty(unit, kAudioUnitProperty_AudioChannelLayout, kAudioUnitScope_Output, 1,
                               &layout, offsetof(AudioChannelLayout, mChannelDescriptions)) != noErr) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Core Audio rejected input channel layout" });
      }
    }
    AURenderCallbackStruct callback{ Callback, this };
    if (AudioUnitSetProperty(unit, kAudioOutputUnitProperty_SetInputCallback, kAudioUnitScope_Global, 0,
                             &callback, sizeof(callback)) != noErr ||
        AudioUnitInitialize(unit) != noErr) {
      return std::unexpected(Error{ ErrorCode::Platform, "Core Audio input initialization failed" });
    }
    initialized = true;
    UInt32 maximum{};
    size = sizeof(maximum);
    if (AudioUnitGetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0,
                             &maximum, &size) != noErr ||
        !maximum || maximum > 65536) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Unsupported Core Audio callback size" });
    }
    scratch.resize(maximum * channels);
    if (AudioOutputUnitStart(unit) != noErr) {
      return std::unexpected(
          Error{ ErrorCode::Platform, "Cannot start Core Audio input. Check device availability" });
    }
    started = true;
    return {};
  }

  std::expected<void, Error> Check() const {
    UInt32 running{};
    UInt32 size = sizeof(running);
    if (queue.Failed() || !detail::AudioDeviceAlive(id) ||
        AudioUnitGetProperty(unit, kAudioOutputUnitProperty_IsRunning, kAudioUnitScope_Global, 0, &running,
                             &size) != noErr ||
        !running) {
      return LostInput();
    }
    return {};
  }
#elif defined(DUNE_AUDIO_MINIAUDIO)
  detail::DeviceContext context;
  ma_device native{};
  bool initialized{};

  ~Device() {
    if (initialized) {
      ma_device_uninit(&native);
    }
  }

  static void Callback(ma_device *native, void *, const void *input, ma_uint32 frames) noexcept {
    auto &device = *static_cast<Device *>(native->pUserData);
    if (!frames || device.queue.Failed()) {
      return;
    }
    if (!input) {
      device.queue.Fail();
      return;
    }
    const auto count = static_cast<std::size_t>(frames) * device.config.channels;
    const auto first = Clock::now() - detail::FrameTime(frames, device.config.sampleRate);
    device.queue.Publish({ static_cast<const float *>(input), count }, first, true);
  }

  static void Notify(const ma_device_notification *notification) noexcept {
    const auto type = notification->type;
    if (type == ma_device_notification_type_stopped || type == ma_device_notification_type_rerouted ||
        type == ma_device_notification_type_interruption_began) {
      auto &self = *static_cast<Device *>(notification->pDevice->pUserData);
      self.queue.Fail();
    }
  }

  std::expected<void, Error> Start() {
    auto endpoint = detail::SelectEndpoint(detail::EnumerateAudio(context, true, false), config);
    if (!endpoint) {
      return std::unexpected(endpoint.error());
    }
#ifdef __APPLE__
    if (auto permission = detail::AuthorizeMicrophone(); !permission) {
      return permission;
    }
#endif
    info = std::move(endpoint->info);
    auto settings = ma_device_config_init(ma_device_type_capture);
    std::array<ma_channel, 8> speakers{ MA_CHANNEL_FRONT_LEFT,   MA_CHANNEL_FRONT_RIGHT,
                                        MA_CHANNEL_FRONT_CENTER, MA_CHANNEL_LFE,
                                        MA_CHANNEL_BACK_LEFT,    MA_CHANNEL_BACK_RIGHT,
                                        MA_CHANNEL_SIDE_LEFT,    MA_CHANNEL_SIDE_RIGHT };
    if (config.channels == 4) {
      speakers[2] = MA_CHANNEL_BACK_LEFT;
      speakers[3] = MA_CHANNEL_BACK_RIGHT;
    }
    if (config.channels > 2) {
      settings.capture.pChannelMap = speakers.data();
    }
    settings.notificationCallback = Notify;
    settings.capture.pDeviceID = &endpoint->id;
    settings.capture.format = ma_format_f32;
    settings.capture.channels = config.channels;
    settings.sampleRate = config.sampleRate;
    settings.dataCallback = Callback;
    settings.pUserData = this;
    if (ma_device_init(&context.native, &settings, &native) != MA_SUCCESS) {
      return std::unexpected(
          Error{ ErrorCode::Platform, "Cannot initialize miniaudio input. Check format and access" });
    }
    initialized = true;
    if (ma_device_start(&native) != MA_SUCCESS) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot start miniaudio input" });
    }
    return {};
  }

  std::expected<void, Error> Check() const {
    if (queue.Failed() || !ma_device_is_started(&native)) {
      return LostInput();
    }
    return {};
  }
#else
  std::expected<void, Error> Start() {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No audio input backend configured" });
  }
  std::expected<void, Error> Check() const {
    return std::unexpected(Error{ ErrorCode::Unsupported, "No audio input backend configured" });
  }
#endif
};

AudioInput::AudioInput(std::unique_ptr<Device> device) : device(std::move(device)) {}
AudioInput::AudioInput(AudioInput &&) noexcept = default;
AudioInput &AudioInput::operator=(AudioInput &&) noexcept = default;
AudioInput::~AudioInput() = default;

std::expected<AudioInput, Error> AudioInput::Open(const AudioInputConfig &config) {
  const auto channels = config.channels;
  if (config.sampleRate < 8000 || config.sampleRate > 384000 ||
      (channels != 1 && channels != 2 && channels != 4 && channels != 6 && channels != 8) ||
      !std::has_single_bit(config.queueFrames) || config.queueFrames > (1u << 20) ||
      !detail::ValidSelector(config)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid audio input configuration" });
  }
  auto device = std::make_unique<Device>(config);
  if (auto result = device->Start(); !result) {
    return std::unexpected(result.error());
  }
  detail::PinEndpoint(device->config, device->info);
  return AudioInput{ std::move(device) };
}

std::expected<AudioInputBlock, Error> AudioInput::ReadInterleaved(std::span<float> samples) {
  return device->queue.Read(samples);
}
std::size_t AudioInput::Available() const noexcept {
  return device->queue.Available();
}
std::uint64_t AudioInput::OverrunFrames() const noexcept {
  return device->queue.OverrunFrames();
}
unsigned AudioInput::SampleRate() const noexcept {
  return device->config.sampleRate;
}
unsigned AudioInput::Channels() const noexcept {
  return device->config.channels;
}
const AudioDeviceInfo &AudioInput::Info() const noexcept {
  return device->info;
}
std::expected<void, Error> AudioInput::Check() const {
  return device->Check();
}
std::expected<void, Error> AudioInput::Reopen() {
  return Reopen(device->config);
}
std::expected<void, Error> AudioInput::Reopen(const AudioInputConfig &config) {
  auto replacement = Open(config);
  if (!replacement) {
    return std::unexpected(replacement.error());
  }
  device.swap(replacement->device);
  return {};
}
} // namespace dune

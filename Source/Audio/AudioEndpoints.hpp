#pragma once

#include <Dune/Audio/Output.hpp>

#if defined(DUNE_AUDIO_MINIAUDIO)
#include <miniaudio.h>
#elif defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>
#endif

namespace dune::detail {
#ifdef __APPLE__
std::expected<void, Error> AuthorizeMicrophone();
#endif

#if defined(DUNE_AUDIO_MINIAUDIO)
struct DeviceContext {
  ma_context native{};
  bool ready{ ma_context_init(nullptr, 0, nullptr, &native) == MA_SUCCESS };

  ~DeviceContext() {
    if (ready) {
      ma_context_uninit(&native);
    }
  }
};
struct AudioEndpoint {
  AudioDeviceInfo info;
  ma_device_id id;
};
std::expected<std::vector<AudioEndpoint>, Error> EnumerateAudio(DeviceContext &context, bool input,
                                                                bool formats);
#elif defined(__APPLE__)
struct AudioEndpoint {
  AudioDeviceInfo info;
  AudioDeviceID id{};
};
bool AudioDeviceAlive(AudioDeviceID id);
std::expected<std::vector<AudioEndpoint>, Error> EnumerateAudio(bool input);
#endif
} // namespace dune::detail

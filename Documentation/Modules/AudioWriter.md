# Export audio

Link `Dune::Audio` and include [`<Dune/Audio/Writer.hpp>`](../../Include/Dune/Audio/Writer.hpp). Export works with offline PCM. No microphone, speaker or window is needed. See the [API reference](../Reference/Audio/Writer.md), [audio guide](Audio.md) and [recorder](../../Examples/Audio/Recorder.cpp).

## Save a clip

Run the [offline export example](../../Examples/Audio/Export.cpp) to render an impulse with a delay, save one second of stereo audio and reopen it. Each command replaces its destination.

```sh
cmake --preset audio
cmake --build --preset audio --target DuneAudioExport
Build/Presets/audio/Examples/DuneAudioExport Build/Echo.wav
Build/Presets/audio/Examples/DuneAudioExport Build/Echo.flac
```

Expect 48,000 frames at 48 kHz. The example chooses a format from the extension. The library uses the argument to `SaveAudio` or `SaveWav` regardless of the path suffix.

```cpp
#include <iostream>
#include <Dune/Audio/Writer.hpp>

int main() {
  dune::AudioBuffer pulse{ 48000, { { .5f, -.25f }, { 0, 0 } } };
  auto result = dune::SaveWav(pulse, "Pulse.wav", dune::WaveEncoding::Pcm24);
  if (!result) {
    std::cerr << result.error().Message() << '\n';
    return 1;
  }
}
```

## Stream a WAVE file

Use [AudioWriter](../Reference/Audio/Writer.md#audiowriter) on a control or file thread. Feed it interleaved floats from [AudioInput](Audio.md#audio-input) or stereo frames from a mixer. Call `Finalize()` explicitly so the writer can report any error updating the header or closing the file.

```cpp
#include <array>
#include <Dune/Audio/Writer.hpp>

int main() {
  auto file = dune::AudioWriter::Open("Blocks.wav", {
    .sampleRate = 48000, .channels = 1, .encoding = dune::WaveEncoding::Float32
  });
  if (!file) {
    return 1;
  }
  std::array<float, 480> block{};
  for (int i = 0; i < 100; ++i) {
    if (!file->WriteInterleaved(block)) {
      return 1;
    }
  }
  return file->Finalize() ? 0 : 1;
}
```

* `Open` validates the path, rate, channel count and encoding before creating or truncating a seekable file. Supply one to eight channels in [standard order](Audio.md#channel-layouts), at 8,000 to 384,000 Hz. Multichannel WAVE uses an explicit speaker mask.
* `Write` accepts stereo frames in a two-channel file. `WriteInterleaved` expects a sample count divisible by the channel count. Neither accepts nonfinite values. Invalid input leaves the writer usable. One successful call appends all requested frames. `FrameCount()` counts frames, including all channels together.
* PCM16 and PCM24 round to the nearest signed integer, half away from zero, and clamp to the representable range. Float32 preserves finite headroom. There is no dither or resampling. Encoding uses a fixed 12 KiB scratch block. An append exceeding the 32-bit RIFF extent, including headers and padding, returns `LimitExceeded` before writing any part of it. Finalize and start a new file to continue.
* Finalization requires at least one frame. It adds any odd-byte pad, patches the size fields and closes the file. I/O failure leaves the writer closed and can leave an incomplete file. Destruction alone closes the handle without completing the header. Use a disposable destination when replacing valuable material.

## Other encoders

Call `SupportsAudioEncoding(format)` before `SaveAudio(buffer, path, format)`. The result describes compiled output support. Check the save result for format or I/O errors. [Decoding capabilities](Audio.md#file-and-device-backends) are independent.

| AudioFormat | Encoder | Whole-buffer behavior |
| --- | --- | --- |
| Wave | Built into Audio | Signed 16-bit stereo. Use `SaveWav` for 24-bit or floating-point samples. |
| Flac | Built into Audio | Quantizes to signed 16-bit stereo before lossless encoding. The [writer](../../Source/Audio/Encode.cpp) uses [FLAC constant and verbatim subframes](https://www.rfc-editor.org/rfc/rfc9639.html#section-9.2). Varying signals can be as large as PCM. Rates above 65,535 Hz must be multiples of 10 Hz. |
| Vorbis | libogg and libvorbisenc | Stereo Ogg Vorbis at the original rate and quality 0.4 if the encoder accepts the rate. |
| Opus | libogg and libopus | Stereo at 48 kHz with 20 ms packets and [pre-skip and end trimming](https://www.rfc-editor.org/rfc/rfc7845.html#section-4). Use `buffer.Resampled(48000)` first for other rates. |
| Mp3 | Unavailable | Returns `Unsupported` before opening the file. |

## Record five seconds

Build `DuneAudioRecorder` in the audio preset. With no arguments the example prints usage and exits. Run `Build/Presets/audio/Examples/DuneAudioRecorder --record Build/Take.wav` only when ready to record. Optionally append an exact input ID from [DuneAudioDevices](../../Examples/Audio/Devices.cpp). The recorder opens the input first, writes mono 24-bit WAVE, reports gaps and counts dropped frames. It writes received samples consecutively without inserting silence for losses. A timeout can leave a shorter file. See [permission and device requirements](Audio.md#audio-input).

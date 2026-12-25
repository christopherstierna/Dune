# Audio

Configure with `-DDUNE_AUDIO=ON`, link `Dune::Audio` and include `<Dune/Audio.hpp>`. The module depends on Core. Windows and Linux builds [require miniaudio](../Guides/Build.md#automatic-backend-selection) for decoding, playback and capture. macOS uses AudioToolbox and Core Audio. It can render to memory without a window or sound device. See [architecture](../Architecture/Overview.md) and [the public declarations](../../Include/Dune/Audio/).

## Choose a data path

| Use case | Entry point | Owner and lifetime |
| --- | --- | --- |
| Short clips, waveform analysis | `ImportAudio(path, limits)`, memory span or stream | `AudioBuffer` shares immutable stereo samples. A `Sound` retains them independently. |
| Long files | `AudioStream::Open(path)` | The stream owns its open file and decoder until destruction. Move transfers ownership. |
| Streamed mixer voice | `bus.AddStream(std::move(stream), capacity)` | The bus owns the voice, decoder and a fixed queue of source frames. Call `voice.Refill()` between blocks. |
| Procedural audio | `AudioBuffer(rate, std::move(frames))` | Frames are validated once at construction. |
| Offline rendering | `AudioMixer::Render(block)` | The caller owns the destination span. Render replaces each frame. |
| Manually decoded input | `stream.Read(block)` followed by `mixer.MixInto(block.first(count))` | Prefilled input is added before master effects at the mixer's rate. |
| [Microphone](#audio-input) | `AudioInput::Open(config)`, then `ReadInterleaved(samples)` | A move-only endpoint owns the capture queue. The caller supplies the destination. |
| [Device changes](#device-discovery-and-hotplug) | `AudioDeviceMonitor::Refresh()` | A control thread polls snapshots and decides when to reopen. |
| [Audio export](AudioWriter.md) | `SaveWav` or `AudioWriter` | Write a complete buffer or stream blocks and finalize outside the callback. |
| Playback | `AudioOutput::Open(config)`, then `Write(block)` | The endpoint copies the accepted prefix and owns its queue and native device. |
| External playback API | `AudioFifo` | One producer writes, one consumer reads. Stop both before destroying it. |

Here is a short offline mix. Both voices may use the same PCM. No file or playback backend is required.

```cpp
#include <array>

#include <Dune/Audio.hpp>

int main() {
  dune::AudioMixer mixer{ 48000 };
  auto &group = mixer.CreateBus();
  const dune::AudioBuffer pulse{ 48000, { { 1, 1 }, { 0, 0 } } };

  auto &left = group.AddSound(pulse);
  auto &right = group.AddSound(pulse);
  left.SetPan(-1);
  right.SetPan(1);
  right.SetGain(0.25f);
  left.Play();
  right.Play();

  std::array<dune::StereoFrame, 128> block;
  mixer.Render(block);
  return block.front().right == 0.25f && left.TakeCompletion() ? 0 : 1;
}
```

See [OfflineMix](../../Examples/Audio/OfflineMix.cpp) for editable environments, and [StreamPlayback](../../Examples/Audio/StreamPlayback.cpp) for bounded playback with device and file errors. Build the examples with `DUNE_BUILD_EXAMPLES=ON`. The streaming executable takes a file path.

## Streamed voices

Move an open `AudioStream` into `AudioBus::AddStream` to use the same `Sound` controls, routing, crossfades and effects as a resident clip. Open each independent voice separately. Each starts stopped at frame zero. Removing the sound or bus closes the file.

The following function renders the first block of a track without opening a device. For continued playback, repeat the refill and render calls while the voice is playing.

```cpp
#include <array>
#include <expected>
#include <utility>

#include <Dune/Audio.hpp>

std::expected<std::array<dune::StereoFrame, 512>, dune::Error>
FirstBlock(dune::AudioStream file) {
  dune::AudioMixer mixer{ file.SampleRate() };
  auto &voice = mixer.CreateBus().AddStream(std::move(file));
  voice.Play();
  if (auto result = voice.Refill(); !result) {
    return std::unexpected(result.error());
  }
  std::array<dune::StereoFrame, 512> block;
  mixer.Render(block);
  return block;
}
```

* By default `Refill` performs synchronous decoding and deferred seeks. Call it for each streaming voice on the mixer thread between blocks. Keep disk access and decoder work outside device callbacks. With [background decoding](#background-decoding) enabled the call polls the worker and transfers ready samples.
* Capacity is 2 to 4,194,304 source frames, default 4,096 (32 KiB of stereo floats). Allow at least `ceil(blockFrames × sourceRate / mixerRate × speed × Doppler)` frames plus one for linear or 16 for windowed-sinc interpolation. A complete loop can repeat from the ring indefinitely.
* When input runs short, the voice contributes silence and freezes its cursor, gain ramp and inserts until the next refill. `Playing()` stays true. Other voices, bus effects and master processing continue. Natural end triggers `TakeCompletion()` once. For compressed tracks, the next refill may first detect EOF after a large playback step.
* Refill after seeking, setting or clearing the loop, stopping and restarting, or replaying a finished track. The logical cursor changes immediately. These operations discard prefetched samples. Pause preserves them. PCM bounds are checked up front. Compressed loops and seeks depend on decoder accuracy. A loop that reaches premature EOF fails during refill. On a decoder error, the voice stops without a completion event. Remove it and reopen the file.

### Background decoding

Call `StartBackgroundDecoding()` on a streamed `Sound` between blocks. It starts one worker and reserves a second block as large as the original queue. For a default stream that makes 64 KiB of PCM plus thread and codec state. During playback keep calling `Refill()` on the control thread to poll the worker. A successful zero count means the block may still be pending. Use `ReadyFrames()` for a conservative estimate of **output** frames including interpolation lookahead, and `Playing()` or `TakeCompletion()` to distinguish starvation from EOF. The [player](../../Examples/Audio/StreamPlayback.cpp) uses this pattern.

The worker owns the decoder while active. It reads at most 1,024 source frames per call, checks cancellation between calls and publishes one immutable block. A seek, loop edit or stop invalidates pending work. `UnderrunFrames()` counts voice starvation across the life of the sound. `StopBackgroundDecoding()` joins the worker and discards prefetched PCM, retaining the current playback cursor for the next synchronous refill. A large playback step that skips past an unknown compressed length still completes naturally after a worker switch. Explicit seeks remain subject to decoder validation. Shutdown, voice removal and bus destruction can wait for an in-progress codec operation. Keep them outside callbacks.

### Resampling

At normal speed with no Doppler shift, the mixer keeps an exact count of whole frames and the fraction left over after converting sample rates. For example, 44,100 frames at 44.1 kHz finish after exactly 48,000 output frames at 48 kHz.

The default voice uses linear interpolation. Set `voice.SetResampling(dune::ResamplingMode::WindowedSinc)` for a normalized 32-tap Blackman-windowed filter. It uses 128 interpolated phases, reduces cutoff above unity step and requires at least 17 stream slots. Coefficients are prepared on the control thread when the playback rate changes. Both modes interpolate across the loop boundary. The filter holds endpoint samples beyond a finite clip and restarts its history after a seek or a playback step that skips the entire available queue. Very large rate changes can still alias.

`AudioBuffer::Resampled(rate)` defaults to windowed sinc for offline conversion. It rounds the output length up to a whole frame and shares storage at the same rate. The default budget is 16,777,216 output frames. Pass a third argument to change it.

## Mixer and signal flow

```text
AudioBuffer or prefilled stream → Sound cursor / interpolation → inserts → gain and pan
          → AudioBus sum → inserts → bus gain ──┬───────────────┐
                                               └→ send gain    │
                           all sends → SendEffects ────────────┤
                  optional prefilled track via MixInto ────────┤
                                                master sum ←───┘
                                           → inserts → gain / mute
                                           → destination frames
```

* `StereoFrame` holds one left and one right float sample. Nominal full scale is ±1. Offline summing allows headroom. The device clips to ±1, silences nonfinite samples and averages channels for mono. Linear gain 1 is unity. Use `std::pow(10.0f, decibels / 20.0f)` to convert a dB gain. Pan is linear balance in [-1,1]. Center preserves both channels.
* Configure the graph on one thread. A mixer owns buses and each bus owns its sounds. Adding siblings preserves references. Removing a sound, removing its bus or destroying the mixer invalidates affected references. Remove finished voices once their tails have drained. Costs scale with active and retained voices and processors.
* `Play` starts or resumes. `Pause` freezes cursor, fade and sound insert history. `Stop` rewinds, cancels fading and resets per-sound effects. Shared bus and master histories remain. Naturally finished voices feed silence to their inserts so a reverb can continue. Call `EffectChain::Reset()` to clear history without removing processors. `TakeCompletion()` consumes a pending natural end event, coalescing any missed completions. Completion measures source exhaustion before device latency and effect tails.
* Source positions and loops use source frames. `SetLoop(dune::LoopRegion{ begin, end })` plays the intro then repeats [begin,end). Set `std::nullopt` to exit looping. Speed, semitone pitch and Doppler change duration together. Choose a [resampling mode](#resampling) between blocks. There is no independent time stretch.
* Fades count **output** frames. The first frame uses the current gain. After N frames the target is reached. `Crossfade` leaves the old cursor running silently, allowing explicit stop or removal afterward. Muting the master continues playback.
* Effect chains run in append order. `SetMix(index, wet, bypass)` controls a linear dry/wet blend. Wet 0 still updates processor state. Bypass freezes it. A send routes an extra copy after bus gain. Use fully wet processors on `SendEffects()` for a dedicated return, since an empty send chain adds another dry copy.
* `AudioDelay` is a feedback echo. `AudioReverb` sums four asymmetric feedback combs per side. `AudioChorus` uses complementary sinusoidal delay modulation. For flanging start with `AudioChorus{ 0.003f, 0.002f, 0.3f, 0.6f }` at 50% wet. Filters are second-order biquads, including a peaking EQ. Compression links channels. The limiter hard clips and distortion uses soft saturation. `EnvironmentEffects` returns editable settings for seven acoustic presets.

## Spatial units

`Spatialize(listener, source)` returns a `SpatialMix` to pass to `Sound::SetSpatialization` whenever the scene changes. The default listener faces −Z, with +Y up and +X right. For 2D use positions in the XY plane. Use meters, meters per second and full cone angles in radians. A source at the listener receives unity gain, centered balance and unity Doppler. Invalid geometry or an unknown attenuation model throws even when the positions coincide.

Distance is clamped between the reference radius r and maximum R. With distance d and rolloff k the inverse gain is r/(r+k(d−r)), linear is max(0,1−k(d−r)/(R−r)), exponential is (d/r) raised to −k. Cone attenuation multiplies distance gain. Radial listener and source velocities affect playback rate assuming a sound speed of 343 m/s, bounded to avoid singularities. The stereo model provides horizontal balance without HRTF processing.

## File and device backends

Query `GetAudioBackend()` without opening a device.

| Build | File decoding | Playback and capture | Verification |
| --- | --- | --- | --- |
| macOS | AudioToolbox, PCM WAVE, native FLAC, MP3 and Ogg Opus subject to installed codec support | Core Audio HAL output and input | WAVE, FLAC, MP3 and Ogg Opus file, memory, buffered stream and incremental reads passed on arm64. Queued playback of silence passed. |
| Linux or Windows | miniaudio, WAVE, FLAC, MP3 | miniaudio playback and capture | The same adapter passed the corpus and a silent output check on macOS. Windows and Linux native checks are pending. |
| Optional Xiph packages on any host | Ogg Vorbis with vorbisfile and Ogg Opus with opusfile | Independent of playback | Both passed the pulse corpus, per-channel checks and repeated seeks on arm64 macOS. |

Import and stream opening return `std::expected`. Inspect `error().Code()` and `error().Message()` for I/O, invalid data, resource limits or unsupported formats. The importer accepts one through eight channels at integer 8–384 kHz subject to codec support. `AudioStream::Format()` reports the detected format. `FrameCount()` is the frame estimate at open or zero for unknown length. Opus decodes at 48 kHz. System Vorbis is deliberately excluded after a decoder lost initial samples. RF64 and arbitrary containers are unavailable. Compressed seek accuracy and end-of-stream padding depend on the decoder. A restricted process may lack access to system codecs even if PCM works.

### Channel layouts

`AudioStream::ReadInterleaved` preserves the original channel order. `Layout()` describes the channels. Pass a whole number of frames in floats. The returned count is in frames, and both read methods advance the same cursor. Use this path to measure per-speaker peaks without opening a device.

| Source | Ordering |
| --- | --- |
| Standard PCM and FLAC | `StandardChannelLayout(count)`. For 5.1 the order is front left, front right, center, LFE, back left, back right. 7.1 appends side left and side right. |
| WAVE extensible | Increasing bits in a nonzero speaker mask. The popcount must agree with the channel count. Supported positions are front pair, center, LFE, back pair, back center and side pair. Zero selects the standard layout. |
| Xiph Vorbis and Opus mapping family 1 | Vorbis speaker order, including center between front left and right when present and LFE at the end. Multichannel Opus requires opusfile. |

`ImportAudio` and `AudioStream::Read` use `DownmixFrame` for the stereo mixer. Front channels pass through, mono is duplicated, center feeds both sides at 1/√2, side and rear pairs feed their respective side at 1/√2, back center feeds both at 1/2 and LFE is omitted. Leave headroom for coherent sources.

`AudioFifo(capacity, channels)` supports one through eight channels. `AudioOutputConfig::channels` accepts 1, 2, 4, 6 or 8 subject to backend support. For both, `WriteInterleaved` accepts standard-order float samples and returns accepted frames. `Write` on a stereo frame span averages for mono, or sends the left and right pair to the front with other channels silent. The queue zero-fills short reads. An incomplete frame request transfers nothing.

### Decoder limits

`AudioDecodeLimits` defaults to 64 MiB input, 16,777,216 frames of decoded PCM and 8 MiB of metadata. File streaming defaults to 1 GiB encoded and 2³¹ frames. A standard input stream is buffered up to the encoded limit. Path reads remain incremental. Empty paths and embedded NUL characters return `InvalidArgument` before file access. The byte and frame limits constrain payloads. Allocator overhead, growth capacity, temporary blocks and codec-internal allocations are additional. Protect file inputs against concurrent modification for the entire read.

The [importer](../../Source/Audio/Import.cpp) checks container bounds before codec setup. The `maxMetadataBytes` budget depends on the format.

| Format | Bytes charged | Additional checks |
| --- | --- | --- |
| RIFF WAVE | Ancillary chunk payloads and any `fmt ` bytes beyond the first 16. Chunk headers and pad bytes are excluded. | At most 4,096 top-level chunks inside the declared RIFF extent. One format chunk must precede one nonempty data chunk. Odd payloads need a pad between chunks. The last pad may be absent. |
| Native FLAC | All metadata blocks including their headers after the signature | At most 4,096 blocks and 4,096 entries per comment block. A malformed count previously caused an excessive allocation in the system parser. |
| Ogg Vorbis and Opus | Identification, comments and Vorbis setup packets, including signatures and tag padding | One logical stream. Check page sequence, serial, continuation, lacing, complete final page, at most 1,048,576 pages, 16 MiB per packet and 4,096 comments. Seekable inputs are scanned by page header, skipping sample payloads. vorbisfile requires an encoded length representable by `long`. |
| MP3 | Complete leading ID3 tag including header and any footer | Validate the tag length and check for a Layer III header after the tag. |

Some decoders accept truncated WAVE files by shortening playback. Dune checks chunk lengths independently and limits decoder reads to the RIFF extent. For basic integer PCM and IEEE float WAVE it checks block alignment, whole frames and the frame budget up front, then checks the decoder's frame count and EOF. Other WAVE encodings depend on the backend. Sample and tag decoding stay with the codec. Dune checks finite PCM and cumulative frames on every read. After a read failure, discard the partially written block and reopen. Some compressed corruption can be indistinguishable from normal codec EOF.

## Audio input

Use [AudioInput](../../Include/Dune/Audio/Input.hpp) on one control thread. Opening starts capture and can prompt for permission. On macOS add `NSMicrophoneUsageDescription` to the application’s Info.plist and enable audio input if the application is sandboxed. Dune checks for a usage description before requesting access. Missing descriptions and permission timeouts return `InvalidState`. Denied or restricted access returns a `Platform` error.

Use [Devices](../../Examples/Audio/Devices.cpp) to inspect the available inputs. The [recorder](../../Examples/Audio/Recorder.cpp) requires an explicit recording request. It captures five seconds of mono PCM and replaces the named WAVE file. Choose a new path and optionally supply the exact input ID from the inspector after the path.

```sh
cmake --preset audio
cmake --build --preset audio --target DuneAudioDevices DuneAudioRecorder
Build/Presets/audio/Examples/DuneAudioDevices
Build/Presets/audio/Examples/DuneAudioRecorder --record Build/Take.wav
```

The following function reads one block from an already opened input. It can handle any supported channel count. Poll again when no block is available.

```cpp
#include <array>
#include <iostream>

#include <Dune/Audio.hpp>

bool Inspect(dune::AudioInput &input) {
  std::array<float, 512 * 8> samples;
  auto block = input.ReadInterleaved(std::span{ samples }.first(512 * input.Channels()));
  if (!block) {
    std::cerr << block.error().Message() << '\n';
    return false;
  }
  if (block->frames) {
    const auto &stamp = block->stamp;
    std::cout << stamp.sequence << "  " << block->frames << " frames  "
              << (stamp.estimated ? "estimated" : "device time")
              << (stamp.discontinuity ? "  new segment" : "") << '\n';
  }
  return true;
}
```

* `AudioInput::Open()` requests the current default at 48 kHz, mono, with a 4,096-frame queue. To select a specific device use `dune::AudioInput::Open({ .sampleRate = 44100, .channels = 2, .deviceId = id })`. Rates are integral Hz in [8,000, 384,000]. Mono, stereo, quad, 5.1 and 7.1 use [standard channel order](#channel-layouts). Unsupported layouts can fail at open.
* Core Audio uses the current hardware rate. Inspect `AudioDeviceInfo::sampleRate` first and request that rate. A mismatched request returns `Unsupported` and leaves the system setting unchanged. When the hardware has more inputs than requested, the first N are selected. Check the physical routing of multichannel interfaces. Miniaudio can convert the hardware format to the requested PCM format.
* The queue holds a power of two between 1 and 1,048,576 frames. The callback copies a prefix into preallocated storage and drops new excess frames. `OverrunFrames()` counts these drops. `Available()` includes every pending block. `ReadInterleaved` returns up to one contiguous block, which may be shorter than the destination. Only the first `block->frames * input.Channels()` floats are written. A partial read advances the next block's timestamp and sequence. A destination containing a fractional frame returns `InvalidArgument`.
* Poll `Check()` periodically, including after a long idle period. A stopped stream can stop producing callbacks entirely. If a callback reports failure, pending audio drains before `ReadInterleaved` returns `DeviceLost`. Handle [recovery](#real-time-ownership-and-recovery) explicitly. Destroy the input to stop capture and discard unread audio. Keep file operations on the caller side. See [audio export](AudioWriter.md) for whole-buffer and incremental output.

### Capture timing

`AudioInputBlock::stamp` describes the first delivered frame on the [Core clock](../../Include/Dune/Core/Time.hpp). Ignore it when the frame count is zero. Add `dune::Seconds{ double(i) / input.SampleRate() }` to locate frame `i` within the block. The Core Audio adapter maps a valid host timestamp into this clock. When host time is missing or implausible, and on miniaudio, Dune estimates the first frame from arrival time minus the block duration. The `estimated` flag identifies that path. These estimates include scheduling and driver uncertainty.

`sequence` counts frames since opening, including Dune queue losses and short positive sample-time gaps reported by Core Audio. `discontinuity` marks the first delivery, a gap or a clock reset. A large hardware time jump starts a new segment without guessing a gap count. Some hardware losses are invisible to the backend. Reset any audio/video matching state on a discontinuity or after reopening. [Sync](../../Examples/Media/Sync.cpp) combines independently linked Audio and Renderer streams on the same clock.

## Device discovery and hotplug

Use `AudioInputDevices()` for capture and `AudioDevices()` for playback. Snapshots report an opaque `id`, device name, default status and any reported native rate and channel hints. A zero nominal rate or empty format list means the information is unavailable. Rate ranges and current channel counts are hints. Device access and configuration can still fail. Discovery and hardware probes can block and belong outside callbacks.

Use `DuneAudioDevices --watch` to compare snapshots once per second without opening a capture stream. The [inspector](../../Examples/Audio/Devices.cpp) calls `AudioDeviceMonitor::Refresh()` and reports each connection, removal, change of default status and change in reported rates, channel capabilities or name. The first successful poll reports all endpoints as connected. Identical and reordered snapshots produce no changes. Input and output IDs are separate. A default switch can change two endpoints. A failed refresh preserves both previous snapshots. Borrow `Inputs()` and `Outputs()` until the next successful refresh. Changes between polls can be missed.

Set either `deviceId` or `device` in the input or output configuration. The latter requires a unique exact name. Each selector is limited to 65,536 bytes, with no embedded NUL. Explicit choices are pinned to the selected ID for `Reopen()`. Backend IDs can change or be reused, and a virtual endpoint can itself follow system routing. If the ID disappears, the request fails. Show the latest device list and let the user choose a replacement before calling `Reopen(config)`. Omit both selectors to resolve the current default at each open.

## Real-time ownership and recovery

Separate producer work from the device callback. Perform loading, seeking, controls, graph construction, spatial updates, device enumeration and status queries on a control thread. Effects preallocate delay storage at append time. Rendering does no I/O, locking, graph edits or allocation. An output callback reads a bounded single-producer/single-consumer ring in fixed chunks and writes samples or silence. An input callback publishes available frames to its own preallocated ring. Release/acquire ordering publishes slots between threads. Do not share a mixer, stream, endpoint control surface or mutable effect chain across callers concurrently.

The application paces production. Match `AudioOutputConfig::sampleRate` to the mixer rate. A 4096-frame queue at 48 kHz can buffer about 85 ms plus hardware latency. Smaller queues improve response and need more frequent refills. Check `Available()` before rendering and retain any unwritten suffix. `SilentFrames()` counts gaps including startup. Draining the queue only confirms handoff to the backend. Destroying the output discards queued samples.

For input and output, [choose a device](#device-discovery-and-hotplug) at open. `Info()` gives the endpoint snapshot taken at open. Check `AudioOutput::Check()` or `AudioInput::Check()` periodically, including after resume. After a disconnect, `Reopen()` retries the saved settings and resolves an unset device to the current default. `Reopen(config)` tries different settings. The replacement must start before the old endpoint is closed. This can fail for exclusive hardware. Failure leaves the previous endpoint intact. Success discards queued samples, resets the output silence counter or input overrun counter and invalidates borrowed info. The mixer survives. Physical unplug, suspend, default-device changes and nondefault devices require live checks.

## Implementation and tests

| Area | Source | Important constraint |
| --- | --- | --- |
| PCM, streamed voices, cursors, routing | [Mixer.cpp](../../Source/Audio/Mixer.cpp) | Preserve half-open loops and stable references. Keep decoder calls in setup and refill. |
| Inserts and presets | [Effects.cpp](../../Source/Audio/Effects.cpp) | Validate before appending. Allocate state outside Process. |
| Distance and Doppler | [Spatial.cpp](../../Source/Audio/Spatial.cpp) | Keep coordinate conventions consistent with Core. |
| Bounded import | [Import.cpp](../../Source/Audio/Import.cpp) | Recheck actual decoded count regardless of headers. |
| Background decoder | [DecoderWorker.cpp](../../Source/Audio/DecoderWorker.cpp) | Cancel old generations and join before closing the decoder. |
| Resampling and channel order | [Resampling.hpp](../../Source/Audio/Resampling.hpp), [Channels.cpp](../../Source/Audio/Channels.cpp) | Configure filters between blocks, downmix according to speaker labels. |
| Input and timing | [Input.cpp](../../Source/Audio/Input.cpp), [CaptureQueue.hpp](../../Source/Audio/CaptureQueue.hpp), [Microphone.mm](../../Source/Audio/Microphone.mm) | Obtain permission on the control thread, publish samples and timestamps together, stop the callback before releasing storage. |
| Device discovery | [AudioEndpoints.hpp](../../Source/Audio/AudioEndpoints.hpp), [DeviceSelection.hpp](../../Source/Audio/DeviceSelection.hpp) | Keep IDs scoped by direction. Preserve the previous endpoint on failed recovery. |
| Ring and hardware | [Output.cpp](../../Source/Audio/Output.cpp) | Stop callback before destroying the queue. |

To add an effect, declare settings in `Effects.hpp`, extend the settings variant, add private processor state and a Prepare overload in `Effects.cpp`, then test impulse response, wet mix, bypass and invalid parameters. To add a file type, use an existing decoder, define bounded container checks before opening, add valid and malformed tests, seed the fuzzer and update the table.

Configure with `cmake --preset audio`, build with `cmake --build --preset audio` and run `ctest --preset audio -R '^Audio(Codecs|Input|Writer)?$'`. [Audio](../../Tests/Audio.cpp) covers playback, DSP, queue contention, WAVE and malformed metadata. AudioCodecs checks [silent and non-silent compressed fixtures](../../Tests/Fixtures/Audio.md) and needs access to system codecs on macOS. These tests run without opening an audio endpoint. [AudioInput](../../Tests/AudioInput.cpp) covers partial reads, wraparound, timestamp provenance, dropped frames, concurrent delivery, synthetic removal, reconnection by ID and default changes. [AudioWriter](../../Tests/AudioWriter.cpp) covers file export. `DUNE_TEST_LIVE=ON` adds a live test that queues silence. See [import fuzzing](../Development/Verification.md#import-fuzzing) for bounded corpus runs.

On arm64 macOS, the streamed voice tests passed under ASan and UBSan. They compare WAVE playback against a resident voice across loop seams, large skips, pitch changes, fades and effects. They also cover insufficient input, replay and completion. AudioCodecs checked decoded EOF and oversized loop regions with the silent compressed fixtures. The non-silent tests check channel order, seek results and metadata bounds. Native Windows and Linux validation is still required.

The audio input tests passed in static and shared Debug builds on arm64 macOS and with ASan+UBSan and TSan. The same synthetic cases passed in a separate build using miniaudio 0.11.23. The Core Audio inspector found one input and one output with IDs and current rates. Physical microphone permission, capture, unplug and recovery remain opt-in checks on each native host.

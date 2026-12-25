# Input · Dune Audio

[API index](../README.md) · [Audio guide](../../Modules/Audio.md) · [Audio/Recorder example](../../../Examples/Audio/Recorder.cpp)

Link `Dune::Audio` and include [`<Dune/Audio/Input.hpp>`](../../../Include/Dune/Audio/Input.hpp). Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback.

## AudioInputDevices

```cpp
std::expected<std::vector<AudioDeviceInfo>, Error> AudioInputDevices()
```

Enumerate audio inputs without starting capture. An empty list means no devices were found. Discovery does not imply permission to record or guarantee the requested stream format.

## AudioInputConfig

```cpp
struct AudioInputConfig
```

Parameters for interleaved floating-point capture. Specify at most one device selector.

| Member | Contract |
| --- | --- |
| `unsigned sampleRate{ 48000 }` | Requested PCM rate in Hz, 8000–384000. Hardware may reject it. |
| `unsigned channels{ 1 }` | 1, 2, 4, 6 or 8 in StandardChannelLayout order. |
| `std::size_t queueFrames{ 4096 }` | Power of two in [1,1048576]. New excess frames are discarded. |
| `std::optional<std::string> device{}` | Unique exact input name, pinned by ID after opening. |
| `std::optional<std::string> deviceId{}` | Opaque input ID. Omit both selectors for the current default. |

## AudioInputBlock

```cpp
struct AudioInputBlock
```

One contiguous portion of a capture callback. Ignore the stamp when frames is zero.

| Member | Contract |
| --- | --- |
| `std::size_t frames{}` | Frames copied. Only the corresponding prefix of the span was written. |
| `CaptureStamp stamp{}` | First frame time and position, including frames dropped by the Dune queue. |

## AudioInput

See [microphone permissions](../../Modules/Audio.md#audio-input), [timestamps](../../Modules/Audio.md#capture-timing) and [the recorder](../../../Examples/Audio/Recorder.cpp).

```cpp
class AudioInput
```

Move-only microphone endpoint. Make public calls on one control thread outside the callback. Open and teardown can block. After move only assignment or destruction is valid.

| Member | Contract |
| --- | --- |
| `static std::expected<AudioInput, Error> Open(const AudioInputConfig &config = {})` | Begin recording. Requires microphone permission and may trigger a system prompt. Supply NSMicrophoneUsageDescription on macOS. Explicit selection never falls back to default. |
| `AudioInput(AudioInput &&) noexcept` | Transfer ownership from the source. |
| `AudioInput &operator=(AudioInput &&) noexcept` | Transfer ownership from the source. |
| `~AudioInput()` | Stop capture and discard unread frames. |
| `std::expected<AudioInputBlock, Error> ReadInterleaved(std::span<float> samples)` | Copy at most one block into a whole number of interleaved frames. Never waits for samples. Zero frames means no data ready. Drain queued audio before reporting a detected callback failure. Call Check periodically to detect a device that has stopped generating callbacks. |
| `std::size_t Available() const noexcept` | Queued frames across all pending blocks. A single read can return fewer. |
| `std::uint64_t OverrunFrames() const noexcept` | Frames dropped because the queue was full since open. Excludes undetectable hardware gaps. |
| `unsigned SampleRate() const noexcept` | PCM frames per second delivered to the caller. |
| `unsigned Channels() const noexcept` | Samples per frame. |
| `const AudioDeviceInfo &Info() const noexcept` | Snapshot taken at open. Invalidated by successful reopen or destruction. |
| `std::expected<void, Error> Check() const` | Query hardware status on the control thread. DeviceLost requires explicit recovery. |
| `std::expected<void, Error> Reopen()` | Retry the last configuration. Follow the current default only for an unpinned endpoint. Success resets counters, timestamps and queue. Failure leaves the previous endpoint intact. |
| `std::expected<void, Error> Reopen(const AudioInputConfig &config)` | Try a different input or configuration with the same guarantees as Reopen(). |

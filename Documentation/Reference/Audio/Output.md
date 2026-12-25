# Output · Dune Audio

[API index](../README.md) · [Audio guide](../../Modules/Audio.md) · [Audio/StreamPlayback example](../../../Examples/Audio/StreamPlayback.cpp)

Link `Dune::Audio` and include [`<Dune/Audio/Output.hpp>`](../../../Include/Dune/Audio/Output.hpp). Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback.

## AudioBackend

```cpp
enum class AudioBackend
```

Available device and file implementation. Mixing and effects work with any backend.

| Enumerator | Contract |
| --- | --- |
| `Offline` | PCM processing only, no built-in file or device access. |
| `CoreAudio` | AudioToolbox decoder and Core Audio input and output. |
| `Miniaudio` | miniaudio decoder and device abstraction. |

## GetAudioBackend

```cpp
AudioBackend GetAudioBackend() noexcept
```

Query the compiled backend without probing devices.

## AudioFifo

```cpp
class AudioFifo
```

Bounded, lock-free PCM queue for host callbacks. Exactly one producer may write and query Available and one consumer may read. Stop both before destruction.

| Member | Contract |
| --- | --- |
| `explicit AudioFifo(std::size_t capacity)` | Capacity must be a power of two in [1,2^22] frames or std::invalid_argument is thrown. |
| `AudioFifo(std::size_t capacity, unsigned channels)` | Explicit interleaved channel count in [1,8], in StandardChannelLayout order. |
| `unsigned Channels() const noexcept` | Number of samples in a single frame. |
| `std::size_t Available() const noexcept` | Number of frames the producer may enqueue without blocking. |
| `std::size_t Write(std::span<const StereoFrame> input) noexcept` | Append stereo, centering mono and leaving extra surround channels silent. Returns the number of frames accepted. |
| `std::size_t WriteInterleaved(std::span<const float> input) noexcept` | Queue raw samples in StandardChannelLayout order. Returns frames, zero for an incomplete final frame. Input is copied before returning. |
| `std::size_t ReadInterleaved(std::span<float> output) noexcept` | Read whole frames into interleaved samples. Zero-fill any shortage. Incomplete frame requests are silenced without consuming input. |
| `std::size_t Read(std::span<StereoFrame> output) noexcept` | Pop frames using DownmixFrame, filling shortages with silence. Returns actual frames read. |

## AudioDeviceFormat

```cpp
struct AudioDeviceFormat
```

Native rate or range and channel count reported by the backend. Opening may still fail.

| Member | Contract |
| --- | --- |
| `double minimumRate{}` | Lower bound in Hz. Two zero bounds indicate any or unspecified rate. |
| `double maximumRate{}` | Upper bound in Hz. Equal positive bounds describe one rate. |
| `unsigned channels{}` | Channel count or zero when unspecified. |
| `bool operator==(const AudioDeviceFormat &) const = default` | Compare all fields for equality. |

## AudioDeviceInfo

```cpp
struct AudioDeviceInfo
```

Snapshot of a connected input or output. Names need not be unique.

| Member | Contract |
| --- | --- |
| `std::string name` | UTF-8 device label. |
| `bool isDefault{}` | Selected by the operating system at enumeration time. |
| `std::string id{}` | Opaque backend identifier within one direction. May change on reconnect. |
| `std::vector<AudioDeviceFormat> formats{}` | Reported capabilities, empty when unknown. |
| `double sampleRate{}` | Current nominal rate in Hz, zero when unavailable. |

## AudioDeviceChangeKind

```cpp
enum class AudioDeviceChangeKind
```

Kind of change observed between two device snapshots.

| Enumerator | Contract |
| --- | --- |
| `Connected` | New endpoint, including newly discovered defaults. |
| `Disconnected` | Endpoint no longer reported. |
| `DefaultChanged` | A retained endpoint gained or lost default status. |
| `CapabilitiesChanged` | Reported formats or name changed. |

## AudioDeviceChange

```cpp
struct AudioDeviceChange
```

Change to one audio endpoint. A switched default can produce changes for both endpoints.

| Member | Contract |
| --- | --- |
| `AudioDeviceChangeKind kind{}` | What changed. |
| `bool input{}` | True for capture, false for playback. |
| `AudioDeviceInfo device` | Latest snapshot, or the previous one for disconnection. |

## AudioDeviceMonitor

See [device discovery](../../Modules/Audio.md#device-discovery-and-hotplug) and [the audio inspector](../../../Examples/Audio/Devices.cpp).

```cpp
class AudioDeviceMonitor
```

Headless polling monitor. Use on one control thread. Refresh can query hardware. It never switches streams.

| Member | Contract |
| --- | --- |
| `std::expected<std::vector<AudioDeviceChange>, Error> Refresh()` | Compare with the last successful poll. First success reports all endpoints as connected. Identical snapshots return no changes. Transient changes between polls can be missed. |
| `std::span<const AudioDeviceInfo> Inputs() const noexcept` | Inputs from the most recent successful refresh. Borrow until the next successful refresh. |
| `std::span<const AudioDeviceInfo> Outputs() const noexcept` | Outputs with the same lifetime as Inputs(). |

## AudioDevices

```cpp
std::expected<std::vector<AudioDeviceInfo>, Error> AudioDevices()
```

Enumerate output devices without initializing playback.

## AudioOutputConfig

```cpp
struct AudioOutputConfig
```

Output parameters. Specify at most one device selector. Match the rate to the source mixer or decoder.

| Member | Contract |
| --- | --- |
| `unsigned sampleRate{ 48000 }` | PCM frequency in Hz, 8000–384000. |
| `unsigned channels{ 2 }` | Mono, stereo, quad, 5.1 or 7.1 (1, 2, 4, 6, 8). |
| `std::size_t queueFrames{ 4096 }` | Power of two, see AudioFifo. |
| `std::optional<std::string> device{}` | Exact unique name, pinned by ID after opening. |
| `std::optional<std::string> deviceId{}` | Opaque output ID. Omit both selectors for the current default. |

## AudioOutput

```cpp
class AudioOutput
```

Move-only output endpoint. Produces silence on underrun and clips to full scale. Use one control thread for all public calls. The backend owns the consumer thread. Destruction stops playback, discards pending frames and closes native resources. After move, only destruction or assignment is valid.

| Member | Contract |
| --- | --- |
| `static std::expected<AudioOutput, Error> Open(const AudioOutputConfig &config = {})` | Start playback. May fail for unsupported formats or an inaccessible device. |
| `AudioOutput(AudioOutput &&) noexcept` | Transfer ownership from the source. |
| `AudioOutput &operator=(AudioOutput &&) noexcept` | Transfer ownership from the source. |
| `~AudioOutput()` | Release owned resources. |
| `std::size_t Available() const noexcept` | Free frames in the output queue. Zero means the producer must wait or retry. |
| `std::size_t Write(std::span<const StereoFrame> frames) noexcept` | Queue stereo PCM at the configured sample rate. Returns the accepted prefix length. |
| `std::size_t WriteInterleaved(std::span<const float> samples) noexcept` | Queue raw interleaved samples in StandardChannelLayout order. Returns accepted frames, or zero for an incomplete final frame. |
| `const AudioDeviceInfo &Info() const noexcept` | Selected endpoint at open. Invalidated by a successful Reopen or destruction. |
| `std::expected<void, Error> Reopen()` | Retry the last successful configuration. Only an unpinned device follows the current default. Success starts a fresh queue and resets the silence counter. Failure leaves the previous endpoint intact. Call only from the control thread. |
| `std::expected<void, Error> Reopen(const AudioOutputConfig &config)` | Switch output device or format with the same guarantees as Reopen(). |
| `std::uint64_t SilentFrames() const noexcept` | Count of zero-filled frames since open, including startup and idle time. |
| `std::expected<void, Error> Check() const` | Check backend status off the callback thread. Reopen after device loss. |

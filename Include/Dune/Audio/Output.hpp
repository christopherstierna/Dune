#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <Dune/Audio/Channels.hpp>
#include <Dune/Core/Error.hpp>

namespace dune {
/// @addtogroup Audio
/// @{

/// Available device and file implementation. Mixing and effects work with any backend.
enum class AudioBackend {
  Offline,   ///< PCM processing only, no built-in file or device access.
  CoreAudio, ///< AudioToolbox decoder and Core Audio input and output.
  Miniaudio  ///< miniaudio decoder and device abstraction.
};

/// Query the compiled backend without probing devices.
[[nodiscard]] DUNE_AUDIO_API AudioBackend GetAudioBackend() noexcept;

/// Bounded, lock-free PCM queue for host callbacks. Exactly one producer may
/// write and query Available and one consumer may read. Stop both before destruction.
class DUNE_AUDIO_API AudioFifo {
public:
  /// Capacity must be a power of two in [1,2^22] frames or std::invalid_argument is thrown.
  explicit AudioFifo(std::size_t capacity);
  /// Explicit interleaved channel count in [1,8], in StandardChannelLayout order.
  AudioFifo(std::size_t capacity, unsigned channels);
  /// Number of samples in a single frame.
  [[nodiscard]] unsigned Channels() const noexcept {
    return channels;
  }
  /// Number of frames the producer may enqueue without blocking.
  [[nodiscard]] std::size_t Available() const noexcept;
  /// Append stereo, centering mono and leaving extra surround channels silent.
  /// Returns the number of frames accepted.
  [[nodiscard]] std::size_t Write(std::span<const StereoFrame> input) noexcept;
  /// Queue raw samples in StandardChannelLayout order. Returns frames, zero
  /// for an incomplete final frame. Input is copied before returning.
  [[nodiscard]] std::size_t WriteInterleaved(std::span<const float> input) noexcept;
  /// Read whole frames into interleaved samples. Zero-fill any shortage.
  /// Incomplete frame requests are silenced without consuming input.
  [[nodiscard]] std::size_t ReadInterleaved(std::span<float> output) noexcept;
  /// Pop frames using DownmixFrame, filling shortages with silence. Returns actual frames read.
  [[nodiscard]] std::size_t Read(std::span<StereoFrame> output) noexcept;

private:
  std::vector<float> samples;
  std::size_t capacity;
  unsigned channels;
  std::atomic<std::uint64_t> written{};
  std::atomic<std::uint64_t> read{};
};

/// Native rate or range and channel count reported by the backend. Opening may still fail.
struct AudioDeviceFormat {
  double minimumRate{}; ///< Lower bound in Hz. Two zero bounds indicate any or unspecified rate.
  double maximumRate{}; ///< Upper bound in Hz. Equal positive bounds describe one rate.
  unsigned channels{};  ///< Channel count or zero when unspecified.
  bool operator==(const AudioDeviceFormat &) const = default;
};

/// Snapshot of a connected input or output. Names need not be unique.
struct AudioDeviceInfo {
  std::string name; ///< UTF-8 device label.
  bool isDefault{}; ///< Selected by the operating system at enumeration time.
  std::string id{}; ///< Opaque backend identifier within one direction. May change on reconnect.
  std::vector<AudioDeviceFormat> formats{}; ///< Reported capabilities, empty when unknown.
  double sampleRate{};                      ///< Current nominal rate in Hz, zero when unavailable.
};

/// Kind of change observed between two device snapshots.
enum class AudioDeviceChangeKind {
  Connected,          ///< New endpoint, including newly discovered defaults.
  Disconnected,       ///< Endpoint no longer reported.
  DefaultChanged,     ///< A retained endpoint gained or lost default status.
  CapabilitiesChanged ///< Reported formats or name changed.
};

/// Change to one audio endpoint. A switched default can produce changes for both endpoints.
struct AudioDeviceChange {
  AudioDeviceChangeKind kind{}; ///< What changed.
  bool input{};                 ///< True for capture, false for playback.
  AudioDeviceInfo device;       ///< Latest snapshot, or the previous one for disconnection.
};

/// Headless polling monitor. Use on one control thread. Refresh can query hardware. It never switches
/// streams.
class DUNE_AUDIO_API AudioDeviceMonitor {
public:
  /// Compare with the last successful poll. First success reports all endpoints as connected.
  /// Identical snapshots return no changes. Transient changes between polls can be missed.
  [[nodiscard]] std::expected<std::vector<AudioDeviceChange>, Error> Refresh();
  /// Inputs from the most recent successful refresh. Borrow until the next successful refresh.
  [[nodiscard]] std::span<const AudioDeviceInfo> Inputs() const noexcept {
    return inputs;
  }
  /// Outputs with the same lifetime as Inputs().
  [[nodiscard]] std::span<const AudioDeviceInfo> Outputs() const noexcept {
    return outputs;
  }

private:
  std::vector<AudioDeviceInfo> inputs, outputs;
};

/// Enumerate output devices without initializing playback.
[[nodiscard]] DUNE_AUDIO_API std::expected<std::vector<AudioDeviceInfo>, Error> AudioDevices();

/// Output parameters. Specify at most one device selector. Match the rate to the source mixer or decoder.
struct AudioOutputConfig {
  unsigned sampleRate{ 48000 };          ///< PCM frequency in Hz, 8000–384000.
  unsigned channels{ 2 };                ///< Mono, stereo, quad, 5.1 or 7.1 (1, 2, 4, 6, 8).
  std::size_t queueFrames{ 4096 };       ///< Power of two, see AudioFifo.
  std::optional<std::string> device{};   ///< Exact unique name, pinned by ID after opening.
  std::optional<std::string> deviceId{}; ///< Opaque output ID. Omit both selectors for the current default.
};

/// Move-only output endpoint. Produces silence on underrun and clips to full scale.
/// Use one control thread for all public calls. The backend owns the consumer thread.
/// Destruction stops playback, discards pending frames and closes native resources.
/// After move, only destruction or assignment is valid.
class DUNE_AUDIO_API AudioOutput {
public:
  /// Start playback. May fail for unsupported formats or an inaccessible device.
  [[nodiscard]] static std::expected<AudioOutput, Error> Open(const AudioOutputConfig &config = {});
  AudioOutput(AudioOutput &&) noexcept;
  AudioOutput &operator=(AudioOutput &&) noexcept;
  ~AudioOutput();

  /// Free frames in the output queue. Zero means the producer must wait or retry.
  [[nodiscard]] std::size_t Available() const noexcept;
  /// Queue stereo PCM at the configured sample rate. Returns the accepted prefix length.
  [[nodiscard]] std::size_t Write(std::span<const StereoFrame> frames) noexcept;
  /// Queue raw interleaved samples in StandardChannelLayout order. Returns
  /// accepted frames, or zero for an incomplete final frame.
  [[nodiscard]] std::size_t WriteInterleaved(std::span<const float> samples) noexcept;
  /// Selected endpoint at open. Invalidated by a successful Reopen or destruction.
  [[nodiscard]] const AudioDeviceInfo &Info() const noexcept;
  /// Retry the last successful configuration. Only an unpinned device follows the current default.
  /// Success starts a fresh queue and resets the silence counter. Failure leaves
  /// the previous endpoint intact. Call only from the control thread.
  [[nodiscard]] std::expected<void, Error> Reopen();
  /// Switch output device or format with the same guarantees as Reopen().
  [[nodiscard]] std::expected<void, Error> Reopen(const AudioOutputConfig &config);
  /// Count of zero-filled frames since open, including startup and idle time.
  [[nodiscard]] std::uint64_t SilentFrames() const noexcept;
  /// Check backend status off the callback thread. Reopen after device loss.
  [[nodiscard]] std::expected<void, Error> Check() const;

private:
  struct Device;
  explicit AudioOutput(std::unique_ptr<Device> device);
  std::unique_ptr<Device> device;
};
/// @}
} // namespace dune

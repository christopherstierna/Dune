#pragma once

#include <Dune/Audio/Output.hpp>
#include <Dune/Core/Time.hpp>

namespace dune {
/// @addtogroup Audio
/// @{

/// Enumerate audio inputs without starting capture. An empty list means no devices were found.
/// Discovery does not imply permission to record or guarantee the requested stream format.
[[nodiscard]] DUNE_AUDIO_API std::expected<std::vector<AudioDeviceInfo>, Error> AudioInputDevices();

/// Parameters for interleaved floating-point capture. Specify at most one device selector.
struct AudioInputConfig {
  unsigned sampleRate{ 48000 };          ///< Requested PCM rate in Hz, 8000–384000. Hardware may reject it.
  unsigned channels{ 1 };                ///< 1, 2, 4, 6 or 8 in StandardChannelLayout order.
  std::size_t queueFrames{ 4096 };       ///< Power of two in [1,1048576]. New excess frames are discarded.
  std::optional<std::string> device{};   ///< Unique exact input name, pinned by ID after opening.
  std::optional<std::string> deviceId{}; ///< Opaque input ID. Omit both selectors for the current default.
};

/// One contiguous portion of a capture callback. Ignore the stamp when frames is zero.
struct AudioInputBlock {
  std::size_t frames{}; ///< Frames copied. Only the corresponding prefix of the span was written.
  CaptureStamp stamp{}; ///< First frame time and position, including frames dropped by the Dune queue.
};

/// Move-only microphone endpoint. Make public calls on one control thread outside the callback.
/// Open and teardown can block. After move only assignment or destruction is valid.
class DUNE_AUDIO_API AudioInput {
public:
  /// Begin recording. Requires microphone permission and may trigger a system prompt.
  /// Supply NSMicrophoneUsageDescription on macOS. Explicit selection never falls back to default.
  [[nodiscard]] static std::expected<AudioInput, Error> Open(const AudioInputConfig &config = {});
  AudioInput(AudioInput &&) noexcept;
  AudioInput &operator=(AudioInput &&) noexcept;
  /// Stop capture and discard unread frames.
  ~AudioInput();

  /// Copy at most one block into a whole number of interleaved frames. Never waits for samples.
  /// Zero frames means no data ready. Drain queued audio before reporting a detected callback failure.
  /// Call Check periodically to detect a device that has stopped generating callbacks.
  [[nodiscard]] std::expected<AudioInputBlock, Error> ReadInterleaved(std::span<float> samples);
  /// Queued frames across all pending blocks. A single read can return fewer.
  [[nodiscard]] std::size_t Available() const noexcept;
  /// Frames dropped because the queue was full since open. Excludes undetectable hardware gaps.
  [[nodiscard]] std::uint64_t OverrunFrames() const noexcept;
  /// PCM frames per second delivered to the caller.
  [[nodiscard]] unsigned SampleRate() const noexcept;
  /// Samples per frame.
  [[nodiscard]] unsigned Channels() const noexcept;
  /// Snapshot taken at open. Invalidated by successful reopen or destruction.
  [[nodiscard]] const AudioDeviceInfo &Info() const noexcept;
  /// Query hardware status on the control thread. DeviceLost requires explicit recovery.
  [[nodiscard]] std::expected<void, Error> Check() const;
  /// Retry the last configuration. Follow the current default only for an unpinned endpoint.
  /// Success resets counters, timestamps and queue. Failure leaves the previous endpoint intact.
  [[nodiscard]] std::expected<void, Error> Reopen();
  /// Try a different input or configuration with the same guarantees as Reopen().
  [[nodiscard]] std::expected<void, Error> Reopen(const AudioInputConfig &config);

private:
  struct Device;
  explicit AudioInput(std::unique_ptr<Device> device);
  std::unique_ptr<Device> device;
};
/// @}
} // namespace dune

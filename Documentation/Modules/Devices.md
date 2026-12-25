# Monitor and synchronize capture devices

[Audio](Audio.md#device-discovery-and-hotplug) and [Renderer](Camera.md) can enumerate and monitor their own devices without a Window event loop. The [synchronization example](../../Examples/Media/Sync.cpp) links both modules. No optional module needs another optional module.

## Watch a device list

```sh
cmake --preset all
cmake --build --preset all --target DuneAudioDevices DuneRendererCameraDevices
Build/Presets/all/Examples/DuneAudioDevices --watch
Build/Presets/all/Examples/DuneRendererCameraDevices --watch
```

Run one inspector at a time and stop with Ctrl+C. Omit `--watch` for a single snapshot. The [audio inspector](../../Examples/Audio/Devices.cpp) shows input and output metadata, default status and reported formats. The [camera inspector](../../Examples/Renderer/CameraDevices.cpp) lists identifiers and labels. Append `--modes` for format probing. This can temporarily open a camera, request permission or fail while another program holds it.

```cpp
#include <iostream>
#include <Dune/Renderer/Devices.hpp>

int main() {
  dune::CameraDeviceMonitor monitor;
  auto changes = monitor.Refresh();
  if (!changes) {
    std::cerr << changes.error().Message() << '\n';
    return 1;
  }
  for (const auto &camera : monitor.Devices()) {
    std::cout << camera.device.name << " [" << camera.device.id << "]\n";
  }
}
```

Keep a monitor alive and call `Refresh()` again on its control thread. First discovery reports each device as connected. Subsequent refreshes report differences from the last successful enumeration. Polling can miss a disconnect and reconnect between calls. Copy IDs before the next refresh invalidates borrowed spans.

* [AudioDeviceMonitor](../Reference/Audio/Output.md#audiodevicemonitor) distinguishes directions, connections, removals, default changes and reported capability changes. A default change can affect two devices.
* [CameraDeviceMonitor](../Reference/Renderer/Devices.md#cameradevicemonitor) tracks IDs and names. With `CameraDeviceMonitor monitor{ true };` it also compares sets of advertised modes. Changes in a probe error category count as capability changes. Inspect `modeError` on each snapshot before using the modes. A failed mode probe leaves a listed camera connected.

Use `DeviceLost` from the stream itself to stop reading or writing. A monitor does not alter a stream. After checking that the device has returned, call [audio Reopen](Audio.md#real-time-ownership-and-recovery) or [camera Reopen](Camera.md#capture-time-and-loss). Explicit selectors remain pinned to their resolved ID. An unpinned audio stream can follow a new default on reopen. A camera retries its previous ID even when originally opened as the default. If an ID changes or could have been reused, ask the application user to choose a device again.

## Match a video frame to audio

```sh
cmake --preset all
cmake --build --preset all --target DuneMediaSync
Build/Presets/all/Examples/DuneMediaSync
```

The default run uses only simulated timestamps. At 48 kHz, a 480-frame audio block lasts 10 ms. A video frame arriving at 12 ms lands 96 samples into the block starting at audio frame 480. The program reports a block skew of 2 ms.

For a five-second **live** measurement with the default camera and microphone, add `--live`. Both permissions are required. The example keeps timestamp history in memory, discards captured content and prints matches and loss counts. No media file is written. On macOS supply both [camera](Camera.md#platform-setup-and-limits) and [microphone](Audio.md#audio-input) usage descriptions in applications that capture both.

[CaptureStamp](../Reference/Core/Time.md#capturestamp) uses the application’s monotonic `Clock`. A camera sample describes one video frame. An audio stamp describes the first frame copied by a successful nonempty read. Sequence numbers count frames within each stream. They cannot be compared directly across devices. A stamp with `estimated` set includes callback or dequeue timing uncertainty.

The [matcher](../../Examples/Media/Timeline.hpp) retains up to 256 audio block descriptors, examines the latest start at or before each video timestamp and accepts only a position inside that block. It uses each block’s timestamp to limit accumulated clock drift. Skew here means video time minus the matched block start. It measures the position in that audio block, not acoustic or optical latency. A rate change, missing audio sequence or clock reset clears old audio. Missing video sequences and discontinuities flag a new match. Clear the timeline explicitly when replacing streams. The [tests](../../Tests/MediaSync.cpp) inject drift, jitter, gaps and restarts. This example does not encode video or correct hardware drift by resampling.

# Webcam capture

Enable `DUNE_RENDERER`, link `Dune::Renderer` and include [Camera.hpp](../../Include/Dune/Renderer/Camera.hpp) or `<Dune/Renderer.hpp>`. A `Camera` captures video into CPU images. It needs no drawing context, window, microphone or audio module. Use [Camera2D](Renderer.md#drawing-conventions) for a view of a scene.

## Show live video

The [Webcam example](../../Examples/Renderer/Webcam.cpp) opens the default camera and displays its feed. Allow camera access if prompted. Resize the window to see how the picture fits. Press F to cycle through the original picture, mirror, grayscale, contrast and sharpen using [CPU image operations](Renderer.md#cpu-image-processing). Press Escape or close the window to release the camera. No images are saved.

```sh
cmake --preset renderer -DCMAKE_BUILD_TYPE=Release
cmake --build --preset renderer --target DuneRendererWebcam
Build/Presets/renderer/Examples/DuneRendererWebcam
```

The [preview loop](../../Examples/Renderer/Webcam.hpp) polls for events and new frames on the same thread. When a frame or drawable is unavailable, [`WaitEventFor`](EventLoop.md#wait-for-input-or-a-deadline) lets Escape or a close request interrupt the five-millisecond wait. The loop updates a texture between draws, recreating it only when the image size changes. Each draw uses the current framebuffer size and one scale factor for both axes to preserve the aspect ratio. The example uses Metal on macOS and software elsewhere. Pass `--once` to exit after the first presentation.

## Save a frame

```cpp
#include <iostream>

#include <Dune/Renderer.hpp>

int main() {
  auto camera = dune::Camera::Open();
  if (!camera) {
    std::cerr << camera.error().Message() << '\n';
    return 1;
  }
  auto frame = camera->CaptureFrame();
  if (!frame) {
    std::cerr << frame.error().Message() << '\n';
    return 1;
  }
  if (auto saved = dune::SaveQoi(*frame, "Photo.qoi"); !saved) {
    std::cerr << saved.error().Message() << '\n';
    return 1;
  }
}
```

`*frame` is an owning `dune::Image`. Inspect its `Size()`, read or edit `Pixels()`, upload it with `CreateTexture`, or write a [PNG or WebP](../Backends/Renderer.md#codecs-and-text) when those encoders are available. Saving replaces any existing file at that path. The image survives subsequent captures and camera destruction.

## Choose a camera and preview it

The [camera example](../../Examples/Renderer/Camera.cpp) lists devices without starting video. With a camera available and permission to use it, run the preview or save a snapshot.

```sh
cmake --preset renderer -DCMAKE_BUILD_TYPE=Release
cmake --build --preset renderer --target DuneRendererCamera
Build/Presets/renderer/Examples/DuneRendererCamera --list
Build/Presets/renderer/Examples/DuneRendererCamera --preview
Build/Presets/renderer/Examples/DuneRendererCamera --save Build/Frame.qoi
```

Append a quoted ID from `--list` to either capture command, for example `--preview "/dev/video2"` on Linux. In your code, check the result of `dune::CameraDevices()`, show each entry's `name` and pass the chosen `id` to `Camera::Open(id)`. An explicit ID selects only that device. Treat IDs as snapshots. Re-enumerate after a disconnect. An empty ID selects the macOS default or the first enumerated camera on Windows and Linux.

* **One frame** — `CaptureFrame()` waits up to five seconds for data. Pass a duration from zero to 60 seconds, such as `std::chrono::milliseconds{ 300 }`. A timeout returns `ErrorCode::InvalidState` and leaves the stream open for another attempt. The wait excludes native calls and pixel conversion.
* **Preview** — `TryCaptureFrame()` returns an error, an empty optional if no frame is ready, or a new image. Pump events between polls and avoid spinning while idle. Call `UpdateTexture` before `BeginFrame`. Capture can skip samples when the consumer is slow.
* **Threading** — Open, use and destroy each camera on one control thread. Opening can wait for permission and device startup. For a responsive interface, capture on a worker and move completed images to the main thread for window presentation. Keep the queue bounded. Destruction stops capture. On `DeviceLost`, try `camera->Reopen()` after the selected device returns or let the user choose a replacement.

## Choose a mode

[CameraModes](../Reference/Renderer/Camera.md#cameramodes) probes a particular device. Pass the same ID to both enumeration and open. A probe can open native resources, require permission or fail if the device is busy. Supply a camera ID to the following commands to override the default device.

```sh
Build/Presets/renderer/Examples/DuneRendererCamera --modes
Build/Presets/renderer/Examples/DuneRendererCamera --configure 1280 720 30
Build/Presets/renderer/Examples/DuneRendererCamera --exact 1280 720 30
```

The two configuration commands open a preview, print requested and negotiated settings, then report known drops on exit. The example accepts integer rates. The API also accepts fractional rates.

```cpp
#include <iostream>
#include <Dune/Renderer/Camera.hpp>

int main() {
  const dune::CameraConfig request{
    .size = { 1280, 720 }, .frameRate = 30, .exact = false, .queueFrames = 2
  };
  auto camera = dune::Camera::Open("", request);
  if (!camera) {
    std::cerr << camera.error().Message() << '\n';
    return 1;
  }
  const auto mode = camera->Mode();
  std::cout << mode.size.x << " x " << mode.size.y << " at " << mode.frameRate
            << " fps, queue " << camera->QueueFrames() << '\n';
  auto sample = camera->CaptureSample();
  if (!sample) {
    std::cerr << sample.error().Message() << '\n';
    return 1;
  }
  std::cout << "Frame " << sample->stamp.sequence << ", known drops "
            << camera->DroppedFrames() << '\n';
}
```

* Omit a size with `{0, 0}`, a rate with zero and a native format with `CameraPixelFormat::Any`. Other sizes must fit [ImageLimits](../Reference/Renderer/Image.md#imagelimits). Rates must be finite and between 0.01 and 1000 fps. Invalid requests fail before probing.
* In an advertised [CameraMode](../Reference/Renderer/Camera.md#cameramode), a positive `minimumFrameRate` begins a continuous range ending at `frameRate`. A zero lower bound indicates a single rate. A zero upper bound means the rate is unknown. A format describes native capture before conversion. `Other` groups remaining encodings, including some device-specific formats.
* Best match ranks candidates first by encoding match, then by the sum of relative width and height errors, then by frame-rate distance. Ties use enumeration order. The driver may still substitute settings, and a mode can fail if it cannot be converted to an image. With `exact = true`, specified dimensions and encoding must match. Dune allows two parts per million in the nominal frame rate to accommodate rounded rates such as 29.97 versus 30000/1001. An unavailable exact mode returns `Unsupported`.
* `queueFrames` is a preference even in exact mode. Request one to eight frames or leave it at zero for the platform default. `QueueFrames()` reports the number of capture slots in use. The camera, OS and conversion path may add latency. Extra retained buffers can cause the device to run out of free capture slots.

## Capture time and loss

`TryCaptureSample()` and `CaptureSample(timeout)` consume the same stream as the image-only methods. Each [CameraSample](../Reference/Renderer/Camera.md#camerasample) owns an `image` and a `stamp`. Use `stamp.time` in [Core clock](../Reference/Core/Time.md#capturestamp) units. A true `stamp.estimated` means callback arrival or dequeue time. A false value indicates a device or capture-session timestamp translated to the same clock. A timestamp does not guarantee synchronized exposure between devices.

The zero-based sequence includes observed skips. `DroppedFrames()` counts known losses such as evicted buffers, reported drops or native sequence gaps. Drivers can hide loss. A discontinuity marks first delivery, a gap, a change in timing source, a clock reversal or an explicit device reset signal. Discard old timing matches at a discontinuity. A first delivered frame can have a nonzero sequence after queue overflow.

* **AVFoundation** retains a bounded queue of BGRA buffers, defaulting to the newest one. It counts late delivery notices and queue overflow. On macOS 12.3 or later it compares the presentation timestamp to the session clock and uses callback arrival if that comparison is unavailable or implausible.
* **Media Foundation** queues asynchronous reads, one by default. Frames carry callback arrival estimates. An empty delivery contributes a skip. Stream ticks and discontinuity flags also signal a reset.
* **V4L2** defaults to requesting four mapped buffers and uses driver sequence gaps to count losses. A monotonic timestamp is compared to the host monotonic clock. Older or ambiguous timestamps fall back to dequeue time.

`Camera::Reopen()` retries the last successful ID and preferences, even when the initial open used a default. It starts a new timeline only after success and invalidates references returned by `Info()`. Failure leaves the previous stream object intact. Some drivers disallow two simultaneous opens. In this case first save the ID, destroy the stream and retry `Open(id, request)`. IDs can change or be reused after a disconnect. Refresh the list and confirm the intended device before reconnecting. See [monitoring devices](Devices.md).

## Camera controls

Use the [camera example](../../Examples/Renderer/Camera.cpp) as a console control panel. It opens the selected device and lists supported controls with current values, units, ranges, increments and restrictions.

```sh
Build/Presets/renderer/Examples/DuneRendererCamera --controls
```

Enter a displayed control number and a temporary value separated by a space. The example attempts one write, reads the result, restores the original value and checks restoration. Type `q` to exit without a change. Some controls persist outside the application. An unplug or error can prevent restoration.

Query `camera->Control(dune::CameraControl::Focus)` for a fresh [CameraControlInfo](../Reference/Renderer/Camera.md#cameracontrolinfo). Check `writable` and `automatic` before calling `SetControl`. Choose a finite value within the inclusive range at a whole number of steps from `minimum`. A zero step denotes continuous settings. Out-of-range and off-step requests return `InvalidArgument`. Drivers may quantize accepted values. Read back the setting to verify it.

| Control | Behavior |
| --- | --- |
| `AutoFocus`, `AutoExposure`, `AutoWhiteBalance` | Use 1 for automatic and 0 for manual or locked. Changing these can affect related ranges and write access. |
| `Focus`, `Exposure`, `WhiteBalance` | Disable the related automatic mode first. A manual write during automatic control returns `InvalidState`. |
| `Brightness`, `Contrast`, `Saturation`, `Zoom` | Device controls apply to future frames. Queued frames can retain earlier settings. |

macOS exposes the three automatic/locked switches only where the device supports both states. Windows queries [camera controls](https://learn.microsoft.com/en-us/windows/win32/api/strmif/ne-strmif-cameracontrolproperty) and video processing interfaces on the selected source. Linux uses V4L2 control queries. Driver-defined scales use the unit `device`. Exposure can use `100 us` ticks on Linux or log-base-two seconds on Windows. The exposure switch groups automatic and aperture-priority settings together on Linux. Missing interfaces, unrecognized controls and read-only writes return `Unsupported`. On disconnect or a native error, stop applying settings and refresh device state.

## Platform setup and limits

| Platform | Setup and capture path |
| --- | --- |
| [macOS](../../Source/Renderer/CameraApple.mm) | Add a nonempty `NSCameraUsageDescription` to the host application's Info.plist. For Continuity Camera on recent systems also include `NSCameraUseContinuityCameraDeviceType`. See the [example plist template](../../Examples/Renderer/Camera.plist.in) and [link options](../../Examples/CMakeLists.txt) for command-line programs. Sandboxed apps also need the camera entitlement. First open can wait up to 60 seconds for consent. AVFoundation converts the selected capture format to BGRA. |
| [Windows](../../Source/Renderer/CameraWindows.cpp) | Enable camera access for desktop apps in Windows privacy settings. The [Media Foundation source reader](https://learn.microsoft.com/en-us/windows/win32/medfound/using-the-source-reader-in-asynchronous-mode) requests RGB32 asynchronously after selecting the [native media type](https://learn.microsoft.com/en-us/windows/win32/api/mfreadwrite/nf-mfreadwrite-imfsourcereader-getnativemediatype). A format change requires reopening. |
| [Linux](../../Source/Renderer/CameraLinux.cpp) | Requires `linux/videodev2.h` at build time and read/write access to the chosen `/dev/video*` node. Discovery checks single-plane [V4L2 streaming](https://docs.kernel.org/userspace-api/media/v4l/mmap.html) devices. By default Dune requests 640 × 480 progressive YUYV with limited-range BT.601 or BT.709, then tries MJPEG. The driver can choose another size. For stepwise sizes and intervals, the probe shows representative limits and the configuration path also tries the requested size or rate rounded to a valid step. Portal-only cameras and multi-plane devices are unsupported. |

Check the returned image size as well as the mode reported at open. Frames are opaque top-down RGBA8, with no automatic mirroring, rotation or profile correction. Dune checks dimensions, row stride and buffer length before converting pixels. Frames must fit the default [image limits](Renderer.md#import-and-typography). Native capture buffers and decoder scratch space are additional.

## Verification

[CameraTest](../../Tests/Camera.cpp) uses synthetic frames and a simulated stream. It covers exact and best-match requests, queue overflow, clock resets, control conflicts, restoration, failed recovery and stale IDs. It also checks row padding, bottom-up storage, channel conversion, ownership, truncated buffers, size bounds, timeouts, lossless QOI export and device loss without starting capture. [WebcamTest](../../Tests/Webcam.cpp) draws synthetic frames to verify orientation, texture reuse, resolution changes and letterboxing. For live verification, try a denied request, grant access, check the preview's orientation and colors, save and reopen the snapshot, then unplug a removable camera during preview and test reopening it. See the [roadmap](../Development/Roadmap.md) for native evidence.

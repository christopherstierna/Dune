# Webcam capture

Enable `DUNE_RENDERER`, link `Dune::Renderer` and include [Camera.hpp](../../Include/Dune/Renderer/Camera.hpp) or `<Dune/Renderer.hpp>`. A `Camera` captures video into CPU images. It needs no drawing context, window, microphone or audio module. Use [Camera2D](Renderer.md#drawing-conventions) for a view of a scene.

## Show live video

The [Webcam example](../../Examples/Renderer/Webcam.cpp) opens the default camera and displays its feed. Allow camera access if prompted. Resize the window to see how the picture fits. Press Escape or close the window to release the camera. No images are saved.

```sh
cmake --preset renderer -DCMAKE_BUILD_TYPE=Release
cmake --build --preset renderer --target DuneRendererWebcam
Build/Presets/renderer/Examples/DuneRendererWebcam
```

The [preview loop](../../Examples/Renderer/Webcam.hpp) polls for events and new frames on the same thread. It updates a texture between draws, recreating it only when the image size changes. Each draw uses the current framebuffer size and one scale factor for both axes to preserve the aspect ratio. The example uses Metal on macOS and software elsewhere. Pass `--once` to exit after the first presentation.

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
* **Threading** — Open, use and destroy each camera on one control thread. Opening can wait for permission and device startup. For a responsive interface, capture on a worker and move completed images to the main thread for window presentation. Keep the queue bounded. Destruction stops capture. On `DeviceLost`, close the camera before opening a replacement.

## Platform setup and limits

| Platform | Setup and capture path |
| --- | --- |
| [macOS](../../Source/Renderer/CameraApple.mm) | Add a nonempty `NSCameraUsageDescription` to the host application's Info.plist. For Continuity Camera on recent systems also include `NSCameraUseContinuityCameraDeviceType`. See the [example plist template](../../Examples/Renderer/Camera.plist.in) and [link options](../../Examples/CMakeLists.txt) for command-line programs. Sandboxed apps also need the camera entitlement. First open can wait up to 60 seconds for consent. AVFoundation retains the newest BGRA buffer until polled. |
| [Windows](../../Source/Renderer/CameraWindows.cpp) | Enable camera access for desktop apps in Windows privacy settings. The [Media Foundation source reader](https://learn.microsoft.com/en-us/windows/win32/medfound/using-the-source-reader-in-asynchronous-mode) requests RGB32 asynchronously. A format change requires reopening. |
| [Linux](../../Source/Renderer/CameraLinux.cpp) | Requires `linux/videodev2.h` at build time and read/write access to the chosen `/dev/video*` node. Discovery checks single-plane [V4L2 streaming](https://docs.kernel.org/userspace-api/media/v4l/mmap.html) devices. Dune requests 640 × 480 progressive YUYV with limited-range BT.601 or BT.709, then tries MJPEG. The driver can choose another size. Portal-only cameras and multi-plane devices are unsupported. |

Native services choose the frame rate and resolution. Check the returned image size. Frames are opaque top-down RGBA8, with no automatic mirroring, rotation or profile correction. Dune checks dimensions, row stride and buffer length before converting pixels. Frames must fit the default [image limits](Renderer.md#import-and-typography). Native capture buffers and decoder scratch space are additional.

## Verification

[CameraTest](../../Tests/Camera.cpp) uses synthetic frames and a simulated stream. It checks row padding, bottom-up storage, channel conversion, ownership, truncated buffers, size bounds, timeouts, lossless QOI export and device loss without starting capture. [WebcamTest](../../Tests/Webcam.cpp) draws synthetic frames to verify orientation, texture reuse, resolution changes and letterboxing. For live verification, try a denied request, grant access, check the preview's orientation and colors, save and reopen the snapshot, then unplug a removable camera during preview and test reopening it. See the [roadmap](../Development/Roadmap.md) for native evidence.

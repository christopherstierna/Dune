# Camera · Dune Renderer

[API index](../README.md) · [Camera guide](../../Modules/Camera.md) · [Renderer/Camera example](../../../Examples/Renderer/Camera.cpp)

Link `Dune::Renderer` and include [`<Dune/Renderer/Camera.hpp>`](../../../Include/Dune/Renderer/Camera.hpp). Keep each renderer and its resources together. Window presentation runs on the main thread. Offscreen software drawing needs no display. Frame coordinates use physical pixels.

## CameraDeviceInfo

```cpp
struct CameraDeviceInfo
```

Snapshot of one video capture device.

| Member | Contract |
| --- | --- |
| `std::string id` | Opaque identifier for Camera::Open. May change after reconnection. |
| `std::string name` | Device label. Multiple devices can have the same label. |

## CameraDevices

```cpp
std::expected<std::vector<CameraDeviceInfo>, Error> CameraDevices()
```

Enumerate video inputs without starting capture. An empty list means no devices were found. Discovery does not guarantee permission, availability or a supported stream format.

## CameraPixelFormat

```cpp
enum class CameraPixelFormat
```

Native capture encoding, before conversion to an owning RGBA8 Image.

| Enumerator | Contract |
| --- | --- |
| `Any` | Accept any available encoding. |
| `Bgra` | BGRA or BGRX. |
| `Yuyv` | YUYV or YUY2. |
| `Uyvy` | UYVY. |
| `Nv12` | Bi-planar 8-bit 4:2:0. |
| `Mjpeg` | Motion JPEG. |
| `Other` | Another native encoding that the system can convert. |

## CameraMode

```cpp
struct CameraMode
```

One advertised mode or the negotiated capture mode.

| Member | Contract |
| --- | --- |
| `Size2u size{}` | Capture dimensions in pixels. |
| `double frameRate{}` | Nominal frames per second, or upper bound for a range. Zero if unknown. |
| `CameraPixelFormat format{}` | Native encoding. |
| `double minimumFrameRate{}` | Lower bound for continuous ranges. Zero for a single rate. |
| `bool operator==(const CameraMode &) const = default` | Compare all advertised mode fields, including any rate range. |

## CameraModes

```cpp
std::expected<std::vector<CameraMode>, Error> CameraModes(std::string_view id = {})
```

Probe modes of an explicit camera, or the default for an empty id. May open the native source and require permission. Results describe candidates and can change before Open.

## CameraConfig

```cpp
struct CameraConfig
```

Capture preferences. Defaults keep the backend's usual mode and buffering.

| Member | Contract |
| --- | --- |
| `Size2u size{}` | Both zero or positive dimensions within the default ImageLimits. |
| `double frameRate{}` | Zero for the default or a finite rate in [0.01,1000] frames per second. |
| `CameraPixelFormat format{}` | Native encoding preference. Does not change the returned Image format. |
| `bool exact{}` | Require specified size, encoding and rate (within two parts per million). |
| `unsigned queueFrames{}` | Preferred buffering in frames, 1 to 8. Zero selects the backend default. |

## CameraSample

```cpp
struct CameraSample
```

Converted frame with capture time, sequence number and continuity information.

| Member | Contract |
| --- | --- |
| `Image image` | Top-down opaque RGBA8, owned by this sample. |
| `CaptureStamp stamp` | Sequence counts observed frames and known skips. First sample flags a reset. |

## CameraControl

```cpp
enum class CameraControl
```

Optional controls. Automatic controls take 0 (manual or locked) or 1 (automatic).

`AutoFocus` · `Focus` · `AutoExposure` · `Exposure` · `AutoWhiteBalance` · `WhiteBalance` · `Brightness` · `Contrast` · `Saturation` · `Zoom`

## CameraControlInfo

```cpp
struct CameraControlInfo
```

A snapshot. Re-query after changing a control, automatic mode or device state.

| Member | Contract |
| --- | --- |
| `double minimum{}` | Inclusive lower bound. |
| `double maximum{}` | Inclusive upper bound. |
| `double step{}` | Increment from minimum. Zero for continuous values. |
| `double value{}` | Current setting in the reported unit. |
| `std::string unit` | "switch", a named physical unit, or "device" for a driver-defined scale. |
| `bool writable{}` | False for read-only, inactive or automatically managed settings. |
| `bool automatic{}` | True if a manual setting is currently managed by an automatic mode. |

## Camera

See [mode selection](../../Modules/Camera.md#choose-a-mode), [controls](../../Modules/Camera.md#camera-controls) and [live filters](../../../Examples/Renderer/Webcam.cpp).

```cpp
class Camera
```

A move-only webcam stream. Open, use and destroy on a single control thread. Opening and stopping can block. No Renderer, window or audio device is needed. Frames are top-down, opaque RGBA8 images that remain valid after the camera closes. The native stream can drop frames if the application cannot keep up.

| Member | Contract |
| --- | --- |
| `static std::expected<Camera, Error> Open(std::string_view id = {})` | Begin video capture. Use an id from CameraDevices(), or leave it empty for the system default (first enumerated device on Windows and Linux). An explicit id never falls back to another device. Ids are limited to 4096 bytes without NULs. On macOS, supply NSCameraUsageDescription. Opening may request user permission. Returns an error if permission, device access or format negotiation fails. |
| `static std::expected<Camera, Error> Open(std::string_view id, const CameraConfig &config)` | Open the same device with mode preferences. Unknown or invalid values fail before probing. Best match prefers the requested format, closest relative size, then closest frame rate. Exact mode returns Unsupported on substitution. Queue depth is always a preference. |
| `Camera(Camera &&) noexcept` | Transfer capture. The source can only be destroyed or assigned to. |
| `Camera &operator=(Camera &&) noexcept` | Stop any current stream and transfer the other camera's stream. |
| `~Camera()` | Stop capture and release the device. |
| `std::expected<void, Error> Reopen()` | Open the previously selected id with the original preferences, even for an initial default. Success starts a new sequence. Failure keeps the original stream, which may be disconnected. Some drivers refuse a second open while the original device is still active. |
| `const CameraDeviceInfo &Info() const noexcept` | Selected device. The reference expires on successful Reopen, assignment or destruction. |
| `CameraMode Mode() const noexcept` | Negotiated native mode at open. Check the image dimensions after dynamic device changes. |
| `unsigned QueueFrames() const noexcept` | Actual capture queue depth, excluding additional internal driver buffering. |
| `std::uint64_t DroppedFrames() const noexcept` | Known skipped frames since open. Counts may exclude losses hidden by the driver. |
| `std::expected<CameraControlInfo, Error> Control(CameraControl control) const` | Query this stream's device. Unsupported controls return ErrorCode::Unsupported. |
| `std::expected<void, Error> SetControl(CameraControl control, double value)` | Set one finite, in-range, step-aligned value. Disable automatic mode first for manual edits. Returns InvalidState for conflicting automatic control and Unsupported for read-only settings. Changes can persist on the device. Read back the value to check for driver adjustment. |
| `std::expected<std::optional<CameraSample>, Error> TryCaptureSample()` | Consume the next frame and its timestamp without waiting. An empty optional means no new sample. |
| `std::expected<CameraSample, Error> CaptureSample(std::chrono::milliseconds timeout = std::chrono::seconds{ 5 })` | Wait for a timestamped frame with the same timeout bounds as CaptureFrame. |
| `std::expected<std::optional<Image>, Error> TryCaptureFrame()` | Consume an available frame without waiting for another one to arrive. An empty optional means no new sample. Conversion runs on the calling thread. Destroy and reopen the camera after device loss. |
| `std::expected<Image, Error> CaptureFrame(std::chrono::milliseconds timeout = std::chrono::seconds{ 5 })` | Wait for one frame, then convert it to an owning image. The timeout bounds the wait for data, excluding native calls and conversion. Valid range is 0 to 60 seconds inclusive. Timeout returns InvalidState and allows retry. |

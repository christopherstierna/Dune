# Devices · Dune Renderer

[API index](../README.md) · [Devices guide](../../Modules/Devices.md) · [Renderer/CameraDevices example](../../../Examples/Renderer/CameraDevices.cpp)

Link `Dune::Renderer` and include [`<Dune/Renderer/Devices.hpp>`](../../../Include/Dune/Renderer/Devices.hpp). Keep each renderer and its resources together. Window presentation runs on the main thread. Offscreen software drawing needs no display. Frame coordinates use physical pixels.

## CameraDeviceSnapshot

```cpp
struct CameraDeviceSnapshot
```

Snapshot of a connected camera. Mode probing is opt-in and can require permission.

| Member | Contract |
| --- | --- |
| `CameraDeviceInfo device` | Opaque id and label at the time of discovery. |
| `std::vector<CameraMode> modes` | Unique advertised modes, empty when unprobed or unavailable. |
| `std::optional<Error> modeError` | A failed probe does not imply disconnection. |

## CameraDeviceChangeKind

```cpp
enum class CameraDeviceChangeKind
```

Differences between two successful camera polls.

| Enumerator | Contract |
| --- | --- |
| `Connected` | New identifier. |
| `Disconnected` | Identifier disappeared. |
| `CapabilitiesChanged` | Name, advertised modes or mode probe error category changed. |

## CameraDeviceChange

```cpp
struct CameraDeviceChange
```

One change with the latest snapshot, or the last known one on removal.

| Member | Contract |
| --- | --- |
| `CameraDeviceChangeKind kind{}` |  |
| `CameraDeviceSnapshot camera` |  |

## CameraDeviceMonitor

See [device discovery](../../Modules/Devices.md) and [the camera inspector](../../../Examples/Renderer/CameraDevices.cpp).

```cpp
class CameraDeviceMonitor
```

Headless camera monitor. Poll on one control thread outside the capture path. No subscriptions or device switching. Short-lived changes between polls can be missed.

| Member | Contract |
| --- | --- |
| `explicit CameraDeviceMonitor(bool probeModes = false) noexcept` | Pass true to query each device's modes on every refresh. Probing can temporarily open a device, request permission or fail while it is in use. The default only enumerates devices. |
| `std::expected<std::vector<CameraDeviceChange>, Error> Refresh()` | Report all initial connections, then only differences. An enumeration failure preserves the previous snapshot. Check individual modeError fields separately when probing. |
| `std::span<const CameraDeviceSnapshot> Devices() const noexcept` | Borrow the devices from the last successful refresh until the next successful refresh. |

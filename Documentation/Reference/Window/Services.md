# Services · Dune Window

[API index](../README.md) · [Services guide](../../Modules/Services.md) · [Window/Services example](../../../Examples/Window/Services.cpp)

Link `Dune::Window` and include [`<Dune/Window/Services.hpp>`](../../../Include/Dune/Window/Services.hpp). Create and use windows on the main thread. A successful request can be asynchronous. Query capabilities before requesting optional operations. Unsupported operations return `ErrorCode::Unsupported`.

## AppearanceMode

```cpp
enum class AppearanceMode
```

Desktop preference for application surfaces.

`Light` · `Dark`

## SystemAppearance

```cpp
struct SystemAppearance
```

Desktop snapshot. Empty values indicate unavailable roles, including unspecified preferences.

| Member | Contract |
| --- | --- |
| `std::optional<AppearanceMode> mode` | Preferred application mode. |
| `std::optional<Color> accent` | Accent or window colorization color. |
| `std::optional<Color> background` | Window background. |
| `std::optional<Color> surface` | Editable or control surface. |
| `std::optional<Color> text` | Normal foreground. |
| `std::optional<Color> selection` | Selected text background. |
| `std::optional<Color> selectedText` | Selected text foreground. |
| `std::optional<bool> highContrast` | Increased contrast requested. |
| `std::optional<bool> reducedMotion` | Reduced animation requested. |
| `bool operator==(const SystemAppearance &) const = default` | Exact comparison including field availability. |

## AppearanceField

```cpp
enum class AppearanceField : unsigned
```

Independent changes, including gaining or losing a role.

`Mode = 1` · `Accent = 2` · `Background = 4` · `Surface = 8` · `Text = 16` · `Selection = 32` · `SelectedText = 64` · `HighContrast = 128` · `ReducedMotion = 256`

## EventAppearanceChanged

```cpp
struct EventAppearanceChanged
```

Application event after the first successful GetSystemAppearance(). Samples may coalesce.

| Member | Contract |
| --- | --- |
| `SystemAppearance appearance` | Complete updated snapshot. |
| `Flags<AppearanceField> changed` | Differences from the previous observation. |

## GetSystemAppearance

```cpp
std::expected<SystemAppearance, Error> GetSystemAppearance()
```

Read system settings on the window thread with a live window. The first successful query starts change detection during event dispatch until the last window closes.

## NotificationPermission

```cpp
enum class NotificationPermission
```

Authorization is distinct from service availability and visible delivery.

| Enumerator | Contract |
| --- | --- |
| `Unknown` | No permission query available. Submission may still succeed. |
| `NotDetermined` | Explicit permission request required before sending. |
| `Allowed` | Authorized by the desktop. |
| `Denied` | User or policy disabled access. |

## NotificationStatus

```cpp
struct NotificationStatus
```

Current desktop notification service and supported callbacks.

| Member | Contract |
| --- | --- |
| `bool available{}` | Can contact a compatible service. |
| `NotificationPermission permission = NotificationPermission::Unknown` | Current authorization. |
| `bool canRequest{}` | Permission can be requested explicitly. |
| `bool activation{}` | Service can report activation by the user. |
| `bool dismissal{}` | Service can report removal or expiration. |

## Notification

```cpp
struct Notification
```

Borrowed submission data. All text is UTF-8 without NUL. The desktop may shorten it.

| Member | Contract |
| --- | --- |
| `std::string_view title` | 1–256 bytes. Windows limit is also 63 UTF-16 units. |
| `std::string_view body` | Up to 4096 bytes. Windows limit is also 255 UTF-16 units. |
| `std::span<const Color> icon{}` | Optional tightly packed top-down RGBA. A preview attachment on macOS. |
| `Size2u size{}` | 1–256 per axis in pixels, or zero on both axes to omit the icon. |

## NotificationId

```cpp
using NotificationId = std::uint64_t
```

Process-local submission identifier. Zero is reserved for permission responses.

## NotificationAction

```cpp
enum class NotificationAction
```

Asynchronous notification or permission result.

| Enumerator | Contract |
| --- | --- |
| `Activated` | User selected the notification. |
| `Dismissed` | Removed or expired. |
| `PermissionGranted` | Permission request succeeded. |
| `PermissionDenied` | Permission request declined. |
| `PermissionFailed` | Service could not complete the request. |

## EventNotification

```cpp
struct EventNotification
```

Application event. Delivery and individual callbacks depend on desktop support.

| Member | Contract |
| --- | --- |
| `NotificationId id` | SendNotification result, or zero for a permission response. |
| `NotificationAction action` | Report from the service. |

## GetNotificationStatus

```cpp
std::expected<NotificationStatus, Error> GetNotificationStatus()
```

Inspect service availability on the window thread with a live window. Never prompts.

## RequestNotificationPermission

```cpp
std::expected<void, Error> RequestNotificationPermission()
```

Start an asynchronous request on the window thread when canRequest is true. Success queues a later EventNotification with ID zero while windows remain open.

## SendNotification

```cpp
std::expected<std::optional<NotificationId>, Error> SendNotification(const Notification &notification)
```

Submit on the window thread with a live window. Never prompts. An ID indicates accepted submission only. Empty optional means denied. Unsupported means no service. Request permission first for NotDetermined, otherwise the call returns InvalidState.

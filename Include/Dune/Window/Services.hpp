#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>

#include <Dune/Core/Color.hpp>
#include <Dune/Core/Error.hpp>
#include <Dune/Core/Flags.hpp>
#include <Dune/Core/Geometry.hpp>
#include <Dune/Window/Export.hpp>

namespace dune {
/// @addtogroup Window
/// @{

/// Desktop preference for application surfaces.
enum class AppearanceMode { Light, Dark };

/// Desktop snapshot. Empty values indicate unavailable roles, including unspecified preferences.
struct SystemAppearance {
  std::optional<AppearanceMode> mode; ///< Preferred application mode.
  std::optional<Color> accent;        ///< Accent or window colorization color.
  std::optional<Color> background;    ///< Window background.
  std::optional<Color> surface;       ///< Editable or control surface.
  std::optional<Color> text;          ///< Normal foreground.
  std::optional<Color> selection;     ///< Selected text background.
  std::optional<Color> selectedText;  ///< Selected text foreground.
  std::optional<bool> highContrast;   ///< Increased contrast requested.
  std::optional<bool> reducedMotion;  ///< Reduced animation requested.

  /// Exact comparison including field availability.
  bool operator==(const SystemAppearance &) const = default;
};

/// Independent changes, including gaining or losing a role.
enum class AppearanceField : unsigned {
  Mode = 1,
  Accent = 2,
  Background = 4,
  Surface = 8,
  Text = 16,
  Selection = 32,
  SelectedText = 64,
  HighContrast = 128,
  ReducedMotion = 256
};

/// Application event after the first successful GetSystemAppearance(). Samples may coalesce.
struct EventAppearanceChanged {
  SystemAppearance appearance;    ///< Complete updated snapshot.
  Flags<AppearanceField> changed; ///< Differences from the previous observation.
};

/// Read system settings on the window thread with a live window. The first successful
/// query starts change detection during event dispatch until the last window closes.
[[nodiscard]] DUNE_WINDOW_API std::expected<SystemAppearance, Error> GetSystemAppearance();

/// Authorization is distinct from service availability and visible delivery.
enum class NotificationPermission {
  Unknown,       ///< No permission query available. Submission may still succeed.
  NotDetermined, ///< Explicit permission request required before sending.
  Allowed,       ///< Authorized by the desktop.
  Denied         ///< User or policy disabled access.
};

/// Current desktop notification service and supported callbacks.
struct NotificationStatus {
  bool available{};                                                    ///< Can contact a compatible service.
  NotificationPermission permission = NotificationPermission::Unknown; ///< Current authorization.
  bool canRequest{}; ///< Permission can be requested explicitly.
  bool activation{}; ///< Service can report activation by the user.
  bool dismissal{};  ///< Service can report removal or expiration.
};

/// Borrowed submission data. All text is UTF-8 without NUL. The desktop may shorten it.
struct Notification {
  std::string_view title;        ///< 1–256 bytes. Windows limit is also 63 UTF-16 units.
  std::string_view body;         ///< Up to 4096 bytes. Windows limit is also 255 UTF-16 units.
  std::span<const Color> icon{}; ///< Optional tightly packed top-down RGBA. A preview attachment on macOS.
  Size2u size{};                 ///< 1–256 per axis in pixels, or zero on both axes to omit the icon.
};

/// Process-local submission identifier. Zero is reserved for permission responses.
using NotificationId = std::uint64_t;

/// Asynchronous notification or permission result.
enum class NotificationAction {
  Activated,         ///< User selected the notification.
  Dismissed,         ///< Removed or expired.
  PermissionGranted, ///< Permission request succeeded.
  PermissionDenied,  ///< Permission request declined.
  PermissionFailed   ///< Service could not complete the request.
};

/// Application event. Delivery and individual callbacks depend on desktop support.
struct EventNotification {
  NotificationId id;         ///< SendNotification result, or zero for a permission response.
  NotificationAction action; ///< Report from the service.
};

/// Inspect service availability on the window thread with a live window. Never prompts.
[[nodiscard]] DUNE_WINDOW_API std::expected<NotificationStatus, Error> GetNotificationStatus();

/// Start an asynchronous request on the window thread when canRequest is true.
/// Success queues a later EventNotification with ID zero while windows remain open.
[[nodiscard]] DUNE_WINDOW_API std::expected<void, Error> RequestNotificationPermission();

/// Submit on the window thread with a live window. Never prompts. An ID indicates
/// accepted submission only. Empty optional means denied. Unsupported means no service.
/// Request permission first for NotDetermined, otherwise the call returns InvalidState.
[[nodiscard]] DUNE_WINDOW_API std::expected<std::optional<NotificationId>, Error>
SendNotification(const Notification &notification);
/// @}
} // namespace dune

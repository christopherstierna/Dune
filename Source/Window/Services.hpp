#pragma once

#include "Peer.hpp"

#include <Dune/Window/Services.hpp>

namespace dune::detail {
Clock::time_point PumpServices(Clock::time_point deadline);
void ReleaseServices();

std::expected<SystemAppearance, Error> NativeAppearance(bool);
std::expected<NotificationStatus, Error> NativeNotificationStatus();
Status NativeRequestPermission();
enum class Submission { Accepted, Denied };
using NotificationReply = std::expected<Submission, Error>;
NotificationReply NativeNotify(NotificationId id, const Notification &notification);
void PollNativeServices();
void ReleaseNativeServices();

inline Flags<AppearanceField> AppearanceChanges(const SystemAppearance &a, const SystemAppearance &b) {
  Flags<AppearanceField> mask;
  mask.Set(AppearanceField::Mode, a.mode != b.mode);
  mask.Set(AppearanceField::Accent, a.accent != b.accent);
  mask.Set(AppearanceField::Background, a.background != b.background);
  mask.Set(AppearanceField::Surface, a.surface != b.surface);
  mask.Set(AppearanceField::Text, a.text != b.text);
  mask.Set(AppearanceField::Selection, a.selection != b.selection);
  mask.Set(AppearanceField::SelectedText, a.selectedText != b.selectedText);
  mask.Set(AppearanceField::HighContrast, a.highContrast != b.highContrast);
  mask.Set(AppearanceField::ReducedMotion, a.reducedMotion != b.reducedMotion);
  return mask;
}

inline bool ValidNotification(const Notification &notice) {
  const auto [width, height] = notice.size;
  const bool validIcon = notice.icon.empty()
                             ? !width && !height
                             : width <= 256 && height <= 256 && notice.icon.size() == width * height;
  return validIcon && !notice.title.empty() && notice.title.size() <= 256 && notice.body.size() <= 4096 &&
         ValidText(notice.title) && ValidText(notice.body);
}

// Keep authorization and submission separate. Unknown allows desktops without a
// permission query to attempt delivery. A rejected request never receives an ID.
template <class Submit>
std::expected<std::optional<NotificationId>, Error> SubmitNotification(const NotificationStatus &service,
                                                                       NotificationId id, Submit submit) {
  if (!service.available) {
    return Unsupported("Desktop notifications");
  }
  if (service.permission == NotificationPermission::Denied) {
    return std::nullopt;
  }
  if (service.permission == NotificationPermission::NotDetermined) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Request notification permission first" });
  }
  auto result = submit(id);
  if (!result) {
    return std::unexpected(result.error());
  }
  if (*result == Submission::Denied) {
    return std::nullopt;
  }
  return id;
}
} // namespace dune::detail

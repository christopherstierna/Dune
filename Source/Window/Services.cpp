#include "Services.hpp"

#include <algorithm>
#include <chrono>

namespace dune {
namespace {
using namespace std::chrono_literals;

std::optional<SystemAppearance> previous;
Clock::time_point nextSample{};
bool notificationsActive{};
NotificationId nextNotification = 1;

auto WrongThread() {
  return std::unexpected(
      Error{ ErrorCode::InvalidState, "Desktop services require a live window on this thread" });
}

std::expected<SystemAppearance, Error> Sample(bool polling) {
  auto value = detail::NativeAppearance(polling);
  if (value) {
    if (previous) {
      if (auto changes = detail::AppearanceChanges(*previous, *value)) {
        detail::EmitGlobal(EventAppearanceChanged{ *value, changes });
      }
    }
    previous = *value;
  }
  nextSample = Clock::now() + 250ms;
  return value;
}
} // namespace

std::expected<SystemAppearance, Error> GetSystemAppearance() {
  if (!detail::IsWindowThread()) {
    return WrongThread();
  }
  return Sample(false);
}

std::expected<NotificationStatus, Error> GetNotificationStatus() {
  if (!detail::IsWindowThread()) {
    return WrongThread();
  }
  return detail::NativeNotificationStatus();
}

detail::Status RequestNotificationPermission() {
  auto status = GetNotificationStatus();
  if (!status) {
    return std::unexpected(status.error());
  }
  if (!status->available || !status->canRequest) {
    return detail::Unsupported("Notification permission request");
  }
  auto result = detail::NativeRequestPermission();
  if (result) {
    notificationsActive = true;
  }
  return result;
}

std::expected<std::optional<NotificationId>, Error> SendNotification(const Notification &notification) {
  if (!detail::ValidNotification(notification)) {
    return std::unexpected(Error{ ErrorCode::InvalidArgument, "Invalid notification text or icon" });
  }
  auto service = GetNotificationStatus();
  if (!service) {
    return std::unexpected(service.error());
  }
  return detail::SubmitNotification(*service, nextNotification++, [&](NotificationId id) {
    auto result = detail::NativeNotify(id, notification);
    if (result && *result == detail::Submission::Accepted) {
      notificationsActive = true;
    }
    return result;
  });
}

Clock::time_point detail::PumpServices(Clock::time_point deadline) {
  if (notificationsActive) {
    PollNativeServices();
    deadline = std::min(deadline, Clock::now() + 100ms);
  }
  if (previous) {
    if (Clock::now() >= nextSample) {
      Sample(true);
    }
    deadline = std::min(deadline, nextSample);
  }
  return deadline;
}

void detail::ReleaseServices() {
  previous.reset();
  notificationsActive = false;
  ReleaseNativeServices();
}
} // namespace dune

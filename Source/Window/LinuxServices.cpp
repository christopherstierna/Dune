#include "Services.hpp"

#ifdef DUNE_WINDOW_PORTAL
#include "ServiceProtocol.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>

namespace dune::detail {
namespace {
constexpr auto Portal = "org.freedesktop.portal.Desktop";
constexpr auto PortalPath = "/org/freedesktop/portal/desktop";
constexpr auto Settings = "org.freedesktop.portal.Settings";
constexpr auto Notices = "org.freedesktop.Notifications";
constexpr auto NoticePath = "/org/freedesktop/Notifications";

struct PendingNotice {
  guint32 native{};
  NotificationId id{};
};

struct Services {
  GMainContext *context = g_main_context_new();
  GDBusConnection *bus{};
  guint settingsSubscription{};
  guint noticesSubscription{};
  guint portalOwner{};
  guint noticesOwner{};
  std::optional<SystemAppearance> appearance;
  bool markup{};
  bool actions{};
  std::array<PendingNotice, 256> pending{};
  std::array<EventNotification, 256> replies{};
  std::size_t count{};

  ~Services() {
    if (bus) {
      Unwatch(settingsSubscription, portalOwner);
      Unwatch(noticesSubscription, noticesOwner);
      g_dbus_connection_close(bus, nullptr, nullptr, nullptr);
      g_object_unref(bus);
    }
    g_main_context_unref(context);
  }

  static void Signal(GDBusConnection *, const gchar *, const gchar *, const gchar *, const gchar *signal,
                     GVariant *parameters, gpointer context) {
    auto &state = *static_cast<Services *>(context);
    if (g_variant_get_size(parameters) > 65536) {
      return;
    }
    if (g_str_equal(signal, "SettingChanged") && g_variant_is_of_type(parameters, G_VARIANT_TYPE("(ssv)"))) {
      if (state.appearance) {
        const char *group{}, *key{};
        g_autoptr(GVariant) value = nullptr;
        g_variant_get(parameters, "(&s&sv)", &group, &key, &value);
        ApplySetting(*state.appearance, group, key, value);
      }
      return;
    }
    if (g_str_equal(signal, "NameOwnerChanged") &&
        g_variant_is_of_type(parameters, G_VARIANT_TYPE("(sss)"))) {
      const char *service{}, *oldOwner{};
      g_variant_get(parameters, "(&s&s&s)", &service, &oldOwner, nullptr);
      if (*oldOwner) {
        if (g_str_equal(service, Notices)) {
          state.pending = {};
        } else if (g_str_equal(service, Portal)) {
          state.appearance.reset();
        }
      }
      return;
    }
    guint32 native{};
    NotificationAction action{};
    if (g_str_equal(signal, "ActionInvoked") && g_variant_is_of_type(parameters, G_VARIANT_TYPE("(us)"))) {
      const char *name{};
      g_variant_get(parameters, "(u&s)", &native, &name);
      if (!g_str_equal(name, "default")) {
        return;
      }
      action = NotificationAction::Activated;
    } else if (g_str_equal(signal, "NotificationClosed") &&
               g_variant_is_of_type(parameters, G_VARIANT_TYPE("(uu)"))) {
      g_variant_get_child(parameters, 0, "u", &native);
      action = NotificationAction::Dismissed;
    } else {
      return;
    }
    for (auto &entry : state.pending) {
      if (entry.id && entry.native == native) {
        if (state.count < state.replies.size()) {
          state.replies[state.count++] = { entry.id, action };
        }
        if (action == NotificationAction::Dismissed) {
          entry = {};
        }
        return;
      }
    }
  }

  void Connect() {
    // The host may have its own GLib loop. Keep both subscription dispatch and
    // bus disconnection policy private to this window session.
    g_autofree char *address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
    if (!address) {
      return;
    }
    constexpr auto flags = static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                                             G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION);
    g_main_context_push_thread_default(context);
    bus = g_dbus_connection_new_for_address_sync(address, flags, nullptr, nullptr, nullptr);
    if (bus) {
      g_dbus_connection_set_exit_on_close(bus, FALSE);
    }
    g_main_context_pop_thread_default(context);
  }

  guint WatchOwner(const char *service) {
    return g_dbus_connection_signal_subscribe(bus, "org.freedesktop.DBus", "org.freedesktop.DBus",
                                              "NameOwnerChanged", "/org/freedesktop/DBus", service,
                                              G_DBUS_SIGNAL_FLAGS_NONE, Signal, this, nullptr);
  }

  // A failed first operation never starts monitoring. Remove its signal sources
  // so an idle application cannot accumulate replies on an unpumped context.
  void Unwatch(guint &events, guint &owner) {
    for (auto subscription : { events, owner }) {
      if (subscription) {
        g_dbus_connection_signal_unsubscribe(bus, subscription);
      }
    }
    events = owner = 0;
  }

  void WatchSettings() {
    if (!settingsSubscription) {
      g_main_context_push_thread_default(context);
      portalOwner = WatchOwner(Portal);
      settingsSubscription =
          g_dbus_connection_signal_subscribe(bus, Portal, Settings, "SettingChanged", PortalPath, nullptr,
                                             G_DBUS_SIGNAL_FLAGS_NONE, Signal, this, nullptr);
      g_main_context_pop_thread_default(context);
    }
  }

  void WatchNotifications() {
    if (!noticesSubscription) {
      g_main_context_push_thread_default(context);
      noticesOwner = WatchOwner(Notices);
      noticesSubscription =
          g_dbus_connection_signal_subscribe(bus, Notices, Notices, nullptr, NoticePath, nullptr,
                                             G_DBUS_SIGNAL_FLAGS_NONE, Signal, this, nullptr);
      g_main_context_pop_thread_default(context);
    }
  }

  void Dispatch() {
    for (int i = 0; i < 32; ++i) {
      if (!g_main_context_iteration(context, FALSE)) {
        break;
      }
    }
    for (std::size_t i = 0; i < count; ++i) {
      EmitGlobal(replies[i]);
    }
    count = 0;
  }
};

std::unique_ptr<Services> services;

bool Connect() {
  if (!services || g_dbus_connection_is_closed(services->bus)) {
    services = std::make_unique<Services>();
    services->Connect();
    if (!services->bus) {
      services.reset();
      return false;
    }
  }
  services->Dispatch();
  return true;
}

bool Missing(GError *error) {
  return g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD) ||
         g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_INTERFACE) ||
         g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN) ||
         g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER);
}

bool Denied(GError *error) {
  return g_error_matches(error, G_DBUS_ERROR, G_DBUS_ERROR_ACCESS_DENIED) ||
         g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED);
}
} // namespace

std::expected<SystemAppearance, Error> NativeAppearance(bool polling) {
  // Avoid a synchronous portal call from a timed wait, even after losing the service.
  // An explicit query can reconnect and read the complete snapshot again.
  if (polling) {
    if (!services || g_dbus_connection_is_closed(services->bus)) {
      return SystemAppearance{};
    }
    services->Dispatch();
    return services->appearance.value_or(SystemAppearance{});
  }
  if (!Connect()) {
    return Unsupported("Settings portal");
  }
  services->WatchSettings();
  const char *names[]{ AppearanceGroup, InterfaceGroup, nullptr };
  g_autoptr(GError) error = nullptr;
  g_autoptr(GVariant) reply = g_dbus_connection_call_sync(
      services->bus, Portal, PortalPath, Settings, "ReadAll", g_variant_new("(^as)", names),
      G_VARIANT_TYPE("(a{sa{sv}})"), G_DBUS_CALL_FLAGS_NONE, 1500, nullptr, &error);
  if ((!reply || g_variant_get_size(reply) > 1024 * 1024) && !services->appearance) {
    services->Unwatch(services->settingsSubscription, services->portalOwner);
  }
  if (!reply) {
    if (Missing(error)) {
      return Unsupported("Settings portal");
    }
    return PlatformError(error ? error->message : "Invalid desktop settings");
  }
  if (g_variant_get_size(reply) > 1024 * 1024) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Oversized settings reply" });
  }
  const auto result = ReadSettings(reply);
  services->appearance = result;
  return result;
}

std::expected<NotificationStatus, Error> NativeNotificationStatus() {
  if (!Connect()) {
    return NotificationStatus{};
  }
  g_autoptr(GError) error = nullptr;
  g_autoptr(GVariant) reply =
      g_dbus_connection_call_sync(services->bus, Notices, NoticePath, Notices, "GetCapabilities", nullptr,
                                  G_VARIANT_TYPE("(as)"), G_DBUS_CALL_FLAGS_NONE, 1500, nullptr, &error);
  if (!reply) {
    if (Missing(error)) {
      return NotificationStatus{};
    }
    if (Denied(error)) {
      return NotificationStatus{ true, NotificationPermission::Denied };
    }
    return PlatformError(error ? error->message : "Invalid notification capabilities");
  }
  if (g_variant_get_size(reply) > 65536) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Oversized notification capabilities" });
  }
  g_autoptr(GVariant) list = g_variant_get_child_value(reply, 0);
  GVariantIter iter;
  g_variant_iter_init(&iter, list);
  const char *capability{};
  services->markup = false;
  services->actions = false;
  while (g_variant_iter_next(&iter, "&s", &capability)) {
    services->markup |= g_str_equal(capability, "body-markup");
    services->actions |= g_str_equal(capability, "actions");
  }
  return NotificationStatus{ .available = true, .activation = services->actions, .dismissal = true };
}

Status NativeRequestPermission() {
  return Unsupported("Notification permission request");
}

NotificationReply NativeNotify(NotificationId identifier, const Notification &notification) {
  services->WatchNotifications();
  auto *args = NotificationArguments(notification, services->markup, services->actions);
  g_autoptr(GError) error = nullptr;
  g_autoptr(GVariant) reply =
      g_dbus_connection_call_sync(services->bus, Notices, NoticePath, Notices, "Notify", args,
                                  G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 1500, nullptr, &error);
  guint32 native{};
  if (reply) {
    g_variant_get(reply, "(u)", &native);
  }
  if (!native && std::ranges::none_of(services->pending, &PendingNotice::id)) {
    services->Unwatch(services->noticesSubscription, services->noticesOwner);
  }
  if (!reply) {
    if (Denied(error)) {
      return Submission::Denied;
    }
    if (Missing(error)) {
      return Unsupported("Desktop notifications");
    }
    return PlatformError(error ? error->message : "Notification service rejected submission");
  }
  if (!native) {
    return PlatformError("Invalid notification identifier");
  }
  // Some daemons never signal expiry. Bound correlation history to the latest 256 submissions.
  auto &pending = services->pending;
  auto slot = std::ranges::find(pending, native, &PendingNotice::native);
  if (slot == pending.end()) {
    slot = std::ranges::min_element(pending, {}, &PendingNotice::id);
  }
  *slot = { native, identifier };
  return Submission::Accepted;
}

void PollNativeServices() {
  if (services) {
    services->Dispatch();
  }
}

void ReleaseNativeServices() {
  services.reset();
}
} // namespace dune::detail
#else
namespace dune::detail {
std::expected<SystemAppearance, Error> NativeAppearance(bool) {
  return Unsupported("Settings portal");
}
std::expected<NotificationStatus, Error> NativeNotificationStatus() {
  return NotificationStatus{};
}
Status NativeRequestPermission() {
  return Unsupported("Notification permission request");
}
NotificationReply NativeNotify(NotificationId, const Notification &) {
  return Unsupported("Desktop notifications");
}
void PollNativeServices() {}
void ReleaseNativeServices() {}
} // namespace dune::detail
#endif

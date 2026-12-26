#pragma once

#include <gio/gio.h>
#include <string>

#include <Dune/Window/Services.hpp>

namespace dune::detail {
inline constexpr auto AppearanceGroup = "org.freedesktop.appearance";
inline constexpr auto InterfaceGroup = "org.gnome.desktop.interface";

inline void ApplySetting(SystemAppearance &result, std::string_view group, std::string_view key,
                         GVariant *value) {
  if (group == InterfaceGroup && key == "enable-animations" &&
      g_variant_is_of_type(value, G_VARIANT_TYPE_BOOLEAN)) {
    result.reducedMotion = !g_variant_get_boolean(value);
  } else if (group == AppearanceGroup && key == "accent-color" &&
             g_variant_is_of_type(value, G_VARIANT_TYPE("(ddd)"))) {
    double r{}, g{}, b{};
    g_variant_get(value, "(ddd)", &r, &g, &b);
    const auto valid = [](double channel) { return channel >= 0 && channel <= 1; };
    result.accent.reset();
    if (valid(r) && valid(g) && valid(b)) {
      result.accent = Color{ ToByte(r), ToByte(g), ToByte(b) };
    }
  } else if (group == AppearanceGroup && g_variant_is_of_type(value, G_VARIANT_TYPE_UINT32)) {
    const auto preference = g_variant_get_uint32(value);
    if (key == "color-scheme") {
      result.mode.reset();
      if (preference == 1 || preference == 2) {
        result.mode = preference == 1 ? AppearanceMode::Dark : AppearanceMode::Light;
      }
    } else if (key == "contrast") {
      result.highContrast.reset();
      if (preference == 1) {
        result.highContrast = true;
      }
    }
  }
}

// Called only after GDBus verifies the signature of the bounded ReadAll response.
inline SystemAppearance ReadSettings(GVariant *reply) {
  SystemAppearance result;
  g_autoptr(GVariant) groups = g_variant_get_child_value(reply, 0);
  for (const char *group : { AppearanceGroup, InterfaceGroup }) {
    g_autoptr(GVariant) fields = g_variant_lookup_value(groups, group, G_VARIANT_TYPE_VARDICT);
    if (fields) {
      for (const char *name : { "accent-color", "color-scheme", "contrast", "enable-animations" }) {
        g_autoptr(GVariant) value = g_variant_lookup_value(fields, name, nullptr);
        if (value) {
          ApplySetting(result, group, name, value);
        }
      }
    }
  }
  return result;
}

// Borrow only validated UTF-8 and tightly packed RGBA from the caller.
inline GVariant *NotificationArguments(const Notification &notification, bool markup, bool hasActions) {
  GVariantBuilder hints;
  g_variant_builder_init(&hints, G_VARIANT_TYPE_VARDICT);
  if (!notification.icon.empty()) {
    static_assert(sizeof(Color) == 4);
    const auto width = static_cast<int>(notification.size.x);
    const auto height = static_cast<int>(notification.size.y);
    auto *pixels = g_variant_new_fixed_array(G_VARIANT_TYPE_BYTE, notification.icon.data(),
                                             notification.icon.size_bytes(), 1);
    g_variant_builder_add(&hints, "{sv}", "image-data",
                          g_variant_new("(iiibii@ay)", width, height, width * 4, TRUE, 8, 4, pixels));
  }
  const std::string title{ notification.title };
  const std::string body{ notification.body };
  g_autofree char *escaped = markup ? g_markup_escape_text(body.c_str(), -1) : nullptr;
  const char *actions[]{ hasActions ? "default" : nullptr, "Open", nullptr };
  return g_variant_new("(susss^asa{sv}i)", "Dune", 0u, "", title.c_str(), escaped ? escaped : body.c_str(),
                       actions, &hints, -1);
}
} // namespace dune::detail

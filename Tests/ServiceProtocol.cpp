#include "../Source/Window/ServiceProtocol.hpp"

#include "Check.hpp"

#include <array>
#include <cstring>

int main() {
  using namespace dune;
  using namespace dune::detail;
  g_autoptr(GVariant) settings = g_variant_parse(
      G_VARIANT_TYPE("(a{sa{sv}})"),
      "({'org.freedesktop.appearance': {'color-scheme': <uint32 1>, 'accent-color': <(0.0, 0.5, 1.0)>,"
      "'contrast': <uint32 1>}, 'org.gnome.desktop.interface': {'enable-animations': <true>}},)",
      nullptr, nullptr, nullptr);
  CHECK(settings);
  auto appearance = ReadSettings(settings);
  CHECK(appearance.mode == AppearanceMode::Dark);
  CHECK(appearance.accent == Color{ 0, 128, 255 });
  CHECK(appearance.highContrast == true && appearance.reducedMotion == false);
  CHECK(!appearance.text && !appearance.selection);
  g_autoptr(GVariant) unspecified = g_variant_new_uint32(0);
  ApplySetting(appearance, AppearanceGroup, "color-scheme", unspecified);
  ApplySetting(appearance, AppearanceGroup, "contrast", unspecified);
  CHECK(!appearance.mode && !appearance.highContrast);
  g_autoptr(GVariant) invalid = g_variant_new("(ddd)", -1., 1., 1.);
  ApplySetting(appearance, AppearanceGroup, "accent-color", invalid);
  CHECK(!appearance.accent);
  ApplySetting(appearance, AppearanceGroup, "color-scheme", invalid);
  CHECK(!appearance.mode);

  const std::array image{ Color{ 2, 4, 6, 8 }, Color::Red };
  for (bool supported : { false, true }) {
    const Notification notice{ "Export", "x < y", image, { 2, 1 } };
    g_autoptr(GVariant) args = NotificationArguments(notice, supported, supported);
    CHECK(g_variant_is_of_type(args, G_VARIANT_TYPE("(susssasa{sv}i)")));
    const char *body{};
    g_variant_get_child(args, 4, "&s", &body);
    CHECK(g_str_equal(body, supported ? "x &lt; y" : "x < y"));
    g_autoptr(GVariant) actions = g_variant_get_child_value(args, 5);
    CHECK(g_variant_n_children(actions) == (supported ? 2u : 0u));
    g_autoptr(GVariant) hints = g_variant_get_child_value(args, 6);
    g_autoptr(GVariant) pixels = g_variant_lookup_value(hints, "image-data", G_VARIANT_TYPE("(iiibiiay)"));
    CHECK(pixels);
    int width{}, height{}, stride{}, bits{}, channels{};
    gboolean alpha{};
    g_autoptr(GVariant) bytes = nullptr;
    g_variant_get(pixels, "(iiibii@ay)", &width, &height, &stride, &alpha, &bits, &channels, &bytes);
    CHECK(width == 2 && height == 1 && stride == 8 && alpha && bits == 8 && channels == 4);
    CHECK(g_variant_get_size(bytes) == sizeof(image));
    CHECK(std::memcmp(image.data(), g_variant_get_data(bytes), sizeof(image)) == 0);
  }
}

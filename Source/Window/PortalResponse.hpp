#pragma once

#include "Dialogs.hpp"

#include <gio/gio.h>

namespace dune::detail {
inline DialogResult SelectionFromResponse(GVariant *response) {
  if (!g_variant_is_of_type(response, G_VARIANT_TYPE("(ua{sv})"))) {
    return PlatformError("Malformed desktop portal response");
  }
  guint32 status{};
  g_variant_get_child(response, 0, "u", &status);
  if (status == 1) {
    return std::nullopt;
  }
  if (status != 0) {
    return PlatformError("File chooser portal failed");
  }
  g_autoptr(GVariant) values = g_variant_get_child_value(response, 1);
  g_autoptr(GVariant) uris = g_variant_lookup_value(values, "uris", G_VARIANT_TYPE_STRING_ARRAY);
  if (!uris) {
    return PlatformError("Missing selected URIs");
  }
  if (g_variant_n_children(uris) > MaxDroppedFiles || g_variant_get_size(uris) > MaxTransferBytes) {
    return DialogLimit();
  }
  Selection selection;
  GVariantIter iterator;
  g_variant_iter_init(&iterator, uris);
  const char *entry{};
  while (g_variant_iter_next(&iterator, "&s", &entry)) {
    const auto path = uri::LocalPath(entry);
    if (path.empty()) {
      return PlatformError("Invalid or non-local file URI");
    }
    if (auto added = selection.Add(path); !added) {
      return std::unexpected(added.error());
    }
  }
  return std::move(selection.paths);
}
} // namespace dune::detail

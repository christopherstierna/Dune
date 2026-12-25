#include "../Source/Window/PortalResponse.hpp"
#include "Check.hpp"

namespace {
auto Reply(unsigned status, const std::vector<const char *> &uris) {
  GVariantBuilder data;
  g_variant_builder_init(&data, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add(&data, "{sv}", "uris", g_variant_new_strv(uris.data(), uris.size()));
  g_autoptr(GVariant) result = g_variant_ref_sink(g_variant_new("(ua{sv})", status, &data));
  return dune::detail::SelectionFromResponse(result);
}
} // namespace

int main() {
  const auto cancelled = Reply(1, {});
  CHECK(cancelled && !*cancelled);
  const auto selected = Reply(0, { "file:///tmp/R%C3%A9sum%C3%A9.txt", "file://localhost/tmp/a%20b" });
  CHECK(selected && *selected && (*selected)->size() == 2);
  CHECK((*selected)->front() == "/tmp/Résumé.txt" && (*selected)->back() == "/tmp/a b");
  CHECK(Reply(2, {}).error().Code() == dune::ErrorCode::Platform);
  CHECK(!Reply(0, { "file:///tmp/good", "file://remote/tmp/bad" }));
  CHECK(!Reply(0, { "file:///bad%00path" }));
  CHECK(Reply(0, std::vector<const char *>(1025, "file:///a")).error().Code() ==
        dune::ErrorCode::LimitExceeded);
}

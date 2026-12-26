#include "../Source/Window/StatusMenu.hpp"
#include "Check.hpp"

namespace {
constexpr dune::CommandId Restore = 0xDEADF00D12345678;
int selections{};

const dune::Command *Resolve(dune::CommandId id) {
  static const dune::Command show{ .id = Restore, .label = "Show_window", .checked = true };
  static const dune::Command hide{ .id = 2, .label = "Hide", .enabled = false };
  return id == Restore ? &show : id == 2 ? &hide : nullptr;
}

void Select(dune::CommandId id) {
  CHECK(id == Restore);
  ++selections;
}
} // namespace

int main() {
  using namespace dune::detail;
  const StatusMenu menu{ { { 0, "Main", { { Restore }, {}, { 2 } } } }, Resolve };
  const auto test = [&](const char *method, const char *args, const char *signature,
                        StatusMenu::Activate activate = Select) {
    g_autoptr(GVariant) value = g_variant_parse(nullptr, args, nullptr, nullptr, nullptr);
    CHECK(value);
    g_autoptr(GVariant) result = menu.Call(method, value, activate);
    CHECK(signature ? (result && g_variant_is_of_type(result, G_VARIANT_TYPE(signature))) : !result);
    if (signature && std::string_view(method) == "GetProperty") {
      g_autoptr(GVariant) label = nullptr;
      g_variant_get(result, "(v)", &label);
      CHECK(g_str_equal(g_variant_get_string(label, nullptr), "Show__window"));
    }
  };
  test("GetLayout", "(0, -1, @as [])", "(u(ia{sv}av))");
  test("GetLayout", "(1, 0, @as [])", "(u(ia{sv}av))");
  test("GetLayout", "(10, -1, @as [])", nullptr);
  test("GetProperty", "(2, 'label')", "(v)");
  test("GetProperty", "(2, 'unused')", nullptr);
  test("GetGroupProperties", "(@ai [], @as [])", "(a(ia{sv}))");
  test("GetGroupProperties", "([1, 2, -2, 4], ['label'])", "(a(ia{sv}))");
  test("AboutToShow", "(1,)", "(b)");
  test("AboutToShowGroup", "([1, 2, 3, 10],)", "(aiai)");
  test("Event", "(2, 'clicked', <0>, uint32 0)", "()", nullptr);
  test("Event", "(4, 'clicked', <0>, uint32 0)", "()");
  test("Event", "(-1, 'clicked', <0>, uint32 0)", nullptr);
  CHECK(selections == 0);
  test("Event", "(2, 'clicked', <0>, uint32 0)", "()");
  CHECK(selections == 1);
  test("EventGroup",
       "([(1, 'clicked', <0>, uint32 0), (2, 'hovered', <0>, uint32 0),"
       "(2, 'clicked', <0>, uint32 0), (-2, 'clicked', <0>, uint32 0)],)",
       "(ai)");
  CHECK(selections == 2);
}

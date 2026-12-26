#include "Check.hpp"

#include <cmath>
#include <string_view>

#include <Dune/GUI.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>

// The Win32 definitions must precede COM and accessibility declarations.
#include <ole2.h>
#include <oleacc.h>

namespace {
VARIANT Child(LONG index) {
  VARIANT value{};
  value.vt = VT_I4;
  value.lVal = index;
  return value;
}
} // namespace

int main() {
  using namespace dune;
  Window window{ WindowConfig{ .title = "Dune accessibility", .size = { 420, 260 }, .visible = false } };
  auto handle = std::get<Win32Handle>(window.Handle()).window;
  GUIContext ui;
  auto bridge = GUIAccessibility::Create(window);
  CHECK(bridge && !GUIAccessibility::Create(window));
  bool checked = false;
  float value = .5f;
  TextBuffer password{ "private" };
  auto submit = [&] {
    ui.BeginFrame(window);
    ui.Checkbox("Visible", checked);
    ui.Slider("Gain", value, 0, 1);
    ui.TextField("Passphrase", password, GUIField::Password);
    ui.Button("Unavailable", { .disabled = true });
    auto frame = ui.EndFrame();
    CHECK(bridge->Publish(frame));
    return frame;
  };
  auto first = submit();
  IAccessible *object{};
  CHECK(AccessibleObjectFromWindow(handle, OBJID_CLIENT, IID_IAccessible,
                                   reinterpret_cast<void **>(&object)) == S_OK &&
        object);
  LONG count{};
  CHECK(object->get_accChildCount(&count) == S_OK && count == 4);
  BSTR name{};
  CHECK(object->get_accName(Child(1), &name) == S_OK && std::wstring_view(name) == L"Visible");
  SysFreeString(name);
  VARIANT result{};
  CHECK(object->get_accRole(Child(1), &result) == S_OK && result.lVal == ROLE_SYSTEM_CHECKBUTTON);
  CHECK(object->get_accState(Child(3), &result) == S_OK && (result.lVal & STATE_SYSTEM_PROTECTED));
  BSTR secret{};
  CHECK(object->get_accValue(Child(3), &secret) == S_FALSE && !secret);
  CHECK(object->accDoDefaultAction(Child(4)) == S_FALSE);
  LONG x{}, y{}, w{}, h{};
  CHECK(object->accLocation(&x, &y, &w, &h, Child(1)) == S_OK);
  CHECK(w == std::lround(first.elements.front().bounds.width * first.scale) && h > 0);
  CHECK(object->accHitTest(x + 2, y + 2, &result) == S_OK && result.lVal == 1);
  CHECK(object->accDoDefaultAction(Child(1)) == S_OK && !checked && bridge->Dispatch(ui) == 1);
  submit();
  CHECK(checked && object->get_accFocus(&result) == S_OK && result.lVal == 1);
  CHECK(object->get_accState(Child(1), &result) == S_OK && (result.lVal & STATE_SYSTEM_CHECKED));
  CHECK(object->accDoDefaultAction(Child(2)) == S_OK && bridge->Dispatch(ui) == 1);
  submit();
  CHECK(value > .5f);
  CHECK(object->accSelect(SELFLAG_TAKEFOCUS, Child(3)) == S_OK && bridge->Dispatch(ui) == 1);
  CHECK(submit().candidate);
  object->Release();
}

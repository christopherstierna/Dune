#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "Accessibility.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <windows.h>

// The common controls and accessibility declarations need the Win32 base types first.
#include <commctrl.h>
#include <ole2.h>
#include <oleacc.h>

namespace dune::detail {
namespace {
LONG Role(GUIRole role) {
  switch (role) {
  case GUIRole::Label:
    return ROLE_SYSTEM_STATICTEXT;
  case GUIRole::Image:
    return ROLE_SYSTEM_GRAPHIC;
  case GUIRole::Button:
  case GUIRole::Node:
  case GUIRole::Pin:
    return ROLE_SYSTEM_PUSHBUTTON;
  case GUIRole::Checkbox:
  case GUIRole::Switch:
    return ROLE_SYSTEM_CHECKBUTTON;
  case GUIRole::Radio:
    return ROLE_SYSTEM_RADIOBUTTON;
  case GUIRole::Slider:
    return ROLE_SYSTEM_SLIDER;
  case GUIRole::SpinButton:
    return ROLE_SYSTEM_SPINBUTTON;
  case GUIRole::Progress:
    return ROLE_SYSTEM_PROGRESSBAR;
  case GUIRole::Separator:
    return ROLE_SYSTEM_SEPARATOR;
  case GUIRole::TextField:
  case GUIRole::Search:
  case GUIRole::Password:
    return ROLE_SYSTEM_TEXT;
  case GUIRole::Scroll:
    return ROLE_SYSTEM_PANE;
  case GUIRole::Tab:
    return ROLE_SYSTEM_PAGETAB;
  case GUIRole::Splitter:
    return ROLE_SYSTEM_SEPARATOR;
  case GUIRole::Dialog:
    return ROLE_SYSTEM_DIALOG;
  case GUIRole::Combo:
    return ROLE_SYSTEM_COMBOBOX;
  case GUIRole::List:
    return ROLE_SYSTEM_LIST;
  case GUIRole::ListItem:
    return ROLE_SYSTEM_LISTITEM;
  case GUIRole::TreeItem:
    return ROLE_SYSTEM_OUTLINEITEM;
  case GUIRole::Table:
    return ROLE_SYSTEM_TABLE;
  case GUIRole::Column:
    return ROLE_SYSTEM_COLUMNHEADER;
  case GUIRole::MenuBar:
    return ROLE_SYSTEM_MENUBAR;
  case GUIRole::MenuItem:
    return ROLE_SYSTEM_MENUITEM;
  case GUIRole::ToolBar:
    return ROLE_SYSTEM_TOOLBAR;
  default:
    return ROLE_SYSTEM_GROUPING;
  }
}
HRESULT String(BSTR *output, std::string_view text) {
  if (!output) {
    return E_POINTER;
  }
  *output = nullptr;
  if (text.empty()) {
    return S_FALSE;
  }
  const int bytes = static_cast<int>(text.size());
  int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), bytes, nullptr, 0);
  if (!length) {
    return E_INVALIDARG;
  }
  *output = SysAllocStringLen(nullptr, length);
  if (!*output) {
    return E_OUTOFMEMORY;
  }
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), bytes, *output, length);
  return S_OK;
}
HRESULT Number(VARIANT *output, LONG number) {
  if (!output) {
    return E_POINTER;
  }
  VariantInit(output);
  output->vt = VT_I4;
  output->lVal = number;
  return S_OK;
}
// MSAA simple children live on the window's apartment. The object can outlive
// the bridge, so detach the HWND and queue before dropping the owner's reference.
struct Accessible final : IAccessible {
  std::atomic<ULONG> references{ 1 };
  HWND window{};
  std::weak_ptr<GUIActions> actions;
  std::vector<GUIElement> items;
  float scale = 1;

  const GUIElement *Find(VARIANT child) const {
    if (!window || child.vt != VT_I4 || child.lVal < 1 ||
        static_cast<std::size_t>(child.lVal) > items.size()) {
      return nullptr;
    }
    return &items[child.lVal - 1];
  }
  bool Send(const GUIElement &element, GUIAction action) {
    auto queue = actions.lock();
    return queue && queue->Send(element, action);
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override {
    if (!result) {
      return E_POINTER;
    }
    *result = nullptr;
    if (id != IID_IUnknown && id != IID_IDispatch && id != IID_IAccessible) {
      return E_NOINTERFACE;
    }
    *result = static_cast<IAccessible *>(this);
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    return ++references;
  }
  ULONG STDMETHODCALLTYPE Release() override {
    auto remaining = --references;
    if (!remaining) {
      delete this;
    }
    return remaining;
  }
  HRESULT STDMETHODCALLTYPE GetTypeInfoCount(UINT *count) override {
    if (!count) {
      return E_POINTER;
    }
    *count = 0;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo **) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID, LPOLESTR *, UINT, LCID, DISPID *) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE Invoke(DISPID, REFIID, LCID, WORD, DISPPARAMS *, VARIANT *, EXCEPINFO *,
                                   UINT *) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE get_accParent(IDispatch **parent) override {
    if (!parent) {
      return E_POINTER;
    }
    *parent = nullptr;
    return window ? AccessibleObjectFromWindow(window, OBJID_WINDOW, IID_IDispatch,
                                               reinterpret_cast<void **>(parent))
                  : S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE get_accChildCount(LONG *count) override {
    if (!count) {
      return E_POINTER;
    }
    *count = static_cast<LONG>(items.size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE get_accChild(VARIANT, IDispatch **child) override {
    if (!child) {
      return E_POINTER;
    }
    *child = nullptr;
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE get_accName(VARIANT child, BSTR *name) override {
    auto e = Find(child);
    return String(name, e ? std::string_view(e->name) : "Dune");
  }
  HRESULT STDMETHODCALLTYPE get_accValue(VARIANT child, BSTR *value) override {
    auto e = Find(child);
    return String(value, e ? std::string_view(e->value) : "");
  }
  HRESULT STDMETHODCALLTYPE get_accDescription(VARIANT, BSTR *value) override {
    return String(value, {});
  }
  HRESULT STDMETHODCALLTYPE get_accRole(VARIANT child, VARIANT *role) override {
    auto e = Find(child);
    return Number(role, e ? Role(e->role) : ROLE_SYSTEM_CLIENT);
  }
  HRESULT STDMETHODCALLTYPE get_accState(VARIANT child, VARIANT *state) override {
    LONG flags = window ? 0 : STATE_SYSTEM_UNAVAILABLE;
    if (auto e = Find(child)) {
      if (e->disabled) {
        flags |= STATE_SYSTEM_UNAVAILABLE;
      }
      if (e->actions.Contains(GUIAction::Focus)) {
        flags |= STATE_SYSTEM_FOCUSABLE;
      }
      if (e->focused) {
        flags |= STATE_SYSTEM_FOCUSED;
      }
      if (e->selected) {
        flags |= e->role == GUIRole::Checkbox || e->role == GUIRole::Switch || e->role == GUIRole::Radio
                     ? STATE_SYSTEM_CHECKED
                     : STATE_SYSTEM_SELECTED;
      }
      if (e->pressed) {
        flags |= STATE_SYSTEM_PRESSED;
      }
      if (e->expanded) {
        flags |= STATE_SYSTEM_EXPANDED;
      }
      if (e->role == GUIRole::Password) {
        flags |= STATE_SYSTEM_PROTECTED;
      }
    }
    return Number(state, flags);
  }
  HRESULT STDMETHODCALLTYPE get_accHelp(VARIANT, BSTR *value) override {
    return String(value, {});
  }
  HRESULT STDMETHODCALLTYPE get_accHelpTopic(BSTR *, VARIANT, LONG *) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE get_accKeyboardShortcut(VARIANT, BSTR *value) override {
    return String(value, {});
  }
  HRESULT First(VARIANT *result, bool selected) {
    if (!result) {
      return E_POINTER;
    }
    VariantInit(result);
    for (std::size_t i = 0; i < items.size(); ++i) {
      if (selected ? items[i].selected : items[i].focused) {
        return Number(result, static_cast<LONG>(i + 1));
      }
    }
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE get_accFocus(VARIANT *result) override {
    return First(result, false);
  }
  HRESULT STDMETHODCALLTYPE get_accSelection(VARIANT *result) override {
    return First(result, true);
  }
  HRESULT STDMETHODCALLTYPE get_accDefaultAction(VARIANT child, BSTR *action) override {
    auto e = Find(child);
    if (e && e->actions.Contains(GUIAction::Activate)) {
      return String(action, "Press");
    }
    if (e && e->actions.Contains(GUIAction::Increment)) {
      return String(action, "Increment");
    }
    if (e && e->actions.Contains(GUIAction::Dismiss)) {
      return String(action, "Dismiss");
    }
    return String(action, {});
  }
  HRESULT STDMETHODCALLTYPE accSelect(LONG flags, VARIANT child) override {
    auto e = Find(child);
    if (!e) {
      return E_INVALIDARG;
    }
    return Send(*e, flags & SELFLAG_TAKESELECTION ? GUIAction::Activate : GUIAction::Focus) ? S_OK : S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE accLocation(LONG *x, LONG *y, LONG *w, LONG *h, VARIANT child) override {
    if (!x || !y || !w || !h) {
      return E_POINTER;
    }
    POINT origin{};
    RECT area{};
    if (!window || !ClientToScreen(window, &origin) || !GetClientRect(window, &area)) {
      return E_FAIL;
    }
    *x = origin.x;
    *y = origin.y;
    *w = area.right;
    *h = area.bottom;
    if (auto e = Find(child)) {
      *x += std::lround(e->bounds.x * scale);
      *y += std::lround(e->bounds.y * scale);
      *w = std::lround(e->bounds.width * scale);
      *h = std::lround(e->bounds.height * scale);
    }
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE accNavigate(LONG direction, VARIANT start, VARIANT *result) override {
    if (!result || start.vt != VT_I4) {
      return E_INVALIDARG;
    }
    VariantInit(result);
    const auto count = static_cast<LONG>(items.size());
    if (!count) {
      return S_FALSE;
    }
    if (direction == NAVDIR_FIRSTCHILD) {
      return Number(result, 1);
    }
    if (direction == NAVDIR_LASTCHILD) {
      return Number(result, count);
    }
    if (Find(start)) {
      if (direction == NAVDIR_NEXT && start.lVal < count) {
        return Number(result, start.lVal + 1);
      }
      if (direction == NAVDIR_PREVIOUS && start.lVal > 1) {
        return Number(result, start.lVal - 1);
      }
    }
    return S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE accHitTest(LONG x, LONG y, VARIANT *result) override {
    POINT pos{ x, y };
    if (!window || !ScreenToClient(window, &pos)) {
      return E_FAIL;
    }
    for (auto i = items.size(); i > 0; --i) {
      if (items[i - 1].bounds.Contains({ pos.x / scale, pos.y / scale })) {
        return Number(result, static_cast<LONG>(i));
      }
    }
    return Number(result, CHILDID_SELF);
  }
  HRESULT STDMETHODCALLTYPE accDoDefaultAction(VARIANT child) override {
    auto e = Find(child);
    if (!e) {
      return S_FALSE;
    }
    const auto action = e->actions.Contains(GUIAction::Activate)  ? GUIAction::Activate
                        : e->actions.Contains(GUIAction::Dismiss) ? GUIAction::Dismiss
                                                                  : GUIAction::Increment;
    return Send(*e, action) ? S_OK : S_FALSE;
  }
  HRESULT STDMETHODCALLTYPE put_accName(VARIANT, BSTR) override {
    return E_NOTIMPL;
  }
  HRESULT STDMETHODCALLTYPE put_accValue(VARIANT, BSTR) override {
    return E_NOTIMPL;
  }
};

struct WindowsBridge final : GUIBridge {
  Accessible *object = new Accessible;
  const HRESULT apartment = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  ~WindowsBridge() override {
    if (object->window) {
      RemoveWindowSubclass(object->window, Procedure, 1);
    }
    object->window = nullptr;
    object->actions.reset();
    object->items.clear();
    object->Release();
    if (SUCCEEDED(apartment)) {
      CoUninitialize();
    }
  }
  static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                    DWORD_PTR data) {
    auto *object = reinterpret_cast<Accessible *>(data);
    if (message == WM_GETOBJECT && static_cast<LONG>(lParam) == static_cast<LONG>(OBJID_CLIENT)) {
      return LresultFromObject(IID_IAccessible, wParam, object);
    }
    if (message == WM_NCDESTROY) {
      RemoveWindowSubclass(window, Procedure, id);
      object->window = nullptr;
    }
    return DefSubclassProc(window, message, wParam, lParam);
  }
  std::expected<void, Error> Publish(const GUIFrame &frame) override {
    if (!object->window) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "GUI owner has closed" });
    }
    auto old = std::move(object->items);
    object->items.assign(frame.elements.begin(), frame.elements.end());
    object->scale = frame.scale;
    if (!std::ranges::equal(old, object->items, {}, &GUIElement::id, &GUIElement::id)) {
      NotifyWinEvent(EVENT_OBJECT_REORDER, object->window, OBJID_CLIENT, CHILDID_SELF);
    }
    for (std::size_t i = 0; i < object->items.size(); ++i) {
      const auto &e = object->items[i];
      if (e.focused && (i >= old.size() || old[i].id != e.id || !old[i].focused)) {
        NotifyWinEvent(EVENT_OBJECT_FOCUS, object->window, OBJID_CLIENT, static_cast<LONG>(i + 1));
      }
      if (i < old.size() && old[i].id == e.id && e.value != old[i].value) {
        NotifyWinEvent(EVENT_OBJECT_VALUECHANGE, object->window, OBJID_CLIENT, static_cast<LONG>(i + 1));
      }
      if (i < old.size() && old[i].id == e.id &&
          (e.selected != old[i].selected || e.disabled != old[i].disabled || e.expanded != old[i].expanded)) {
        NotifyWinEvent(EVENT_OBJECT_STATECHANGE, object->window, OBJID_CLIENT, static_cast<LONG>(i + 1));
      }
    }
    return {};
  }
};
} // namespace

std::expected<std::unique_ptr<GUIBridge>, Error> OpenGUIBridge(Window &window,
                                                               const std::shared_ptr<GUIActions> &actions) {
  auto bridge = std::make_unique<WindowsBridge>();
  if (FAILED(bridge->apartment)) {
    return std::unexpected(Error{ ErrorCode::Platform, "GUI accessibility requires a COM UI apartment" });
  }
  bridge->object->window = std::get<Win32Handle>(window.Handle()).window;
  bridge->object->actions = actions;
  if (!SetWindowSubclass(bridge->object->window, WindowsBridge::Procedure, 1,
                         reinterpret_cast<DWORD_PTR>(bridge->object))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot expose GUI accessibility on this window" });
  }
  return bridge;
}
} // namespace dune::detail

#include "Check.hpp"

#include <Dune/Window.hpp>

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

int main() {
  using namespace dune;
  Window first{ WindowConfig{ .title = "Win32 text test", .visible = false } };
  Window second{ WindowConfig{ .title = "Second text test", .visible = false, .opacity = .5f } };
  CHECK(first.Capabilities().composition && second.Capabilities().composition);
  CHECK(first.Capabilities().touch && first.Capabilities().pen);
  const auto handle = std::get<Win32Handle>(first.Handle()).window;
  const auto other = std::get<Win32Handle>(second.Handle()).window;
  POINT point{ 40, 40 };
  CHECK(ClientToScreen(handle, &point));
  const auto location = MAKELPARAM(point.x, point.y);
  CHECK(first.SetHitTest([](Point2f) { return HitTest::Drag; }));
  CHECK(SendMessageW(handle, WM_NCHITTEST, 0, location) == HTCAPTION);
  CHECK(first.SetHitTest([](Point2f) { return HitTest::ResizeBottomRight; }));
  CHECK(SendMessageW(handle, WM_NCHITTEST, 0, location) == HTBOTTOMRIGHT);
  CHECK(first.SetHitTest({}) && SendMessageW(handle, WM_NCHITTEST, 0, location) == HTCLIENT);
  CHECK(!first.Capabilities().opacity && second.Capabilities().opacity);
  CHECK(first.Capabilities().exclusiveFullscreen);
  // A hidden HWND cannot acquire a mode, even with valid dimensions.
  const auto exclusive = first.SetExclusiveFullscreen(DisplayMode{ { 800, 600 }, 0 });
  CHECK(!exclusive && exclusive.error().Code() == ErrorCode::InvalidState);
  CHECK(!first.IsExclusiveFullscreen() && first.SetExclusiveFullscreen(std::nullopt));
  // Desktop fullscreen changes styles only. Restoring a hidden window must
  // not show or focus it as a side effect of SetWindowPlacement.
  CHECK(first.SetFullscreen(true));
  CHECK(!IsWindowVisible(handle));
  CHECK(first.SetFullscreen(false));
  CHECK(!IsWindowVisible(handle));
  CHECK(GetClassLongPtrW(handle, GCL_STYLE) & CS_OWNDC);
  CHECK(!(GetClassLongPtrW(other, GCL_STYLE) & CS_OWNDC));
  CHECK(GetWindowLongPtrW(other, GWL_EXSTYLE) & WS_EX_LAYERED);
  BYTE alpha{};
  DWORD flags{};
  CHECK(GetLayeredWindowAttributes(other, nullptr, &alpha, &flags));
  CHECK(alpha == 128 && (flags & LWA_ALPHA));
  CHECK(second.SetOpacity(0.f));
  CHECK(GetLayeredWindowAttributes(other, nullptr, &alpha, &flags) && alpha == 0);
  CHECK(second.SetOpacity(1.f));
  CHECK(GetLayeredWindowAttributes(other, nullptr, &alpha, &flags) && alpha == 255);
  // Win32 sends application activation to every top-level window.
  for (const auto active : { TRUE, FALSE }) {
    SendMessageW(handle, WM_ACTIVATEAPP, active, 0);
    SendMessageW(other, WM_ACTIVATEAPP, active, 0);
  }
  // Capture changes can arrive without a matching contact. Do not synthesize
  // touch or pen events from these notifications, or inject device input.
  SendMessageW(handle, WM_POINTERCAPTURECHANGED, 1, reinterpret_cast<LPARAM>(other));
  SendMessageW(other, WM_POINTERLEAVE, 1, 0);
  SendMessageW(handle, WM_CANCELMODE, 0, 0);
  // Use only our hidden HWNDs. Real pre-edit and candidate UI need a live IME.
  SendMessageW(handle, WM_IME_STARTCOMPOSITION, 0, 0);
  SendMessageW(handle, WM_IME_COMPOSITION, 0, 0);
  SendMessageW(handle, WM_IME_ENDCOMPOSITION, 0, 0);
  SendMessageW(handle, WM_CHAR, 0xd83c, 1);
  SendMessageW(other, WM_CHAR, 'A', 1);
  SendMessageW(handle, WM_CHAR, 0xdf0a, 1);
  SendMessageW(handle, WM_CHAR, 0x3042, 1);
  int commits = 0;
  int activations = 0;
  while (auto event = PollEvent()) {
    if (const auto *activation = event.GetIf<EventActivation>()) {
      CHECK(!event.Window() && activation->active == (activations == 0));
      ++activations;
    }
    CHECK(!event.IsType<EventComposition>());
    CHECK(!event.IsType<EventTouch>() && !event.IsType<EventPen>());
    if (const auto *text = event.GetIf<EventText>()) {
      CHECK(event.Window() == (commits == 0 ? second.Id() : first.Id()));
      CHECK(text->text == (commits == 0 ? "A" : commits == 1 ? "🌊" : "あ"));
      ++commits;
    }
  }
  CHECK(commits == 3);
  CHECK(activations == 2);

  // Keep the native VK and extended scan values alongside the portable
  // identity. Repeat and release must not trigger the default shortcut.
  SendMessageW(handle, WM_KEYDOWN, VK_ESCAPE, 1 | (1 << 16));
  CHECK(first.Input().Pressed(Key::Escape) && first.Input().Pressed(PhysicalKey::Escape));
  SendMessageW(handle, WM_KEYDOWN, VK_ESCAPE, 1 | (1 << 16) | (1 << 30));
  SendMessageW(handle, WM_KEYUP, VK_ESCAPE, 1 | (1 << 16) | (1 << 30));
  CHECK(!first.Input().Pressed(Key::Escape));
  int transitions{};
  while (auto event = PollEvent()) {
    if (const auto *key = event.GetIf<EventKey>()) {
      CHECK(key->scanCode == 1 && key->keyCode == VK_ESCAPE);
      CHECK(key->key == Key::Escape && key->physical == PhysicalKey::Escape);
      CHECK(key->pressed == (transitions < 2) && key->repeated == (transitions == 1));
      CHECK(Shortcut{ Key::Escape, key->modifiers }.Matches(*key) == (transitions == 0));
      ++transitions;
    }
  }
  CHECK(transitions == 3);
}

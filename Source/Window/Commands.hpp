#pragma once

#include "Peer.hpp"

namespace dune::detail {
Status ValidateMenu(const Menu &menu, const WindowPeer *owner = nullptr);
const Command *FindCommand(CommandId id, const WindowPeer *owner = nullptr);
Status InvokeCommand(WindowPeer *owner, CommandId id);
using TranslateShortcut = bool (*)(WindowPeer &, CommandId, void *);
bool DispatchShortcut(WindowPeer &owner, EventKey key, TranslateShortcut translate = nullptr,
                      void *native = nullptr);
void ReleaseCommands();
void DetachMenus(WindowPeer &owner);
#ifdef DUNE_WINDOW_GTK_X11
bool GtkAvailable();
bool SupportsGtkPopup(const WindowPeer &owner);
Status GtkPopup(WindowPeer &owner, const Menu &menu, Point2f position);
void CancelGtkPopup(WindowPeer &owner);
#endif
#if defined(__APPLE__) || defined(_WIN32)
void DestroyMenus(WindowPeer &owner);
Status InstallBar(WindowPeer &owner, const Menu &menu);
Status PopupMenu(WindowPeer *owner, const Menu &menu, void *native, Point2f position);
#endif
#ifdef __APPLE__
void FocusBar(WindowPeer &owner, bool focused);
#endif
#ifdef _WIN32
bool MenuSelection(WindowPeer &owner, unsigned index);
#endif
} // namespace dune::detail

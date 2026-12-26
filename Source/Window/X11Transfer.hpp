#pragma once

#include "LinuxClipboard.hpp"
#include "Peer.hpp"

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <poll.h>
#include <span>
#include <stdexcept>

#undef Status

namespace dune::detail::x11 {
// A foreign window may disappear between a request and our reply. X errors
// arrive asynchronously, so synchronize only those operations on that display.
// Xlib's handler is process-wide. Forward unrelated errors to the previous
// handler, including errors from older requests on our own connection.
class ForeignRequests {
public:
  explicit ForeignRequests(Display *display) : display(display), first(NextRequest(display)) {
    current = this;
    previous = XSetErrorHandler(Handle);
  }
  ForeignRequests(const ForeignRequests &) = delete;
  ForeignRequests &operator=(const ForeignRequests &) = delete;
  ~ForeignRequests() {
    Check();
    XSetErrorHandler(previous.load());
    current = nullptr;
  }

  bool Check() {
    if (first != NextRequest(display)) {
      XSync(display, False);
      first = NextRequest(display);
    }
    return !failed;
  }

private:
  static int Handle(Display *display, XErrorEvent *error) {
    auto *scope = current;
    if (scope && scope->display == display && error->serial >= scope->first &&
        error->serial < NextRequest(display)) {
      scope->failed = true;
      return 0;
    }
    const auto fallback = previous.load();
    return fallback ? fallback(display, error) : 0;
  }
  inline static thread_local ForeignRequests *current{};
  inline static std::atomic<XErrorHandler> previous{};
  Display *display;
  unsigned long first;
  bool failed{};
};

// Xlib widens format-32 items to unsigned long even on LP64 systems.
struct Property {
  Atom type{};
  int format{};
  unsigned long count{}, after{};
  unsigned char *data{};
  bool valid{};

  Property(Display *display, ::Window window, Atom property, long words, bool remove) {
    const auto status = XGetWindowProperty(display, window, property, 0, words, remove, AnyPropertyType,
                                           &type, &format, &count, &after, &data);
    valid = status == Success && type != None && (!count || data);
  }
  Property(const Property &) = delete;
  Property &operator=(const Property &) = delete;
  ~Property() {
    if (data) {
      XFree(data);
    }
  }

  std::span<Atom> Atoms(Atom expected) const {
    if (!valid || type != expected || format != 32 || after) {
      return {};
    }
    return { reinterpret_cast<Atom *>(data), count };
  }
};

// Give each conversion its own unadvertised requestor. Late replies to a
// timed-out operation cannot be mistaken for a subsequent clipboard or drop.
class Conversion {
public:
  enum class Result { Waiting, Complete, Refused, Invalid, TooLarge };

  Conversion(Display *display, Atom selection, Atom target, Atom property, Time time)
      : display(display), selection(selection), target(target), property(property), time(time),
        window(XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0)) {
    if (window) {
      XSelectInput(display, window, PropertyChangeMask);
      XConvertSelection(display, selection, target, property, window, time);
      XFlush(display);
    }
  }
  Conversion(const Conversion &) = delete;
  Conversion &operator=(const Conversion &) = delete;
  ~Conversion() {
    if (window) {
      XDestroyWindow(display, window);
      XFlush(display);
    }
  }

  bool Matches(const XEvent &event) const {
    if (event.type == SelectionNotify) {
      const auto &reply = event.xselection;
      return reply.requestor == window && reply.selection == selection && reply.target == target &&
             reply.time == time && (!reply.property || reply.property == property);
    }
    return event.type == PropertyNotify && event.xproperty.window == window &&
           event.xproperty.atom == property;
  }

  Result Advance(const XEvent &event, Atom incr, std::vector<Atom> *targets = nullptr) {
    if (event.type == SelectionNotify) {
      if (incremental) {
        return Result::Invalid;
      }
      if (!event.xselection.property) {
        return Result::Refused;
      }
    } else if (!incremental || event.xproperty.state != PropertyNewValue) {
      // Ignore the initial write before SelectionNotify and our own deletes.
      return Result::Waiting;
    }

    const auto remaining = MaxTransferBytes - bytes.size();
    Property value{ display, window, property, targets ? 256L : static_cast<long>((remaining + 3) / 4),
                    true };
    if (!value.valid) {
      return Result::Invalid;
    }
    if (value.after) {
      return Result::TooLarge;
    }
    if (!incremental && value.type == incr) {
      const auto size = value.Atoms(incr);
      // Some owners (including xclip) send an empty format-32 marker.
      if (value.format != 32 || size.size() > 1) {
        return Result::Invalid;
      }
      if (!size.empty() && size.front() > MaxTransferBytes) {
        return Result::TooLarge;
      }
      // The announced size is a lower bound. Check each chunk independently.
      incremental = true;
      return Result::Waiting;
    }
    if (targets) {
      if (value.type != XA_ATOM || value.format != 32 || value.count > 256 - targets->size()) {
        return Result::Invalid;
      }
      if (value.count) {
        const auto offered = value.Atoms(XA_ATOM);
        targets->insert(targets->end(), offered.begin(), offered.end());
        if (incremental) {
          return Result::Waiting;
        }
      }
      return Result::Complete;
    }
    if (value.type != target || value.format != 8) {
      return Result::Invalid;
    }
    if (value.count > remaining) {
      return Result::TooLarge;
    }
    if (value.count) {
      bytes.append(reinterpret_cast<const char *>(value.data), value.count);
      if (incremental) {
        return Result::Waiting;
      }
    }
    return Result::Complete;
  }

  Display *display;
  Atom selection, target, property;
  Time time;
  ::Window window;
  std::string bytes;
  bool incremental{};
};

class Transfers {
public:
  explicit Transfers(Display *display) : display(display) {
    // Intern the protocol names in one batch, including private properties.
    const char *names[]{ "CLIPBOARD",    "TARGETS",       "TIMESTAMP",     "MULTIPLE",
                         "ATOM_PAIR",    "INCR",          "UTF8_STRING",   "text/plain;charset=utf-8",
                         "text/plain",   "TEXT",          "text/uri-list", "_DUNE_SELECTION",
                         "XdndAware",    "XdndEnter",     "XdndPosition",  "XdndLeave",
                         "XdndDrop",     "XdndTypeList",  "XdndSelection", "XdndStatus",
                         "XdndFinished", "XdndActionCopy" };
    static_assert(std::size(names) == Count);
    if (!XInternAtoms(display, const_cast<char **>(names), Count, False, atoms.data())) {
      throw std::runtime_error("Cannot initialize X11 selection atoms");
    }
    owner = XCreateSimpleWindow(display, DefaultRootWindow(display), 0, 0, 1, 1, 0, 0, 0);
    if (!owner) {
      throw std::runtime_error("Cannot create X11 clipboard owner");
    }
    XSelectInput(display, owner, PropertyChangeMask);
  }
  Transfers(const Transfers &) = delete;
  Transfers &operator=(const Transfers &) = delete;
  ~Transfers() {
    XDestroyWindow(display, owner);
  }

  void Advertise(::Window window) const {
    constexpr unsigned long version = 5;
    XChangeProperty(display, window, atoms[Aware], XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(&version), 1);
  }

  Status Write(std::string_view text, const ClipboardFormat *format = nullptr) {
    Atom type = None;
    if (format) {
      type = XInternAtom(display, clipboard::Mime(*format).c_str(), False);
      if (!type) {
        return PlatformError("Cannot create X11 clipboard atom");
      }
    }
    auto next = std::make_shared<std::string>(text);
    auto legacy = type ? nullptr : Latin1(next);
    const auto time = ServerTime();
    if (!time) {
      return PlatformError("Cannot obtain X11 clipboard timestamp");
    }
    XSetSelectionOwner(display, atoms[Clipboard], owner, time);
    if (XGetSelectionOwner(display, atoms[Clipboard]) != owner) {
      return PlatformError("Cannot acquire X11 clipboard ownership");
    }
    acquired = time;
    contents = std::move(next);
    latin = std::move(legacy);
    published = type;
    EmitGlobal(EventClipboardChanged{});
    return {};
  }

  std::expected<clipboard::Formats, Error> Discover() {
    std::vector<Atom> targets;
    auto values = Read(nullptr, &targets);
    if (!values) {
      return std::unexpected(values.error());
    }
    clipboard::Formats offered;
    ForeignRequests scope{ display };
    for (Atom target : targets) {
      if (target == XA_STRING) {
        clipboard::Add(offered, { ClipboardKind::Text });
      } else if (target) {
        // A foreign TARGETS list can contain stale or invalid atoms.
        std::unique_ptr<char, decltype(&XFree)> name{ XGetAtomName(display, target), XFree };
        if (name) {
          clipboard::AddMime(offered, name.get());
        }
      }
    }
    return offered;
  }

  std::expected<std::string, Error> Read(const ClipboardFormat *format = nullptr,
                                         std::vector<Atom> *targets = nullptr) {
    const Atom type = targets  ? atoms[Targets]
                      : format ? XInternAtom(display, clipboard::Mime(*format).c_str(), True)
                               : None;
    if (format && !type) {
      return Unsupported("Requested X11 clipboard type");
    }
    const auto source = XGetSelectionOwner(display, atoms[Clipboard]);
    if (!source) {
      if (targets) {
        return std::string{};
      }
      return PlatformError("No X11 clipboard owner");
    }
    if (source == owner && contents) {
      if (targets) {
        targets->push_back(published ? published : atoms[Utf8]);
        return std::string{};
      }
      if (type != published) {
        return Unsupported("Requested X11 clipboard type");
      }
      return *contents;
    }
    const auto deadline = Clock::now() + std::chrono::seconds{ 1 };
    const auto time = ServerTime();
    if (!time) {
      return PlatformError("Cannot obtain X11 clipboard timestamp");
    }
    const std::array choices{ atoms[Utf8], atoms[MimeUtf8], atoms[Plain], XA_STRING };
    const auto requested = type ? std::span<const Atom>(&type, 1) : std::span<const Atom>(choices);
    for (Atom target : requested) {
      Conversion request{ display, atoms[Clipboard], target, atoms[Data], time };
      if (!request.window) {
        return PlatformError("Cannot create X11 clipboard requestor");
      }
      XEvent event{};
      auto result = Conversion::Result::Waiting;
      while (result == Conversion::Result::Waiting) {
        if (!Wait(request, event, deadline)) {
          return PlatformError("X11 clipboard transfer failed or timed out");
        }
        result = request.Advance(event, atoms[Incr], targets);
      }
      if (result == Conversion::Result::Refused) {
        continue;
      }
      if (result == Conversion::Result::TooLarge) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "X11 clipboard exceeds 4 MiB" });
      }
      if (result != Conversion::Result::Complete) {
        return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid X11 clipboard property" });
      }
      if (type) {
        return std::move(request.bytes);
      }
      return Decode(std::move(request.bytes), target == XA_STRING);
    }
    return Unsupported("Requested X11 clipboard formats");
  }

  // While awaiting a selection, keep the normal native event pump responsive
  // and ensure WaitEvent also wakes to retire abandoned transfers.
  int Timeout(int timeout) {
    const auto now = Clock::now();
    if (drop && now >= dropDeadline) {
      Finish(false);
    }
    for (std::size_t i = 0; i < outgoing.size();) {
      if (now >= outgoing[i].deadline) {
        Remove(i);
      } else {
        const auto remaining = Milliseconds(outgoing[i++].deadline - now);
        timeout = timeout < 0 ? remaining : std::min(timeout, remaining);
      }
    }
    if (drop) {
      const auto remaining = Milliseconds(dropDeadline - now);
      timeout = timeout < 0 ? remaining : std::min(timeout, remaining);
    }
    return timeout;
  }

  bool Handle(const XEvent &event) {
    if (event.type == SelectionRequest && event.xselectionrequest.owner == owner &&
        event.xselectionrequest.selection == atoms[Clipboard]) {
      if (!event.xselectionrequest.send_event) {
        Serve(event.xselectionrequest);
      }
      return true;
    }
    if (event.type == SelectionClear && event.xselectionclear.window == owner &&
        event.xselectionclear.selection == atoms[Clipboard]) {
      // We may have reacquired ownership since this event was queued.
      if (XGetSelectionOwner(display, atoms[Clipboard]) != owner) {
        contents.reset();
        latin.reset();
        EmitGlobal(EventClipboardChanged{});
      }
      return true;
    }
    if (drop && drop->Matches(event)) {
      const auto result = drop->Advance(event, atoms[Incr]);
      if (result == Conversion::Result::Complete) {
        auto paths = ParseFileUris(drop->bytes);
        const bool accepted = !paths.empty();
        if (accepted) {
          drag.peer->Emit(EventFilesDropped{ std::move(paths) });
        }
        Finish(accepted);
      } else if (result != Conversion::Result::Waiting) {
        Finish(false);
      }
      return true;
    }
    if (event.type == PropertyNotify && !event.xproperty.send_event &&
        event.xproperty.state == PropertyDelete) {
      for (std::size_t i = 0; i < outgoing.size(); ++i) {
        const auto &item = outgoing[i];
        if (event.xproperty.window == item.window && event.xproperty.atom == item.property &&
            event.xproperty.serial >= item.serial) {
          SendChunk(i);
          return true;
        }
      }
    }
    return false;
  }

  void Detach(::Window window) {
    if (window == drag.target) {
      Finish(false);
    }
  }

  void ClientMessageReceived(const XClientMessageEvent &event, WindowPeer &peer) {
    if (event.format != 32) {
      return;
    }
    const auto *fields = event.data.l;
    const auto source = static_cast<::Window>(static_cast<std::uint32_t>(fields[0]));
    if (!source) {
      return;
    }
    if (event.message_type == atoms[Enter]) {
      Finish(false);
      const auto version = static_cast<std::uint32_t>(fields[1]) >> 24;
      const bool offered = version >= 3 && version <= 5 && OffersUris(source, fields);
      drag = { &peer, event.window, source, version, offered, false };
    } else if (drag.target == event.window && drag.source == source && !drop) {
      if (event.message_type == atoms[Leave]) {
        drag = {};
      } else if (event.message_type == atoms[Position]) {
        // Always negotiate a copy. Never authorize a source-side deletion.
        drag.accepted = drag.offered;
        Reply(atoms[DragStatus], drag.accepted ? 3 : 2, 0, drag.accepted ? atoms[Copy] : None);
      } else if (event.message_type == atoms[Drop]) {
        dropDeadline = Clock::now() + std::chrono::seconds{ 5 };
        if (drag.accepted && XGetSelectionOwner(display, atoms[DragSelection]) == source) {
          drop.emplace(display, atoms[DragSelection], atoms[Uris], atoms[Data],
                       static_cast<std::uint32_t>(fields[2]));
        }
        if (!drop || !drop->window) {
          Reply(atoms[Finished], 0, 0, 0);
          drop.reset();
          drag = {};
        }
      }
    }
  }

private:
  enum Name {
    Clipboard,
    Targets,
    Timestamp,
    Multiple,
    Pairs,
    Incr,
    Utf8,
    MimeUtf8,
    Plain,
    Text,
    Uris,
    Data,
    Aware,
    Enter,
    Position,
    Leave,
    Drop,
    TypeList,
    DragSelection,
    DragStatus,
    Finished,
    Copy,
    Count
  };

  static int Milliseconds(Clock::duration duration) {
    return static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(duration).count());
  }

  // ICCCM uses a server timestamp for ownership and conversion requests.
  Time ServerTime() const {
    const auto serial = NextRequest(display);
    XChangeProperty(display, owner, atoms[Data], XA_INTEGER, 8, PropModeReplace, nullptr, 0);
    XSync(display, False);
    XEvent event{};
    while (XCheckWindowEvent(display, owner, PropertyChangeMask, &event)) {
      if (event.type == PropertyNotify && !event.xproperty.send_event && event.xproperty.serial == serial &&
          event.xproperty.atom == atoms[Data]) {
        return event.xproperty.time;
      }
    }
    return CurrentTime;
  }

  bool Wait(Conversion &request, XEvent &event, Clock::time_point deadline) const {
    // Leave unrelated input in the Xlib queue, preserving event order.
    const auto match = [](Display *, XEvent *candidate, XPointer data) -> Bool {
      return reinterpret_cast<Conversion *>(data)->Matches(*candidate);
    };
    for (;;) {
      const auto now = Clock::now();
      if (now >= deadline) {
        return false;
      }
      if (XCheckIfEvent(display, &event, match, reinterpret_cast<XPointer>(&request))) {
        return true;
      }
      pollfd input{ ConnectionNumber(display), POLLIN, 0 };
      const auto ready = poll(&input, 1, Milliseconds(deadline - now));
      if (ready < 0 && errno == EINTR) {
        continue;
      }
      if (ready <= 0 || (input.revents & (POLLERR | POLLHUP | POLLNVAL))) {
        return false;
      }
    }
  }

  // XA_STRING is ISO-8859-1. Advertise it only when the validated UTF-8 input
  // is representable without replacing characters.
  static std::shared_ptr<const std::string> Latin1(const std::shared_ptr<std::string> &text) {
    const auto first = std::ranges::find_if(*text, [](unsigned char c) { return c >= 128; });
    if (first == text->end()) {
      return text;
    }
    auto result = std::make_shared<std::string>(text->begin(), first);
    for (auto current = first; current != text->end(); ++current) {
      const auto c = static_cast<unsigned char>(*current);
      if (c < 128) {
        *result += static_cast<char>(c);
      } else if (c == 0xc2 || c == 0xc3) {
        *result += static_cast<char>(((c & 3) << 6) | (*++current & 63));
      } else {
        return {};
      }
    }
    return result;
  }

  static std::expected<std::string, Error> Decode(std::string text, bool latin) {
    if (!text.empty() && text.back() == '\0') {
      text.pop_back();
    }
    if (latin) {
      const auto extra = std::ranges::count_if(text, [](unsigned char c) { return c >= 128; });
      if (static_cast<std::size_t>(extra) > MaxTransferBytes - text.size()) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "Decoded X11 clipboard exceeds 4 MiB" });
      }
      std::string utf8;
      utf8.reserve(text.size() + extra);
      for (unsigned char c : text) {
        if (c < 128) {
          utf8 += static_cast<char>(c);
        } else {
          utf8 += static_cast<char>(0xc0 | (c >> 6));
          utf8 += static_cast<char>(0x80 | (c & 63));
        }
      }
      text = std::move(utf8);
    }
    if (!ValidText(text)) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid UTF-8 clipboard text" });
    }
    return text;
  }

  bool OffersUris(::Window source, const long *fields) const {
    if (!(fields[1] & 1)) {
      return std::find(fields + 2, fields + 5, static_cast<long>(atoms[Uris])) != fields + 5;
    }
    ForeignRequests scope{ display };
    Property list{ display, source, atoms[TypeList], 256, false };
    const auto types = list.Atoms(XA_ATOM);
    return std::ranges::find(types, atoms[Uris]) != types.end();
  }

  void Reply(Atom type, long flags, Atom action, Atom accepted) const {
    XEvent response{};
    auto &message = response.xclient;
    message.type = ClientMessage;
    message.display = display;
    message.window = drag.source;
    message.message_type = type;
    message.format = 32;
    message.data.l[0] = static_cast<long>(drag.target);
    message.data.l[1] = flags;
    message.data.l[2] = static_cast<long>(action);
    message.data.l[4] = static_cast<long>(accepted);
    ForeignRequests scope{ display };
    XSendEvent(display, drag.source, False, NoEventMask, &response);
  }

  void Finish(bool accepted) {
    if (drop) {
      // Only version 5 defines status and action in XdndFinished.
      const bool success = accepted && drag.version >= 5;
      Reply(atoms[Finished], success ? 1 : 0, success ? atoms[Copy] : None, 0);
      drop.reset();
    }
    drag = {};
  }

  // INCR sends keep a snapshot until the final zero-length chunk. A clipboard
  // replacement or SelectionClear does not truncate a reader already in flight.
  struct Send {
    ::Window window;
    Atom property, type;
    long savedMask;
    unsigned long serial;
    Clock::time_point deadline;
    std::shared_ptr<const std::string> bytes;
    std::size_t offset{};
  };

  void Remove(std::size_t index) {
    const auto window = outgoing[index].window;
    const auto mask = outgoing[index].savedMask;
    outgoing.erase(outgoing.begin() + static_cast<std::ptrdiff_t>(index));
    if (std::ranges::find(outgoing, window, &Send::window) == outgoing.end()) {
      ForeignRequests scope{ display };
      XSelectInput(display, window, mask);
    }
  }

  void SendChunk(std::size_t index) {
    auto &item = outgoing[index];
    const auto count = std::min(chunkSize, item.bytes->size() - item.offset);
    bool ok{};
    {
      ForeignRequests scope{ display };
      item.serial = NextRequest(display);
      XChangeProperty(display, item.window, item.property, item.type, 8, PropModeAppend,
                      reinterpret_cast<const unsigned char *>(item.bytes->data() + item.offset),
                      static_cast<int>(count));
      ok = scope.Check();
    }
    if (!ok || !count) {
      Remove(index);
    } else {
      item.offset += count;
      item.deadline = Clock::now() + std::chrono::seconds{ 5 };
    }
  }

  void WriteWords(::Window window, Atom property, Atom type, std::span<const unsigned long> words) const {
    XChangeProperty(display, window, property, type, 32, PropModeReplace,
                    reinterpret_cast<const unsigned char *>(words.data()), static_cast<int>(words.size()));
  }

  bool Convert(::Window window, Atom target, Atom property) {
    for (const auto &item : outgoing) {
      if (item.window == window && item.property == property) {
        return false;
      }
    }
    if (target == atoms[Targets]) {
      const std::array supported{ atoms[Targets],  atoms[Timestamp],
                                  atoms[Multiple], published ? published : atoms[Utf8],
                                  atoms[MimeUtf8], atoms[Plain],
                                  atoms[Text],     XA_STRING };
      WriteWords(window, property, XA_ATOM, std::span{ supported }.first(published ? 4 : latin ? 8 : 7));
    } else if (target == atoms[Timestamp]) {
      WriteWords(window, property, XA_INTEGER, { &acquired, 1 });
    } else {
      if (target == atoms[Text]) {
        target = atoms[Utf8];
      }
      if (published ? target != published
                    : target != atoms[Utf8] && target != atoms[MimeUtf8] && target != atoms[Plain] &&
                          !(target == XA_STRING && latin)) {
        return false;
      }
      const auto &bytes = target == XA_STRING ? latin : contents;
      if (bytes->size() <= chunkSize) {
        XChangeProperty(display, window, property, target, 8, PropModeReplace,
                        reinterpret_cast<const unsigned char *>(bytes->data()),
                        static_cast<int>(bytes->size()));
      } else {
        // Bound simultaneous streams and retained clipboard generations.
        if (outgoing.size() >= 8) {
          return false;
        }
        auto previous = std::ranges::find(outgoing, window, &Send::window);
        long mask{};
        if (previous != outgoing.end()) {
          mask = previous->savedMask;
        } else {
          XWindowAttributes attributes{};
          if (!XGetWindowAttributes(display, window, &attributes)) {
            return false;
          }
          mask = attributes.your_event_mask;
        }
        outgoing.push_back({ window, property, target, mask, NextRequest(display),
                             Clock::now() + std::chrono::seconds{ 5 }, bytes });
        XSelectInput(display, window, mask | PropertyChangeMask);
        const unsigned long size = bytes->size();
        WriteWords(window, property, atoms[Incr], { &size, 1 });
      }
    }
    return true;
  }

  bool MultipleTargets(::Window window, Atom property) {
    Property value{ display, window, property, 64, false };
    auto pairs = value.Atoms(atoms[Pairs]);
    if (pairs.empty() || pairs.size() % 2) {
      return false;
    }
    for (std::size_t i = 0; i < pairs.size(); i += 2) {
      const auto destination = pairs[i + 1];
      if (!destination || destination == property || !Convert(window, pairs[i], destination)) {
        pairs[i] = None;
      }
    }
    WriteWords(window, property, atoms[Pairs], pairs);
    return true;
  }

  void Serve(const XSelectionRequestEvent &request) {
    if (!request.requestor) {
      return;
    }
    XEvent response{};
    auto &notify = response.xselection;
    notify.type = SelectionNotify;
    notify.display = display;
    notify.requestor = request.requestor;
    notify.selection = request.selection;
    notify.target = request.target;
    notify.time = request.time;
    const auto property = request.property ? request.property : request.target;
    const auto age = static_cast<std::uint32_t>(request.time - acquired);
    ForeignRequests scope{ display };
    if (contents && property && (request.time == CurrentTime || age < 0x80000000u)) {
      const bool ok = request.target == atoms[Multiple]
                          ? request.property && MultipleTargets(request.requestor, property)
                          : Convert(request.requestor, request.target, property);
      if (ok && scope.Check()) {
        notify.property = property;
      }
    }
    XSendEvent(display, request.requestor, False, NoEventMask, &response);
  }

  Display *display;
  const std::size_t chunkSize =
      static_cast<std::size_t>(std::clamp(XMaxRequestSize(display) - 6, 1L, 16384L)) * 4;
  std::array<Atom, Count> atoms{};
  ::Window owner{};
  Time acquired{};
  Atom published{};
  std::shared_ptr<const std::string> contents, latin;
  std::vector<Send> outgoing;

  struct Drag {
    WindowPeer *peer{};
    ::Window target{}, source{};
    unsigned version{};
    bool offered{}, accepted{};
  } drag;
  std::optional<Conversion> drop;
  Clock::time_point dropDeadline{};
};
} // namespace dune::detail::x11

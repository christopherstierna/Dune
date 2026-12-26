#pragma once

#include "LinuxClipboard.hpp"
#include "Peer.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <new>
#include <optional>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <wayland-client.h>

namespace dune::detail {
// One device handles both the selection and incoming drags for the active seat.
// Native listeners only install bounded state. The window pump services the
// descriptors, parses complete transfers and emits events on the UI thread.
class WaylandTransfer {
  using Lookup = WindowPeer *(*)(void *, wl_surface *);
  using Milliseconds = std::chrono::milliseconds;
  static constexpr std::size_t MaxWriters = 4;
  static constexpr auto TransferTimeout = std::chrono::seconds{ 5 };
  static constexpr auto UriList = "text/uri-list";
  static constexpr std::array formats{ "text/plain;charset=utf-8", "text/plain;charset=UTF-8", "UTF8_STRING",
                                       "text/plain" };

  static void ReleaseDevice(wl_data_device *device) {
    if (wl_data_device_get_version(device) >= WL_DATA_DEVICE_RELEASE_SINCE_VERSION) {
      wl_data_device_release(device);
    } else {
      wl_data_device_destroy(device);
    }
  }

  struct Descriptor {
    int fd = -1;

    Descriptor() = default;
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;
    ~Descriptor() {
      Reset();
    }

    void Reset(int next = -1) noexcept {
      if (fd >= 0) {
        close(fd);
      }
      fd = next;
    }

    bool Nonblocking() const noexcept {
      const auto flags = fcntl(fd, F_GETFL);
      return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
    }
  };

  struct Receiver {
    Descriptor input;
    std::string bytes;

    bool Start(wl_data_offer *offer, const char *mime) {
      int ends[2];
      if (pipe2(ends, O_CLOEXEC) < 0) {
        return false;
      }
      input.Reset(ends[0]);
      Descriptor output;
      output.Reset(ends[1]);
      // Only the read end is nonblocking. Other clients can use blocking writes.
      if (!input.Nonblocking()) {
        input.Reset();
        return false;
      }
      bytes.clear();
      wl_data_offer_receive(offer, mime, output.fd);
      return true;
    }

    // One bounded chunk per pass lets other descriptors make progress.
    std::expected<bool, Error> Step() {
      std::array<char, 16384> buffer;
      const auto count = read(input.fd, buffer.data(), buffer.size());
      if (count < 0) {
        if (errno == EAGAIN || errno == EINTR) {
          return false;
        }
        return PlatformError("Wayland transfer read failed");
      }
      if (!count) {
        input.Reset();
        return true;
      }
      const auto size = static_cast<std::size_t>(count);
      if (size > MaxTransferBytes - bytes.size()) {
        return std::unexpected(Error{ ErrorCode::LimitExceeded, "Wayland transfer exceeds 4 MiB" });
      }
      bytes.append(buffer.data(), size);
      return false;
    }
  };

  // A receiver can close a pipe at any point. Block SIGPIPE only around the
  // write on this thread. Preserve pending signals and the application's handler.
  static bool Write(int fd, std::string_view text, std::size_t &offset) noexcept {
    sigset_t blocked{}, previous{}, pending{};
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE);
    if (pthread_sigmask(SIG_BLOCK, &blocked, &previous) != 0) {
      return false;
    }
    bool more = false;
    if (sigpending(&pending) == 0) {
      const auto length = std::min<std::size_t>(text.size() - offset, 65536);
      const auto count = write(fd, text.data() + offset, length);
      if (count > 0) {
        offset += static_cast<std::size_t>(count);
        more = offset < text.size();
      } else if (count < 0 && (errno == EAGAIN || errno == EINTR)) {
        more = true;
      } else if (count < 0 && errno == EPIPE && !sigismember(&pending, SIGPIPE)) {
        const timespec immediate{};
        while (sigtimedwait(&blocked, nullptr, &immediate) < 0 && errno == EINTR) {
        }
      }
    }
    pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    return more;
  }

  struct Sender {
    Descriptor output;
    std::shared_ptr<const std::string> bytes;
    std::size_t offset{};
    Clock::time_point deadline{};

    void Close() noexcept {
      output.Reset();
      bytes.reset();
    }
  };

  struct Offer {
    std::unique_ptr<wl_data_offer, decltype(&wl_data_offer_destroy)> proxy;
    std::size_t format = formats.size();
    clipboard::Formats offered;
    bool uris{};
    std::uint32_t action{};
    WindowPeer *target{};

    explicit Offer(wl_data_offer *offer) : proxy(offer, wl_data_offer_destroy) {}

    bool Negotiates() const noexcept {
      return wl_data_offer_get_version(proxy.get()) >= WL_DATA_OFFER_SET_ACTIONS_SINCE_VERSION;
    }

    bool Accepted() const noexcept {
      return target && uris && (!Negotiates() || action == WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    }
  };

  void NewOffer(wl_data_offer *proxy) noexcept {
    static const wl_data_offer_listener callbacks{
      .offer =
          [](void *data, wl_data_offer *, const char *mime) {
            auto &offer = *static_cast<Offer *>(data);
            const std::string_view type{ mime };
            offer.uris |= type == UriList;
            if (offer.offered.size() < 256 && type.size() <= 128) {
              clipboard::AddMime(offer.offered, type);
            }
            for (std::size_t i = 0; i < offer.format; ++i) {
              if (type == formats[i]) {
                offer.format = i;
                break;
              }
            }
          },
      .source_actions = [](void *, wl_data_offer *, std::uint32_t) {},
      .action = [](void *data, wl_data_offer *,
                   std::uint32_t action) { static_cast<Offer *>(data)->action = action; }
    };

    // The protocol sends data_offer, its MIME types, then enter or selection.
    // The offer keeps a stable address when transferred to its final owner.
    pending.reset(new (std::nothrow) Offer{ proxy });
    if (!pending) {
      wl_data_offer_destroy(proxy);
    } else if (wl_data_offer_add_listener(proxy, &callbacks, pending.get()) < 0) {
      pending.reset();
    }
  }

  std::unique_ptr<Offer> Take(wl_data_offer *proxy) noexcept {
    if (pending && pending->proxy.get() == proxy) {
      return std::move(pending);
    }
    return {};
  }

  void Enter(std::uint32_t serial, wl_surface *surface, wl_data_offer *proxy) noexcept {
    drag = Take(proxy);
    if (!drag) {
      return;
    }
    if (!drop && drag->uris) {
      drag->target = lookup(context, surface);
    }
    // Never negotiate move or ask. Dune does not delete source files.
    if (drag->Negotiates()) {
      const auto copy =
          drag->target ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
      wl_data_offer_set_actions(proxy, copy, copy);
    }
    wl_data_offer_accept(proxy, serial, drag->target ? UriList : nullptr);
  }

  void Drop() noexcept {
    if (drag && drag->Accepted() && dropReader.Start(drag->proxy.get(), UriList)) {
      drop = std::move(drag);
      dropDeadline = Clock::now() + TransferTimeout;
    } else {
      drag.reset();
    }
  }

  void EndDrop() noexcept {
    dropReader.input.Reset();
    dropReader.bytes.clear();
    drop.reset();
  }

  void Send(wl_data_source *proxy, std::string_view mime, int fd) noexcept {
    Descriptor destination;
    destination.Reset(fd);
    if (source.get() != proxy || !text || text->empty() ||
        (published.empty() ? std::ranges::find(formats, mime) == formats.end() : mime != published)) {
      return;
    }
    // A foreign regular or device file can block despite O_NONBLOCK.
    struct stat status{};
    if (fstat(fd, &status) < 0 || !(S_ISFIFO(status.st_mode) || S_ISSOCK(status.st_mode)) ||
        !destination.Nonblocking()) {
      return;
    }
    for (auto &writer : writers) {
      if (!writer.bytes) {
        writer.output.Reset(std::exchange(destination.fd, -1));
        writer.bytes = text;
        writer.offset = 0;
        writer.deadline = Clock::now() + TransferTimeout;
        break;
      }
    }
  }

public:
  static constexpr std::size_t PollSlots = MaxWriters + 1;

  WaylandTransfer() = default;
  WaylandTransfer(const WaylandTransfer &) = delete;
  WaylandTransfer &operator=(const WaylandTransfer &) = delete;

  bool Available() const noexcept {
    return device != nullptr;
  }

  void Attach(wl_data_device_manager *manager, wl_seat *seat, void *owner, Lookup find) {
    static const wl_data_device_listener callbacks{
      .data_offer = [](void *data, wl_data_device *,
                       wl_data_offer *offer) { static_cast<WaylandTransfer *>(data)->NewOffer(offer); },
      .enter =
          [](void *data, wl_data_device *, std::uint32_t serial, wl_surface *surface, wl_fixed_t, wl_fixed_t,
             wl_data_offer *offer) { static_cast<WaylandTransfer *>(data)->Enter(serial, surface, offer); },
      .leave = [](void *data, wl_data_device *) { static_cast<WaylandTransfer *>(data)->drag.reset(); },
      .motion = [](void *, wl_data_device *, std::uint32_t, wl_fixed_t, wl_fixed_t) {},
      .drop = [](void *data, wl_data_device *) { static_cast<WaylandTransfer *>(data)->Drop(); },
      .selection =
          [](void *data, wl_data_device *, wl_data_offer *offer) {
            auto &self = *static_cast<WaylandTransfer *>(data);
            self.selection = self.Take(offer);
            ++self.revision;
            EmitGlobal(EventClipboardChanged{});
          }
    };
    context = owner;
    lookup = find;
    device.reset(wl_data_device_manager_get_data_device(manager, seat));
    if (!device || wl_data_device_add_listener(device.get(), &callbacks, this) < 0) {
      throw std::runtime_error("Wayland data device initialization failed");
    }
  }

  void Detach() noexcept {
    for (auto &writer : writers) {
      writer.Close();
    }
    EndDrop();
    drag.reset();
    pending.reset();
    selection.reset();
    source.reset();
    text.reset();
    device.reset();
    Focus(false);
  }

  void Forget(WindowPeer *peer) noexcept {
    if (drag && drag->target == peer) {
      drag.reset();
    }
    if (drop && drop->target == peer) {
      EndDrop();
    }
  }

  void Focus(bool active) noexcept {
    // Compositors need not resend the selection between surfaces of one client.
    // Retain the offer but gate its use on keyboard focus and a fresh sync.
    focused = active;
    inputSerial.reset();
    ++revision;
  }

  void Input(std::uint32_t serial) noexcept {
    if (focused) {
      inputSerial = serial;
    }
  }

  Status Publish(wl_data_device_manager *manager, std::string_view value, std::string type = {}) {
    if (!Available()) {
      return Unsupported("Wayland clipboard");
    }
    if (!inputSerial) {
      return std::unexpected(Error{ ErrorCode::InvalidState,
                                    "Wayland clipboard writes require a key or button event while focused" });
    }
    static const wl_data_source_listener callbacks{
      .target = [](void *, wl_data_source *, const char *) {},
      .send = [](void *data, wl_data_source *proxy, const char *mime,
                 int fd) { static_cast<WaylandTransfer *>(data)->Send(proxy, mime, fd); },
      .cancelled =
          [](void *data, wl_data_source *proxy) {
            auto &self = *static_cast<WaylandTransfer *>(data);
            if (self.source.get() == proxy) {
              self.source.reset();
              self.text.reset();
            }
          },
      .dnd_drop_performed = [](void *, wl_data_source *) {},
      .dnd_finished = [](void *, wl_data_source *) {},
      .action = [](void *, wl_data_source *, std::uint32_t) {}
    };
    auto snapshot = std::make_shared<const std::string>(value);
    decltype(source) next{ wl_data_device_manager_create_data_source(manager), wl_data_source_destroy };
    if (!next || wl_data_source_add_listener(next.get(), &callbacks, this) < 0) {
      return PlatformError("Could not create a Wayland clipboard source");
    }
    if (type.empty()) {
      for (const auto *mime : formats) {
        wl_data_source_offer(next.get(), mime);
      }
    } else {
      wl_data_source_offer(next.get(), type.c_str());
    }
    published = std::move(type);
    wl_data_device_set_selection(device.get(), next.get(), *inputSerial);
    source = std::move(next);
    text = std::move(snapshot);
    return {};
  }

  template <class Dispatch>
  std::expected<std::string, Error> Read(wl_display *display, Dispatch dispatch,
                                         const ClipboardFormat *requested = nullptr,
                                         clipboard::Formats *offered = nullptr) {
    if (!Available()) {
      return Unsupported("Wayland clipboard");
    }
    if (!focused) {
      return std::unexpected(
          Error{ ErrorCode::InvalidState, "Wayland clipboard reads require keyboard focus" });
    }
    // Wait for selection updates already in flight, including our own preceding
    // set_selection. A synchronous wl_display_roundtrip has no timeout.
    const auto deadline = Clock::now() + std::chrono::seconds{ 1 };
    auto remaining = [&] {
      return static_cast<int>(std::chrono::ceil<Milliseconds>(deadline - Clock::now()).count());
    };
    static const wl_callback_listener syncCallbacks{ .done = [](void *data, wl_callback *, std::uint32_t) {
      *static_cast<bool *>(data) = true;
    } };
    bool synced = false;
    std::unique_ptr<wl_callback, decltype(&wl_callback_destroy)> sync{ wl_display_sync(display),
                                                                       wl_callback_destroy };
    if (!sync || wl_callback_add_listener(sync.get(), &syncCallbacks, &synced) < 0) {
      return PlatformError("Could not synchronize Wayland clipboard");
    }
    while (!synced) {
      const int wait = remaining();
      if (wait <= 0) {
        return PlatformError("Wayland clipboard sync timed out");
      }
      dispatch(std::min(wait, 10), -1);
    }
    if (!focused || !Available()) {
      return std::unexpected(Error{ ErrorCode::InvalidState, "Wayland clipboard focus lost" });
    }
    if (offered) {
      if (selection) {
        *offered = selection->offered;
      }
      return std::string{};
    }
    if (requested) {
      if (!selection || std::ranges::find(selection->offered, *requested) == selection->offered.end()) {
        return Unsupported("Requested Wayland clipboard format");
      }
    } else if (!selection || selection->format == formats.size()) {
      return PlatformError("Wayland clipboard contains no text");
    }
    const std::string mime = requested ? clipboard::Mime(*requested) : formats[selection->format];
    Receiver reader;
    if (!reader.Start(selection->proxy.get(), mime.c_str())) {
      return PlatformError("Could not open Wayland clipboard pipe");
    }
    const auto current = revision;
    for (;;) {
      const int wait = remaining();
      if (wait <= 0) {
        return PlatformError("Wayland clipboard transfer timed out");
      }
      dispatch(wait, reader.input.fd);
      if (revision != current) {
        return std::unexpected(Error{ ErrorCode::InvalidState, "Wayland clipboard changed during transfer" });
      }
      const auto result = reader.Step();
      if (!result) {
        return std::unexpected(result.error());
      }
      if (*result) {
        if (!requested && !ValidText(reader.bytes)) {
          return std::unexpected(Error{ ErrorCode::InvalidData, "Invalid UTF-8 Wayland clipboard text" });
        }
        return std::move(reader.bytes);
      }
    }
  }

  // Register nonblocking descriptors in the display poll. A finite deadline
  // still wakes WaitEvent when a peer neither transfers data nor disconnects.
  void Watch(std::span<pollfd, PollSlots> handles, int &timeout) const noexcept {
    const auto now = Clock::now();
    const auto add = [&](std::size_t index, int fd, short events, Clock::time_point deadline) {
      handles[index] = { fd, events, 0 };
      if (fd >= 0) {
        const auto remaining = std::max(Milliseconds{}, std::chrono::ceil<Milliseconds>(deadline - now));
        const int wait = static_cast<int>(remaining.count());
        timeout = timeout < 0 ? wait : std::min(wait, timeout);
      }
    };
    add(0, dropReader.input.fd, POLLIN, dropDeadline);
    for (std::size_t i = 0; i < writers.size(); ++i) {
      add(i + 1, writers[i].output.fd, POLLOUT, writers[i].deadline);
    }
  }

  void Service() {
    const auto now = Clock::now();
    for (auto &writer : writers) {
      if (writer.bytes &&
          (now >= writer.deadline || !Write(writer.output.fd, *writer.bytes, writer.offset))) {
        writer.Close();
      }
    }
    if (!drop) {
      return;
    }
    if (now >= dropDeadline) {
      EndDrop();
      return;
    }
    const auto complete = dropReader.Step();
    if (complete && !*complete) {
      return;
    }
    auto offer = std::move(drop);
    auto bytes = std::move(dropReader.bytes);
    EndDrop();
    if (complete && offer->Accepted()) {
      auto paths = ParseFileUris(bytes);
      if (!paths.empty()) {
        offer->target->Emit(EventFilesDropped{ std::move(paths) });
        if (offer->Negotiates()) {
          wl_data_offer_finish(offer->proxy.get());
        }
      }
    }
  }

private:
  void *context{};
  Lookup lookup{};
  bool focused{};
  std::optional<std::uint32_t> inputSerial;
  std::uint64_t revision{};
  std::unique_ptr<wl_data_device, decltype(&ReleaseDevice)> device{ nullptr, ReleaseDevice };
  std::unique_ptr<wl_data_source, decltype(&wl_data_source_destroy)> source{ nullptr,
                                                                             wl_data_source_destroy };
  std::shared_ptr<const std::string> text;
  std::string published;
  std::unique_ptr<Offer> pending, selection, drag, drop;
  Clock::time_point dropDeadline{};
  Receiver dropReader;
  std::array<Sender, MaxWriters> writers;
};
} // namespace dune::detail

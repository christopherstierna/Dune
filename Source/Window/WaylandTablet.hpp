#pragma once

// Included inside the Wayland implementation after the peer definition.
// Each tablet tool has independent proximity, tip state and frame boundaries.
struct TabletSeat {
  struct Tool {
    TabletSeat *owner{};
    WaylandPeer *focus{};
    EventPen sample{};
    bool touching{}, leaving{}, positioned{};

    void Submit() {
      if (focus && positioned) {
        auto event = sample;
        if (!touching || leaving) {
          event.pressure = 0;
        }
        focus->Emit(event);
      }
      if (leaving) {
        *this = Tool{ owner };
      }
    }
  };

  Connection &connection;
  Resource<zwp_tablet_seat_v2, zwp_tablet_seat_v2_destroy> seat;
  std::unordered_set<zwp_tablet_v2 *> tablets;
  std::unordered_map<zwp_tablet_tool_v2 *, Tool> tools;

  explicit TabletSeat(Connection &connection)
      : connection(connection),
        seat(zwp_tablet_manager_v2_get_tablet_seat(connection.tabletManager.get(), connection.seat.get())) {
    static const zwp_tablet_seat_v2_listener callbacks{
      .tablet_added =
          [](void *data, zwp_tablet_seat_v2 *, zwp_tablet_v2 *tablet) {
            auto &self = *static_cast<TabletSeat *>(data);
            Resource<zwp_tablet_v2, zwp_tablet_v2_destroy> guard{ tablet };
            self.connection.Guard([&] {
              self.Add(tablet);
              guard.release();
            });
          },
      .tool_added =
          [](void *data, zwp_tablet_seat_v2 *, zwp_tablet_tool_v2 *tool) {
            auto &self = *static_cast<TabletSeat *>(data);
            Resource<zwp_tablet_tool_v2, zwp_tablet_tool_v2_destroy> guard{ tool };
            self.connection.Guard([&] {
              self.Add(tool);
              guard.release();
            });
          },
      .pad_added = [](void *, zwp_tablet_seat_v2 *,
                      zwp_tablet_pad_v2 *pad) { zwp_tablet_pad_v2_destroy(pad); }
    };
    if (!seat || zwp_tablet_seat_v2_add_listener(seat.get(), &callbacks, this) < 0) {
      throw std::runtime_error("Could not listen for Wayland tablets");
    }
  }

  ~TabletSeat() {
    for (const auto &entry : tools) {
      zwp_tablet_tool_v2_destroy(entry.first);
    }
    for (auto *tablet : tablets) {
      zwp_tablet_v2_destroy(tablet);
    }
  }

  void Forget(WaylandPeer *peer) noexcept {
    for (auto &[key, tool] : tools) {
      if (tool.focus == peer) {
        tool = Tool{ this };
      }
    }
  }

  void Add(zwp_tablet_v2 *tablet) {
    static const zwp_tablet_v2_listener callbacks{
      .name = [](void *, zwp_tablet_v2 *, const char *) {},
      .id = [](void *, zwp_tablet_v2 *, std::uint32_t, std::uint32_t) {},
      .path = [](void *, zwp_tablet_v2 *, const char *) {},
      .done = [](void *, zwp_tablet_v2 *) {},
      .removed =
          [](void *data, zwp_tablet_v2 *value) {
            static_cast<TabletSeat *>(data)->tablets.erase(value);
            zwp_tablet_v2_destroy(value);
          }
    };
    if (tablets.size() >= 256 || zwp_tablet_v2_add_listener(tablet, &callbacks, this) < 0) {
      throw std::runtime_error("Could not register Wayland tablet");
    }
    tablets.insert(tablet);
  }

  void Add(zwp_tablet_tool_v2 *tool) {
    using Native = zwp_tablet_tool_v2;
    using Uint = std::uint32_t;
    static const zwp_tablet_tool_v2_listener callbacks{
      .type = [](void *, Native *, Uint) {},
      .hardware_serial = [](void *, Native *, Uint, Uint) {},
      .hardware_id_wacom = [](void *, Native *, Uint, Uint) {},
      .capability = [](void *, Native *, Uint) {},
      .done = [](void *, Native *) {},
      .removed =
          [](void *data, Native *value) {
            auto &self = *static_cast<Tool *>(data)->owner;
            self.tools.erase(value);
            zwp_tablet_tool_v2_destroy(value);
          },
      .proximity_in =
          [](void *data, Native *, Uint, zwp_tablet_v2 *, wl_surface *surface) {
            auto &state = *static_cast<Tool *>(data);
            state = Tool{ state.owner, state.owner->connection.Lookup(surface) };
          },
      .proximity_out = [](void *data, Native *) { static_cast<Tool *>(data)->leaving = true; },
      .down = [](void *data, Native *, Uint) { static_cast<Tool *>(data)->touching = true; },
      .up = [](void *data, Native *) { static_cast<Tool *>(data)->touching = false; },
      .motion =
          [](void *data, Native *, wl_fixed_t x, wl_fixed_t y) {
            auto &state = *static_cast<Tool *>(data);
            state.sample.position = { static_cast<float>(wl_fixed_to_double(x)),
                                      static_cast<float>(wl_fixed_to_double(y)) };
            state.positioned = true;
          },
      .pressure =
          [](void *data, Native *, Uint value) {
            static_cast<Tool *>(data)->sample.pressure = std::min(value, 65535u) / 65535.f;
          },
      .distance = [](void *, Native *, Uint) {},
      .tilt =
          [](void *data, Native *, wl_fixed_t x, wl_fixed_t y) {
            const auto axis = [](wl_fixed_t v) {
              return std::clamp(static_cast<float>(wl_fixed_to_double(v) / 90.), -1.f, 1.f);
            };
            static_cast<Tool *>(data)->sample.tilt = { axis(x), axis(y) };
          },
      .rotation = [](void *, Native *, wl_fixed_t) {},
      .slider = [](void *, Native *, std::int32_t) {},
      .wheel = [](void *, Native *, wl_fixed_t, std::int32_t) {},
      .button = [](void *, Native *, Uint, Uint, Uint) {},
      .frame =
          [](void *data, Native *, Uint) {
            auto &state = *static_cast<Tool *>(data);
            state.owner->connection.Guard([&] { state.Submit(); });
          }
    };
    if (tools.size() >= 1024) {
      throw std::length_error("Too many Wayland tablet tools");
    }
    // A rehash preserves node addresses used by the protocol listener.
    auto [entry, added] = tools.emplace(tool, Tool{ this });
    if (!added || zwp_tablet_tool_v2_add_listener(tool, &callbacks, &entry->second) < 0) {
      tools.erase(entry);
      throw std::runtime_error("Could not register Wayland tablet tool");
    }
  }
};

#pragma once

// Included after XInput2.h. Select slave devices individually so the master
// pointer's ordinary core mouse stream remains available to the application.
namespace dune::detail::x11 {
struct Axis {
  int number{ -1 };
  double minimum{}, maximum{};
  float value{};

  void Read(int index, double input, bool signedAxis) {
    if (number == index && std::isfinite(input)) {
      const auto fraction = std::clamp((input - minimum) / (maximum - minimum), 0., 1.);
      value = static_cast<float>(signedAxis ? fraction * 2 - 1 : fraction);
    }
  }
};

struct Pen {
  Axis pressure, tiltX, tiltY;
  bool touching{};

  EventPen Sample(const XIDeviceEvent &event) {
    // XI2 packs only changed axes, in mask order. Retain the other values.
    const auto &state = event.valuators;
    int offset{};
    if (state.mask && state.values && state.mask_len > 0 && state.mask_len <= 1024) {
      for (int i = 0; i < state.mask_len * 8; ++i) {
        if (XIMaskIsSet(state.mask, i)) {
          const auto value = state.values[offset++];
          pressure.Read(i, value, false);
          tiltX.Read(i, value, true);
          tiltY.Read(i, value, true);
        }
      }
    }
    if (event.detail == 1 && (event.evtype == XI_ButtonPress || event.evtype == XI_ButtonRelease)) {
      touching = event.evtype == XI_ButtonPress;
    } else if (event.buttons.mask && event.buttons.mask_len > 0) {
      touching = XIMaskIsSet(event.buttons.mask, 1);
    }
    return { { static_cast<float>(event.event_x), static_cast<float>(event.event_y) },
             touching ? pressure.value : 0.f,
             { tiltX.value, tiltY.value } };
  }
};

using Pens = std::unordered_map<int, Pen>;

inline Pens QueryPens(Display *display) {
  Pens result;
  int count{};
  std::unique_ptr<XIDeviceInfo, decltype(&XIFreeDeviceInfo)> devices{
    XIQueryDevice(display, XIAllDevices, &count), XIFreeDeviceInfo
  };
  if (!devices || count <= 0 || count > 4096) {
    return result;
  }
  const auto pressure = XInternAtom(display, "Abs Pressure", True);
  const auto tiltX = XInternAtom(display, "Abs Tilt X", True);
  const auto tiltY = XInternAtom(display, "Abs Tilt Y", True);
  for (int i = 0; i < count; ++i) {
    const auto &device = devices.get()[i];
    if (device.use != XISlavePointer || !device.enabled || device.num_classes > 1024) {
      continue;
    }
    Pen pen;
    bool touch{};
    for (int c = 0; c < device.num_classes; ++c) {
      const auto *info = device.classes[c];
      if (info->type == XITouchClass) {
        touch = true;
      }
      if (info->type != XIValuatorClass) {
        continue;
      }
      const auto &axis = *reinterpret_cast<const XIValuatorClassInfo *>(info);
      if (!axis.label || axis.mode != XIModeAbsolute || !(axis.max > axis.min) ||
          !std::isfinite(axis.max - axis.min)) {
        continue;
      }
      const Axis range{ axis.number, axis.min, axis.max };
      if (axis.label == pressure) {
        pen.pressure = range;
      } else if (axis.label == tiltX) {
        pen.tiltX = range;
      } else if (axis.label == tiltY) {
        pen.tiltY = range;
      }
    }
    if (pen.pressure.number >= 0 && !touch) {
      result.emplace(device.deviceid, pen);
    }
  }
  return result;
}

inline bool SelectPens(Display *display, ::Window window, const Pens &pens) {
  if (pens.empty()) {
    return false;
  }
  unsigned char mask[XIMaskLen(XI_Motion)]{};
  XISetMask(mask, XI_Motion);
  XISetMask(mask, XI_ButtonPress);
  XISetMask(mask, XI_ButtonRelease);
  ForeignRequests requests(display);
  bool selected{};
  for (const auto &entry : pens) {
    XIEventMask events{ entry.first, static_cast<int>(sizeof(mask)), mask };
    selected |= XISelectEvents(display, window, &events, 1) == Success;
  }
  return requests.Check() && selected;
}

inline void WatchPens(Display *display) {
  unsigned char mask[XIMaskLen(XI_HierarchyChanged)]{};
  XISetMask(mask, XI_HierarchyChanged);
  XIEventMask events{ XIAllDevices, static_cast<int>(sizeof(mask)), mask };
  ForeignRequests requests(display);
  XISelectEvents(display, DefaultRootWindow(display), &events, 1);
}
} // namespace dune::detail::x11

#pragma once

// Included after RandR. Keep the existing desktop size, position, rotation
// and output assignment. Never move another output to accommodate a mode.
namespace dune::detail::x11 {
class Fullscreen {
  using Resources = std::unique_ptr<XRRScreenResources, decltype(&XRRFreeScreenResources)>;
  using Controller = std::unique_ptr<XRRCrtcInfo, decltype(&XRRFreeCrtcInfo)>;

public:
  Status Enter(Display *display, ::Window window, DisplayMode requested) {
    ::Window focus{}, child{};
    int revert{}, x{}, y{};
    XWindowAttributes attributes{};
    const auto root = DefaultRootWindow(display);
    if (!XGetInputFocus(display, &focus, &revert) || focus != window ||
        !XGetWindowAttributes(display, window, &attributes) || attributes.map_state != IsViewable ||
        !XTranslateCoordinates(display, window, root, attributes.width / 2, attributes.height / 2, &x, &y,
                               &child)) {
      return std::unexpected(
          Error{ ErrorCode::InvalidState, "Exclusive fullscreen requires a focused X11 window" });
    }
    ForeignRequests requests(display);
    Resources resources{ XRRGetScreenResourcesCurrent(display, root), XRRFreeScreenResources };
    if (!resources || resources->noutput > 1024 || resources->nmode > 65535) {
      return PlatformError("Cannot read XRandR resources");
    }

    std::unordered_set<RRMode> candidates;
    for (int i = 0; i < resources->nmode; ++i) {
      const auto &mode = resources->modes[i];
      const double rate = X11RefreshRate(mode.dotClock, mode.hTotal, mode.vTotal,
                                         mode.modeFlags & RR_Interlace, mode.modeFlags & RR_DoubleScan);
      if (mode.width == requested.pixels.x && mode.height == requested.pixels.y &&
          (!requested.refreshRate || requested.refreshRate == rate)) {
        candidates.insert(mode.id);
      }
    }
    for (int i = 0; i < resources->noutput; ++i) {
      auto id = resources->outputs[i];
      std::unique_ptr<XRROutputInfo, decltype(&XRRFreeOutputInfo)> info{
        XRRGetOutputInfo(display, resources.get(), id), XRRFreeOutputInfo
      };
      if (!info || info->connection != RR_Connected || !info->crtc) {
        continue;
      }
      Controller current{ XRRGetCrtcInfo(display, resources.get(), info->crtc), XRRFreeCrtcInfo };
      if (!current || current->noutput != 1 || !current->mode || x < current->x || y < current->y ||
          static_cast<unsigned>(x - current->x) >= current->width ||
          static_cast<unsigned>(y - current->y) >= current->height) {
        continue;
      }
      for (int j = 0; j < info->nmode; ++j) {
        if (!candidates.contains(info->modes[j])) {
          continue;
        }
        const auto result = XRRSetCrtcConfig(display, resources.get(), info->crtc, CurrentTime, current->x,
                                             current->y, info->modes[j], current->rotation, &id, 1);
        if (result != RRSetConfigSuccess) {
          return PlatformError("XRandR rejected fullscreen geometry");
        }
        output = id;
        crtc = info->crtc;
        previous = current->mode;
        selected = info->modes[j];
        return {};
      }
    }
    return Unsupported("Requested XRandR mode on a single, unmirrored display");
  }

  bool Restore(Display *display) noexcept {
    if (!previous || previous == selected) {
      return true;
    }
    ForeignRequests requests(display);
    Resources resources{ XRRGetScreenResourcesCurrent(display, DefaultRootWindow(display)),
                         XRRFreeScreenResources };
    if (!resources) {
      return false;
    }
    Controller current{ XRRGetCrtcInfo(display, resources.get(), crtc), XRRFreeCrtcInfo };
    if (!current) {
      return false;
    }
    // A user mode change, mirroring or a different device supersedes our mode.
    if (current->mode != selected || current->noutput != 1 || current->outputs[0] != output) {
      return true;
    }
    return XRRSetCrtcConfig(display, resources.get(), crtc, CurrentTime, current->x, current->y, previous,
                            current->rotation, &output, 1) == RRSetConfigSuccess;
  }

private:
  RROutput output{};
  RRCrtc crtc{};
  RRMode previous{}, selected{};
};
} // namespace dune::detail::x11

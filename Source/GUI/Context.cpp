#include "../Window/Peer.hpp"
#include "State.hpp"

namespace dune::detail {
namespace {
constexpr GUIId Basis = 14695981039346656037ull;
GUIId Mix(GUIId seed, unsigned char byte) {
  return (seed ^ byte) * 1099511628211ull;
}

bool Editable(GUIRole role) {
  return role == GUIRole::TextField || role == GUIRole::Password || role == GUIRole::Search;
}
Key Controller(GamepadButton button) {
  switch (button) {
  case GamepadButton::South:
    return Key::Enter;
  case GamepadButton::East:
    return Key::Escape;
  case GamepadButton::Left:
    return Key::Left;
  case GamepadButton::Right:
    return Key::Right;
  case GamepadButton::Up:
    return Key::Up;
  case GamepadButton::Down:
    return Key::Down;
  case GamepadButton::LeftShoulder:
  case GamepadButton::RightShoulder:
    return Key::Tab;
  default:
    return Key::Unknown;
  }
}
bool Confirm(Key key) {
  return key == Key::Enter || key == Key::KeypadEnter || key == Key::Space;
}
bool EditingKey(const EventKey &event) {
  const auto key = event.key;
  if (event.modifiers.Contains(Modifier::Primary)) {
    return key == Key::A || key == Key::C || key == Key::V || key == Key::X || key == Key::Y ||
           key == Key::Z || key == Key::Left || key == Key::Right || key == Key::Delete ||
           key == Key::Backspace;
  }
  return (key >= Key::A && key <= Key::Digit9) || (key >= Key::Backspace && key <= Key::Slash) ||
         (key >= Key::Home && key <= Key::Up) || (key >= Key::KeypadDivide && key <= Key::KeypadEqual) ||
         Confirm(key) || key == Key::Unknown;
}
bool NavigationKey(GUIRole role, Key key) {
  const bool horizontal = key == Key::Left || key == Key::Right;
  const bool direction = horizontal || key == Key::Up || key == Key::Down;
  switch (role) {
  case GUIRole::Tab:
    return horizontal;
  case GUIRole::TreeItem:
    return direction;
  case GUIRole::Canvas:
    return direction || key == Key::Delete || key == Key::Backspace || key == Key::Minus ||
           key == Key::Equal || key == Key::Escape || key == Key::Space;
  default:
    return false;
  }
}
bool Finite(Point2f point) {
  return Extent(std::abs(point.x)) && Extent(std::abs(point.y));
}
} // namespace

GUIId Hash(GUIId seed, std::string_view key) {
  seed = Mix(seed, 1);
  for (unsigned char byte : key) {
    seed = Mix(seed, byte);
  }
  return seed ? seed : 1;
}
GUIId Hash(GUIId seed, GUIId key) {
  seed = Mix(seed, 2);
  for (unsigned i = 0; i < 8; ++i) {
    seed = Mix(seed, static_cast<unsigned char>(key >> (i * 8)));
  }
  return seed ? seed : 1;
}

void GUIState::Check() const {
  if (!active) {
    throw std::logic_error("GUI submission requires BeginFrame");
  }
}
GUIId GUIState::Id(std::string_view key) const {
  Check();
  Require(!key.empty() && key.size() <= TextLimit, "GUI requires a nonempty key of at most 1 MiB");
  return Hash(scopes.back(), key);
}
void GUIState::CancelPointer() {
  touch.reset();
  capture = dragSource = dragCandidate = 0;
  moved = dragActive = dragReleased = middlePressed = false;
  drag = {};
  node = {};
  dock = {};
}
void GUIState::SetFocus(GUIId id) {
  if (focus != id) {
    textInput.Cancel();
    textScroll = {};
    editor = 0;
    upstream = scrollByWheel = false;
    candidate.reset();
    focus = id;
    submittedFocus = active && id != 0;
  }
}
void GUIState::Dismiss() {
  if (!popups.empty()) {
    SetFocus(popups.back().restore);
    popups.pop_back();
    CancelPointer();
    redraw = true;
  }
}
void GUIState::Consume(Signal &event) {
  event.claimed = true;
  if (event.index < consumed.size()) {
    consumed[event.index] = 1;
  }
}

void GUIState::Begin(GUIInput frame, const GUITheme *overrideTheme) {
  if (active) {
    throw std::logic_error("GUI frame is already active");
  }
  Require(Valid(frame.size) && frame.size.x > 0 && frame.size.y > 0 && frame.scale > 0 && frame.scale <= 16 &&
              frame.events.size() <= 65536,
          "Invalid GUI viewport, scale or event count");
  const auto &requested = overrideTheme ? *overrideTheme : defaults;
  const auto before = system;
  auto palette = ResolveGUITheme(requested, before);
  if (input.window != frame.window) {
    CancelPointer();
    SetFocus(0);
    actions.clear();
    popups.clear();
    previous.clear();
    transitions.clear();
    pendingPin = pendingCanvas = 0;
    swallowRelease = spacePressed = false;
    focusedWindow = true;
    pointer = { -1, -1 };
  }
  input = frame;
  theme = requested;
  root = { 0, 0, input.size.x, input.size.y };
  live = nullptr;
  candidate.reset();
  target.reset();
  error.reset();
  redraw = dragSubmitted = dragReleased = lastHot = submittedFocus = false;
  pointerBlocked = false;
  pointerLayer = 0;
  floatingLayer = 512;
  hover = lastId = 0;
  lastBounds = {};
  for (auto &popup : popups) {
    popup.submitted = false;
  }
  for (auto &[key, t] : transitions) {
    t.seen = false;
  }
  consumed.assign(input.events.size(), 0);
  draws.clear();
  textRuns.clear();
  events.clear();
  elements.clear();
  hits.clear();
  seen.clear();
  scopes.assign(1, Hash(Basis, input.window));
  groups.assign(1, Group{ root, root });
  Route();
  if (system != before) {
    auto updated = ResolveGUITheme(theme, system);
    redraw |= updated != palette;
    palette = std::move(updated);
  }
  styles.clear();
  styles.push_back(std::move(palette));
  active = true;
}

void GUIState::Route() {
  // Target chronological transitions before submission. A previous hit is only a routing hint.
  // Interact rechecks the current clip, ID, enabled state and geometry before accepting input.
  auto hitAt = [&](Point2f point, bool wheel = false) -> const Hit * {
    const Hit *best = nullptr;
    unsigned topLayer = 0;
    for (const auto &hit : previous) {
      if (hit.role == GUIRole::Node || hit.role == GUIRole::Pin || hit.popup != Top() ||
          !hit.rect.Contains(point)) {
        continue;
      }
      if (hit.layer > topLayer) {
        best = nullptr;
        topLayer = hit.layer;
      }
      if (hit.layer != topLayer ||
          (wheel && hit.role != GUIRole::Scroll && hit.role != GUIRole::Canvas && !hit.wheel)) {
        continue;
      }
      if (!best || best->layer <= hit.layer) {
        best = &hit;
      }
    }
    return best;
  };
  auto advance = [&](bool reverse) {
    GUIId first = 0, prior = 0, next = 0;
    bool found = false;
    for (const auto &hit : previous) {
      if (hit.popup != Top() || hit.skipTab || !hit.actions.Contains(GUIAction::Focus) || hit.rect.Empty()) {
        continue;
      }
      if (!first) {
        first = hit.id;
      }
      if (found && !next && !reverse) {
        next = hit.id;
      }
      if (hit.id == focus) {
        found = true;
        if (reverse) {
          next = prior;
        }
      }
      prior = hit.id;
    }
    SetFocus(next ? next : (reverse ? prior : first));
    return first != 0;
  };
  for (auto [id, action] : actions) {
    if (action == GUIAction::Dismiss) {
      if (id == Top()) {
        Dismiss();
      }
      break;
    }
    SetFocus(id);
    if (action != GUIAction::Focus) {
      events.push_back({ .kind = Kind::Action, .index = consumed.size(), .target = id, .action = action });
    }
  }
  actions.clear();
  bool cancelled = false;
  bool unassignedPress = false;
  for (std::size_t i = 0; i < input.events.size(); ++i) {
    const auto &event = input.events[i];
    if (const auto *appearance = event.GetIf<EventAppearanceChanged>(); appearance && !event.Window()) {
      system = appearance->appearance;
      continue;
    }
    const auto *pad = event.GetIf<EventGamepadButton>();
    if (pad && (!input.gamepad || !focusedWindow)) {
      continue;
    }
    if (event.Window() != input.window &&
        !(event.Window() == 0 && (pad || event.IsType<EventQuit>() || event.IsType<EventActivation>()))) {
      continue;
    }
    auto *focusChange = event.GetIf<EventFocus>();
    auto *activation = event.GetIf<EventActivation>();
    if (focusChange || activation || event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>() ||
        event.IsType<EventWindowMinimized>()) {
      focusedWindow = (focusChange && focusChange->focused) || (activation && activation->active);
      if (!focusedWindow) {
        cancelled = true;
        spacePressed = false;
        pendingPin = pendingCanvas = 0;
        for (auto &signal : events) {
          Consume(signal);
        }
        SetFocus(0);
        CancelPointer();
        popups.clear();
        pointer = { -1, -1 };
      } else {
        cancelled = false;
      }
      continue;
    }
    if (cancelled) {
      continue;
    }
    const bool blocked = Top() != 0;
    if (const auto *key = event.GetIf<EventKey>(); key || pad) {
      EventKey translated = key ? *key
                                : EventKey{ .modifiers = Flags<Modifier>{}.Set(
                                                Modifier::Shift, pad->button == GamepadButton::LeftShoulder),
                                            .pressed = pad->pressed,
                                            .key = Controller(pad->button) };
      if (translated.key == Key::Space) {
        spacePressed = translated.pressed;
      }
      if (translated.key == Key::Unknown && pad) {
        continue;
      }
      if (translated.pressed && translated.key == Key::Escape) {
        if (capture || dragCandidate || pendingPin || !popups.empty()) {
          if (capture || dragCandidate) {
            for (auto &signal : events) {
              if (signal.target == capture) {
                Consume(signal);
              }
            }
            CancelPointer();
          } else if (pendingPin) {
            pendingCanvas = pendingPin = 0;
          } else {
            Dismiss();
          }
          consumed[i] = 1;
          continue;
        }
      }
      const auto focused = std::ranges::find(previous, focus, &Hit::id);
      bool canStep = focused != previous.end() && focused->actions.Contains(GUIAction::Increment);
      bool navigation = translated.key == Key::Tab;
      bool reverse = translated.modifiers.Contains(Modifier::Shift);
      const bool vertical = translated.key == Key::Up || translated.key == Key::Down;
      const bool leaveStrip = focused != previous.end() && vertical &&
                              (focused->role == GUIRole::Button || focused->role == GUIRole::Radio);
      if (pad && (focused == previous.end() || !focused->collection || leaveStrip) &&
          (!canStep || translated.key == Key::Up || translated.key == Key::Down) &&
          (translated.key == Key::Left || translated.key == Key::Right || translated.key == Key::Up ||
           translated.key == Key::Down)) {
        navigation = true;
        reverse = translated.key == Key::Left || translated.key == Key::Up;
      }
      if (!pad && focused != previous.end() && !focused->collection && focused->role == GUIRole::MenuItem &&
          (translated.key == Key::Down || translated.key == Key::Up)) {
        navigation = true;
        reverse = translated.key == Key::Up;
      }
      if (navigation && translated.pressed && textInput.Preedit().empty()) {
        consumed[i] = advance(reverse) || blocked;
        if (!focus) {
          events.push_back({ .kind = Kind::Key, .index = i, .key = translated });
        }
        continue;
      }
      GUIId shortcut = 0;
      if (focused == previous.end() || !Editable(focused->role) ||
          (!EditingKey(translated) && textInput.Preedit().empty())) {
        for (const auto &hit : previous) {
          if (hit.popup == Top() && !hit.rect.Empty() && hit.actions.Contains(GUIAction::Activate) &&
              hit.shortcut && hit.shortcut->Matches(translated)) {
            shortcut = hit.id;
            break;
          }
        }
      }
      if (blocked) {
        consumed[i] = 1;
      }
      events.push_back({ .kind = Kind::Key,
                         .index = i,
                         .target = shortcut ? shortcut : focus,
                         .key = translated,
                         .action = shortcut ? GUIAction::Activate : GUIAction{} });
      continue;
    }
    if (event.IsType<EventText>() || event.IsType<EventComposition>()) {
      if (blocked) {
        consumed[i] = 1;
      }
      events.push_back({ .kind = Kind::Text, .index = i, .target = focus });
      continue;
    }
    if (const auto *scroll = event.GetIf<EventScroll>()) {
      const auto *hit = hitAt(pointer, true);
      if (Finite(scroll->delta) && (hit || previous.empty())) {
        events.push_back({ .kind = Kind::Wheel,
                           .index = i,
                           .target = hit ? hit->id : 0,
                           .point = pointer,
                           .delta = scroll->delta * (scroll->precise ? 1.f : 28.f) });
      }
      if (blocked) {
        consumed[i] = 1;
      }
      continue;
    }
    Point2f position;
    Kind kind;
    if (const auto *sample = event.GetIf<EventTouch>()) {
      // Trackpad contacts describe fingers on the device. Its cursor and clicks
      // arrive independently as mouse events, even while a finger is resting.
      if (sample->indirect) {
        continue;
      }
      position = { sample->position.x * input.size.x, sample->position.y * input.size.y };
      if (sample->phase == TouchPhase::Began) {
        if (touch || capture || !Finite(position)) {
          continue;
        }
        touch = sample->contact;
      }
      if (touch != sample->contact) {
        continue;
      }
      if (sample->phase == TouchPhase::Cancelled || !Finite(position) || sample->phase < TouchPhase::Began ||
          sample->phase > TouchPhase::Cancelled) {
        for (auto &signal : events) {
          if (signal.target == capture && (signal.kind == Kind::Press || signal.kind == Kind::Move)) {
            Consume(signal);
          }
        }
        if (capture) {
          consumed[i] = 1;
        }
        unassignedPress = false;
        CancelPointer();
        continue;
      }
      kind = sample->phase == TouchPhase::Began   ? Kind::Press
             : sample->phase == TouchPhase::Moved ? Kind::Move
                                                  : Kind::Release;
      if (kind == Kind::Release) {
        touch.reset();
      }
    } else if (const auto *button = event.GetIf<EventMouseButton>(); button && !touch) {
      if (button->button == MouseButton::Middle) {
        const auto *canvas = hitAt(button->position);
        if (button->pressed && canvas && canvas->role == GUIRole::Canvas && !capture) {
          middlePressed = true;
        }
        if (!middlePressed) {
          continue;
        }
        kind = button->pressed ? Kind::Press : Kind::Release;
      } else if (button->button == MouseButton::Left && !middlePressed) {
        kind = button->pressed ? Kind::Press : Kind::Release;
      } else if (button->button == MouseButton::Right && button->pressed) {
        kind = Kind::Context;
      } else {
        if (blocked) {
          consumed[i] = 1;
        }
        continue;
      }
      position = button->position;
    } else if (const auto *move = event.GetIf<EventMouseMoved>(); move && !touch) {
      position = move->position;
      kind = Kind::Move;
    } else {
      continue;
    }
    if (!Finite(position)) {
      continue;
    }
    const Vector2f delta = position - pointer;
    pointer = position;
    if (kind == Kind::Press) {
      swallowRelease = false;
    } else if (kind == Kind::Release && swallowRelease) {
      swallowRelease = false;
      consumed[i] = 1;
      continue;
    }
    if (blocked) {
      consumed[i] = 1;
      if ((kind == Kind::Press || kind == Kind::Context) && !popups.back().bounds.Contains(position)) {
        if (!popups.back().modal) {
          const auto contact = touch;
          Dismiss();
          touch = contact;
          swallowRelease = kind == Kind::Press;
        }
        continue;
      }
    }
    const Hit *hit = hitAt(position);
    if (kind == Kind::Press) {
      if (capture) {
        consumed[i] = 1;
        continue;
      }
      moved = false;
      origin = position;
      unassignedPress = !hit;
      if (hit && hit->actions && !hit->actions.Contains(GUIAction::Dismiss)) {
        capture = hit->id;
        if (hit->draggable) {
          dragCandidate = capture;
        }
        if (hit->actions.Contains(GUIAction::Focus)) {
          SetFocus(capture);
        }
      } else {
        SetFocus(0);
        if (hit && !hit->id) {
          // A panel background owns this press. Zero here is not an unassigned first-frame event.
          consumed[i] = 1;
          swallowRelease = true;
          continue;
        }
      }
    }
    if (capture && (std::abs(position.x - origin.x) >= 4 || std::abs(position.y - origin.y) >= 4)) {
      moved = true;
      if (dragCandidate == capture) {
        dragActive = true;
      }
    }
    auto targetId = capture ? capture : (hit ? hit->id : 0);
    if (unassignedPress && (kind == Kind::Move || kind == Kind::Release)) {
      targetId = 0;
      if (kind == Kind::Release) {
        unassignedPress = false;
      }
    }
    events.push_back({ .kind = kind,
                       .index = i,
                       .target = targetId,
                       .point = pointer,
                       .origin = origin,
                       .delta = delta,
                       .captured = capture != 0,
                       .drag = moved,
                       .pan = spacePressed || middlePressed,
                       .layer = hit ? hit->layer : 0 });
    if (capture || hit) {
      consumed[i] = 1;
    }
    if (kind == Kind::Release) {
      if (dragActive && !dragReleased) {
        dragReleased = true;
        dropPoint = position;
        if (!dragSource) {
          dragSource = capture;
        }
      }
      middlePressed = false;
      capture = dragCandidate = 0;
      moved = false;
    }
  }
  if (const auto *hit = hitAt(pointer)) {
    hover = hit->id;
    pointerLayer = hit->layer;
    pointerBlocked = !hit->id;
  }
}

float GUIState::Animate(GUIId id, bool on, GUITransition transition) {
  const float goal = on ? 1.f : 0.f;
  if (styles.back().reducedMotion || transition.duration.count() == 0) {
    return goal;
  }
  auto found = transitions.find(id);
  if (!on && found == transitions.end()) {
    return 0;
  }
  auto &value = transitions[id];
  value.seen = true;
  auto distance = std::abs(value.to - value.from);
  float current = value.to;
  if (distance > 0) {
    const auto elapsed = Seconds(input.time.time_since_epoch()) - Seconds(value.start.time_since_epoch());
    const double t = elapsed.count() / (transition.duration.count() * distance);
    current = Lerp(value.from, value.to, static_cast<float>(Ease(transition.easing, std::clamp(t, 0., 1.))));
  }
  if (value.to != goal) {
    value = { input.time, current, goal, true };
  }
  if (std::abs(goal - current) < .0001f) {
    value.from = value.to = goal;
    return goal;
  }
  redraw = true;
  return current;
}

Item GUIState::Interact(std::string_view label, GUIRole role, const GUIOptions &options,
                        Flags<GUIAction> allowed, float height, GUIId strip) {
  Check();
  Require(label.size() <= TextLimit && ValidUtf8(label, false), "Invalid GUI label");
  Item item;
  item.id = Id(options.key.empty() ? label : options.key);
  Require(seen.insert(item.id).second, "Duplicate interactive GUI ID");
  item.style = Override(styles.back(), options.style);
  const auto &group = Current();
  if (height <= 0) {
    height = role == GUIRole::Slider ? SliderHeight(item.style) : ControlHeight(item.style);
  }
  item.rect = Next(options, item.style, height);
  item.clip = Clip(group.clip, item.rect);
  lastId = item.id;
  item.disabled = options.disabled;
  const bool blocked = group.popup != Top();
  const bool enabled = !item.disabled && !blocked && !item.clip.Empty();
  item.hit = hits.size();
  hits.push_back({ item.id, item.clip, group.popup, group.layer, role,
                   options.disabled ? Flags<GUIAction>{} : allowed, options.shortcut });
  hits.back().collection = strip;
  if (!enabled) {
    if (capture == item.id) {
      CancelPointer();
    }
    if (focus == item.id) {
      SetFocus(0);
    }
  } else {
    if (group.popup && !focus && allowed.Contains(GUIAction::Focus) && options.key != "scroll-bar") {
      SetFocus(item.id);
    }
    bool rejected = false;
    for (auto &signal : events) {
      if (signal.claimed || (signal.target && signal.target != item.id)) {
        continue;
      }
      // Route recorded keyboard focus at the time of each event. Only focus established
      // here during submission (for example a first-frame press) can fill a missing target.
      const bool keyboardTarget =
          !rejected && (signal.target == item.id || (submittedFocus && focus == item.id));
      bool handled = false;
      switch (signal.kind) {
      case Kind::Action:
        if (!allowed.Contains(signal.action)) {
          continue;
        }
        item.activated |= signal.action == GUIAction::Activate;
        item.steps += (signal.action == GUIAction::Increment) - (signal.action == GUIAction::Decrement);
        handled = true;
        break;
      case Kind::Key: {
        const auto &key = signal.key;
        if (!signal.target && key.pressed && key.key == Key::Tab && allowed.Contains(GUIAction::Focus)) {
          SetFocus(item.id);
          Consume(signal);
          continue;
        }
        if (options.shortcut && options.shortcut->Matches(key) && allowed.Contains(GUIAction::Activate)) {
          signal.action = GUIAction::Activate;
          item.activated = true;
          handled = true;
        } else if (keyboardTarget) {
          if (key.pressed && !key.repeated && Confirm(key.key) && allowed.Contains(GUIAction::Activate)) {
            signal.action = GUIAction::Activate;
            item.activated = true;
            handled = true;
          } else if (key.pressed && allowed.Contains(GUIAction::Increment)) {
            if (key.key == Key::Right || key.key == Key::Up) {
              ++item.steps;
              handled = true;
            }
            if (key.key == Key::Left || key.key == Key::Down) {
              --item.steps;
              handled = true;
            }
          }
          if ((Editable(role) && (EditingKey(key) || !textInput.Preedit().empty())) ||
              NavigationKey(role, key.key) || (strip && (key.key == Key::Left || key.key == Key::Right))) {
            handled = true;
          }
          if (key.key == Key::Menu) {
            handled = false;
          }
          if (!key.pressed && Confirm(key.key)) {
            handled = true;
          }
        }
        break;
      }
      case Kind::Text:
        handled = Editable(role) && keyboardTarget;
        break;
      case Kind::Context:
        continue;
      case Kind::Wheel:
        handled = Editable(role) && signal.target == item.id && focus == item.id &&
                  item.clip.Contains(signal.point);
        break;
      case Kind::Press:
        if (!item.clip.Contains(signal.point)) {
          if (!signal.target) {
            continue;
          }
          // A routed press missed after reflow. Discard its provisional focus and any
          // following edits that relied on it. Unassigned background presses have no owner.
          rejected = true;
          if (capture == item.id) {
            CancelPointer();
          }
          if (focus == item.id) {
            SetFocus(0);
          }
          continue;
        }
        rejected = false;
        if (!signal.target) {
          if (capture && capture != item.id) {
            continue;
          }
          capture = item.id;
          if (allowed.Contains(GUIAction::Focus)) {
            SetFocus(item.id);
          }
        }
        item.pressed = true;
        item.origin = signal.point;
        item.point = signal.point;
        handled = true;
        break;
      case Kind::Move:
      case Kind::Release:
        // Hover samples preceding a press are not part of a drag, even within a single event batch.
        if (rejected || (!signal.captured && (signal.target || !item.pressed || capture != item.id))) {
          continue;
        }
        item.point = signal.point;
        item.origin = signal.origin;
        item.dragged |= signal.drag;
        item.delta += signal.delta;
        if (signal.kind == Kind::Release) {
          item.released = true;
          if (!signal.target) {
            capture = 0;
          }
          if (item.clip.Contains(signal.point) && allowed.Contains(GUIAction::Activate) &&
              !(dragActive && item.id == dragSource)) {
            signal.action = GUIAction::Activate;
            item.activated = true;
          }
        }
        handled = true;
        break;
      }
      if (handled) {
        Consume(signal);
        item.events.push_back(&signal);
      }
    }
  }
  redraw |= item.activated || item.released || item.steps != 0;
  item.hovered = enabled && item.clip.Contains(pointer) &&
                 (group.layer > pointerLayer || (!pointerBlocked && (!hover || hover == item.id)));
  item.held = enabled && capture == item.id;
  if (item.held) {
    item.origin = origin;
    item.point = pointer;
    item.dragged = moved;
  }
  item.focused = enabled && focus == item.id;
  // A strip can move focus to an earlier sibling. Animate once its final selection is known.
  if (role != GUIRole::Tab && !strip) {
    item.hover = Animate(Hash(item.id, "hover"), item.hovered, theme.hover);
    item.focus = Animate(Hash(item.id, "focus"), item.focused, theme.focus);
  }
  lastHot = item.hovered || item.focused;
  item.element = elements.size();
  elements.push_back({ item.id,
                       role,
                       std::string(label),
                       {},
                       item.clip,
                       enabled ? allowed : Flags<GUIAction>{},
                       !enabled,
                       item.focused,
                       false,
                       false,
                       item.hovered,
                       item.held });
  return item;
}

void GUIState::Describe(const Item &item, std::string_view value, bool selected, bool expanded) {
  auto &element = elements[item.element];
  element.value = value;
  element.selected = selected;
  element.expanded = expanded;
}

void GUIState::Decorate(GUIRole role, std::string_view label, Rectf bounds, std::string_view value) {
  Require(label.size() <= TextLimit && ValidUtf8(label, false), "Invalid GUI name");
  auto clip = Clip(Current().clip, bounds);
  if (!clip.Empty()) {
    elements.push_back(
        { 0, role, std::string(label), std::string(value), clip, {}, Current().popup != Top() });
  }
}

void GUIState::Block(Rectf bounds) {
  const auto &group = Current();
  hits.push_back({ 0, Clip(group.clip, bounds), group.popup, group.layer, GUIRole::Group });
}
} // namespace dune::detail

namespace dune {
GUIContext::GUIContext(GUITheme theme, SystemAppearance system)
    : state(std::make_unique<detail::GUIState>()) {
  (void)ResolveGUITheme(theme, system);
  state->defaults = std::move(theme);
  state->system = std::move(system);
}
GUIContext::~GUIContext() = default;
void GUIContext::BeginFrame(GUIInput input, const GUITheme *theme) {
  completedDraws = {};
  completedScale = 0;
  state->Begin(input, theme);
}
void GUIContext::BeginFrame(Window &window, std::span<const Event> events, GUITextEngine *text,
                            const GUITheme *theme) {
  if (!window.IsOpen()) {
    throw std::invalid_argument("GUI requires an open window");
  }
  if (!state->initialized || state->input.window != window.Id()) {
    state->system = GetSystemAppearance().value_or(SystemAppearance{});
    state->initialized = true;
  }
  auto size = window.Size();
  auto engine = text ? nullptr : detail::WindowPeer::TextEngineFor(window).lock();
  BeginFrame({ .size = { static_cast<float>(size.x), static_cast<float>(size.y) },
               .window = window.Id(),
               .events = events,
               .scale = window.ContentScale(),
               .gamepad = window.State().focused,
               .text = text ? text : engine.get() },
             theme);
  state->liveText = std::move(engine);
  state->live = &window;
}
void GUIContext::Cancel() noexcept {
  completedDraws = {};
  completedScale = 0;
  state->CancelPointer();
  state->SetFocus(0);
  state->active = false;
  state->popups.clear();
  state->actions.clear();
  state->draws.clear();
  state->textRuns.clear();
  state->elements.clear();
  state->previous.clear();
  state->transitions.clear();
  state->pendingCanvas = state->pendingPin = 0;
  state->spacePressed = state->swallowRelease = false;
  state->live = nullptr;
  state->input.text = nullptr;
  state->liveText.reset();
}
GUIFrame GUIContext::EndFrame() {
  auto &s = *state;
  s.Check();
  if (s.groups.size() != 1 || s.scopes.size() != 1 || s.styles.size() != 1) {
    throw std::logic_error("Unbalanced GUI frame");
  }
  while (!s.popups.empty() && !s.popups.back().submitted) {
    s.Dismiss();
  }
  if (s.capture && !s.seen.contains(s.capture)) {
    s.CancelPointer();
  }
  if (s.focus && !s.seen.contains(s.focus)) {
    s.SetFocus(0);
  }
  auto drop = s.FinishDrag();
  if (!s.capture) {
    s.dock = {};
    s.node = {};
  }
  if (!s.seen.contains(s.pendingCanvas)) {
    s.pendingCanvas = s.pendingPin = 0;
  }
  std::erase_if(s.transitions, [](const auto &entry) {
    return !entry.second.seen || (entry.second.to == 0 && entry.second.from == 0);
  });
  for (auto &element : s.elements) {
    element.focused = s.focus && element.id == s.focus;
  }
  std::erase_if(s.elements, [](const auto &element) { return element.bounds.Empty(); });
  if (!std::ranges::is_sorted(s.draws, {}, &GUIDraw::layer)) {
    std::stable_sort(s.draws.begin(), s.draws.end(),
                     [](const auto &a, const auto &b) { return a.layer < b.layer; });
  }
  s.previous.swap(s.hits);
  if (s.live) {
    if (s.candidate && s.live->Capabilities().textInputRect) {
      if (auto result = s.live->SetTextInputRect(*s.candidate); !result) {
        s.ErrorOnce(result.error());
      }
    }
    if (s.redraw) {
      s.live->RequestRedraw();
    }
  }
  s.active = false;
  s.live = nullptr;
  s.input.events = {};
  s.input.text = nullptr;
  s.liveText.reset();
  s.input.clipboard = nullptr;
  s.events.clear();
  completedDraws = s.draws;
  completedScale = s.input.scale;
  return { s.input.window, s.input.scale, s.draws,     s.elements,      s.consumed, s.focus,
           s.capture,      s.redraw,      s.candidate, std::move(drop), s.error };
}
bool GUIContext::Perform(GUIId id, GUIAction action) {
  if (state->active || !id || state->actions.size() >= 256) {
    return false;
  }
  if (action != GUIAction::Focus && action != GUIAction::Activate && action != GUIAction::Increment &&
      action != GUIAction::Decrement && action != GUIAction::Dismiss) {
    return false;
  }
  const auto hit = std::ranges::find(state->previous, id, &detail::Hit::id);
  if (hit == state->previous.end() || hit->popup != state->Top() || hit->rect.Empty() ||
      !hit->actions.Contains(action)) {
    return false;
  }
  state->actions.emplace_back(id, action);
  return true;
}
void GUIContext::Focus(GUIId id) {
  state->Check();
  if (state->Current().popup == state->Top()) {
    state->SetFocus(id);
  }
}
GUIId GUIContext::Id(std::string_view key) const {
  return state->Id(key);
}
void GUIContext::PushId(std::string_view key) {
  state->scopes.push_back(Id(key));
}
void GUIContext::PushId(GUIId key) {
  state->Check();
  state->scopes.push_back(detail::Hash(state->scopes.back(), key));
}
void GUIContext::PopId() {
  auto &s = *state;
  if (s.scopes.size() <= s.Current().scopeDepth + 1) {
    throw std::logic_error("Unbalanced GUI ID scope");
  }
  s.scopes.pop_back();
}
void GUIContext::PushStyle(const GUIStyle &style) {
  state->Check();
  state->styles.push_back(detail::Override(state->styles.back(), style));
}
void GUIContext::PopStyle() {
  auto &s = *state;
  if (s.styles.size() <= std::max<std::size_t>(1, s.Current().styleDepth)) {
    throw std::logic_error("Unbalanced GUI style scope");
  }
  s.styles.pop_back();
}
GUIPalette GUIContext::Style() const {
  state->Check();
  return state->styles.back();
}
} // namespace dune

#include "State.hpp"

namespace dune {
namespace detail {
// Choose readable foregrounds even when an OS supplies only part of a color pair.
static float Luminance(Color color) {
  auto linear = ToLinear(color);
  return .2126f * linear.r + .7152f * linear.g + .0722f * linear.b;
}
Color Legible(Color foreground, Color background, float ratio) {
  const float a = Luminance(foreground) + .05f, b = Luminance(background) + .05f;
  if (std::max(a, b) >= std::min(a, b) * ratio) {
    return foreground;
  }
  return b > .229f ? Color::Black : Color::White;
}
static Color Accent(Color background, Color accent) {
  const auto a = Luminance(background) + .05f, b = Luminance(accent) + .05f;
  if (std::max(a, b) >= 3 * std::min(a, b)) {
    return accent;
  }
  return Lerp(accent, Legible(accent, background), .65f);
}

GUIPalette Override(GUIPalette result, const GUIStyle &style) {
  if (style.font) {
    Require(style.font->size() <= 4096 && ValidUtf8(*style.font, false), "Invalid GUI font family");
    result.font = *style.font;
  }
  if (style.fontSize) {
    result.fontSize = *style.fontSize;
  }
  if (style.padding) {
    result.padding = *style.padding;
  }
  if (style.margin) {
    result.margin = *style.margin;
  }
  if (style.gap) {
    result.gap = *style.gap;
  }
  if (style.radius) {
    result.radius = *style.radius;
  }
  if (style.borderWidth) {
    result.borderWidth = *style.borderWidth;
  }
  if (style.shadow) {
    result.shadow = *style.shadow;
  }
  Require(result.fontSize > 0 && result.fontSize <= 256 && Valid(result.padding) && Valid(result.margin) &&
              Extent(result.gap) && Extent(result.radius) && Extent(result.borderWidth) &&
              Extent(result.shadow),
          "Invalid GUI style metrics");
  if (style.background) {
    result.background = *style.background;
  }
  if (style.surface) {
    result.surface = *style.surface;
  }
  if (style.normal) {
    result.normal = *style.normal;
  }
  if (style.hovered) {
    result.hovered = *style.hovered;
  }
  if (style.pressed) {
    result.pressed = *style.pressed;
  }
  if (style.selected) {
    result.selected = *style.selected;
  }
  if (style.focused) {
    result.focused = *style.focused;
  }
  if (style.disabled) {
    result.disabled = *style.disabled;
  }
  if (style.text) {
    result.text = *style.text;
  }
  if (style.secondary) {
    result.secondary = *style.secondary;
  }
  if (style.disabledText) {
    result.disabledText = *style.disabledText;
  }
  if (style.accent) {
    result.accent = *style.accent;
    result.accentText = Legible(result.accentText, result.accent);
  }
  if (style.accentText) {
    result.accentText = *style.accentText;
  }
  if (style.selection) {
    result.selection = *style.selection;
    result.selectedText = Legible(result.selectedText, result.selection);
  }
  if (style.selectedText) {
    result.selectedText = *style.selectedText;
  }
  if (style.border) {
    result.border = *style.border;
  }
  if (style.danger) {
    result.danger = *style.danger;
  }
  return result;
}

} // namespace detail

GUIPalette ResolveGUITheme(const GUITheme &theme, const SystemAppearance &system) {
  for (const auto transition : { theme.focus, theme.hover, theme.popup, theme.disclosure }) {
    detail::Require(transition.duration.count() >= 0 && std::isfinite(transition.duration.count()) &&
                        transition.easing >= Easing::Linear && transition.easing <= Easing::Smoother,
                    "Invalid GUI transition");
  }
  detail::Require(theme.mode >= GUIThemeMode::System && theme.mode <= GUIThemeMode::Custom,
                  "Invalid GUI theme");
  GUIPalette p;
  const bool automatic = theme.mode == GUIThemeMode::System;
  const bool dark = theme.mode == GUIThemeMode::Dark || (automatic && system.mode == AppearanceMode::Dark);
  p.highContrast = theme.highContrast || system.highContrast.value_or(false);
  p.reducedMotion = theme.reducedMotion || system.reducedMotion.value_or(false);
  p.fontSize = 14;
  p.padding = { 12, 6 };
  p.gap = 8;
  p.radius = 6;
  p.borderWidth = p.highContrast ? 2 : 1;
  p.shadow = p.highContrast ? 0 : 2;
  p.background = dark ? Color{ 23, 26, 33 } : Color{ 238, 241, 246 };
  p.surface = dark ? Color{ 34, 39, 49 } : Color::White;
  p.text = dark ? Color{ 240, 243, 250 } : Color{ 29, 37, 52 };
  p.accent = dark ? Color{ 116, 172, 255 } : Color{ 35, 91, 207 };
  if (automatic) {
    p.background = system.background.value_or(p.background);
    p.surface = system.surface.value_or(p.surface);
    p.text = system.text.value_or(p.text);
    p.accent = system.accent.value_or(p.accent);
  }
  p.text = detail::Legible(p.text, p.surface, p.highContrast ? 7 : 4.5f);
  p.accentText = detail::Legible(Color::White, p.accent);
  p.focused = detail::Accent(p.surface, p.accent);
  p.selection = Lerp(p.surface, p.accent, p.highContrast ? 1.f : dark ? .48f : .28f);
  if (automatic && system.selection) {
    p.selection = *system.selection;
  }
  p.selectedText = detail::Legible(automatic ? system.selectedText.value_or(p.text) : p.text, p.selection);
  p.normal = Lerp(p.surface, p.text, dark ? .075f : .035f);
  p.hovered = Lerp(p.normal, p.text, dark ? .085f : .055f);
  p.pressed = Lerp(p.normal, p.text, dark ? .15f : .12f);
  p.selected = Lerp(p.surface, p.accent, p.highContrast ? .32f : dark ? .27f : .15f);
  p.border = Lerp(p.surface, p.text, p.highContrast ? .8f : .21f);
  p.secondary = detail::Legible(Lerp(p.surface, p.text, p.highContrast ? .85f : .7f), p.surface);
  p.disabled = Lerp(p.surface, p.text, .04f);
  p.disabledText = Lerp(p.surface, p.text, p.highContrast ? .85f : .53f);
  p.danger = dark ? Color{ 255, 109, 99 } : Color{ 190, 40, 42 };
  return detail::Override(std::move(p), theme.style);
}
} // namespace dune

#pragma once

#include <optional>
#include <string>

#include <Dune/Core/Interpolation.hpp>
#include <Dune/Core/Time.hpp>
#include <Dune/GUI/Export.hpp>
#include <Dune/Window/Services.hpp>

namespace dune {
/// @defgroup GUI GUI
/// @brief Immediate-mode controls and editor tools in logical client coordinates.
/// @{

/// System uses the current appearance snapshot. Custom starts from Dune's light defaults.
enum class GUIThemeMode { System, Light, Dark, Custom };

/// A reversible transition. Use a zero duration to snap to the target.
struct GUITransition {
  Seconds duration{ 0.12 };       ///< Full distance in seconds, finite and nonnegative.
  Easing easing = Easing::Smooth; ///< Core easing curve.
};

/// Unspecified fields inherit the enclosing style. Distances are logical client units.
struct GUIStyle {
  std::optional<std::string> font{};  ///< Installed family. Empty selects the platform default.
  std::optional<float> fontSize{};    ///< Em height in (0, 256].
  std::optional<Size2f> padding{};    ///< Control insets, default {12, 6}. Panels double the vertical inset.
  std::optional<Size2f> margin{};     ///< Extra space around a flow item or inside a grid cell, default zero.
  std::optional<float> gap{};         ///< Space between consecutive items, default 8.
  std::optional<float> radius{};      ///< Corner radius.
  std::optional<float> borderWidth{}; ///< Inset border thickness.
  std::optional<float> shadow{};      ///< Surface shadow offset and spread.
  std::optional<Color> background{};  ///< Window background.
  std::optional<Color> surface{};     ///< Panels and text fields.
  std::optional<Color> normal{};      ///< Resting control fill.
  std::optional<Color> hovered{};     ///< Pointer hover fill.
  std::optional<Color> pressed{};     ///< Captured control fill.
  std::optional<Color> selected{};    ///< Selected control, row or tab fill.
  std::optional<Color> focused{};     ///< Inset focus ring and text caret.
  std::optional<Color> disabled{};    ///< Unavailable control fill.
  std::optional<Color> text{};        ///< Normal foreground.
  std::optional<Color> secondary{};   ///< Supporting labels and placeholders.
  std::optional<Color> disabledText{}; ///< Unavailable foreground.
  std::optional<Color> accent{};       ///< Primary controls and active tracks.
  std::optional<Color> accentText{};   ///< Foreground over accent.
  std::optional<Color> selection{};    ///< Text selection background, paired with selectedText.
  std::optional<Color> selectedText{}; ///< Foreground over selection.
  std::optional<Color> border{};       ///< Separators and control edges.
  std::optional<Color> danger{};       ///< Destructive actions and rejected operations.
};

/// Application defaults. System motion preferences take precedence over animation durations.
struct GUITheme {
  GUIThemeMode mode = GUIThemeMode::System;   ///< Source of the starting palette.
  GUIStyle style{};                           ///< Global overrides, also applied after system changes.
  bool highContrast{};                        ///< Force increased contrast.
  bool reducedMotion{};                       ///< Force instant transitions.
  GUITransition hover{};                      ///< Hover fade.
  GUITransition focus{};                      ///< Keyboard ring fade.
  GUITransition disclosure{ Seconds{ .18 } }; ///< Disclosure chevron rotation.
  GUITransition popup{ Seconds{ .14 } };      ///< Popup reveal.
};

/// Fully resolved values. Use GUIContext::Style for the current group.
struct GUIPalette {
  std::string font;                               ///< Installed font family.
  float fontSize{};                               ///< Logical em height.
  Size2f padding{}, margin{};                     ///< Inner and outer insets per axis.
  float gap{}, radius{}, borderWidth{}, shadow{}; ///< Logical distances.
  Color background{}, surface{};                  ///< Window and panel fills.
  Color normal{}, hovered{}, pressed{}, selected{}, focused{}, disabled{}; ///< Control states.
  Color text{}, secondary{}, disabledText{}; ///< Normal, supporting and unavailable text.
  Color accent{}, accentText{};              ///< Primary fill and matching ink.
  Color selection{}, selectedText{};         ///< Selection fill and matching ink.
  Color border{}, danger{};                  ///< Dividers and rejected operations.
  bool highContrast{}, reducedMotion{};      ///< Effective preferences.
  /// Compare effective styles, including geometry and motion preferences.
  bool operator==(const GUIPalette &) const = default;
};

/// Resolve defaults, system roles and explicit overrides. Throws std::invalid_argument for invalid metrics.
[[nodiscard]] DUNE_GUI_API GUIPalette ResolveGUITheme(const GUITheme &theme,
                                                      const SystemAppearance &system = {});
/// @}
} // namespace dune

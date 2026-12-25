#pragma once

#include <numbers>

#include <Dune/Audio/Export.hpp>
#include <Dune/Core/Vector.hpp>

namespace dune {
/// @addtogroup Audio
/// @{

/// Right-handed listener. For 2D use z = 0 for source and listener positions.
struct AudioListener {
  Vector3f position{};          ///< Meters.
  Vector3f velocity{};          ///< Meters per second.
  Vector3f forward{ 0, 0, -1 }; ///< Nonzero facing direction.
  Vector3f up{ 0, 1, 0 };       ///< Vertical axis, independent of forward.
};

/// Distance falloff outside the reference radius.
enum class Attenuation {
  Inverse,    ///< Reciprocal with linear denominator.
  Linear,     ///< Linear between reference and maximum distances.
  Exponential ///< Power law.
};

/// Point emitter with an optional directional cone.
struct AudioSource {
  Vector3f position{};                               ///< Meters.
  Vector3f velocity{};                               ///< Meters per second.
  Vector3f forward{ 0, 0, -1 };                      ///< Nonzero cone axis.
  Attenuation model{ Attenuation::Inverse };         ///< Distance law.
  float referenceDistance{ 1 };                      ///< Positive radius at unity gain.
  float maxDistance{ 100 };                          ///< Clamp distance, greater than referenceDistance.
  float rolloff{ 1 };                                ///< Nonnegative distance coefficient.
  float innerAngle{ 2 * std::numbers::pi_v<float> }; ///< Full cone angle in [0,2π] radians.
  float outerAngle{ 2 * std::numbers::pi_v<float> }; ///< Full angle at outerGain, at least innerAngle.
  float outerGain{ 0 };                              ///< Gain outside cone in [0,1].
};

/// Apply via Sound::SetSpatialization(). Defaults disable spatial adjustments.
struct SpatialMix {
  float gain{ 1 };    ///< Linear attenuation.
  float pan{};        ///< Stereo balance in [-1,1].
  float doppler{ 1 }; ///< Playback rate multiplier.
};

/// Evaluate distance, direction, stereo pan and Doppler at 343 m/s, limiting radial
/// velocities to ±90% of sound speed. Throws std::invalid_argument for invalid geometry.
[[nodiscard]] DUNE_AUDIO_API SpatialMix Spatialize(const AudioListener &listener, const AudioSource &source);
/// @}
} // namespace dune

# Spatial · Dune Audio

[API index](../README.md) · [Audio guide](../../Modules/Audio.md) · [Audio/OfflineMix example](../../../Examples/Audio/OfflineMix.cpp)

Link `Dune::Audio` and include [`<Dune/Audio/Spatial.hpp>`](../../../Include/Dune/Audio/Spatial.hpp). Render offline or feed a device. Coordinate changes between blocks on the mixer thread. Keep allocation, decoding and blocking operations outside the device callback.

## AudioListener

```cpp
struct AudioListener
```

Right-handed listener. For 2D use z = 0 for source and listener positions.

| Member | Contract |
| --- | --- |
| `Vector3f position{}` | Meters. |
| `Vector3f velocity{}` | Meters per second. |
| `Vector3f forward{ 0, 0, -1 }` | Nonzero facing direction. |
| `Vector3f up{ 0, 1, 0 }` | Vertical axis, independent of forward. |

## Attenuation

```cpp
enum class Attenuation
```

Distance falloff outside the reference radius.

| Enumerator | Contract |
| --- | --- |
| `Inverse` | Reciprocal with linear denominator. |
| `Linear` | Linear between reference and maximum distances. |
| `Exponential` | Power law. |

## AudioSource

```cpp
struct AudioSource
```

Point emitter with an optional directional cone.

| Member | Contract |
| --- | --- |
| `Vector3f position{}` | Meters. |
| `Vector3f velocity{}` | Meters per second. |
| `Vector3f forward{ 0, 0, -1 }` | Nonzero cone axis. |
| `Attenuation model{ Attenuation::Inverse }` | Distance law. |
| `float referenceDistance{ 1 }` | Positive radius at unity gain. |
| `float maxDistance{ 100 }` | Clamp distance, greater than referenceDistance. |
| `float rolloff{ 1 }` | Nonnegative distance coefficient. |
| `float innerAngle{ 2 * std::numbers::pi_v<float> }` | Full cone angle in [0,2π] radians. |
| `float outerAngle{ 2 * std::numbers::pi_v<float> }` | Full angle at outerGain, at least innerAngle. |
| `float outerGain{ 0 }` | Gain outside cone in [0,1]. |

## SpatialMix

```cpp
struct SpatialMix
```

Apply via Sound::SetSpatialization(). Defaults disable spatial adjustments.

| Member | Contract |
| --- | --- |
| `float gain{ 1 }` | Linear attenuation. |
| `float pan{}` | Stereo balance in [-1,1]. |
| `float doppler{ 1 }` | Playback rate multiplier. |

## Spatialize

```cpp
SpatialMix Spatialize(const AudioListener &listener, const AudioSource &source)
```

Evaluate distance, direction, stereo pan and Doppler at 343 m/s, limiting radial velocities to ±90% of sound speed. Throws std::invalid_argument for invalid geometry.

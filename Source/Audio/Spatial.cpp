#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <Dune/Audio/Spatial.hpp>

namespace dune {
SpatialMix Spatialize(const AudioListener &listener, const AudioSource &source) {
  const auto right = Normalize(Cross(listener.forward, listener.up));
  const auto forward = Normalize(source.forward);
  const auto offset = source.position - listener.position;
  const auto distance = Length(offset);

  if (!right || !forward || !std::isfinite(distance) || !std::isfinite(Length(source.velocity)) ||
      !std::isfinite(Length(listener.velocity)) ||
      !(source.referenceDistance > 0 && source.maxDistance > source.referenceDistance &&
        std::isfinite(source.maxDistance) && std::isfinite(source.rolloff) && source.rolloff >= 0 &&
        source.innerAngle >= 0 && source.outerAngle >= source.innerAngle &&
        source.outerAngle <= 2 * std::numbers::pi_v<float> && source.outerGain >= 0 &&
        source.outerGain <= 1)) {
    throw std::invalid_argument("Invalid audio listener or source");
  }
  const auto radius = source.referenceDistance;
  const auto clamped = std::clamp(distance, radius, source.maxDistance);
  float gain = 1;
  switch (source.model) {
  case Attenuation::Inverse:
    gain = radius / (radius + source.rolloff * (clamped - radius));
    break;
  case Attenuation::Linear:
    gain = std::max(0.0f, 1 - source.rolloff * ((clamped - radius) / (source.maxDistance - radius)));
    break;
  case Attenuation::Exponential:
    gain = std::pow(clamped / radius, -source.rolloff);
    break;
  default:
    throw std::invalid_argument("Invalid attenuation model");
  }
  if (distance == 0) {
    return {};
  }

  const auto direction = *Normalize(offset);
  const auto angle = 2 * std::acos(std::clamp(Dot(*forward, -direction), -1.0f, 1.0f));
  if (angle > source.innerAngle) {
    gain *= angle >= source.outerAngle
                ? source.outerGain
                : std::lerp(1.0f, source.outerGain,
                            (angle - source.innerAngle) / (source.outerAngle - source.innerAngle));
  }

  const auto radial = [&](Vector3f velocity) {
    return 343.0f + std::clamp(Dot(velocity, direction), -308.7f, 308.7f);
  };
  return { gain, std::clamp(Dot(direction, *right), -1.0f, 1.0f),
           radial(listener.velocity) / radial(source.velocity) };
}
} // namespace dune

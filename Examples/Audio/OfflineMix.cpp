#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <iostream>

#include <Dune/Audio.hpp>

// Compare the reverb tail of a single impulse across editable presets.
// Works without file codecs, speakers or an audio service.
int main() try {
  for (const auto environment : { dune::AudioEnvironment::SmallRoom, dune::AudioEnvironment::Cathedral }) {
    dune::AudioMixer mixer;
    auto &effects = mixer.CreateBus();
    auto &impulse = effects.AddSound(dune::AudioBuffer{ mixer.SampleRate(), { { 1, 1 } } });

    auto preset = dune::EnvironmentEffects(environment);
    for (auto &effect : preset) {
      effect.wet = 0.6f;
      effects.Effects().Append(effect);
    }

    impulse.Play();
    std::cout << (environment == dune::AudioEnvironment::SmallRoom ? "Small room" : "Cathedral") << '\n';
    std::array<dune::StereoFrame, 4800> block;
    for (unsigned interval = 0; interval < 10; ++interval) {
      mixer.Render(block);
      float peak = 0;
      for (const auto &frame : block) {
        peak = std::max({ peak, std::abs(frame.left), std::abs(frame.right) });
      }
      std::cout << interval * 100 << " ms  peak " << peak << '\n';
    }
  }
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

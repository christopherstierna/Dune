#include "DefaultInput.hpp"
#include "Take.hpp"

#include <iostream>
#include <stdexcept>

#include <Dune/GUI.hpp>
#include <Dune/Renderer.hpp>

namespace {
using namespace dune;
using namespace std::chrono_literals;

class Recorder {
public:
  void Run(bool once) {
    if (window.Capabilities().sizeLimits) {
      (void)window.SetSizeLimits({ 460, 260 });
    }
    std::vector<Event> events;
    for (;;) {
      if (input) {
        Drain();
      }
      auto pixels = window.FramebufferSize();
      if (pixels.x && pixels.y) {
        Draw(events);
        if (once) {
          return;
        }
      }
      events.clear();
      auto wait = input ? WaitEventFor(16ms) : WaitEventUntil(Clock::time_point::max());
      if (wait.status == WaitStatus::Closed) {
        return;
      }
      for (auto event = std::move(wait.event); event; event = PollEvent()) {
        if (event.IsType<EventQuit>() || event.IsType<EventWindowCloseRequest>()) {
          return;
        }
        events.push_back(std::move(event));
      }
    }
  }

private:
  void Start() {
    auto opened = example::OpenInput();
    if (!opened) {
      status = opened.error().Message();
      return;
    }
    input = std::move(*opened);
    take = { .rate = input->SampleRate(), .samples = {} };
    take.samples.reserve(take.Limit());
    deadline = Clock::now() + 10s;
    status = "Recording from " + input->Info().name;
  }

  void Stop() {
    const auto dropped = input->OverrunFrames();
    input.reset();
    status = take.samples.empty() ? "No samples received" : "Take ready";
    if (take.gap || dropped) {
      status += "   ·   Capture gap, " + std::to_string(dropped) + " frames dropped from queue";
    }
  }

  void Drain() {
    std::array<float, 2048> samples;
    while (take.samples.size() < take.Limit()) {
      auto block = input->ReadInterleaved(samples);
      if (!block) {
        input.reset();
        status = block.error().Message();
        return;
      }
      if (!block->frames) {
        if (auto check = input->Check(); !check) {
          input.reset();
          status = check.error().Message();
        } else if (Clock::now() >= deadline) {
          Stop();
          status += "   ·   Timed out";
        }
        return;
      }
      take.Append(std::span{ samples }.first(block->frames), block->stamp.discontinuity);
    }
    Stop();
  }

  void Save() {
    FileDialogOptions options;
    options.title = "Save recording as WAVE";
    options.suggestedName = "Take.wav";
    const auto path = SaveFileDialog(window, options);
    if (!path) {
      status = path.error().Message();
    } else if (*path) {
      auto saved = take.Save(**path);
      status = saved ? "Saved 24-bit WAVE" : saved.error().Message();
    }
  }

  void Draw(std::span<const Event> events) {
    ui.BeginFrame(window, events);
    const auto palette = ui.Style();
    const float width = std::max(1.f, window.Size().x - 48.f);
    const float bottom = std::max(150.f, window.Size().y - 66.f);
    ui.Label("Voice recorder", { .bounds = Rectf{ 24, 14, width, 34 }, .style = { .fontSize = 22 } });
    ui.Label(status, { .key = "status", .bounds = Rectf{ 24, 50, width, 26 } });
    const auto record =
        ui.Button(input                  ? "Stop"
                  : take.samples.empty() ? "Record 5 seconds"
                                         : "New take",
                  { .key = "record", .bounds = Rectf{ 24, bottom, width * .5f - 6, 40 }, .primary = true });
    const auto save =
        ui.Button("Save WAVE…", { .bounds = Rectf{ 30 + width * .5f, bottom, width * .5f - 6, 40 },
                                  .disabled = input || take.samples.empty() });
    auto frame = ui.EndFrame();
    if (frame.error) {
      throw std::runtime_error(frame.error->Message());
    }

    canvas.BeginFrame();
    canvas.Clear(palette.background);
    // Convert logical controls to framebuffer pixels for the five-second timeline.
    const float scale = window.ContentScale();
    const float height = (bottom - 104) * scale;
    const float top = 84 * scale;
    const float left = 24 * scale;
    const float step = width * scale / take.peaks.size();
    canvas.FillRect({ left, top, width * scale, height }, Color{ 18, 30, 48 });
    for (int i = 1; i < 5; ++i) {
      canvas.FillRect({ left + i * width * scale / 5, top, scale, height }, Color{ 50, 66, 87 });
    }
    for (std::size_t i = 0; i < take.peaks.size(); ++i) {
      const auto peak = take.peaks[i];
      const float bar = std::max(2 * scale, std::min(1.f, peak) * height);
      canvas.FillRect({ left + i * step, top + (height - bar) / 2, step * .72f, bar },
                      peak >= 1 ? Color{ 255, 121, 97 } : Color{ 88, 224, 192 });
    }
    if (take.rate) {
      const float progress = static_cast<float>(take.samples.size()) / take.Limit();
      canvas.FillRect({ left, top + height, width * scale * progress, 3 * scale }, palette.accent);
    }
    if (auto drawn = canvas.DrawGUI(frame); !drawn) {
      throw std::runtime_error(drawn.error().Message());
    }
    if (auto end = canvas.EndFrame(); !end) {
      throw std::runtime_error(end.error().Message());
    }

    // Open devices and modal dialogs only after completing the frame.
    if (record) {
      if (input) {
        Stop();
      } else {
        Start();
      }
    } else if (save) {
      Save();
    }
    if (record || save) {
      window.RequestRedraw();
    }
  }

  Window window{ "Dune Recorder", 660, 340 };
  Renderer canvas{ window };
  GUIContext ui;
  std::optional<AudioInput> input;
  Clock::time_point deadline;
  recorder::Take take;
  std::string status = "Ready   ·   Record up to five seconds from the default microphone";
};
} // namespace

int main(int argc, char **argv) try {
  if (argc > 2 || (argc == 2 && std::string_view{ argv[1] } != "--once")) {
    std::cerr << "Usage: DuneAudioRecorder [--once]\n";
    return 2;
  }
  Recorder recorder;
  recorder.Run(argc == 2);
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}

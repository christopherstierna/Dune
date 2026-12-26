#include <array>
#include <string_view>

#include <Dune/Dune.hpp>

static_assert(dune::VersionMajor == 1);

#if !defined(EXPECT_ALL) && (defined(DUNE_GUI) || defined(DUNE_RENDERER_GUI) || defined(DUNE_MATH) ||        \
                             defined(DUNE_AUDIO) || defined(DUNE_RENDERER) || defined(DUNE_DATA_FORMATS))
#error Unexpected optional usage requirement
#endif
int main() {
  // Resolve the installed Window symbols without opening a native window.
  volatile auto decide = &dune::SaveDiscardCancelDialog;
  volatile auto progress = &dune::ProgressDialog;
  volatile auto print = &dune::PrintDialog;
  volatile auto menus = &dune::Window::SetMenuBar;
  volatile auto popup = &dune::Window::ShowContextMenu;
  volatile auto commands = &dune::SetApplicationCommands;
  volatile auto tray = &dune::TrayIcon::Create;
  volatile auto notify = &dune::SendNotification;
  volatile auto appearance = &dune::GetSystemAppearance;
  volatile auto formats = &dune::ClipboardFormats;
  if (!decide || !progress || !print || !menus || !popup || !commands || !tray || !notify || !appearance ||
      !formats || dune::OpenInBrowser("invalid")) {
    return 1;
  }
  dune::FrameTimer timer;
  timer.Tick();
  dune::TextBuffer buffer;
  dune::TextInput input;
  dune::FixedStepAccumulator stepper{ dune::Seconds{ .01 } };
  if (!input.Handle(buffer, { 1, dune::EventText{ "x" } }).value_or(false) || buffer.Text() != "x" ||
      stepper.Advance(dune::Seconds{ .02 }).steps != 2) {
    return 1;
  }
#ifdef EXPECT_ALL
  // Exercise shared-library exports without opening a device or a dialog.
  const auto camera = dune::Camera::Open(std::string_view{ "\0", 1 });
  const std::array faces{ dune::SystemFont{ "Example", "Regular" } };
  if (camera || camera.error().Code() != dune::ErrorCode::InvalidArgument ||
      dune::FindSystemFont(faces, "example") != faces.front()) {
    return 1;
  }
  dune::Renderer canvas{ dune::Size2u{ 16, 16 } };
  if (!dune::Renderer::IsBackendSupported(dune::RendererBackend::Auto) ||
      canvas.GetCapabilities().backend != dune::RendererBackend::Software) {
    return 1;
  }
  dune::GUIContext form;
  form.BeginFrame({ .size = { 16, 16 } });
  form.Separator();
  auto frame = form.EndFrame();
  canvas.BeginFrame();
  if (frame.error || !canvas.DrawGUI(form) || !canvas.EndFrame()) {
    return 1;
  }
  dune::AudioMixer mixer;
  const dune::AudioBuffer pulse{ 24000, { { 1, -1 }, { 0, 0 } } };
  const auto invalidInput = dune::AudioInput::Open({ .sampleRate = 0 });
  const auto invalidWriter = dune::AudioWriter::Open({});
  dune::CameraDeviceMonitor monitor;
  const auto image = dune::Image{ { 2, 1 }, dune::Color::White }.Grayscale();
  if (invalidInput || invalidInput.error().Code() != dune::ErrorCode::InvalidArgument || invalidWriter ||
      !dune::SupportsAudioEncoding(dune::AudioFormat::Wave) || !monitor.Devices().empty() || !image ||
      image->Histogram().alpha[255] != 2) {
    return 1;
  }
  auto &voice = mixer.CreateBus().AddSound(pulse.Resampled(mixer.SampleRate()));
  voice.SetResampling(dune::ResamplingMode::WindowedSinc);
  voice.Play();
  const auto decode = voice.StartBackgroundDecoding();
  if (voice.ReadyFrames() != 4 || dune::StandardChannelLayout(6).size() != 6 || decode ||
      decode.error().Code() != dune::ErrorCode::InvalidState) {
    return 1;
  }
  auto label = dune::LayoutText("ABBA");
  if (label) {
    if (!label->CaretBounds({ 1 }) || label->Lines().empty() || label->ToUtf16(2) != 2) {
      return 1;
    }
    dune::GlyphAtlas page{ { 128, 64 } };
    auto run = page.Add(*label);
    if (!run || run->empty() || !label->Rasterize({ .outlineWidth = 1 })) {
      return 1;
    }
  } else if (label.error().Code() != dune::ErrorCode::Unsupported) {
    return 1;
  }
  const auto tile = canvas.CreateTexture(dune::Image{ { 4, 4 }, dune::Color::Red });
  if (!tile || !canvas.GenerateMipmaps(*tile) || tile->MipLevelCount() != 3) {
    return 1;
  }
  if (!canvas.GetCapabilities().SupportsBlendMode(dune::BlendMode::Multiply)) {
    return 1;
  }
  canvas.BeginFrame();
  canvas.Clear(dune::Color::White);
  canvas.SetBlendMode(dune::BlendMode::Multiply);
  canvas.Draw(dune::Sprite{ .texture = *tile,
                            .filter = dune::TextureFilter::Trilinear,
                            .addressX = dune::TextureAddress::Repeat,
                            .sampleRect = dune::Rectf{ -4, 0, 8, 4 } });
  canvas.FlushBatch();
  if (!canvas.EndFrame() || canvas.Statistics().batches != 2 || mixer.SampleRate() == 0) {
    return 1;
  }
  const auto pixels = canvas.ReadPixels();
  if (!pixels || pixels->At({ 0, 0 }) != dune::Color::Red) {
    return 1;
  }
#endif
  return dune::PollEvent() ? 1 : 0;
}

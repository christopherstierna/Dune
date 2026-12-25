#include "CameraCapture.hpp"

#include <mutex>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
// clang-format on
#include <dshow.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <wrl/implements.h>

namespace dune {
namespace {
using Microsoft::WRL::ComPtr;
constexpr DWORD videoStream = MF_SOURCE_READER_FIRST_VIDEO_STREAM;

// These calls must balance on the control thread, after the last source,
// sample and callback are released. Preserve any pre-existing COM apartment.
struct MediaRuntime {
  const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const HRESULT status =
      SUCCEEDED(apartment) || apartment == RPC_E_CHANGED_MODE ? MFStartup(MF_VERSION) : apartment;

  MediaRuntime() = default;
  MediaRuntime(const MediaRuntime &) = delete;
  MediaRuntime &operator=(const MediaRuntime &) = delete;
  ~MediaRuntime() {
    if (SUCCEEDED(status)) {
      MFShutdown();
    }
    if (SUCCEEDED(apartment)) {
      CoUninitialize();
    }
  }
};

struct Sources {
  IMFActivate **items{};
  UINT32 count{};

  Sources() = default;
  Sources(const Sources &) = delete;
  Sources &operator=(const Sources &) = delete;
  ~Sources() {
    for (UINT32 i = 0; items && i < count; ++i) {
      items[i]->Release();
    }
    CoTaskMemFree(items);
  }

  bool Load() {
    ComPtr<IMFAttributes> attributes;
    return SUCCEEDED(MFCreateAttributes(&attributes, 1)) &&
           SUCCEEDED(attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                                         MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID)) &&
           SUCCEEDED(MFEnumDeviceSources(attributes.Get(), &items, &count));
  }
};

std::string Attribute(IMFActivate *source, REFGUID key) {
  UINT32 size{};
  if (FAILED(source->GetStringLength(key, &size)) || !size || size > 4096) {
    return {};
  }
  std::wstring wide(size + 1, L'\0');
  if (FAILED(source->GetString(key, wide.data(), size + 1, nullptr))) {
    return {};
  }
  const int length = static_cast<int>(size);
  const int count =
      WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length, nullptr, 0, nullptr, nullptr);
  if (!count || count > 4096) {
    return {};
  }
  std::string text(static_cast<std::size_t>(count), '\0');
  if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), length, text.data(), count, nullptr,
                           nullptr)) {
    return {};
  }
  return text;
}

CameraDeviceInfo Describe(IMFActivate *source) {
  return { Attribute(source, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK),
           Attribute(source, MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME) };
}

CameraPixelFormat Encoding(REFGUID format) {
  if (format == MFVideoFormat_RGB32 || format == MFVideoFormat_ARGB32) {
    return CameraPixelFormat::Bgra;
  }
  if (format == MFVideoFormat_NV12) {
    return CameraPixelFormat::Nv12;
  }
  if (format == MFVideoFormat_YUY2) {
    return CameraPixelFormat::Yuyv;
  }
  if (format == MFVideoFormat_UYVY) {
    return CameraPixelFormat::Uyvy;
  }
  if (format == MFVideoFormat_MJPG) {
    return CameraPixelFormat::Mjpeg;
  }
  return CameraPixelFormat::Other;
}

CameraMode DescribeFormat(IMFMediaType *type) {
  GUID format{};
  Size2u size{};
  if (FAILED(type->GetGUID(MF_MT_SUBTYPE, &format)) ||
      FAILED(MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &size.x, &size.y))) {
    return {};
  }
  UINT32 numerator{}, denominator{};
  double rate{};
  if (SUCCEEDED(MFGetAttributeRatio(type, MF_MT_FRAME_RATE, &numerator, &denominator)) && denominator) {
    rate = static_cast<double>(numerator) / denominator;
  }
  return { size, rate, Encoding(format) };
}

std::expected<std::vector<CameraMode>, Error> Modes(IMFSourceReader *reader,
                                                    std::vector<DWORD> *indices = nullptr) {
  std::vector<CameraMode> modes;
  for (DWORD i = 0; i < 4096; ++i) {
    ComPtr<IMFMediaType> type;
    const auto status = reader->GetNativeMediaType(videoStream, i, &type);
    if (status == MF_E_NO_MORE_TYPES) {
      return modes;
    }
    if (FAILED(status)) {
      return std::unexpected(Error{ ErrorCode::Platform, "Cannot enumerate native camera modes" });
    }
    auto mode = DescribeFormat(type.Get());
    if (detail::CameraSizeFits(mode.size.x, mode.size.y)) {
      modes.push_back(mode);
      if (indices) {
        indices->push_back(i);
      }
    }
  }
  return std::unexpected(Error{ ErrorCode::LimitExceeded, "Too many camera modes" });
}

struct WindowsControl {
  LONG property;
  bool processing;
  bool toggle;
  const char *unit{ "device" };
};

WindowsControl Property(CameraControl control) {
  switch (control) {
  case CameraControl::AutoFocus:
    return { CameraControl_Focus, false, true };
  case CameraControl::Focus:
    return { CameraControl_Focus, false, false, "mm" };
  case CameraControl::AutoExposure:
    return { CameraControl_Exposure, false, true };
  case CameraControl::Exposure:
    return { CameraControl_Exposure, false, false, "log2(s)" };
  case CameraControl::AutoWhiteBalance:
    return { VideoProcAmp_WhiteBalance, true, true };
  case CameraControl::WhiteBalance:
    return { VideoProcAmp_WhiteBalance, true, false, "K" };
  case CameraControl::Brightness:
    return { VideoProcAmp_Brightness, true, false };
  case CameraControl::Contrast:
    return { VideoProcAmp_Contrast, true, false };
  case CameraControl::Saturation:
    return { VideoProcAmp_Saturation, true, false };
  case CameraControl::Zoom:
    return { CameraControl_Zoom, false, false, "mm" };
  }
  return { -1, false, false };
}

template <class Interface>
std::expected<CameraControlInfo, Error> QueryNative(Interface *device, WindowsControl spec) {
  LONG minimum{}, maximum{}, step{}, original{}, caps{}, value{}, flags{};
  if (!device || FAILED(device->GetRange(spec.property, &minimum, &maximum, &step, &original, &caps))) {
    return detail::UnsupportedControl();
  }
  if (FAILED(device->Get(spec.property, &value, &flags))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot read camera control" });
  }
  const bool automatic = (flags & CameraControl_Flags_Auto) != 0;
  const bool manual = (caps & CameraControl_Flags_Manual) != 0;
  if (spec.toggle) {
    if (!(caps & CameraControl_Flags_Auto)) {
      return detail::UnsupportedControl();
    }
    return CameraControlInfo{ 0, 1, 1, automatic ? 1. : 0., "switch", manual };
  }
  return CameraControlInfo{ static_cast<double>(minimum),
                            static_cast<double>(maximum),
                            static_cast<double>(std::max<LONG>(1, step)),
                            static_cast<double>(value),
                            spec.unit,
                            manual && !automatic,
                            automatic };
}

template <class Interface>
std::expected<void, Error> WriteNative(Interface *device, WindowsControl spec, double value) {
  LONG flags{}, current{};
  if (!device || FAILED(device->Get(spec.property, &current, &flags))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Cannot read camera control" });
  }
  if (!spec.toggle && (flags & CameraControl_Flags_Auto)) {
    return std::unexpected(Error{ ErrorCode::InvalidState, "Disable the automatic mode first" });
  }
  if (FAILED(device->Set(spec.property, spec.toggle ? current : static_cast<LONG>(value),
                         spec.toggle && value ? CameraControl_Flags_Auto : CameraControl_Flags_Manual))) {
    return std::unexpected(Error{ ErrorCode::Platform, "Camera rejected control" });
  }
  return {};
}

// Each completed request occupies one bounded slot until Poll replaces it.
// The callback never refers back to the source reader or Camera.
struct Receiver final
    : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                   IMFSourceReaderCallback> {
  std::mutex mutex;
  detail::CameraQueue<ComPtr<IMFSample>> frames;
  bool stopped{};
  bool gap{};

  HRESULT STDMETHODCALLTYPE OnReadSample(HRESULT result, DWORD, DWORD streamFlags, LONGLONG,
                                         IMFSample *frame) override {
    std::lock_guard lock{ mutex };
    constexpr DWORD end =
        MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED;
    if (FAILED(result) || (streamFlags & end)) {
      stopped = true;
      return S_OK;
    }
    UINT32 discontinuity{};
    if (frame) {
      frame->GetUINT32(MFSampleExtension_Discontinuity, &discontinuity);
    }
    const bool reset = gap || discontinuity || (streamFlags & MF_SOURCE_READERF_STREAMTICK);
    gap = !frame;
    ComPtr<IMFSample> sample;
    sample = frame;
    frames.Push(std::move(sample), { Clock::now(), 0, true, reset });
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnEvent(DWORD, IMFMediaEvent *) override {
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE OnFlush(DWORD) override {
    return S_OK;
  }
};

struct BufferLock {
  IMFMediaBuffer *buffer;
  ~BufferLock() {
    buffer->Unlock();
  }
};

struct WindowsCamera final : detail::CameraStream {
  MediaRuntime runtime;
  ComPtr<Receiver> receiver = Microsoft::WRL::Make<Receiver>();
  ComPtr<IAMCameraControl> controls;
  ComPtr<IAMVideoProcAmp> processing;
  ComPtr<IMFSourceReader> reader;
  Size2u size;
  LONG stride{};
  bool failed = false;

  std::uint64_t Dropped() const noexcept override {
    std::lock_guard lock{ receiver->mutex };
    return receiver->frames.dropped;
  }

  bool Stopped() const {
    std::lock_guard lock{ receiver->mutex };
    return failed || receiver->stopped;
  }

  std::expected<CameraControlInfo, Error> Query(CameraControl control) const override {
    if (Stopped()) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Camera disconnected or stopped" });
    }
    const auto spec = Property(control);
    if (spec.property < 0) {
      return detail::UnsupportedControl();
    }
    return spec.processing ? QueryNative(processing.Get(), spec) : QueryNative(controls.Get(), spec);
  }
  std::expected<void, Error> Write(CameraControl control, double value) override {
    const auto spec = Property(control);
    return spec.processing ? WriteNative(processing.Get(), spec, value)
                           : WriteNative(controls.Get(), spec, value);
  }

  bool Request() {
    return SUCCEEDED(reader->ReadSample(videoStream, 0, nullptr, nullptr, nullptr, nullptr));
  }

  std::expected<void, Error> Attach(IMFActivate *activation) {
    ComPtr<IMFAttributes> attributes;
    if (!receiver || FAILED(MFCreateAttributes(&attributes, 2)) ||
        FAILED(attributes->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, receiver.Get())) ||
        FAILED(attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE))) {
      return std::unexpected(Error{ ErrorCode::Platform, "Could not configure camera reader" });
    }

    ComPtr<IMFMediaSource> source;
    if (FAILED(activation->ActivateObject(IID_PPV_ARGS(&source)))) {
      return std::unexpected(
          Error{ ErrorCode::Platform, "Cannot open camera. Check Windows privacy settings" });
    }
    // A successful reader owns shutdown of the source.
    if (FAILED(MFCreateSourceReaderFromMediaSource(source.Get(), attributes.Get(), &reader))) {
      source->Shutdown();
      return std::unexpected(Error{ ErrorCode::Platform, "Could not create camera reader" });
    }

    (void)source.As(&controls);
    (void)source.As(&processing);
    return {};
  }

  std::expected<void, Error> Configure(const CameraConfig &config) {
    if (detail::HasCameraPreference(config)) {
      std::vector<DWORD> indices;
      auto modes = Modes(reader.Get(), &indices);
      if (!modes) {
        return std::unexpected(modes.error());
      }
      auto choice = detail::ChooseCameraMode(config, *modes);
      if (!choice) {
        return std::unexpected(choice.error());
      }
      ComPtr<IMFMediaType> native;
      if (FAILED(reader->GetNativeMediaType(videoStream, indices[choice->index], &native)) ||
          FAILED(reader->SetCurrentMediaType(videoStream, nullptr, native.Get()))) {
        return std::unexpected(Error{ ErrorCode::Unsupported, "Camera rejected the requested native mode" });
      }
    }
    ComPtr<IMFMediaType> request;
    ComPtr<IMFMediaType> actual;
    GUID format{};
    if (FAILED(MFCreateMediaType(&request)) ||
        FAILED(request->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) ||
        FAILED(request->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32)) ||
        FAILED(reader->SetCurrentMediaType(videoStream, nullptr, request.Get())) ||
        FAILED(reader->GetCurrentMediaType(videoStream, &actual)) ||
        FAILED(actual->GetGUID(MF_MT_SUBTYPE, &format)) || format != MFVideoFormat_RGB32 ||
        FAILED(MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &size.x, &size.y))) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Camera does not offer RGB32 conversion" });
    }
    if (!detail::CameraSizeFits(size.x, size.y)) {
      return std::unexpected(Error{ ErrorCode::LimitExceeded, "Camera frame exceeds size limits" });
    }

    ComPtr<IMFMediaType> native;
    if (SUCCEEDED(reader->GetNativeMediaType(videoStream, MF_SOURCE_READER_CURRENT_TYPE_INDEX, &native))) {
      mode = DescribeFormat(native.Get());
    }
    if (!mode.size.x) {
      mode = DescribeFormat(actual.Get());
      mode.format = CameraPixelFormat::Other;
    }
    if (config.exact && config.size.x && config.size != size) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Camera substituted a different output size" });
    }
    UINT32 encodedStride{};
    if (SUCCEEDED(actual->GetUINT32(MF_MT_DEFAULT_STRIDE, &encodedStride))) {
      stride = static_cast<LONG>(encodedStride);
    } else if (FAILED(MFGetStrideForBitmapInfoHeader(format.Data1, size.x, &stride))) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Unknown camera row stride" });
    }
    receiver->frames.capacity = std::max(1u, config.queueFrames);
    if (!Request()) {
      return std::unexpected(Error{ ErrorCode::Platform, "Could not start camera capture" });
    }
    while (queueFrames < config.queueFrames && Request()) {
      ++queueFrames;
    }
    return {};
  }

  detail::CameraResult Poll() override {
    ComPtr<IMFSample> sample;
    {
      std::lock_guard lock{ receiver->mutex };
      if (failed || receiver->stopped) {
        return std::unexpected(Error{ ErrorCode::DeviceLost, "Camera stopped or changed video format" });
      }
      if (!receiver->frames.count) {
        return std::nullopt;
      }
      auto pending = receiver->frames.Pop();
      stamp = pending.stamp;
      sample = std::move(pending.frame);
      if (!sample) {
        ++receiver->frames.dropped;
      }
    }
    failed = !Request();
    if (failed) {
      return std::unexpected(Error{ ErrorCode::DeviceLost, "Could not request the next camera frame" });
    }
    if (!sample) {
      return std::nullopt;
    }

    // Lock exposes the contiguous representation with the media type's
    // signed default stride, even for an underlying padded 2D buffer.
    ComPtr<IMFMediaBuffer> buffer;
    BYTE *data{};
    DWORD length{};
    if (FAILED(sample->ConvertToContiguousBuffer(&buffer)) || FAILED(buffer->Lock(&data, nullptr, &length))) {
      return std::unexpected(Error{ ErrorCode::Platform, "Could not read the camera frame" });
    }
    const BufferLock lock{ buffer.Get() };
    if (!data) {
      return std::unexpected(Error{ ErrorCode::InvalidData, "Empty camera frame" });
    }
    const auto pitch = static_cast<std::size_t>(stride < 0 ? -static_cast<std::int64_t>(stride) : stride);
    return detail::CameraPixels(size, { data, length }, pitch, detail::CameraFormat::Bgrx, stride < 0);
  }
};
} // namespace

std::expected<std::vector<CameraDeviceInfo>, Error> CameraDevices() {
  MediaRuntime runtime;
  Sources sources;
  if (FAILED(runtime.status) || !sources.Load()) {
    return std::unexpected(Error{ ErrorCode::Platform, "Media Foundation could not enumerate cameras" });
  }
  std::vector<CameraDeviceInfo> result;
  for (UINT32 i = 0; i < sources.count; ++i) {
    auto info = Describe(sources.items[i]);
    if (!info.id.empty()) {
      result.push_back(std::move(info));
    }
  }
  return result;
}

namespace {
std::expected<std::unique_ptr<WindowsCamera>, Error> AttachCamera(std::string_view id) {
  auto camera = std::make_unique<WindowsCamera>();
  Sources sources;
  if (FAILED(camera->runtime.status) || !sources.Load()) {
    return std::unexpected(Error{ ErrorCode::Platform, "Media Foundation could not enumerate cameras" });
  }
  for (UINT32 i = 0; i < sources.count; ++i) {
    auto info = Describe(sources.items[i]);
    if (info.id.empty() || (!id.empty() && id != info.id)) {
      continue;
    }

    camera->info = std::move(info);
    if (auto result = camera->Attach(sources.items[i]); !result) {
      return std::unexpected(std::move(result.error()));
    }
    return camera;
  }
  return std::unexpected(Error{ ErrorCode::DeviceLost, "Requested camera was not found" });
}
} // namespace
std::expected<std::vector<CameraMode>, Error> detail::ProbeCamera(std::string_view id) {
  auto camera = AttachCamera(id);
  if (!camera) {
    return std::unexpected(camera.error());
  }
  return Modes((*camera)->reader.Get());
}

std::expected<std::unique_ptr<detail::CameraStream>, Error> detail::OpenCamera(std::string_view id,
                                                                               const CameraConfig &config) {
  auto camera = AttachCamera(id);
  if (!camera) {
    return std::unexpected(camera.error());
  }
  if (auto result = (*camera)->Configure(config); !result) {
    return std::unexpected(result.error());
  }
  return std::move(*camera);
}
} // namespace dune

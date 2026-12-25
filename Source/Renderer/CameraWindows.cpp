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
#include <mfapi.h>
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

// One asynchronous read is outstanding at a time. The callback owns its
// sample until Poll takes it. It never refers back to the reader or Camera.
struct Receiver final
    : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
                                   IMFSourceReaderCallback> {
  std::mutex mutex;
  bool ready = false;
  HRESULT status = S_OK;
  DWORD flags{};
  ComPtr<IMFSample> sample;

  HRESULT STDMETHODCALLTYPE OnReadSample(HRESULT result, DWORD, DWORD streamFlags, LONGLONG,
                                         IMFSample *frame) override {
    std::lock_guard lock{ mutex };
    status = result;
    flags = streamFlags;
    sample = frame;
    ready = true;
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
  ComPtr<IMFSourceReader> reader;
  Size2u size;
  LONG stride{};
  bool failed = false;

  bool Request() {
    return SUCCEEDED(reader->ReadSample(videoStream, 0, nullptr, nullptr, nullptr, nullptr));
  }

  std::expected<void, Error> Configure(IMFActivate *activation) {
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

    UINT32 encodedStride{};
    if (SUCCEEDED(actual->GetUINT32(MF_MT_DEFAULT_STRIDE, &encodedStride))) {
      stride = static_cast<LONG>(encodedStride);
    } else if (FAILED(MFGetStrideForBitmapInfoHeader(format.Data1, size.x, &stride))) {
      return std::unexpected(Error{ ErrorCode::Unsupported, "Unknown camera row stride" });
    }
    if (!Request()) {
      return std::unexpected(Error{ ErrorCode::Platform, "Could not start camera capture" });
    }
    return {};
  }

  detail::CameraResult Poll() override {
    ComPtr<IMFSample> sample;
    {
      std::lock_guard lock{ receiver->mutex };
      constexpr DWORD stopped =
          MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED;
      if (failed || FAILED(receiver->status) || (receiver->flags & stopped)) {
        return std::unexpected(Error{ ErrorCode::DeviceLost, "Camera stopped or changed video format" });
      }
      if (!receiver->ready) {
        return std::nullopt;
      }
      receiver->ready = false;
      sample = std::move(receiver->sample);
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

std::expected<std::unique_ptr<detail::CameraStream>, Error> detail::OpenCamera(std::string_view id) {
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
    if (auto result = camera->Configure(sources.items[i]); !result) {
      return std::unexpected(std::move(result.error()));
    }
    return camera;
  }
  return std::unexpected(Error{ ErrorCode::DeviceLost, "Requested camera was not found" });
}
} // namespace dune

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ClipboardBitmap.hpp"
#include "ClipboardHtml.hpp"

#include <array>
#include <cstring>
#include <windows.h>

// DROPFILES relies on the Win32 declarations.
#include <shlobj.h>

namespace dune::detail::clipboard {
namespace {
constexpr std::wstring_view Prefix = L"org.dune.clipboard.";
struct Access {
  ~Access() {
    CloseClipboard();
  }
};

UINT Type(const ClipboardFormat &format) {
  switch (format.kind) {
  case Kind::Image:
    return CF_DIBV5;
  case Kind::Text:
    return CF_UNICODETEXT;
  case Kind::Files:
    return CF_HDROP;
  case Kind::Html:
    return RegisterClipboardFormatW(L"HTML Format");
  case Kind::Rtf:
    return RegisterClipboardFormatW(L"Rich Text Format");
  case Kind::Custom: {
    std::wstring name(Prefix);
    name.append(format.name.begin(), format.name.end());
    return RegisterClipboardFormatW(name.c_str());
  }
  }
  return 0;
}

Result PasteFiles(std::string_view bytes) {
  static_assert(sizeof(wchar_t) == 2);
  if (bytes.size() < sizeof(DROPFILES)) {
    return InvalidData();
  }
  DROPFILES header{};
  std::memcpy(&header, bytes.data(), sizeof(header));
  if (!header.fWide) {
    return Unsupported("Legacy ANSI clipboard file list");
  }
  if (header.pFiles < sizeof(header) || header.pFiles > bytes.size() || header.pFiles % 2) {
    return InvalidData();
  }
  auto start = static_cast<std::size_t>(header.pFiles);
  Files files;
  for (auto i = start; i + 2 <= bytes.size(); i += 2) {
    if (Word(bytes, i, 2)) {
      continue;
    }
    if (i == start) {
      if (files.empty()) {
        return InvalidData();
      }
      return files;
    }
    if (i - start > 4096 * 2 || files.size() == MaxDroppedFiles) {
      return Limit();
    }
    std::wstring name((i - start) / 2, L'\0');
    std::memcpy(name.data(), bytes.data() + start, i - start);
    files.emplace_back(std::move(name));
    if (!ValidPath(files.back())) {
      return InvalidData();
    }
    start = i + 2;
  }
  return InvalidData();
}

std::expected<std::string, Error> Encode(const ClipboardFormat &format, const ClipboardData &data) {
  if (format.kind == Kind::Image) {
    return Bitmap(std::get<ClipboardImage>(data), false);
  }
  if (format.kind == Kind::Files) {
    DROPFILES header{};
    header.pFiles = sizeof(header);
    header.fWide = TRUE;
    std::string bytes(reinterpret_cast<const char *>(&header), sizeof(header));
    for (const auto &path : std::get<Files>(data)) {
      const auto length = (path.native().size() + 1) * sizeof(wchar_t);
      if (length + sizeof(wchar_t) > MaxTransferBytes - bytes.size()) {
        return Limit();
      }
      bytes.append(reinterpret_cast<const char *>(path.c_str()), length);
    }
    bytes.append(sizeof(wchar_t), '\0');
    return bytes;
  }
  const auto &bytes = std::get<std::string>(data);
  if (format.kind == Kind::Html) {
    return HtmlDocument(bytes);
  }
  if (format.kind == Kind::Rtf) {
    if (bytes.size() == MaxTransferBytes) {
      return Limit();
    }
    return bytes + '\0';
  }
  // GlobalSize can exceed the requested allocation. Prefix binary data with its exact byte count.
  if (bytes.size() > MaxTransferBytes - 4) {
    return Limit();
  }
  std::string framed(4, '\0');
  PutWord(framed, 0, static_cast<unsigned>(bytes.size()));
  framed += bytes;
  return framed;
}
} // namespace

std::expected<Formats, Error> Discover() {
  if (!OpenClipboard(nullptr)) {
    return PlatformError("Clipboard is busy");
  }
  Access access;
  Formats result;
  for (auto kind : { Kind::Text, Kind::Image, Kind::Files, Kind::Html, Kind::Rtf }) {
    if (IsClipboardFormatAvailable(Type({ kind })) ||
        (kind == Kind::Image && IsClipboardFormatAvailable(CF_DIB))) {
      Add(result, { kind });
    }
  }
  unsigned count{};
  for (UINT id = EnumClipboardFormats(0); id; id = EnumClipboardFormats(id)) {
    if (++count > 256) {
      return Limit();
    }
    std::array<wchar_t, 256> buffer{};
    const int size = GetClipboardFormatNameW(id, buffer.data(), static_cast<int>(buffer.size()));
    if (size <= 0) {
      continue;
    }
    std::wstring_view name{ buffer.data(), static_cast<std::size_t>(size) };
    if (name.starts_with(Prefix) && std::ranges::all_of(name, [](wchar_t c) { return c < 128; })) {
      name.remove_prefix(Prefix.size());
      std::string key(name.begin(), name.end());
      if (ValidName(key)) {
        Add(result, { Kind::Custom, std::move(key) });
      }
    }
  }
  return result;
}

Result Read(const ClipboardFormat &format) {
  if (!OpenClipboard(nullptr)) {
    return PlatformError("Clipboard is busy");
  }
  Access access;
  UINT id = Type(format);
  if (id == CF_DIBV5 && !IsClipboardFormatAvailable(id)) {
    id = CF_DIB;
  }
  if (!id || !IsClipboardFormatAvailable(id)) {
    return Unsupported("Requested clipboard type");
  }
  auto handle = static_cast<HGLOBAL>(GetClipboardData(id));
  if (!handle) {
    return PlatformError("Clipboard read failed");
  }
  const auto size = GlobalSize(handle);
  if (size > MaxTransferBytes) {
    return Limit();
  }
  auto *data = static_cast<const char *>(GlobalLock(handle));
  if (!data) {
    return PlatformError("Cannot lock clipboard data");
  }
  struct Lock {
    HGLOBAL handle;
    ~Lock() {
      GlobalUnlock(handle);
    }
  } lock{ handle };
  const std::string_view bytes(data, size);
  switch (format.kind) {
  case Kind::Text: {
    const auto *text = reinterpret_cast<const wchar_t *>(data);
    const auto capacity = size / sizeof(wchar_t);
    const auto length = wcsnlen(text, capacity);
    if (length == capacity) {
      return InvalidData();
    }
    if (!length) {
      return std::string{};
    }
    const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, static_cast<int>(length),
                                          nullptr, 0, nullptr, nullptr);
    if (count <= 0) {
      return InvalidData();
    }
    if (static_cast<std::size_t>(count) > MaxTransferBytes) {
      return Limit();
    }
    std::string utf8(count, '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, static_cast<int>(length), utf8.data(), count,
                            nullptr, nullptr) != count) {
      return InvalidData();
    }
    return utf8;
  }
  case Kind::Files:
    return PasteFiles(bytes);
  case Kind::Image:
    return ParseBitmap(bytes, false);
  case Kind::Html:
    return HtmlFragment(bytes);
  case Kind::Rtf:
    return std::string(bytes.substr(0, bytes.find('\0')));
  case Kind::Custom:
    if (size < 4 || Word(bytes, 0) > size - 4) {
      return InvalidData();
    }
    return std::string(bytes.substr(4, Word(bytes, 0)));
  default:
    return Unsupported("Requested clipboard type");
  }
}

Status Write(const ClipboardFormat &format, const ClipboardData &data) {
  if (format.kind == Kind::Text) {
    // Keep the text-only API intact while bounding both UTF-8 and native CF_UNICODETEXT here.
    const auto &text = std::get<std::string>(data);
    const int units = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.c_str(), -1, nullptr, 0);
    if (units <= 0) {
      return InvalidData();
    }
    if (static_cast<std::size_t>(units) > MaxTransferBytes / sizeof(wchar_t)) {
      return Limit();
    }
    return SetClipboardText(text);
  }
  auto encoded = Encode(format, data);
  if (!encoded) {
    return std::unexpected(encoded.error());
  }
  const auto type = Type(format);
  auto owner = GetActiveWindow();
  if (!type || !owner || !OpenClipboard(owner)) {
    return PlatformError("Clipboard write requires an active window and available clipboard");
  }
  Access access;
  HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, encoded->size());
  auto *bytes = handle ? GlobalLock(handle) : nullptr;
  if (!bytes) {
    GlobalFree(handle);
    return PlatformError("Cannot allocate clipboard data");
  }
  std::memcpy(bytes, encoded->data(), encoded->size());
  GlobalUnlock(handle);
  if (!EmptyClipboard() || !SetClipboardData(type, handle)) {
    GlobalFree(handle);
    return PlatformError("Clipboard write failed");
  }
  return {};
}
} // namespace dune::detail::clipboard

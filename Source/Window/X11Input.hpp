#pragma once

// Included after Xlib, with its Status macro undefined.
namespace dune::detail::x11 {
class Composition {
public:
  explicit Composition(WindowPeer &owner) : peer(owner) {}

  XIC Create(XIM method, ::Window window) {
    XIMStyles *styles{};
    if (XGetIMValues(method, XNQueryInputStyle, &styles, nullptr) || !styles) {
      return nullptr;
    }
    const std::unique_ptr<XIMStyles, decltype(&XFree)> release{ styles, XFree };
    const auto available = std::span{ styles->supported_styles, styles->count_styles };
    for (const XIMStyle style :
         { XIMPreeditCallbacks | XIMStatusNothing, XIMPreeditCallbacks | XIMStatusNone }) {
      if (std::ranges::find(available, style) == available.end()) {
        continue;
      }

      auto *attributes =
          XVaCreateNestedList(0, XNPreeditStartCallback, &start, XNPreeditDoneCallback, &done,
                              XNPreeditDrawCallback, &draw, XNPreeditCaretCallback, &caret, nullptr);
      if (!attributes) {
        break;
      }
      auto *ic = XCreateIC(method, XNInputStyle, style, XNClientWindow, window, XNFocusWindow, window,
                           XNPreeditAttributes, attributes, nullptr);
      XFree(attributes);
      if (ic) {
        supported = true;
        return ic;
      }
    }
    return nullptr;
  }

  bool Supported() const noexcept {
    return supported;
  }

  void Clear() {
    if (!preedit.Text().empty()) {
      preedit.Clear();
      peer.Emit(EventComposition{});
    }
  }

  void Check() const {
    if (failure) {
      std::rethrow_exception(failure);
    }
  }

private:
  // Do not change the process locale. XIM passes either a sequence of
  // wchar_t values or exactly length characters in the input method locale.
  static std::string Characters(const XIMText &value) {
    std::string result;
    std::mbstate_t state{};
    const char *bytes = value.encoding_is_wchar ? nullptr : value.string.multi_byte;
    for (unsigned i = 0; i < value.length; ++i) {
      wchar_t scalar{};
      if (bytes) {
        const auto n = std::mbrtowc(&scalar, bytes, MB_CUR_MAX, &state);
        if (!n || n > static_cast<std::size_t>(MB_CUR_MAX)) {
          return {};
        }
        bytes += n;
      } else {
        scalar = value.string.wide_char[i];
      }
      const auto code = static_cast<std::uint32_t>(scalar);
      if (!code || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) {
        return {};
      }
      if (code < 0x80) {
        result.push_back(static_cast<char>(code));
      } else {
        const auto tail = [&](unsigned shift) {
          result.push_back(static_cast<char>(0x80 | ((code >> shift) & 63)));
        };
        if (code < 0x800) {
          result.push_back(static_cast<char>(0xc0 | (code >> 6)));
        } else {
          if (code < 0x10000) {
            result.push_back(static_cast<char>(0xe0 | (code >> 12)));
          } else {
            result.push_back(static_cast<char>(0xf0 | (code >> 18)));
            tail(12);
          }
          tail(6);
        }
        tail(0);
      }
      if (result.size() > Preedit::MaxBytes) {
        return {};
      }
    }
    return result;
  }

  void Change(const XIMPreeditDrawCallbackStruct &change) {
    const auto *text = change.text;
    if (text && (text->encoding_is_wchar ? !text->string.wide_char : !text->string.multi_byte)) {
      return; // Feedback-only change.
    }
    const auto replacement = text ? Characters(*text) : std::string{};
    if ((text && text->length && replacement.empty()) ||
        !preedit.Replace(change.chg_first, change.chg_length, replacement)) {
      Clear();
      return;
    }
    peer.Emit(EventComposition{ preedit.Text() });
  }

  static int Update(XIC, XPointer data, XPointer call) noexcept {
    auto &self = *reinterpret_cast<Composition *>(data);
    try {
      if (call) {
        self.Change(*reinterpret_cast<XIMPreeditDrawCallbackStruct *>(call));
      } else {
        self.Clear();
      }
    } catch (...) {
      self.failure = std::current_exception();
    }
    return 0;
  }

  WindowPeer &peer;
  Preedit preedit;
  bool supported{};
  std::exception_ptr failure;
  XICCallback start{ reinterpret_cast<XPointer>(this),
                     [](XIC, XPointer, XPointer) { return static_cast<int>(Preedit::MaxBytes); } };
  XICCallback done{ reinterpret_cast<XPointer>(this),
                    [](XIC ic, XPointer data, XPointer) { return Update(ic, data, nullptr); } };
  XICCallback draw{ reinterpret_cast<XPointer>(this), Update };
  XICCallback caret{ reinterpret_cast<XPointer>(this), [](XIC, XPointer, XPointer) { return 0; } };
};
} // namespace dune::detail::x11

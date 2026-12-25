#include "../Core/Utf8.hpp"
#include "Codec.hpp"

#include <charconv>
#include <cmath>
#include <utility>

namespace dune::detail::codec {
void Parser::Fail(std::string_view message, ErrorCode code, std::size_t offset) const {
  if (offset == std::string_view::npos) {
    offset = pos;
  }
  std::size_t line = 1;
  std::size_t column = 1;
  for (std::size_t i = 0; i < offset; ++i) {
    if (Break(input[i])) {
      if (input[i] != '\n' || i == 0 || input[i - 1] != '\r') {
        ++line;
      }
      column = 1;
    } else {
      ++column;
    }
  }
  throw Error{ code, "line " + std::to_string(line) + ", column " + std::to_string(column) + ": " +
                         std::string{ message } };
}

void Parser::CheckDepth(std::size_t depth) const {
  if (depth > limits.depth || depth > 128) {
    Fail("nesting limit", ErrorCode::LimitExceeded);
  }
}

void Parser::Count(std::size_t depth) {
  CheckDepth(depth);
  if (!limits.values) {
    Fail("value limit", ErrorCode::LimitExceeded);
  }
  --limits.values;
}

namespace {
unsigned Hex(Parser &parser, unsigned digits) {
  unsigned result{};
  for (unsigned i = 0; i < digits; ++i) {
    const char ch = parser.Peek();
    unsigned digit{};
    if (Digit(ch)) {
      digit = ch - '0';
    } else if (ch >= 'a' && ch <= 'f') {
      digit = ch - 'a' + 10;
    } else if (ch >= 'A' && ch <= 'F') {
      digit = ch - 'A' + 10;
    } else {
      parser.Fail("invalid hexadecimal escape");
    }
    ++parser.pos;
    result = result * 16 + digit;
  }
  return result;
}

void Escape(Parser &parser, std::string &text, DocumentFormat format, unsigned digits) {
  auto code = Hex(parser, digits);
  if (format == DocumentFormat::Json && code >= 0xd800 && code <= 0xdbff && parser.Take("\\u")) {
    const auto low = Hex(parser, 4);
    if (low < 0xdc00 || low > 0xdfff) {
      parser.Fail("invalid surrogate pair");
    }
    code = 0x10000 + (code - 0xd800) * 1024 + low - 0xdc00;
  }
  if (code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) {
    parser.Fail("invalid Unicode scalar");
  }
  if (code < 0x80) {
    text += static_cast<char>(code);
    return;
  }
  const int bytes = code < 0x800 ? 2 : code < 0x10000 ? 3 : 4;
  text += static_cast<char>((bytes == 2 ? 0xc0 : bytes == 3 ? 0xe0 : 0xf0) | (code >> ((bytes - 1) * 6)));
  for (int i = bytes - 2; i >= 0; --i) {
    text += static_cast<char>(0x80 | ((code >> (i * 6)) & 0x3f));
  }
}
} // namespace

std::string Parser::Quoted(DocumentFormat format, bool longString) {
  const auto quote = Peek();
  const bool toml = format == DocumentFormat::Toml;
  ++pos;
  const std::string_view pair = quote == '"' ? "\"\"" : "''";
  const bool multiline = longString && Take(pair);
  if (multiline && !Take("\r\n")) {
    Take('\n');
  }
  std::string text;
  while (!End()) {
    if (Take(quote)) {
      if (multiline) {
        if (!Take(pair)) {
          text += quote;
          continue;
        }
        for (int i = 0; i < 2 && Take(quote); ++i) {
          text += quote;
        }
      } else if (format == DocumentFormat::Yaml && quote == '\'' && Take(quote)) {
        text += quote;
        continue;
      }
      return text;
    }
    if (multiline && (Take("\r\n") || Take('\n'))) {
      text += '\n';
      continue;
    }
    const auto ch = static_cast<unsigned char>(Peek());
    if ((ch < 32 && !(ch == '\t' && format != DocumentFormat::Json)) || (ch == 127 && toml)) {
      Fail("invalid control character in string");
    }
    if (quote == '\'' || !Take('\\')) {
      text += input[pos++];
      continue;
    }
    if (multiline && (Space(Peek()) || Break(Peek()))) {
      Spaces();
      if (!Take("\r\n") && !Take('\n')) {
        Fail("expected an escaped line ending");
      }
      do {
        Spaces();
      } while (Take("\r\n") || Take('\n'));
      continue;
    }
    if (End()) {
      Fail("truncated string escape");
    }
    const auto escape = input[pos++];
    switch (escape) {
    case '"':
    case '\\':
      text += escape;
      break;
    case '/':
      if (toml) {
        Fail("invalid escape");
      }
      text += '/';
      break;
    case 'b':
      text += '\b';
      break;
    case 'f':
      text += '\f';
      break;
    case 'n':
      text += '\n';
      break;
    case 'r':
      text += '\r';
      break;
    case 't':
      text += '\t';
      break;
    case 'u':
      Escape(*this, text, format, 4);
      break;
    case 'U':
      if (format == DocumentFormat::Json) {
        Fail("invalid escape");
      }
      Escape(*this, text, format, 8);
      break;
    default:
      Fail("invalid escape");
    }
  }
  Fail("unterminated string");
}

Document Parser::Number(std::string_view token, std::size_t start, bool toml) const {
  auto invalid = [&] { Fail("invalid or out-of-range number", ErrorCode::InvalidData, start); };
  if (toml && token.starts_with('+')) {
    token.remove_prefix(1);
    if (token.starts_with('-')) {
      invalid();
    }
  }
  auto digits = token;
  if (digits.starts_with('-')) {
    digits.remove_prefix(1);
  }
  if (digits.empty() || !Digit(digits[0]) || (digits.size() > 1 && digits[0] == '0' && Digit(digits[1]))) {
    invalid();
  }
  const auto *end = token.data() + token.size();
  if (token.find_first_of(".eE") == std::string_view::npos) {
    std::int64_t number{};
    const auto result = std::from_chars(token.data(), end, number);
    if (result.ptr != end || result.ec != std::errc{}) {
      invalid();
    }
    return Document{ number };
  }
  const auto point = token.find('.');
  if (point != std::string_view::npos && (point + 1 == token.size() || !Digit(token[point + 1]))) {
    invalid();
  }
  double number{};
  const auto result = std::from_chars(token.data(), end, number);
  if (result.ptr != end || result.ec != std::errc{} || !std::isfinite(number)) {
    invalid();
  }
  return Document{ number };
}

void Writer::Count(std::size_t depth) {
  if (depth > limits.depth || depth > 128 || !limits.values) {
    throw Error{ ErrorCode::LimitExceeded, "Document nesting or value limit" };
  }
  --limits.values;
}

void Writer::Append(std::string_view text) {
  if (text.size() > limits.bytes - output.size()) {
    throw Error{ ErrorCode::LimitExceeded, "Document byte limit" };
  }
  output += text;
}

void Writer::Spaces(std::size_t count) {
  if (count > limits.bytes - output.size()) {
    throw Error{ ErrorCode::LimitExceeded, "Document byte limit" };
  }
  output.append(count, ' ');
}

void Writer::Quote(std::string_view text, DocumentFormat format) {
  if (!ValidUtf8(text)) {
    throw Error{ ErrorCode::InvalidData, "Invalid UTF-8 string" };
  }
  Put('"');
  for (const auto ch : text) {
    const auto byte = static_cast<unsigned char>(ch);
    if (ch == '"' || ch == '\\') {
      Put('\\');
      Put(ch);
    } else if (ch == '\n') {
      Append("\\n");
    } else if (ch == '\r') {
      Append("\\r");
    } else if (ch == '\t') {
      Append("\\t");
    } else if (byte < 32 || (byte == 127 && format != DocumentFormat::Json)) {
      constexpr std::string_view hex = "0123456789abcdef";
      Append("\\u00");
      Put(hex[byte >> 4]);
      Put(hex[byte & 15]);
    } else {
      Put(ch);
    }
  }
  Put('"');
}

void Writer::Scalar(const Document &document, DocumentFormat format) {
  const auto &value = document.value;
  if (const auto *str = std::get_if<std::string>(&value)) {
    Quote(*str, format);
  } else if (const auto *integer = std::get_if<std::int64_t>(&value)) {
    Append(std::to_string(*integer));
  } else if (const auto *number = std::get_if<double>(&value)) {
    if (!std::isfinite(*number)) {
      throw Error{ ErrorCode::InvalidData, "Expected a finite number" };
    }
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), *number, std::chars_format::general);
    const std::string_view token(buffer, result.ptr);
    Append(token);
    if (token.find_first_of(".eE") == std::string_view::npos) {
      Append(".0");
    }
  } else if (const auto *flag = std::get_if<bool>(&value)) {
    Append(*flag ? "true" : "false");
  } else if (std::holds_alternative<std::nullptr_t>(value) && format != DocumentFormat::Toml) {
    Append("null");
  } else {
    throw Error{ ErrorCode::Unsupported, "Value cannot be represented in this format" };
  }
}
} // namespace dune::detail::codec

namespace dune {
namespace {
std::unexpected<Error> Unavailable() {
  return std::unexpected(Error{ ErrorCode::Unsupported, "Document format unavailable" });
}
} // namespace

bool SupportsDocument(DocumentFormat format) noexcept {
  switch (format) {
#ifdef DUNE_DATA_JSON
  case DocumentFormat::Json:
    return true;
#endif
#ifdef DUNE_DATA_YAML
  case DocumentFormat::Yaml:
    return true;
#endif
#ifdef DUNE_DATA_TOML
  case DocumentFormat::Toml:
    return true;
#endif
  default:
    return false;
  }
}

std::expected<Document, Error> ParseDocument(DocumentFormat format, std::string_view text,
                                             DocumentLimits limits) try {
  if (!SupportsDocument(format)) {
    return Unavailable();
  }
  if (text.size() > limits.bytes) {
    return std::unexpected(Error{ ErrorCode::LimitExceeded, "Document byte limit" });
  }
  detail::codec::Parser parser{ text, limits };
  if (!detail::ValidUtf8(text)) {
    // Locate the first malformed scalar without paying a per-character call
    // on valid documents.
    for (std::size_t start = 0; start < text.size();) {
      const auto lead = static_cast<unsigned char>(text[start]);
      const auto count = lead < 0xc0 ? 1u : lead < 0xe0 ? 2u : lead < 0xf0 ? 3u : 4u;
      if (!detail::ValidUtf8(text.substr(start, count))) {
        parser.Fail("invalid UTF-8 document", ErrorCode::InvalidData, start);
      }
      start += count;
    }
  }
  switch (format) {
#ifdef DUNE_DATA_JSON
  case DocumentFormat::Json:
    return ReadJson(parser);
#endif
#ifdef DUNE_DATA_YAML
  case DocumentFormat::Yaml:
    return ReadYaml(parser);
#endif
#ifdef DUNE_DATA_TOML
  case DocumentFormat::Toml:
    return ReadToml(parser);
#endif
  default:
    return Unavailable();
  }
} catch (Error &error) {
  return std::unexpected(std::move(error));
}

std::expected<std::string, Error> WriteDocument(DocumentFormat format,
                                                [[maybe_unused]] const Document &document,
                                                [[maybe_unused]] unsigned indent, DocumentLimits limits) try {
  detail::codec::Writer writer{ limits };
  switch (format) {
#ifdef DUNE_DATA_JSON
  case DocumentFormat::Json:
    if (indent > 8) {
      return std::unexpected(Error{ ErrorCode::InvalidArgument, "JSON indentation exceeds eight spaces" });
    }
    WriteJson(writer, document, indent);
    break;
#endif
#ifdef DUNE_DATA_YAML
  case DocumentFormat::Yaml:
    WriteYaml(writer, document);
    break;
#endif
#ifdef DUNE_DATA_TOML
  case DocumentFormat::Toml:
    WriteToml(writer, document);
    break;
#endif
  default:
    return Unavailable();
  }
  return std::move(writer.output);
} catch (Error &error) {
  return std::unexpected(std::move(error));
}

std::expected<Document, Error> LoadDocument(DocumentFormat format, const std::filesystem::path &path,
                                            DocumentLimits limits) {
  if (!SupportsDocument(format)) {
    return Unavailable();
  }
  auto bytes = ReadBytes(path, limits.bytes);
  if (!bytes) {
    return std::unexpected(bytes.error());
  }
  return ParseDocument(format, { reinterpret_cast<const char *>(bytes->data()), bytes->size() }, limits);
}

std::expected<void, Error> SaveDocument(DocumentFormat format, const std::filesystem::path &path,
                                        const Document &document, WriteMode mode, unsigned indent,
                                        DocumentLimits limits) {
  auto text = WriteDocument(format, document, indent, limits);
  if (!text) {
    return std::unexpected(text.error());
  }
  return WriteText(path, *text, mode);
}
} // namespace dune

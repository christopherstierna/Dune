#pragma once

#include <optional>

#include <Dune/DataFormats/Document.hpp>

namespace dune::detail::codec {
using Object = Document::Object;
using Array = Document::Array;

inline bool Digit(char ch) {
  return ch >= '0' && ch <= '9';
}

inline bool Space(char ch) {
  return ch == ' ' || ch == '\t';
}

inline bool Break(char ch) {
  return ch == '\n' || ch == '\r';
}

// Keep source offsets rather than line counters so lookahead can rewind and
// diagnostics can refer to the beginning of a token.
struct Parser {
  std::string_view input;
  DocumentLimits limits;
  std::size_t pos{};

  bool End() const {
    return pos == input.size();
  }
  char Peek() const {
    return End() ? '\0' : input[pos];
  }
  bool Take(char ch) {
    if (!End() && Peek() == ch) {
      ++pos;
      return true;
    }
    return false;
  }
  bool Take(std::string_view token) {
    if (!input.substr(pos).starts_with(token)) {
      return false;
    }
    pos += token.size();
    return true;
  }
  void Spaces() {
    while (Space(Peek())) {
      ++pos;
    }
  }
  [[noreturn]] void Fail(std::string_view message, ErrorCode code = ErrorCode::InvalidData,
                         std::size_t offset = std::string_view::npos) const;
  void CheckDepth(std::size_t depth) const;
  void Count(std::size_t depth);
  std::string Quoted(DocumentFormat format, bool longString = false);
  Document Number(std::string_view token, std::size_t start, bool toml = false) const;
};

struct Writer {
  DocumentLimits limits;
  std::string output{};

  void Count(std::size_t depth);
  void Append(std::string_view text);
  void Put(char ch) {
    Append({ &ch, 1 });
  }
  void Spaces(std::size_t count);
  void Quote(std::string_view text, DocumentFormat format);
  void Scalar(const Document &document, DocumentFormat format);
};

Document ReadJson(Parser &parser);
void WriteJson(Writer &writer, const Document &document, unsigned indent);
Document ReadYaml(Parser &parser);
void WriteYaml(Writer &writer, const Document &document);
Document ReadToml(Parser &parser);
void WriteToml(Writer &writer, const Document &document);
} // namespace dune::detail::codec

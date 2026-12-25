#include "Codec.hpp"

namespace dune::detail::codec {
namespace {
void Whitespace(Parser &parser) {
  while (Space(parser.Peek()) || Break(parser.Peek())) {
    ++parser.pos;
  }
}

Document Value(Parser &parser, std::size_t depth) {
  Whitespace(parser);
  parser.Count(depth);
  if (parser.Take('{')) {
    Object object;
    Whitespace(parser);
    if (!parser.Take('}')) {
      do {
        Whitespace(parser);
        const auto start = parser.pos;
        if (parser.Peek() != '"') {
          parser.Fail("expected a quoted object key");
        }
        auto key = parser.Quoted(DocumentFormat::Json);
        if (object.contains(key)) {
          parser.Fail("duplicate object key", ErrorCode::InvalidData, start);
        }
        Whitespace(parser);
        if (!parser.Take(':')) {
          parser.Fail("expected ':' after key");
        }
        object.emplace(std::move(key), Value(parser, depth + 1));
        Whitespace(parser);
      } while (parser.Take(','));
      if (!parser.Take('}')) {
        parser.Fail("expected '}'");
      }
    }
    return Document{ std::move(object) };
  }
  if (parser.Take('[')) {
    Array array;
    Whitespace(parser);
    if (!parser.Take(']')) {
      do {
        array.push_back(Value(parser, depth + 1));
        Whitespace(parser);
      } while (parser.Take(','));
      if (!parser.Take(']')) {
        parser.Fail("expected ']'");
      }
    }
    return Document{ std::move(array) };
  }
  if (parser.Peek() == '"') {
    return Document{ parser.Quoted(DocumentFormat::Json) };
  }
  if (parser.Take("null")) {
    return {};
  }
  if (parser.Take("true")) {
    return Document{ true };
  }
  if (parser.Take("false")) {
    return Document{ false };
  }
  if (parser.Peek() != '-' && !Digit(parser.Peek())) {
    parser.Fail("expected JSON value");
  }
  const auto start = parser.pos;
  while (std::string_view{ "-+0123456789.eE" }.contains(parser.Peek())) {
    ++parser.pos;
  }
  return parser.Number(parser.input.substr(start, parser.pos - start), start);
}

void Emit(Writer &writer, const Document &doc, unsigned indent, std::size_t depth) {
  writer.Count(depth);
  const auto *object = std::get_if<Object>(&doc.value);
  const auto *array = std::get_if<Array>(&doc.value);
  if (!object && !array) {
    writer.Scalar(doc, DocumentFormat::Json);
    return;
  }
  writer.Put(object ? '{' : '[');
  bool first = true;
  auto separate = [&] {
    if (!first) {
      writer.Put(',');
    }
    if (indent) {
      writer.Put('\n');
      writer.Spaces(indent * (depth + 1));
    }
    first = false;
  };
  if (object) {
    for (const auto &[key, child] : *object) {
      separate();
      writer.Quote(key, DocumentFormat::Json);
      writer.Append(indent ? ": " : ":");
      Emit(writer, child, indent, depth + 1);
    }
  } else {
    for (const auto &child : *array) {
      separate();
      Emit(writer, child, indent, depth + 1);
    }
  }
  if (indent && !first) {
    writer.Put('\n');
    writer.Spaces(indent * depth);
  }
  writer.Put(object ? '}' : ']');
}
} // namespace

Document ReadJson(Parser &parser) {
  auto document = Value(parser, 0);
  Whitespace(parser);
  if (!parser.End()) {
    parser.Fail("unexpected text after JSON value");
  }
  return document;
}

void WriteJson(Writer &writer, const Document &document, unsigned indent) {
  Emit(writer, document, indent, 0);
}
} // namespace dune::detail::codec

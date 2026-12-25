#include "Codec.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <limits>
#include <utility>

namespace dune::detail::codec {
namespace {
constexpr auto format = DocumentFormat::Toml;

std::optional<DateTimeKind> Temporal(std::string_view text) {
  auto number = [&](std::size_t offset, std::size_t count = 2) {
    unsigned result{};
    for (const char digit : text.substr(offset, count)) {
      if (!Digit(digit)) {
        return 10000u;
      }
      result = result * 10 + digit - '0';
    }
    return result;
  };
  const bool date = text.size() >= 10 && text[4] == '-' && text[7] == '-';
  if (date) {
    using namespace std::chrono;
    const auto y = number(0, 4);
    const auto m = number(5);
    const auto d = number(8);
    if (y > 9999 || m > 12 || d > 31 ||
        !year_month_day(year{ static_cast<int>(y) }, month{ m }, day{ d }).ok()) {
      return {};
    }
    if (text.size() == 10) {
      return DateTimeKind::Date;
    }
    if (text[10] != 'T' && text[10] != 't' && text[10] != ' ') {
      return {};
    }
    text.remove_prefix(11);
  }
  if (text.size() < 8 || text[2] != ':' || text[5] != ':' || number(0) > 23 || number(3) > 59 ||
      number(6) > 60) {
    return {};
  }
  text.remove_prefix(8);
  if (text.starts_with('.')) {
    if (text.size() == 1 || !Digit(text[1])) {
      return {};
    }
    do {
      text.remove_prefix(1);
    } while (!text.empty() && Digit(text.front()));
  }
  if (text.empty()) {
    return date ? DateTimeKind::LocalDateTime : DateTimeKind::Time;
  }
  if (date && (text == "Z" || text == "z" ||
               (text.size() == 6 && (text[0] == '+' || text[0] == '-') && text[3] == ':' && number(1) < 24 &&
                number(4) < 60))) {
    return DateTimeKind::OffsetDateTime;
  }
  return {};
}

bool Bare(char ch) {
  return Digit(ch) || ch == '_' || ch == '-' || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

std::string Key(Parser &parser) {
  parser.Spaces();
  const auto start = parser.pos;
  if (parser.Peek() == '"' || parser.Peek() == '\'') {
    return parser.Quoted(format);
  }
  while (Bare(parser.Peek())) {
    ++parser.pos;
  }
  if (parser.pos == start) {
    parser.Fail("expected a TOML key");
  }
  return std::string{ parser.input.substr(start, parser.pos - start) };
}

void Skip(Parser &parser) {
  do {
    parser.Spaces();
    if (parser.Take('#')) {
      while (!parser.End() && !Break(parser.Peek())) {
        ++parser.pos;
      }
    }
  } while (parser.Take('\n') || parser.Take("\r\n"));
}

// Inline values are sealed. Keep state only for paths that TOML permits
// extending. Each [[header]] starts a fresh subtree at the latest element.
enum class Kind { Implicit, Header, Dotted, List };
struct Path {
  Kind kind{};
  std::map<std::string, Path, std::less<>> children{};
};

struct Context {
  Object &object;
  Path &path;
  std::size_t depth;
};

Context Descend(Parser &parser, Context context, const std::string &key, std::size_t start, Kind kind) {
  auto &object = context.object;
  auto &children = context.path.children;
  auto found = object.find(key);
  const auto depth = context.depth + 1;
  parser.CheckDepth(depth);
  if (found == object.end()) {
    parser.Count(depth);
    children.emplace(key, Path{ kind });
    found = object.emplace(key, kind == Kind::List ? Document{ Array{} } : Document{ Object{} }).first;
  } else {
    auto entry = children.find(key);
    if (entry == children.end() || (kind == Kind::List && entry->second.kind != Kind::List) ||
        (kind == Kind::Header && entry->second.kind != Kind::Implicit) ||
        (kind == Kind::Dotted && entry->second.kind != Kind::Dotted &&
         entry->second.kind != Kind::Implicit)) {
      parser.Fail("duplicate or conflicting table definition", ErrorCode::InvalidData, start);
    }
    if (kind != Kind::Implicit) {
      entry->second.kind = kind;
    }
  }
  auto &path = children.at(key);
  if (path.kind == Kind::List) {
    auto &list = std::get<Array>(found->second.value);
    if (kind == Kind::List) {
      parser.Count(depth + 1);
      path.children.clear();
      list.push_back(Document{ Object{} });
    }
    return { std::get<Object>(list.back().value), path, depth + 1 };
  }
  return { std::get<Object>(found->second.value), path, depth };
}

Context Header(Parser &parser, Context context, bool list) {
  parser.Spaces();
  const auto start = parser.pos;
  auto key = Key(parser);
  parser.Spaces();
  if (parser.Take('.')) {
    return Header(parser, Descend(parser, context, key, start, Kind::Implicit), list);
  }
  if (!parser.Take(']') || (list && !parser.Take(']'))) {
    parser.Fail("expected closing table bracket");
  }
  return Descend(parser, context, key, start, list ? Kind::List : Kind::Header);
}

Document Value(Parser &parser, std::size_t depth);

void Assign(Parser &parser, Context context) {
  parser.Spaces();
  const auto start = parser.pos;
  auto key = Key(parser);
  parser.Spaces();
  if (parser.Take('.')) {
    Assign(parser, Descend(parser, context, key, start, Kind::Dotted));
    return;
  }
  if (!parser.Take('=')) {
    parser.Fail("expected '='");
  }
  if (context.object.contains(key)) {
    parser.Fail("duplicate key", ErrorCode::InvalidData, start);
  }
  context.object.emplace(std::move(key), Value(parser, context.depth + 1));
}

Document Atom(Parser &parser) {
  const auto start = parser.pos;
  while (!parser.End() && !Break(parser.Peek()) && !std::string_view{ ",]}#" }.contains(parser.Peek())) {
    if (Space(parser.Peek()) &&
        !(parser.pos - start == 10 && parser.Peek() == ' ' && parser.input[start + 4] == '-' &&
          parser.input[start + 7] == '-' && parser.input.size() > parser.pos + 1 &&
          Digit(parser.input[parser.pos + 1]))) {
      break;
    }
    ++parser.pos;
  }
  auto token = parser.input.substr(start, parser.pos - start);
  if (token == "true" || token == "false") {
    return Document{ token == "true" };
  }
  if (const auto kind = Temporal(token)) {
    return Document{ DocumentDateTime{ *kind, std::string{ token } } };
  }
  if (token == "inf" || token == "+inf" || token == "-inf") {
    return Document{ token == "-inf" ? -std::numeric_limits<double>::infinity()
                                     : std::numeric_limits<double>::infinity() };
  }
  if (token == "nan" || token == "+nan" || token == "-nan") {
    return Document{ std::numeric_limits<double>::quiet_NaN() };
  }
  const int base = token.starts_with("0x")   ? 16
                   : token.starts_with("0o") ? 8
                   : token.starts_with("0b") ? 2
                                             : 10;
  if (base != 10) {
    token.remove_prefix(2);
  }
  std::string clean;
  if (token.contains('_')) {
    const auto digit = [base](char ch) {
      return Digit(ch) || (base == 16 && ((ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F')));
    };
    for (std::size_t i = 0; i < token.size(); ++i) {
      if (token[i] != '_') {
        clean += token[i];
      } else if (i == 0 || i + 1 == token.size() || !digit(token[i - 1]) || !digit(token[i + 1])) {
        parser.Fail("invalid digit separator", ErrorCode::InvalidData, start + i);
      }
    }
    token = clean;
  }
  if (base == 10) {
    return parser.Number(token, start, true);
  }
  std::int64_t result{};
  const auto end = token.data() + token.size();
  const auto number = std::from_chars(token.data(), end, result, base);
  if (token.starts_with('-') || number.ec != std::errc{} || number.ptr != end) {
    parser.Fail("invalid base-prefixed integer", ErrorCode::InvalidData, start);
  }
  return Document{ result };
}

Document Value(Parser &parser, std::size_t depth) {
  parser.Spaces();
  parser.Count(depth);
  if (parser.Peek() == '"' || parser.Peek() == '\'') {
    return Document{ parser.Quoted(format, true) };
  }
  if (parser.Take('[')) {
    Array array;
    Skip(parser);
    while (!parser.Take(']')) {
      array.push_back(Value(parser, depth + 1));
      Skip(parser);
      if (parser.Take(']')) {
        break;
      }
      if (!parser.Take(',')) {
        parser.Fail("expected ',' or ']'");
      }
      Skip(parser);
    }
    return Document{ std::move(array) };
  }
  if (parser.Take('{')) {
    Object object;
    Path path;
    parser.Spaces();
    if (!parser.Take('}')) {
      do {
        Assign(parser, { object, path, depth });
        parser.Spaces();
      } while (parser.Take(','));
      if (!parser.Take('}')) {
        parser.Fail("expected '}'");
      }
    }
    return Document{ std::move(object) };
  }
  return Atom(parser);
}

void EmitKey(Writer &writer, std::string_view key) {
  if (!key.empty() && std::ranges::all_of(key, Bare)) {
    writer.Append(key);
  } else {
    writer.Quote(key, format);
  }
}

void Inline(Writer &writer, const Document &doc, std::size_t depth) {
  writer.Count(depth);
  const auto &value = doc.value;
  if (const auto *date = std::get_if<DocumentDateTime>(&value)) {
    if (Temporal(date->text) != date->kind) {
      throw Error{ ErrorCode::InvalidData, "Invalid TOML date or time" };
    }
    writer.Append(date->text);
  } else if (const auto *number = std::get_if<double>(&value); number && !std::isfinite(*number)) {
    writer.Append(std::isnan(*number) ? "nan" : *number < 0 ? "-inf" : "inf");
  } else if (const auto *array = std::get_if<Array>(&value)) {
    writer.Put('[');
    bool first = true;
    for (const auto &child : *array) {
      if (!std::exchange(first, false)) {
        writer.Append(", ");
      }
      Inline(writer, child, depth + 1);
    }
    writer.Put(']');
  } else if (const auto *object = std::get_if<Object>(&value)) {
    writer.Put('{');
    bool first = true;
    for (const auto &[key, child] : *object) {
      if (!std::exchange(first, false)) {
        writer.Append(", ");
      }
      EmitKey(writer, key);
      writer.Append(" = ");
      Inline(writer, child, depth + 1);
    }
    writer.Put('}');
  } else {
    writer.Scalar(doc, format);
  }
}

bool TableList(const Document &doc) {
  const auto *array = std::get_if<Array>(&doc.value);
  return array && !array->empty() && std::ranges::all_of(*array, [](const Document &child) {
           return std::holds_alternative<Object>(child.value);
         });
}

// Emit scalars before opening child sections. TOML has no syntax to resume the root.
void Section(Writer &writer, const Object &object, std::vector<std::string_view> &path, std::size_t depth,
             bool list) {
  writer.Count(depth);
  if (!path.empty()) {
    if (!writer.output.empty()) {
      writer.Put('\n');
    }
    writer.Append(list ? "[[" : "[");
    for (std::size_t i = 0; i < path.size(); ++i) {
      if (i) {
        writer.Put('.');
      }
      EmitKey(writer, path[i]);
    }
    writer.Append(list ? "]]\n" : "]\n");
  }
  for (const auto &[key, child] : object) {
    if (!std::holds_alternative<Object>(child.value) && !TableList(child)) {
      EmitKey(writer, key);
      writer.Append(" = ");
      Inline(writer, child, depth + 1);
      writer.Put('\n');
    }
  }
  for (const auto &[key, child] : object) {
    path.push_back(key);
    if (const auto *nested = std::get_if<Object>(&child.value)) {
      Section(writer, *nested, path, depth + 1, false);
    } else if (TableList(child)) {
      writer.Count(depth + 1);
      for (const auto &entry : std::get<Array>(child.value)) {
        Section(writer, std::get<Object>(entry.value), path, depth + 2, true);
      }
    }
    path.pop_back();
  }
}
} // namespace

Document ReadToml(Parser &parser) {
  parser.Count(0);
  for (std::size_t i = 0; i < parser.input.size(); ++i) {
    const auto ch = static_cast<unsigned char>(parser.input[i]);
    if ((ch < 32 && ch != '\t' && ch != '\n' &&
         !(ch == '\r' && parser.input.substr(i).starts_with("\r\n"))) ||
        ch == 127) {
      parser.Fail("unexpected TOML control character", ErrorCode::InvalidData, i);
    }
  }
  Object root;
  Path path;
  const Context context{ root, path, 0 };
  Skip(parser);
  while (!parser.End()) {
    const bool header = parser.Take('[');
    const auto current = header ? Header(parser, context, parser.Take('[')) : context;
    if (header) {
      parser.Spaces();
      if (!parser.End() && !Break(parser.Peek()) && parser.Peek() != '#') {
        parser.Fail("unexpected text after table header");
      }
      Skip(parser);
    }
    while (!parser.End() && parser.Peek() != '[') {
      Assign(parser, current);
      parser.Spaces();
      if (!parser.End() && !Break(parser.Peek()) && parser.Peek() != '#') {
        parser.Fail("unexpected text after TOML value");
      }
      Skip(parser);
    }
  }
  return Document{ std::move(root) };
}

void WriteToml(Writer &writer, const Document &document) {
  const auto *root = std::get_if<Object>(&document.value);
  if (!root) {
    throw Error{ ErrorCode::InvalidArgument, "TOML requires a table at the root" };
  }
  std::vector<std::string_view> path;
  Section(writer, *root, path, 0, false);
}
} // namespace dune::detail::codec

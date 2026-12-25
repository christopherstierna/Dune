#include "Codec.hpp"

#include <utility>

namespace dune::detail::codec {
namespace {
constexpr auto format = DocumentFormat::Yaml;

struct Yaml {
  Parser &p;
  std::size_t lineStart{};

  bool LineEnd() const {
    return p.End() || Break(p.Peek()) || p.Peek() == '#';
  }
  bool Marker(std::string_view token) const {
    auto line = p.input.substr(p.pos);
    return line.starts_with(token) &&
           (line.size() == token.size() || Space(line[token.size()]) || Break(line[token.size()]));
  }
  void CheckFeature() const {
    if (std::string_view{ "!&*%" }.contains(p.Peek()) || p.input.substr(p.pos).starts_with("<<:")) {
      p.Fail("YAML tags, anchors, aliases, directives and merges are unsupported", ErrorCode::Unsupported);
    }
  }
  void SkipLine() {
    if (p.Peek() == '#') {
      while (!p.End() && !Break(p.Peek())) {
        ++p.pos;
      }
    }
    if (!p.End() && !(p.Take("\r\n") || p.Take('\n') || p.Take('\r'))) {
      p.Fail("unexpected text at end of line");
    }
    lineStart = p.pos;
  }

  // At entry the cursor points to a line start. Leave it at the next content byte.
  void Next() {
    while (!p.End()) {
      while (p.Take(' ')) {
      }
      if (p.Peek() == '\t') {
        p.Fail("tab indentation");
      }
      if (!LineEnd()) {
        return;
      }
      SkipLine();
    }
  }
  void FinishLine() {
    p.Spaces();
    SkipLine();
    Next();
  }

  std::size_t Indent() const {
    return p.pos - lineStart;
  }

  bool Quoted() const {
    return p.Peek() == '\'' || p.Peek() == '"';
  }

  std::optional<std::string> Key(bool flow) {
    CheckFeature();
    if (Marker("?")) {
      p.Fail("complex YAML keys are unsupported", ErrorCode::Unsupported);
    }
    const auto start = p.pos;
    const bool quoted = Quoted();
    std::string key;
    if (quoted) {
      key = p.Quoted(format);
      p.Spaces();
    } else {
      while (!LineEnd() && !(flow && std::string_view{ ",[]{}" }.contains(p.Peek()))) {
        if (p.Peek() == ':' && (flow || Marker(":"))) {
          break;
        }
        ++p.pos;
      }
    }
    if (p.Peek() != ':' || (!flow && !Marker(":"))) {
      p.pos = start;
      return {};
    }
    if (!quoted) {
      auto slice = p.input.substr(start, p.pos - start);
      while (!slice.empty() && Space(slice.back())) {
        slice.remove_suffix(1);
      }
      if (slice.empty()) {
        p.Fail("empty plain key");
      }
      if (slice == "<<") {
        p.Fail("YAML merges are unsupported", ErrorCode::Unsupported, start);
      }
      key = slice;
    }
    ++p.pos;
    p.Spaces();
    return key;
  }

  Document Scalar(bool flow) {
    if (Quoted()) {
      return Document{ p.Quoted(format) };
    }
    const auto start = p.pos;
    while (!p.End() && !Break(p.Peek()) && !(flow && std::string_view{ ",[]{}" }.contains(p.Peek()))) {
      if (p.Peek() == '#' && (start == p.pos || Space(p.input[p.pos - 1]))) {
        break;
      }
      if (Marker(":")) {
        p.Fail("unexpected mapping delimiter");
      }
      ++p.pos;
    }
    auto token = p.input.substr(start, p.pos - start);
    while (!token.empty() && Space(token.back())) {
      token.remove_suffix(1);
    }
    if (token.empty()) {
      p.Fail("expected YAML scalar");
    }
    if (token == "~" || token == "null" || token == "Null" || token == "NULL") {
      return {};
    }
    if (token == "true" || token == "True" || token == "TRUE") {
      return Document{ true };
    }
    if (token == "false" || token == "False" || token == "FALSE") {
      return Document{ false };
    }
    if ((Digit(token[0]) || (token.size() > 1 && token[0] == '-' && Digit(token[1]))) &&
        token.find_first_not_of("0123456789-+.eE") == std::string_view::npos) {
      return p.Number(token, start);
    }
    return Document{ std::string{ token } };
  }

  Document Flow(std::size_t depth, bool nested = false) {
    p.Count(depth);
    CheckFeature();
    if (p.Take('[')) {
      Array result;
      p.Spaces();
      while (!p.Take(']')) {
        result.push_back(Flow(depth + 1, true));
        p.Spaces();
        if (p.Take(']')) {
          break;
        }
        if (!p.Take(',')) {
          p.Fail("expected ',' or ']'");
        }
        p.Spaces();
      }
      return Document{ std::move(result) };
    }
    if (p.Take('{')) {
      Object result;
      p.Spaces();
      while (!p.Take('}')) {
        const auto start = p.pos;
        auto key = Key(true);
        if (!key || result.contains(*key)) {
          p.Fail("invalid or duplicate mapping key", ErrorCode::InvalidData, start);
        }
        result.emplace(std::move(*key), Flow(depth + 1, true));
        p.Spaces();
        if (p.Take('}')) {
          break;
        }
        if (!p.Take(',')) {
          p.Fail("expected ',' or '}'");
        }
        p.Spaces();
      }
      return Document{ std::move(result) };
    }
    if (std::string_view{ "|>@\x60]}" }.contains(p.Peek()) || Marker("-") || Marker("?")) {
      p.Fail("invalid scalar indicator");
    }
    return Scalar(nested);
  }

  Document Multiline(std::size_t depth, std::size_t parent) {
    p.Count(depth);
    const bool folded = p.Peek() == '>';
    ++p.pos;
    const bool strip = p.Take('-');
    const bool keep = !strip && p.Take('+');
    p.Spaces();
    SkipLine();
    std::size_t indent = 0;
    std::size_t breaks = 0;
    std::string text;
    bool previousWord = false;
    while (!p.End()) {
      while (p.Take(' ')) {
      }
      const auto spaces = Indent();
      const bool blank = p.End() || Break(p.Peek());
      if (!blank && spaces <= parent) {
        p.pos = lineStart;
        break;
      }
      if (!blank && !indent) {
        indent = spaces;
      }
      if (!blank && spaces < indent) {
        p.Fail("inconsistent block indentation");
      }
      if (!blank || (indent && spaces > indent)) {
        // Fold only between ordinary lines. Keep extra indentation as content,
        // even on an otherwise empty line. Chomping handles trailing breaks.
        const bool word = spaces == indent;
        if (folded && previousWord && word && breaks) {
          if (breaks == 1) {
            text += ' ';
          }
          --breaks;
        }
        text.append(breaks, '\n');
        breaks = 0;
        previousWord = word;
        const auto first = lineStart + indent;
        while (!p.End() && !Break(p.Peek())) {
          ++p.pos;
        }
        text.append(p.input.substr(first, p.pos - first));
      }
      if (!p.End()) {
        ++breaks;
      }
      SkipLine();
    }
    if (keep) {
      text.append(breaks, '\n');
    } else if (!strip && breaks && !text.empty()) {
      text += '\n';
    }
    Next();
    return Document{ std::move(text) };
  }

  Document Child(std::size_t depth, std::size_t indent, bool list) {
    if (LineEnd()) {
      FinishLine();
      if (p.End() || Indent() < indent || (Indent() == indent && (list || !Marker("-")))) {
        p.Count(depth);
        return {};
      }
      return Block(depth);
    }
    if (p.Peek() == '|' || p.Peek() == '>') {
      return Multiline(depth, indent);
    }
    if (list) {
      return Block(depth);
    }
    auto value = Flow(depth);
    FinishLine();
    return value;
  }

  Document Block(std::size_t depth) {
    p.CheckDepth(depth);
    const auto indent = Indent();
    if (Marker("-")) {
      p.Count(depth);
      Array array;
      do {
        ++p.pos;
        p.Spaces();
        array.push_back(Child(depth + 1, indent, true));
      } while (!p.End() && Indent() == indent && Marker("-"));
      return Document{ std::move(array) };
    }
    if (p.Peek() == '|' || p.Peek() == '>') {
      return Multiline(depth, indent);
    }
    if (p.Peek() != '[' && p.Peek() != '{') {
      auto key = Key(false);
      if (key) {
        p.Count(depth);
        Object mapping;
        while (true) {
          mapping.emplace(std::move(*key), Child(depth + 1, indent, false));
          if (p.End() || Indent() != indent || Marker("-") || Marker("...")) {
            break;
          }
          const auto start = p.pos;
          key = Key(false);
          if (!key || mapping.contains(*key)) {
            p.Fail("invalid or duplicate mapping key", ErrorCode::InvalidData, start);
          }
        }
        return Document{ std::move(mapping) };
      }
    }
    auto value = Flow(depth);
    FinishLine();
    return value;
  }
};

void Emit(Writer &writer, const Document &doc, std::size_t depth) {
  writer.Count(depth);
  const auto *array = std::get_if<Array>(&doc.value);
  const auto *mapping = std::get_if<Object>(&doc.value);
  if ((array && !array->empty()) || (mapping && !mapping->empty())) {
    if (depth) {
      writer.Put('\n');
    }
    if (array) {
      for (const auto &child : *array) {
        writer.Spaces(depth * 2);
        writer.Put('-');
        Emit(writer, child, depth + 1);
      }
    } else {
      for (const auto &[key, child] : *mapping) {
        writer.Spaces(depth * 2);
        writer.Quote(key, format);
        writer.Put(':');
        Emit(writer, child, depth + 1);
      }
    }
    return;
  }
  if (depth) {
    writer.Put(' ');
  }
  if (array || mapping) {
    writer.Append(array ? "[]" : "{}");
  } else {
    writer.Scalar(doc, format);
  }
  writer.Put('\n');
}
} // namespace

Document ReadYaml(Parser &parser) {
  for (std::size_t i = 0; i < parser.input.size(); ++i) {
    const auto ch = static_cast<unsigned char>(parser.input[i]);
    if ((ch < 32 && !Space(parser.input[i]) && !Break(parser.input[i])) || ch == 127) {
      parser.Fail("invalid YAML control character", ErrorCode::InvalidData, i);
    }
  }
  Yaml yaml{ parser };
  yaml.Next();
  if (yaml.Marker("---")) {
    parser.pos += 3;
    yaml.FinishLine();
  }
  if (parser.End()) {
    parser.Count(0);
    return {};
  }
  auto result = yaml.Block(0);
  if (yaml.Marker("...")) {
    parser.pos += 3;
    yaml.FinishLine();
  }
  if (!parser.End()) {
    parser.Fail("inconsistent indentation or extra document");
  }
  return result;
}

void WriteYaml(Writer &writer, const Document &document) {
  Emit(writer, document, 0);
}
} // namespace dune::detail::codec

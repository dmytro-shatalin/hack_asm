//
// Created by dshatalin on 10/15/26.
//

#include "parser.hpp"
#include "lexer.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace hack_asm;

auto to_string(auto first, auto last) -> std::string {
  return std::ranges::to<std::string>(
      std::ranges::subrange(first, last) |
      std::views::transform([](std::byte b) { return static_cast<char>(b); }));
}

auto error(std::string msg, const uint16_t l = 0) -> diagnostic {
  return diagnostic{.level = severity::error, .line = l, .msg = std::move(msg)};
}

auto is_boundary(const token &t) -> bool {
  return t.type == token_type::newline || t.type == token_type::end;
}

} // namespace

namespace hack_asm {

class parser::impl {
  std::vector<std::byte> bfr_;
  std::vector<token> tokens_;
  std::size_t pos_{0};

public:
  explicit impl(std::vector<std::byte> buffer);

  impl(const impl &) = delete;

  impl(impl &&) noexcept = default;

  impl &operator=(const impl &) = delete;

  impl &operator=(impl &&) = default;

  void reset();

  auto parse() -> std::expected<std::vector<statement>, diagnostic>;

private:
  auto lex_all() -> std::optional<diagnostic>;

  auto parse_inst_a(std::vector<statement> &out) -> std::optional<diagnostic>;

  auto parse_inst_c(std::vector<statement> &out) -> std::optional<diagnostic>;

  auto parse_label(std::vector<statement> &out) -> std::optional<diagnostic>;

  auto parse_jump_macro(std::vector<statement> &out)
      -> std::optional<diagnostic>;

  auto peek(const size_t k = 0) const -> const token &;

  auto at(token_type t, const size_t k = 0) const -> bool;

  auto at_word(std::string_view w, const size_t k = 0) const -> bool;

  auto take() -> const token &;

  auto expect(token_type t, const size_t k = 0) -> std::optional<const token &>;

  auto expect_word(std::string_view w, const size_t k = 0)
      -> std::optional<const token &>;

  auto either(token_type l, token_type r, const size_t k = 0)
      -> std::optional<const token &>;

  auto expect_boundaries() -> std::optional<diagnostic>;
};

// parse_base

parser::parser(std::vector<std::byte> buffer)
    : pimpl_(std::make_unique<impl>(std::move(buffer))) {}

parser::~parser() = default;

parser::parser(parser &&) noexcept = default;

parser &parser::operator=(parser &&) noexcept = default;

void parser::reset() const { this->pimpl_->reset(); }

auto parser::parse() const
    -> std::expected<std::vector<statement>, diagnostic> {
  return this->pimpl_->parse();
}

// parser::impl

parser::impl::impl(std::vector<std::byte> buffer) : bfr_(std::move(buffer)) {}

void parser::impl::reset() {
  tokens_.clear();
  pos_ = 0;
}

auto parser::impl::parse()
    -> std::expected<std::vector<statement>, diagnostic> {
  this->reset();

  if (auto err = lex_all(); err) {
    return std::unexpected(err.value());
  }

  std::vector<statement> stmts;
  while (pos_ < tokens_.size()) {
    const auto t = tokens_[pos_];
    switch (t.type) {
    case hack_asm::token_type::at: {
      if (auto err = parse_inst_a(stmts); err) {
        return std::unexpected(err.value());
      }
      continue;
    }
    case hack_asm::token_type::ident:
      if (at_word("JUMP")) {
        if (auto err = parse_jump_macro(stmts); err) {
          return std::unexpected(err.value());
        }
        continue;
      }
      // fall through
    case hack_asm::token_type::number:
      // fall through
    case hack_asm::token_type::symbol: {
      if (auto err = parse_inst_c(stmts); err) {
        return std::unexpected(err.value());
      }
      continue;
    }
    case hack_asm::token_type::lparen: {
      if (auto err = parse_label(stmts); err) {
        return std::unexpected(err.value());
      }
      continue;
    }
    default:
      return std::unexpected(error("unexpected symbol", t.line));
    }
  }

  return stmts;
}

auto parser::impl::lex_all() -> std::optional<diagnostic> {
  lexer lex{bfr_};

  while (true) {
    const auto t = lex.next();
    if (t.type == token_type::end) {
      break;
    }
    if (t.type == token_type::error) {
      return error(t.text, t.line);
    }
    if (t.type == token_type::comment || t.type == token_type::block_comment) {
      continue;
    }
    tokens_.push_back(std::move(t));
  }

  return std::nullopt;
}

auto parser::impl::parse_inst_a(std::vector<statement> &out)
    -> std::optional<diagnostic> {
  const auto line = peek().line;

  if (!expect(token_type::at)) {
    return diagnostic{
        .level = severity::error, .line = peek().line, .msg = "invalid symbol"};
  }

  const auto target = either(token_type::ident, token_type::number);
  if (!target.has_value()) {
    return diagnostic{
        .level = severity::error, .line = line, .msg = "invalid target"};
  }

  out.push_back(inst_a_stmt{.target = target->text, .line = line});
  return expect_boundaries();
}

auto parser::impl::parse_inst_c(std::vector<statement> &out)
    -> std::optional<diagnostic> {
  const auto line = peek().line;

  inst_c_stmt stmt;
  if (at(token_type::ident) && at(token_type::equal, 1)) {
    stmt.dest = take().text;
    take();
  }

  std::optional<std::string> index;
  while (!at(token_type::semicolon) && !is_boundary(peek())) {
    if (at_word("M") && at(token_type::lbracket, 1)) {
      take();
      take();
      const auto idx = either(token_type::ident, token_type::number);
      if (!idx.has_value()) {
        return error("invalid index", line);
      }
      index = std::move(idx->text);
      if (expect(token_type::rbracket)) {
        return error("expected closing bracket", line);
      }
      stmt.comp += "M";
      continue;
    }
    stmt.comp += take().text;
  }

  if (at(token_type::semicolon)) {
    const auto j = expect(token_type::ident);
    if (!j.has_value()) {
      return error("invalid jump", line);
    }
    stmt.jump = j->text;
  }

  if (index) {
    out.push_back(inst_a_stmt{.target = index.value(), .line = line});
  }

  out.push_back(std::move(stmt));
  return expect_boundaries();
}

auto parser::impl::parse_label(std::vector<statement> &out)
    -> std::optional<diagnostic> {
  const auto line = peek().line;

  if (!expect(token_type::lparen)) {
    return error("invalid symbol", line);
  }

  const auto name = either(token_type::ident, token_type::number);
  if (!name.has_value()) {
    return error("invalid label name", line);
  }

  if (!expect(token_type::rparen).has_value()) {
    return error("expected closing parentheses", line);
  }

  out.push_back(label_stmt{.name = name->text, .line = line});
  return expect_boundaries();
}

auto parser::impl::parse_jump_macro(std::vector<statement> &out)
    -> std::optional<diagnostic> {
  const auto tok = take();
  if (tok.text == "JUMP") {
    const auto target = either(token_type::ident, token_type::number);
    if (!target.has_value()) {
      return error("invalid target", peek().line);
    }
    out.push_back(inst_a_stmt{.target = target->text, .line = tok.line});
    out.push_back(
        inst_c_stmt{.dest = "", .comp = "0", .jump = "JMP", .line = tok.line});
    return expect_boundaries();
  } else if (tok.text == "JMP") {
    out.push_back(
        inst_c_stmt{.dest = "", .comp = "0", .jump = "JMP", .line = tok.line});
    return expect_boundaries();
  }
  return error("invalid symbol", tok.line);
}

auto parser::impl::peek(const size_t k) const -> const token & {
  const auto i = pos_ + k;
  return i < tokens_.size() ? tokens_[i] : tokens_.back();
}

auto parser::impl::at(token_type t, const size_t k) const -> bool {
  return peek(k).type == t;
}

auto parser::impl::at_word(std::string_view w, const size_t k) const -> bool {
  return peek(k).type == token_type::ident && peek(k).text == w;
}

auto parser::impl::take() -> const token & {
  if (pos_ == tokens_.size() - 1) {
    return tokens_.back();
  }
  return tokens_.at(pos_++);
}

auto parser::impl::expect(token_type t, const size_t k)
    -> std::optional<const token &> {
  if (!at(t, k)) {
    return std::nullopt;
  }
  return take();
}

auto parser::impl::expect_word(std::string_view w, const size_t k)
    -> std::optional<const token &> {
  if (!at_word(w, k)) {
    return std::nullopt;
  }
  return take();
}

auto parser::impl::either(token_type l, token_type r, const size_t k)
    -> std::optional<const token &> {
  if (!at(l, k) && !at(r, k)) {
    return std::nullopt;
  }
  return take();
}

auto parser::impl::expect_boundaries() -> std::optional<diagnostic> {
  while (pos_ < tokens_.size()) {
    auto t = take();
    if (t.type == token_type::comment || t.type == token_type::block_comment) {
      continue;
    }
    if (is_boundary(t)) {
      return std::nullopt;
    }
    return error("expected end of statement", t.line);
  }
  return error("unexpected end of file");
}

} // namespace hack_asm

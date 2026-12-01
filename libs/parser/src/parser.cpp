//
// Created by dshatalin on 10/15/26.
//

#include "parser.hpp"
#include "lexer.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <queue>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace hack_asm;

auto error(std::string msg, const uint16_t l = 0) -> diagnostic {
  return diagnostic{.level = severity::error, .line = l, .msg = std::move(msg)};
}

auto is_boundary(const token &t) -> bool {
  return t.type == token_type::newline || t.type == token_type::end;
}

} // namespace

namespace hack_asm {

class parser::impl {
  std::vector<std::byte> data_;
  std::vector<token> tokens_;
  std::queue<statement> bfr_;
  std::size_t pos_{0};
  std::optional<diagnostic> err_;

public:
  explicit impl(std::vector<std::byte> buffer);

  impl(const impl &) = delete;

  impl(impl &&) noexcept = default;

  impl &operator=(const impl &) = delete;

  impl &operator=(impl &&) = default;

  void reset();

  auto next() -> std::expected<statement, diagnostic>;

  [[nodiscard]] auto eof() const -> bool;

private:
  auto lex_all() -> std::optional<diagnostic>;

  auto parse_inst_a() -> std::optional<diagnostic>;

  auto parse_inst_c() -> std::optional<diagnostic>;

  auto parse_label() -> std::optional<diagnostic>;

  auto parse_jump_macro() -> std::optional<diagnostic>;

  [[nodiscard]] auto peek(size_t k = 0) const -> const token &;

  [[nodiscard]] auto at(token_type t, size_t k = 0) const -> bool;

  [[nodiscard]] auto at_word(std::string_view w, size_t k = 0) const -> bool;

  auto take() -> const token *;

  auto expect(token_type t, size_t k = 0) -> const token *;

  auto either(token_type l, token_type r, size_t k = 0) -> const token *;

  auto expect_boundaries() -> std::optional<diagnostic>;

  auto pop_buffer() -> std::optional<statement>;
};

// parse_base

parser::parser(std::vector<std::byte> buffer)
    : pimpl_(std::make_unique<impl>(std::move(buffer))) {}

parser::~parser() = default;

parser::parser(parser &&) noexcept = default;

parser &parser::operator=(parser &&) noexcept = default;

void parser::reset() const { this->pimpl_->reset(); }

auto parser::next() const -> std::expected<statement, diagnostic> {
  return this->pimpl_->next();
}

auto parser::parse() const
    -> std::expected<std::vector<statement>, diagnostic> {
  pimpl_->reset();

  std::vector<statement> stmts;
  while (!pimpl_->eof()) {
    auto stmt = pimpl_->next();
    if (!stmt) {
      return std::unexpected(stmt.error());
    }
    stmts.emplace_back(stmt.value());
  }
  return stmts;
}

auto parser::eof() const -> bool {
  return pimpl_->eof();
}

// parser::impl

parser::impl::impl(std::vector<std::byte> buffer) : data_(std::move(buffer)) {
  err_ = lex_all();
}

void parser::impl::reset() {
  tokens_.clear();
  pos_ = 0;
  err_ = lex_all();
}

auto parser::impl::next() -> std::expected<statement, diagnostic> {
  if (eof()) {
    return std::unexpected(error("end of file"));
  }
  if (!bfr_.empty()) {
    if (auto stmt = pop_buffer(); stmt.has_value()) {
      return stmt.value();
    }
  }
  const auto t = tokens_[pos_];
  switch (t.type) {
  case token_type::at: {
    if (auto err = parse_inst_a(); err) {
      return std::unexpected(err.value());
    }
    return pop_buffer().value();
  }
  case token_type::ident:
    if (at_word("JUMP")) {
      if (auto err = parse_jump_macro(); err) {
        return std::unexpected(err.value());
      }
      return pop_buffer().value();
    }
    // fall through
  case token_type::number:
    // fall through
  case token_type::symbol: {
    if (auto err = parse_inst_c(); err) {
      return std::unexpected(err.value());
    }
    return pop_buffer().value();
  }
  case token_type::lparen: {
    if (auto err = parse_label(); err) {
      return std::unexpected(err.value());
    }
    return pop_buffer().value();
  }
  default:
    return std::unexpected(error("unexpected symbol", t.line));
  }
}

auto parser::impl::lex_all() -> std::optional<diagnostic> {
  lexer lex{data_};

  while (true) {
    auto t = lex.next();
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

auto parser::impl::eof() const -> bool { return pos_ >= tokens_.size(); }

auto parser::impl::parse_inst_a() -> std::optional<diagnostic> {
  const auto line = peek().line;

  if (!expect(token_type::at)) {
    return error("invalid symbol", line);
  }

  const auto target = either(token_type::ident, token_type::number);
  if (!target) {
    return error("invalid target", line);
  }

  bfr_.emplace(a_text{.target = target->text, .line = line});
  return expect_boundaries();
}

auto parser::impl::parse_inst_c() -> std::optional<diagnostic> {
  const auto line = peek().line;

  c_text stmt;
  if (at(token_type::ident) && at(token_type::equal, 1)) {
    stmt.dest = take()->text;
    take();
  }

  std::optional<std::string> index;
  while (!at(token_type::semicolon) && !is_boundary(peek())) {
    if (at_word("M") && at(token_type::lbracket, 1)) {
      take();
      take();
      const auto idx = either(token_type::ident, token_type::number);
      if (!idx) {
        return error("invalid index", line);
      }
      index = idx->text;
      if (expect(token_type::rbracket)) {
        return error("expected closing bracket", line);
      }
      stmt.comp += 'M';
      continue;
    }
    stmt.comp += take()->text;
  }

  if (at(token_type::semicolon)) {
    const auto j = expect(token_type::ident);
    if (!j) {
      return error("invalid jump", line);
    }
    stmt.jump = j->text;
  }

  if (index) {
    bfr_.emplace(a_text{.target = index.value(), .line = line});
  }

  bfr_.emplace(std::move(stmt));
  return expect_boundaries();
}

auto parser::impl::parse_label() -> std::optional<diagnostic> {
  const auto line = peek().line;

  if (!expect(token_type::lparen)) {
    return error("invalid symbol", line);
  }

  const auto name = either(token_type::ident, token_type::number);
  if (!name) {
    return error("invalid label name", line);
  }

  if (!expect(token_type::rparen)) {
    return error("expected closing parentheses", line);
  }

  bfr_.emplace(label_text{.name = name->text, .line = line});
  return expect_boundaries();
}

auto parser::impl::parse_jump_macro() -> std::optional<diagnostic> {
  const auto tok = take();
  if (tok->text == "JUMP") {
    const auto target = either(token_type::ident, token_type::number);
    if (!target) {
      return error("invalid target", peek().line);
    }
    bfr_.emplace(a_text{.target = target->text, .line = tok->line});
    bfr_.emplace(
        c_text{.dest = "", .comp = "0", .jump = "JMP", .line = tok->line});
    return expect_boundaries();
  }
  if (tok->text == "JMP") {
    bfr_.emplace(
        c_text{.dest = "", .comp = "0", .jump = "JMP", .line = tok->line});
    return expect_boundaries();
  }
  return error("invalid symbol", tok->line);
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

auto parser::impl::take() -> const token * {
  if (pos_ == tokens_.size() - 1) {
    return &tokens_.back();
  }
  return &tokens_.at(pos_++);
}

auto parser::impl::expect(const token_type t, const size_t k) -> const token * {
  if (!at(t, k)) {
    return nullptr;
  }
  return take();
}

auto parser::impl::either(const token_type l, const token_type r,
                          const size_t k) -> const token * {
  if (!at(l, k) && !at(r, k)) {
    return nullptr;
  }
  return take();
}

auto parser::impl::expect_boundaries() -> std::optional<diagnostic> {
  while (pos_ < tokens_.size()) {
    const auto t = take();
    if (t->type == token_type::comment ||
        t->type == token_type::block_comment) {
      continue;
    }
    if (is_boundary(*t)) {
      return std::nullopt;
    }
    return error("expected end of statement", t->line);
  }
  return error("unexpected end of file");
}

auto parser::impl::pop_buffer() -> std::optional<statement> {
  if (bfr_.empty()) {
    return std::nullopt;
  }
  auto stmt = bfr_.front();
  bfr_.pop();
  return stmt;
}

} // namespace hack_asm

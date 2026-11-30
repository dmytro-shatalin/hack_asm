//
// Created by dshatalin on 11/30/26.
//

#include "lexer.hpp"

#include <optional>
#include <tuple>

namespace {

using namespace hack_asm;

enum class comment_parse_st : std::uint8_t { start, single, block, end };

template <bool Advance>
auto exit(const token_type t, std::string str, const uint16_t l)
    -> std::tuple<std::optional<token>, bool> {
  return std::make_tuple(token{.type = t, .text = std::move(str), .line = l},
                         Advance);
}

template <bool Advance>
auto exit(const token_type t) -> std::tuple<std::optional<token>, bool> {
  return exit<Advance>(t, "", 0);
}

auto error(std::string str, const uint16_t l)
    -> std::tuple<std::optional<token>, bool> {
  return std::make_tuple(
      token{.type = token_type::error, .text = std::move(str), .line = l},
      false);
}

auto skip() -> std::tuple<std::optional<token>, bool> {
  return std::make_tuple(std::nullopt, true);
}

auto parse_ident_state(const std::uint16_t line) {
  return [l = line, str = std::string{}](
             const char b) mutable -> std::tuple<std::optional<token>, bool> {
    if (std::isalpha(b) || b == '_') {
      str.push_back(b);
      return skip();
    }
    return exit<false>(token_type::ident, std::move(str), l);
  };
}

auto parse_number_state(const std::uint16_t line) {
  return [l = line, str = std::string{}](
             const char b) mutable -> std::tuple<std::optional<token>, bool> {
    if (std::isdigit(b)) {
      str.push_back(b);
      return skip();
    }
    return exit<false>(token_type::number, std::move(str), l);
  };
}

auto parse_comment_state(const std::uint16_t line) {
  return [l = line, st = comment_parse_st::start](
             const char b) mutable -> std::tuple<std::optional<token>, bool> {
    switch (st) {
    case comment_parse_st::start:
      if (b == '/') {
        st = comment_parse_st::single;
      } else if (b == '*') {
        st = comment_parse_st::block;
      } else {
        return error("invalid character", l);
      }
      return skip();
    case comment_parse_st::single:
      if (b == '\n') {
        return exit<false>(token_type::comment);
      }
      return skip();
    case comment_parse_st::block:
      if (b == '*') {
        st = comment_parse_st::end;
      }
      return skip();
    case comment_parse_st::end:
      if (b == '/') {
        return exit<true>(token_type::block_comment);
      }
      if (b == '*') {
        return skip();
      }
      st = comment_parse_st::block;
      return skip();
    }
    return error("internal error", 0);
  };
}

auto can_skip(const char b) -> bool {
  return b == ' ' || b == '\t' || b == '\r';
}

} // namespace

namespace hack_asm {

auto lexer::next() -> token {
  if (bfr_.empty()) {
    return token{.type = token_type::end};
  }
  while (off_ < bfr_.size()) {
    const auto b = next_byte();
    auto [token, advance] = parse_token(b);
    if (advance) {
      ++off_;
    }
    if (b == '\n') {
      ++l_;
    }
    if (token.has_value()) {
      return token.value();
    }
  }
  if (st_) {
    if (auto [t, _] = st_(EOF); t.has_value()) {
      return t.value();
    }
  }
  return token{.type = token_type::end};
}

void lexer::reset() {
  off_ = 0;
  l_ = 0;
}

auto lexer::next_byte() -> char {
  if (bfr_.empty()) {
    return EOF;
  }
  if (off_ >= bfr_.empty()) {
    return static_cast<char>(bfr_[bfr_.size() - 1]);
  }
  return static_cast<char>(bfr_[off_]);
}

auto lexer::parse_token(const char b)
    -> std::tuple<std::optional<token>, bool> {
  if (st_) {
    if (auto tup = st_(b); get<0>(tup).has_value()) {
      st_ = nullptr;
      return tup;
    }
  }

  if (can_skip(b)) {
    return std::make_tuple(std::nullopt, true);
  }

  if (std::isalpha(b) || b == '_') {
    st_ = parse_ident_state(l_);
    return st_(b);
  }
  if (std::isdigit(b)) {
    st_ = parse_number_state(l_);
    return st_(b);
  }

  switch (b) {
  case '@':
    return std::make_tuple(token{.type = token_type::at, .line = l_}, true);
  case '/':
    st_ = parse_comment_state(l_);
    return std::make_tuple(std::nullopt, true);
  case '=':
    return std::make_tuple(token{.type = token_type::equal, .line = l_}, true);
  case '+':
  case '-':
  case '&':
  case '|':
    return std::make_tuple(token{.type = token_type::symbol,
                                 .text = std::string(1, b),
                                 .line = l_},
                           true);
  case ';':
    return std::make_tuple(token{.type = token_type::semicolon, .line = l_},
                           true);
  case '(':
    return std::make_tuple(token{.type = token_type::lparen, .line = l_}, true);
  case ')':
    return std::make_tuple(token{.type = token_type::rparen, .line = l_}, true);
  case '[':
    return std::make_tuple(token{.type = token_type::lbracket, .line = l_},
                           true);
  case ']':
    return std::make_tuple(token{.type = token_type::rbracket, .line = l_},
                           true);
  case '\n':
    return std::make_tuple(token{.type = token_type::newline, .line = l_},
                           true);
  case EOF:
    return std::make_tuple(token{.type = token_type::end, .line = l_}, true);
  default:
    return std::make_tuple(std::nullopt, true);
  }
}

} // namespace hack_asm

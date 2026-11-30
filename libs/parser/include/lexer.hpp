//
// Created by dshatalin on 11/30/26.
//

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace hack_asm {

enum class token_type : std::uint8_t {
  at,
  ident,
  number,
  comment,
  block_comment,
  equal,
  symbol,
  semicolon,
  lparen,
  rparen,
  lbracket,
  rbracket,
  newline,
  end,
  error
};

struct token {
  token_type type;
  std::string text{};
  std::uint16_t line{0};
};

class lexer {
  std::vector<std::byte> bfr_;
  std::size_t off_{0};
  std::uint16_t l_{0};
  std::function<std::tuple<std::optional<token>, bool>(char)> st_{nullptr};

public:
  explicit lexer(std::vector<std::byte> buffer) : bfr_(std::move(buffer)) {}

  auto next() -> token;

  void reset();

private:
  auto next_byte() -> char;

  auto parse_token(char b) -> std::tuple<std::optional<token>, bool>;
};

} // namespace hack_asm

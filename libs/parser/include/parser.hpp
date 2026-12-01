//
// Created by dshatalin on 10/15/26.
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace hack_asm {
enum class state : uint8_t {
  scan_continue,
  scan_begin_a_instruction,
  scan_begin_c_instruction,
  scan_end_instruction,
  scan_begin_label,
  scan_end_label,
  scan_skip_space,
  scan_end,
  scan_error,
};

enum class severity : uint8_t { weak_warning, warning, error };

struct diagnostic {
  severity level;
  std::size_t line;
  std::string msg;
};

struct a_text {
  std::string target;
  std::uint16_t line;
};

struct c_text {
  std::string dest;
  std::string comp;
  std::string jump;
  std::uint16_t line;
};

struct label_text {
  std::string name;
  std::uint16_t line;
};

using statement = std::variant<a_text, c_text, label_text>;

struct parse_result {
  std::vector<statement> stmts_;
  std::vector<diagnostic> wrns_;

  [[nodiscard]] bool has_warnings() const { return !wrns_.empty(); }
};

class parse_error : public std::runtime_error {
  hack_asm::diagnostic diagnostic_;
  std::string path_;

public:
  explicit parse_error(std::string path, hack_asm::diagnostic d)
      : std::runtime_error{
            std::format("parse error at line {}: {}", d.line, d.msg)},
        diagnostic_{std::move(d)}, path_(std::move(path)) {}

  [[nodiscard]] const hack_asm::diagnostic &diagnostic() const noexcept {
    return diagnostic_;
  }

  [[nodiscard]] std::string path() const noexcept { return path_; }
};

class parser {
  class impl;
  std::unique_ptr<impl> pimpl_;

public:
  // Constructors
  explicit parser(std::vector<std::byte> buffer);

  ~parser();

  parser(parser &) = delete;

  parser(parser &&) noexcept;

  // Operators
  parser &operator=(parser &) = delete;

  parser &operator=(parser &&) noexcept;

  void reset() const;

  [[nodiscard]] auto next() const -> std::expected<statement, diagnostic>;

  [[nodiscard]] auto parse() const -> std::expected<std::vector<statement>, diagnostic>;

  [[nodiscard]] auto eof() const -> bool;
};
} // namespace hack_asm

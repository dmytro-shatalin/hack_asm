//
// Created by dshatalin on 10/15/26.
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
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

struct a_instruction {
  std::uint16_t target{0};
  std::uint16_t line{0};
};

struct c_instruction {
  std::uint8_t dest{0};
  std::uint8_t comp{0};
  std::uint8_t jump{0};
  std::string mnemonic{""};
  std::uint16_t line{0};
};

using instruction_t = std::variant<a_instruction, c_instruction>;

struct parse_result {
  std::vector<instruction_t> instructions_;
  std::vector<diagnostic> warnings_;

  [[nodiscard]] bool has_warnings() const { return !warnings_.empty(); }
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

class scanner {
  class impl;

  std::unique_ptr<impl> pimpl_;

public:
  // Constructors
  scanner();

  ~scanner();

  scanner(scanner &) = delete;

  scanner(scanner &&) noexcept;

  // Operators
  scanner &operator=(scanner &) = delete;

  scanner &operator=(scanner &&) noexcept;

  void reset() const;

  [[nodiscard]] auto feed(std::byte c) const -> state;

  [[nodiscard]] auto eof() const -> state;

  [[nodiscard]] auto instruction() const -> std::uint16_t;

  [[nodiscard]] auto line() const -> std::uint16_t;

  [[nodiscard]] auto last_diagnostic() const
      -> const std::optional<diagnostic> &;

  void reset_diagnostic() const;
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

  [[nodiscard]] auto parse() const -> std::expected<parse_result, diagnostic>;
};
} // namespace hack_asm

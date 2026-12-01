//
// Created by dshatalin on 10/25/26.
//

#pragma once

#include "output_format.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace hack_asm {

struct a_inst {
  std::uint16_t target{0};
  std::uint16_t line{0};
};

struct c_inst {
  std::uint8_t dest{0};
  std::uint8_t comp{0};
  std::uint8_t jump{0};
  std::string mnemonic{""};
  std::uint16_t line{0};
};

using instruction = std::variant<a_inst, c_inst>;

template <output_format Format> struct encoder;

template <> struct encoder<output_format::binary> {
  auto operator()(std::span<const instruction> s) const
      -> std::vector<std::byte>;
};

template <> struct encoder<output_format::listing> {
  auto operator()(std::span<const instruction> s) const
      -> std::vector<std::byte>;
};

template <> struct encoder<output_format::symbolic> {
  auto operator()(std::span<const instruction> s) const
      -> std::vector<std::byte>;
};

} // namespace hack_asm

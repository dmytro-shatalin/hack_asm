//
// Created by dshatalin on 10/25/26.
//

#pragma once

#include "output_format.hpp"
#include "parser.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace hack_asm {

template <output_format Format> struct encoder;

template <> struct encoder<output_format::binary> {
  auto operator()(std::span<const instruction_t> s) const -> std::vector<std::byte>;
};

template <> struct encoder<output_format::listing> {
  auto operator()(std::span<const instruction_t> s) const -> std::vector<std::byte>;
};

template <> struct encoder<output_format::symbolic> {
  auto operator()(std::span<const instruction_t> s) const -> std::vector<std::byte>;
};

} // namespace hack_asm

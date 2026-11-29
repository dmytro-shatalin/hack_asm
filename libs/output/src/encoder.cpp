#include "encoder.hpp"
#include "output_format.hpp"
#include "parser.hpp"
#include <cstddef>
#include <cstdint>
#include <format>
#include <string_view>
#include <variant>
#include <vector>

namespace {

#ifdef _WIN32
constexpr std::string_view NEW_LINE = "\r\n";
#else
constexpr std::string_view NEW_LINE = "\n";
#endif

template <class... Ts> struct overloaded : Ts... {
  using Ts::operator()...;
};

template <std::uint16_t Mask> inline auto shift(std::uint16_t i, int s) {
  if (s > 0)
    return (i << std::abs(s)) & Mask;
  else if (s < 0)
    return (i >> std::abs(s)) & Mask;
  return i & Mask;
}

} // namespace

namespace hack_asm {

auto encoder<output_format::binary>::operator()(
    const std::span<const instruction_t> s) const -> std::vector<std::byte> {
  std::vector<std::byte> encoded;

  for (auto const &i : s) {
    std::visit(overloaded{
                   [&](const a_instruction &inst) mutable {
                     encoded.push_back(
                         static_cast<std::byte>(shift<0xff>(inst.target, -8)));
                     encoded.push_back(
                         static_cast<std::byte>(shift<0xff>(inst.target, 0)));
                   },
                   [&](const c_instruction &inst) mutable {
                     encoded.push_back(static_cast<std::byte>(
                         shift<0xe0>(0b111, 5) | shift<0x1f>(inst.comp, -2)));
                     encoded.push_back(static_cast<std::byte>(
                         shift<0xc0>(inst.comp, 6) | shift<0x38>(inst.dest, 3) |
                         shift<0x7>(inst.jump, 0)));
                   },
               },
               i);
  }

  return encoded;
}

auto encoder<output_format::listing>::operator()(
    std::span<const instruction_t> s) const -> std::vector<std::byte> {
  std::vector<std::byte> encoded;

  size_t addr{0};
  for (auto const &i : s) {
    std::visit(overloaded{
                   [&](const a_instruction &inst) mutable {
                     auto str = std::format("{:6d}\t{:015b}\t{:016b}\t\t@{}",
                                            inst.line, addr++, inst.target,
                                            inst.target);
                     str.append(NEW_LINE);
                     for (auto b : str) {
                       encoded.push_back(static_cast<std::byte>(b));
                     }
                   },
                   [&](const c_instruction &inst) mutable {
                     uint16_t bits = shift<0xe000>(0b111, 13) |
                                     shift<0x1fc0>(inst.comp, 6) |
                                     shift<0x38>(inst.dest, 3) |
                                     shift<0x7>(inst.jump, 0);
                     auto str =
                         std::format("{:6d}\t{:015b}\t{:016b}\t\t{:s}",
                                     inst.line, addr++, bits, inst.mnemonic);
                     str.append(NEW_LINE);
                     for (auto b : str) {
                       encoded.push_back(static_cast<std::byte>(b));
                     }
                   },
               },
               i);
  }

  return encoded;
}

auto encoder<output_format::symbolic>::operator()(
    std::span<const instruction_t> const s) const -> std::vector<std::byte> {
  std::vector<std::byte> encoded;

  for (auto const &i : s) {
    std::visit(overloaded{
                   [&](const a_instruction &inst) mutable {
                     std::string str{"@" + std::to_string(inst.target)};
                     str.append(NEW_LINE);
                     for (auto b : str) {
                       encoded.push_back(static_cast<std::byte>(b));
                     }
                   },
                   [&](const c_instruction &inst) mutable {
                     std::string str{inst.mnemonic};
                     str.append(NEW_LINE);
                     for (auto b : str) {
                       encoded.push_back(static_cast<std::byte>(b));
                     }
                   },
               },
               i);
  }

  return encoded;
}

} // namespace hack_asm

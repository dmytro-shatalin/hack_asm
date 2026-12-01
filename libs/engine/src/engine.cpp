//
// Created by dshatalin on 10/25/26.
//

#include "engine.hpp"
#include "diagnostic_report.hpp"
#include "encoder.hpp"
#include "output_format.hpp"
#include "parser.hpp"
#include "writer.hpp"

#include "threadlib/thread_pool.h"
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <print>
#include <queue>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace hack_asm;

namespace fs = std::filesystem;

const std::unordered_map<std::string, std::uint16_t> default_labels{
    {"R0", 0},   {"R1", 1},         {"R2", 2},      {"R3", 3},   {"R4", 4},
    {"R5", 5},   {"R6", 6},         {"R7", 7},      {"R8", 8},   {"R9", 9},
    {"R10", 10}, {"R11", 11},       {"R12", 12},    {"R13", 13}, {"R14", 14},
    {"R15", 15}, {"SCREEN", 16384}, {"KBD", 24576}, {"SP", 0},   {"LCL", 1},
    {"ARG", 2},  {"THIS", 3},       {"THAT", 4}};

const std::unordered_map<std::string, std::uint8_t> comp_lut{
    {"0", 0b0101010},   {"1", 0b0111111},   {"-1", 0b0111010},
    {"D", 0b0001100},   {"A", 0b0110000},   {"M", 0b1110000},
    {"!D", 0b0001101},  {"!A", 0b0110001},  {"!M", 0b1110001},
    {"-D", 0b0001111},  {"-A", 0b0110011},  {"-M", 0b1110011},
    {"D+1", 0b0011111}, {"A+1", 0b0110111}, {"M+1", 0b1110111},
    {"D-1", 0b0001110}, {"A-1", 0b0110010}, {"M-1", 0b1110010},
    {"D+A", 0b0000010}, {"D+M", 0b1000010}, {"D-A", 0b0010011},
    {"D-M", 0b1010011}, {"A-D", 0b0000111}, {"M-D", 0b1000111},
    {"D&A", 0b0000000}, {"D&M", 0b1000000}, {"D|A", 0b0010101},
    {"D|M", 0b1010101},
};

const std::unordered_map<std::string, uint8_t> jump_lut{
    {"null", 0b000}, {"JGT", 0b001}, {"JEQ", 0b010}, {"JGE", 0b011},
    {"JLT", 0b100},  {"JNE", 0b101}, {"JLE", 0b110}, {"JMP", 0b111},
};

struct parse_result {
  std::vector<instruction> instructions;
  std::vector<diagnostic> wrns;

  [[nodiscard]] bool has_warnings() const { return !wrns.empty(); }
};

auto read_source_lines(const fs::path &path) -> std::vector<std::string> {
  std::ifstream file{path};
  std::vector<std::string> lines;
  std::string line;

  while (std::getline(file, line)) {
    if (line.ends_with('\r')) {
      line.pop_back();
    }
    lines.push_back(std::move(line));
  }

  return lines;
}

class path_resolver {
  std::string ext_;
  bool r_;

public:
  explicit path_resolver(std::string_view ext, bool recur)
      : ext_(ext.starts_with('.') ? ext : "." + std::string(ext)), r_(recur) {}

  [[nodiscard]] auto resolve(std::span<std::string> inputs)
      -> std::expected<std::vector<fs::path>, std::error_code> {
    std::vector<fs::path> paths;
    for (const auto &p : inputs) {
      if (auto ec = resolve_paths(p, paths); ec) {
        return std::unexpected(ec);
      }
    }
    return paths;
  }

private:
  [[nodiscard]] auto is_acceptable(const fs::path &p) const -> bool {
    return p.extension().string() == ext_;
  }

  auto resolve_paths(std::string_view p, std::vector<fs::path> &paths) const
      -> std::error_code {
    std::error_code ec;

    fs::path path{p};
    if (!fs::exists(path, ec)) {
      return ec ? ec
                : std::make_error_code(std::errc::no_such_file_or_directory);
    }

    if (!fs::is_directory(path, ec)) {
      if (ec) {
        return ec;
      }
      if (!is_acceptable(path)) {
        return {};
      }
      paths.push_back(std::move(path));
      return {};
    }

    std::queue<fs::path> dirs{{path}};
    while (!dirs.empty()) {
      auto dir = dirs.front();
      dirs.pop();
      for (const auto &e : fs::directory_iterator{dir}) {
        if (e.is_directory(ec) && r_) {
          dirs.push(e);
          continue;
        }
        if (ec) {
          return ec;
        }
        if (is_acceptable(e)) {
          paths.push_back(e);
        }
      }
    }

    return {};
  };
};

auto to_diagnostic(const std::exception &e) -> diagnostic {
  return diagnostic{.level = severity::error, .line = 0, .msg = e.what()};
}

struct file_result {
  std::filesystem::path ipath;
  std::string opath;
  std::optional<parse_result> parsed;
  std::optional<diagnostic> error;

  [[nodiscard]] bool has_diagnostics() const {
    return error.has_value() || (parsed.has_value() && parsed->has_warnings());
  }
};

auto make_job(const std::filesystem::path &p, const std::string_view odir,
              const std::string_view ext) {
  const auto ipath = std::filesystem::absolute(p).lexically_normal();

  const auto opath = odir.empty() ? p : fs::path(odir) / p.filename();
  std::string output = (opath.parent_path() / opath.stem()).string();
  output += ext;

  return [ipath, path = p,
          output = std::move(output)](std::stop_token) mutable -> file_result {
    try {
      std::ifstream file{path, std::ios::binary};
      if (!file) {
        throw std::runtime_error{"failed to open file: " + ipath.string()};
      }

      const auto file_size = std::filesystem::file_size(path);
      std::vector<std::byte> buffer(file_size);

      if (!file.read(reinterpret_cast<char *>(buffer.data()),
                     static_cast<std::streamsize>(file_size))) {
        throw std::runtime_error{"failed to read file: " + ipath.string()};
      }

      parser parser{std::move(buffer)};

      std::vector<statement> stmts;
      while (!parser.eof()) {
        auto parsed = parser.next();
        if (!parsed) {
          return file_result{
              .ipath = ipath,
              .opath = output,
              .parsed = std::nullopt,
              .error = parsed.error(),
          };
        }
        std::visit();
      }
      return file_result{
          .ipath = ipath,
          .opath = output,
          .parsed = std::move(*parsed),
          .error = std::nullopt,
      };
    } catch (std::exception &e) {
      return file_result{
          .ipath = ipath,
          .opath = output,
          .parsed = std::nullopt,
          .error = to_diagnostic(e),
      };
    }
  };
}

auto make_jobs(std::span<std::filesystem::path> ipaths, std::string_view odir,
               std::string_view ext)
    -> std::vector<std::function<file_result(std::stop_token)>> {
  std::vector<std::function<file_result(std::stop_token)>> jobs;
  for (const auto &p : ipaths) {
    jobs.emplace_back(make_job(p, odir, ext));
  }
  return jobs;
}

void report(const file_result &fr, bool quiet) {
  if (quiet) {
    return;
  }
  const auto ip = fr.ipath;
  std::optional<std::vector<std::string>> lines;
  if (fr.error) {
    lines = read_source_lines(ip);
    std::println(
        stderr, "{}",
        hack_asm::diagnostic_report{ip, fr.error.value(), lines.value()}.str());
  }
  if (fr.parsed && fr.parsed->has_warnings()) {
    if (!lines) {
      lines = read_source_lines(ip);
    }
    for (const auto &w : fr.parsed->wrns) {
      std::println(stderr, "{}",
                   hack_asm::diagnostic_report{ip, w, lines.value()}.str());
    }
  }
}

} // namespace

namespace hack_asm {

class assembler::impl {
  threadlib::thread_pool pool_;

  path_resolver resolver_;

  std::vector<std::string> inputs_;

  std::string odir_;

  bool q_{};

public:
  explicit impl(std::vector<std::string> &&in, std::string &&out, uint16_t t,
                bool r, bool q)
      : pool_(t), resolver_(assembler::source_extension, r),
        inputs_(std::move(in)), odir_(std::move(out)), q_(q) {}

  ~impl() { pool_.stop_forced(); }

  impl(impl &) = delete;

  impl(impl &&other) noexcept = default;

  impl &operator=(impl &) = delete;

  impl &operator=(impl &&) noexcept = default;

  template <output_format Format> auto run() -> bool {
    bool failed = false;
    try {
      constexpr auto ext = extention_for<Format>;
      const encoder<Format> encode;

      auto paths = resolver_.resolve(inputs_);
      if (!paths) {
        std::println(stderr, "failed to resolve paths");
        return false;
      }

      std::vector<std::function<file_result(std::stop_token)>> jobs =
          ::make_jobs(paths.value(), odir_, ext);
      auto list = pool_.submit_list(jobs);

      for (const auto results = list.all(); const auto &r : results) {
        ::report(r, q_);
        if (!r.parsed) {
          failed = true;
          continue;
        }
        auto encoded = encode(r.parsed->instructions);
        write_file(r.opath, encoded);
      }
    } catch (std::exception &exc) {
      std::println(stderr, "{}", exc.what(), exc.what());
      failed = true;
    } catch (...) {
      std::println(stderr, "unexpected error");
      failed = true;
    }

    return !failed;
  }
};

assembler::assembler(plan plan)
    : f_(plan.format),
      pimpl_(std::make_unique<impl>(std::move(plan.inputs),
                                    std::move(plan.output_dir), plan.threads,
                                    plan.recursive, plan.quiet)) {};

assembler::~assembler() = default;

assembler::assembler(assembler &&) noexcept = default;

assembler &assembler::operator=(assembler &&) noexcept = default;

auto assembler::run() const -> bool {
  switch (f_) {
  case output_format::binary:
    return pimpl_->run<output_format::binary>();
  case output_format::listing:
    return pimpl_->run<output_format::listing>();
  case output_format::symbolic:
    return pimpl_->run<output_format::symbolic>();
  }
  std::unreachable();
}

} // namespace hack_asm

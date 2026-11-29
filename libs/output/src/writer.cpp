//
// Created by dshatalin on 11/23/26.
//

#include "writer.hpp"
#include <filesystem>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <system_error>

namespace hack_asm {

namespace fs = std::filesystem;

void write_file(fs::path p, std::span<const std::byte> bytes) {
  std::error_code ec;

  if (p.has_parent_path()) {
    const auto parent_path = p.parent_path();
    fs::create_directories(parent_path, ec);
    if (ec) {
      throw std::runtime_error{"failed to create parent path: " +
                               parent_path.string()};
    }
  }

  std::ofstream file{p, std::ios::binary | std::ios::trunc};
  if (!file) {
    throw std::runtime_error("failed to open file: " + p.string());
  }

  file.write(reinterpret_cast<const char *>(bytes.data()),
             static_cast<std::streamsize>(bytes.size_bytes()));
  if (file.bad()) {
    throw std::runtime_error("failed to write to the file: " + p.string());
  }
  file.close();
}

} // namespace hack_asm

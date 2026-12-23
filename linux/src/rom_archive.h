#pragma once
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace roms {
namespace fs = std::filesystem;
struct NoRom : std::runtime_error { using std::runtime_error::runtime_error; };
bool archived(const fs::path &);
struct Entry {
    fs::path filename;
    std::vector<unsigned char> bytes;
};
Entry unpack(const fs::path &, bool headerOnly = false);
} // namespace roms

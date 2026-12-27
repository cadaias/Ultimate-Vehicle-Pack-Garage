// Adds one case to the shared exact-table gate: an archive that lies inside the pinned data archive.
#pragma once
#include "scoped_gate.hpp"
#include <string>
#include <vector>

namespace ucp::archive::nested {
struct Archive {
    std::string name;
    uint64_t offset=0;                       // start inside the data archive
    std::vector<uint8_t> table;              // complete stored table, read from the pinned file
    std::array<uint8_t,32> table_sha256{};   // what the build found there
    std::array<uint8_t,32> original_sha256{};// the same archive's table in the original file
};
enum class Data : int { not_mounted=0, accepted=1, refused=2 };
// Installs the shared gate with its own single table hook and answers the archives inside the data scope
// first. Every other call reaches the shared gate with the native caller it came from.
Vm6Result install(std::span<const scoped::Config> configs,size_t data_index,std::vector<Archive> archives) noexcept;
// Whether the title's own check took the pinned data archive's table.
Data data_state() noexcept;
} // namespace ucp::archive::nested

// Offline qualification of one owned rebuilt table. This file installs no hook
// and changes no native validation policy. A future adapter must populate every
// prerequisite from its pinned archive and bounded read, not from caller input.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace ucp::archive {
inline constexpr size_t maximum_table_size = 16 * 1024 * 1024;
inline constexpr uintptr_t copied_mount_return_rva = 0x00fa880a;
enum class Ownership { forward_original, exact_owned_candidate };

struct Prerequisites {
    bool title_verified = false;
    bool wrapper_and_body_guards_verified = false;
    // Must mean the whole candidate was hashed through its held read handle,
    // the handle excludes writers/deleters, and the actual native source is
    // tied to that same file identity. An environment path alone is insufficient.
    bool immutable_source_identity_verified = false;
};
struct Observation {
    uintptr_t caller_rva = 0;
    uint32_t mode = 0;
    bool descriptor_readable = false;
    uint8_t descriptor_flags = 0;
    // Exactly the whole stored table read from context+8 before native decrypt.
    // The adapter must read no length until the fixed header matches its pin.
    std::span<const uint8_t> stored_table;
};
struct TablePins {
    std::span<const uint8_t> candidate;
    std::span<const uint8_t> original;
};

inline uint32_t little_u32(std::span<const uint8_t> table, size_t offset) noexcept {
    uint32_t number = 0;
    std::memcpy(&number, table.data() + offset, sizeof(number));
    return number;
}
inline bool valid_stored_table(std::span<const uint8_t> table) noexcept {
    if (table.size() < 64 || table.size() > maximum_table_size) return false;
    return little_u32(table, 0) == 0x52504639 &&
        little_u32(table, 4) == table.size() &&
        little_u32(table, 8) >= 64 && little_u32(table, 8) <= table.size();
}
inline bool exact_bytes(std::span<const uint8_t> a, std::span<const uint8_t> b) noexcept {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}
inline Ownership qualify(const Prerequisites& prerequisites, const TablePins& pins,
                         const Observation& observation) noexcept {
    if (!prerequisites.title_verified || !prerequisites.wrapper_and_body_guards_verified ||
        !prerequisites.immutable_source_identity_verified)
        return Ownership::forward_original;
    // Only the copied DirectStorage mount path has been qualified with these
    // inputs. Ordinary Local's FC2669 caller cannot authorize this gate.
    // In particular mode 1 is base-only, and mode 2 is a later native path with
    // descriptor bit zero already set. Neither can authorize an exception here.
    if (observation.caller_rva != copied_mount_return_rva || observation.mode != 0 ||
        !observation.descriptor_readable || observation.descriptor_flags != 0)
        return Ownership::forward_original;
    if (!valid_stored_table(pins.candidate) || !valid_stored_table(pins.original) ||
        exact_bytes(pins.candidate, pins.original))
        return Ownership::forward_original;
    return exact_bytes(observation.stored_table, pins.candidate)
        ? Ownership::exact_owned_candidate : Ownership::forward_original;
}
} // namespace ucp::archive

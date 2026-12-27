#pragma once
#include <vm6/mod_api.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ucp::archive::scoped {
struct Config {
    const Vm6ModApiV1* api = nullptr;
    const char* canonical_path = nullptr;
    uint64_t candidate_size = 0;
    std::array<uint8_t,32> candidate_sha256{};
    std::span<const uint8_t> original_toc;
    std::span<const uint8_t> candidate_toc;
    void* owner_context = nullptr;
    // Called on every eligible native invocation, with descriptor +0x10/+0x18/
    // +0x20 and candidate_size. The proxy must recognize its exact device and a
    // current source handle opened for its immutable, pinned candidate. Offset
    // zero and complete source size must match. A path or old descriptor address
    // is not ownership evidence. The callback must release any lock on return.
    bool (*owns_source)(void* owner, const void* device, uint64_t native_handle,
                        uint64_t offset, uint64_t size) noexcept = nullptr;
    // Explicit, default-off opt-in for the measured core data.rpf split layout.
    // Only the exact original data TOC can enable this separately guarded route.
    bool enable_mode1_data = false;
};
struct Stats {
    uint64_t accepted = 0;
    uint64_t forwarded = 0;
    uint64_t source_misses = 0;
    uint64_t table_misses = 0;
};
// Installs only the guarded 0x8EC200 wrapper through the supplied VM6 owner.
// Original/candidate TOCs are copied privately. The original signed TOC and
// unchanged archive cannot be enabled as exceptions. The containing proxy DLL,
// callback and owner context must live for the complete process lifetime.
Vm6Result install(const Config& config) noexcept;
// One wrapper owns at most three independently pinned source scopes. This keeps
// the measured immediate native caller intact; two C++ wrapper chains cannot
// assume that forwarding preserves _ReturnAddress(). No scope can borrow the
// other's current source proof or table bytes.
Vm6Result install_scopes(std::span<const Config> configs) noexcept;
Stats stats() noexcept;
} // namespace ucp::archive::scoped

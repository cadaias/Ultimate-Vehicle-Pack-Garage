// Development transport proof: redirect one nested archive to a pinned local copy.
// An explicit build option adds the separately qualified exact-candidate gate.
// On-disk game files and candidate bytes are never modified here.
#include <vm6/mod_api.h>
#include "production_paths.hpp"
#include <Windows.h>
#include <bcrypt.h>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>
#ifndef UCP_CANDIDATE_PIN_HEADER
#define UCP_CANDIDATE_PIN_HEADER "candidate_pin.hpp"
#endif
#include UCP_CANDIDATE_PIN_HEADER
#ifndef UCP_ARCHIVE_GATE
#define UCP_ARCHIVE_GATE 0
#endif
#if UCP_ARCHIVE_GATE
#include "table_pins.hpp"
#include "../../research/archive-transport/scoped_gate.hpp"
#endif

#ifdef UCP_PROXY_NAMESPACE
namespace UCP_PROXY_NAMESPACE {
#else
namespace {
#endif
constexpr size_t slot_count = 81;
constexpr uint64_t bad_handle = ~uint64_t{0};
constexpr const char* target_path = candidate_pin::virtual_path;
constexpr std::array<uint8_t, 16> get_signature{0xe9,0x0b,0,0,0,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc,0xcc};
constexpr std::array<uint8_t, 32> title_hash{
    0xe9,0x50,0x20,0xb2,0xfa,0x4a,0x72,0x1d,0xb3,0xdf,0x59,0xfd,0xec,0xf7,0x56,0x21,
    0x73,0x0a,0xc5,0x59,0xd8,0x83,0x52,0x52,0xf6,0xc3,0xb6,0x58,0xd5,0xa0,0x89,0x93};
const Vm6ModApiV1* host = nullptr;
using GetDevice = void* (*)(const char*, uint8_t);
GetDevice original_get = nullptr;
struct Proxy { void** methods = nullptr; void* real_local = nullptr; } proxy;
static_assert(sizeof(Proxy) == 16 && offsetof(Proxy, real_local) == 8);
std::array<void*, slot_count> methods{};
void* forwarder_memory = nullptr;
std::string local_path;
std::string title_path;
HANDLE candidate_lock = INVALID_HANDLE_VALUE; // retained for process lifetime
FILE_ID_INFO candidate_identity{};
std::vector<HANDLE> parent_locks; // no delete sharing: canonical ancestors cannot be rebound
std::atomic<uint64_t> redirects{0};
uintptr_t image_base = 0;
std::mutex bind_mutex;
std::atomic<bool> local_bound{false};
std::mutex source_mutex;
std::unordered_set<uint64_t> owned_sources;

void log(const char* operation, uint64_t result = 0) {
    if (!host || !host->log) return;
    char text[512]{};
    std::snprintf(text, sizeof(text), "%s %s result=%016llX", candidate_pin::log_prefix, operation, static_cast<unsigned long long>(result));
    host->log(host->context, VM6_LOG_INFO, text);
}
bool is_target(const char* source) {
    if (!source) return false;
    char text[256]{};
    __try {
        for (size_t i = 0; i < sizeof(text); ++i) {
            char c = source[i];
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
            text[i] = c == '\\' ? '/' : c;
            if (!c) return std::strcmp(text, target_path) == 0;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { }
    return false;
}
template<class Fn> Fn method(void* device, size_t slot) { return reinterpret_cast<Fn>((*static_cast<void***>(device))[slot]); }
struct Route { void* device; const char* path; };
Route route(const char* name) {
    return is_target(name) ? Route{proxy.real_local, title_path.c_str()} : Route{original_get ? original_get(name, 1) : nullptr, name};
}
uint64_t open_ex(Proxy*, const char* name, uint32_t read_only, uint32_t share, uint32_t flags) {
    if (!(read_only & 1u)) return bad_handle;
    const auto one = route(name); if (!one.device) return bad_handle;
    using Fn = uint64_t (*)(void*, const char*, uint32_t, uint32_t, uint32_t);
    const auto result = method<Fn>(one.device, 1)(one.device, one.path, read_only, share, flags);
    log("OpenEx", result); return result;
}
uint64_t open(Proxy*, const char* name, uint32_t read_only) {
    if (!(read_only & 1u)) return bad_handle;
    const auto one = route(name); if (!one.device) return bad_handle;
    using Fn = uint64_t (*)(void*, const char*, uint32_t);
    const auto result = method<Fn>(one.device, 4)(one.device, one.path, read_only);
    log("Open", result); return result;
}
uint64_t open_bulk(Proxy*, const char* name, uint64_t* out) {
    const auto one = route(name); if (!one.device) return bad_handle;
    using Fn = uint64_t (*)(void*, const char*, uint64_t*);
    const auto result = method<Fn>(one.device, 5)(one.device, one.path, out);
    if (is_target(name) && result != bad_handle) { std::lock_guard lock(source_mutex); owned_sources.insert(result); }
    log("OpenBulk", result); return result;
}
uint64_t open_bulk_drm(Proxy*, const char* name, uint64_t* out, void* drm) {
    const auto one = route(name); if (!one.device) return bad_handle;
    using Fn = uint64_t (*)(void*, const char*, uint64_t*, void*);
    const auto result = method<Fn>(one.device, 6)(one.device, one.path, out, drm);
    if (is_target(name) && result != bad_handle) { std::lock_guard lock(source_mutex); owned_sources.insert(result); }
    log("OpenBulkDrm", result); return result;
}
template<size_t Slot> uint32_t close_source(Proxy*, uint64_t handle) {
    // Revoke before calling native code. Even if the native cache later reuses
    // this address, only a new exact-target open can establish ownership again.
    { std::lock_guard lock(source_mutex); owned_sources.erase(handle); }
    // Both qualified backing devices define EAX here (Local: 0/-1; DS: 0).
    using Fn = uint32_t (*)(void*, uint64_t);
    return method<Fn>(proxy.real_local, Slot)(proxy.real_local, handle);
}
uint32_t read_full(Proxy*, const char* name, void* buffer, uint32_t count) {
    const auto one = route(name); if (!one.device) return 0xffffffffu;
    using Fn = uint32_t (*)(void*, const char*, void*, uint32_t);
    return method<Fn>(one.device, 11)(one.device, one.path, buffer, count);
}
template<size_t Slot> uint64_t path_u64(Proxy*, const char* name) {
    const auto one = route(name); if (!one.device) return bad_handle;
    using Fn = uint64_t (*)(void*, const char*);
    return method<Fn>(one.device, Slot)(one.device, one.path);
}
uint32_t attributes(Proxy*, const char* name) {
    const auto one = route(name); if (!one.device) return 0xffffffffu;
    using Fn = uint32_t (*)(void*, const char*);
    return method<Fn>(one.device, 45)(one.device, one.path);
}
uint32_t resource_info(Proxy*, const char* name, void* out) {
    const auto one = route(name); if (!one.device) return 0;
    // Both native implementations return EAX. Local returns its version byte
    // zero-extended; DirectStorage returns the complete DWORD byte count (or 0
    // for a missing file). Preserve every bit through diagnostics.
    using Fn = uint32_t (*)(void*, const char*, void*);
    const auto result = method<Fn>(one.device, 53)(one.device, one.path, out);
    log("GetResourceInfo", result); return result;
}
const char* fix_relative(Proxy*, char* destination, int32_t capacity, const char* source) {
    if (is_target(source)) {
        if (!destination || capacity <= 0) return destination;
        if (title_path.size() >= static_cast<size_t>(capacity)) { destination[0] = 0; return destination; }
        std::memmove(destination, title_path.c_str(), title_path.size() + 1); return destination;
    }
    void* device = original_get ? original_get(source, 1) : nullptr;
    using Fn = const char* (*)(void*, char*, int32_t, const char*);
    return device ? method<Fn>(device, 40)(device, destination, capacity, source) : destination;
}
uint64_t find_ex(Proxy*, const char* name, void* data, void* filter) {
    const auto one = route(name); if (!one.device) return bad_handle;
    using Fn = uint64_t (*)(void*, const char*, void*, void*);
    return method<Fn>(one.device, 35)(one.device, one.path, data, filter);
}
uint64_t find(Proxy*, const char* name, void* data) {
    const auto one = route(name); if (!one.device) return bad_handle;
    using Fn = uint64_t (*)(void*, const char*, void*);
    return method<Fn>(one.device, 36)(one.device, one.path, data);
}
uint64_t refuse_handle() { return bad_handle; }
uint8_t refuse_boolean() { return 0; }
void* retain(Proxy* self, uint32_t) { return self; }
const char* debug_name(Proxy*) { return "UcpArchiveProxy"; }

bool initialize_proxy(void* local) {
    if (!local) return false;
    constexpr size_t width = 16;
    auto* bytes = static_cast<uint8_t*>(VirtualAlloc(nullptr, width * slot_count, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!bytes) return false;
    for (size_t slot = 0; slot < slot_count; ++slot) {
        auto* at = bytes + slot * width;
        // Only RCX and volatile RAX change. Stack arguments and XMM registers
        // remain exactly where the original caller put them.
        const uint8_t code[]{0x48,0x8b,0x49,0x08,0x48,0x8b,0x01,0xff,0xa0};
        const auto displacement = static_cast<uint32_t>(slot * sizeof(void*));
        std::memcpy(at, code, sizeof(code)); std::memcpy(at + sizeof(code), &displacement, sizeof(displacement));
        std::memset(at + sizeof(code) + sizeof(displacement), 0xcc, width - sizeof(code) - sizeof(displacement));
        methods[slot] = at;
    }
    DWORD previous = 0;
    if (!VirtualProtect(bytes, width * slot_count, PAGE_EXECUTE_READ, &previous) || !FlushInstructionCache(GetCurrentProcess(), bytes, width * slot_count)) return false;
    forwarder_memory = bytes;
    methods[0] = reinterpret_cast<void*>(&retain);
    methods[1] = reinterpret_cast<void*>(&open_ex); methods[4] = reinterpret_cast<void*>(&open);
    methods[5] = reinterpret_cast<void*>(&open_bulk); methods[6] = reinterpret_cast<void*>(&open_bulk_drm);
    methods[11] = reinterpret_cast<void*>(&read_full);
    methods[17] = reinterpret_cast<void*>(&close_source<17>); methods[18] = reinterpret_cast<void*>(&close_source<18>);
    methods[28] = reinterpret_cast<void*>(&path_u64<28>); methods[31] = reinterpret_cast<void*>(&path_u64<31>);
    methods[33] = reinterpret_cast<void*>(&path_u64<33>); methods[35] = reinterpret_cast<void*>(&find_ex);
    methods[36] = reinterpret_cast<void*>(&find); methods[40] = reinterpret_cast<void*>(&fix_relative);
    methods[45] = reinterpret_cast<void*>(&attributes); methods[53] = reinterpret_cast<void*>(&resource_info);
    methods[62] = reinterpret_cast<void*>(&debug_name);
    // Only path-based mutators are refused here. Handle methods (including
    // native write/failure stubs) keep the complete forwarding ABI; every
    // candidate handle was opened read-only and the held file excludes writers.
    for (const auto slot : {7,8,9}) methods[slot] = reinterpret_cast<void*>(&refuse_handle);
    for (const auto slot : {23,24,26,27,34,46}) methods[slot] = reinterpret_cast<void*>(&refuse_boolean);
    proxy = {methods.data(), local};
    return true;
}
void* get_device(const char* name, uint8_t read_only) {
    if (!read_only || !is_target(name)) return original_get(name, read_only);
    if (!local_bound.load(std::memory_order_acquire)) {
        std::lock_guard lock(bind_mutex);
        if (!local_bound.load(std::memory_order_relaxed)) {
            // Metadata archives need DirectStorage; ordinary XML uses Local.
            // Build pins select exactly one known path/device pair. These are
            // static native objects, not pointer variables.
            void* local = reinterpret_cast<void*>(image_base + candidate_pin::device_rva); uintptr_t table = 0;
            if (!host || host->read_memory(host->context, reinterpret_cast<uint64_t>(local), &table, sizeof(table)) != VM6_OK || table != image_base + candidate_pin::vtable_rva ||
                !initialize_proxy(local)) { log("local device unavailable; original route retained"); return original_get(name, read_only); }
            log("backing pinned native device", reinterpret_cast<uint64_t>(local));
            local_bound.store(true, std::memory_order_release);
        }
    }
    if (redirects.fetch_add(1) == 0) log("ROUTE exact pinned virtual path");
    return &proxy;
}

bool sha256_handle(HANDLE input, std::array<uint8_t, 32>& digest) {
    LARGE_INTEGER start{};
    if (input == INVALID_HANDLE_VALUE || !SetFilePointerEx(input, start, nullptr, FILE_BEGIN)) return false;
    BCRYPT_ALG_HANDLE algorithm = nullptr; BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0;
    DWORD object_size = 0, written = 0;
    if (ok) ok = BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&object_size), sizeof(object_size), &written, 0) >= 0;
    std::vector<uint8_t> object(object_size), buffer(1024 * 1024);
    if (ok) ok = BCryptCreateHash(algorithm, &hash, object.data(), object_size, nullptr, 0, 0) >= 0;
    while (ok) {
        DWORD count = 0;
        if (!ReadFile(input, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr)) { ok = false; break; }
        if (!count) break;
        ok = BCryptHashData(hash, buffer.data(), count, 0) >= 0;
    }
    if (ok) ok = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0;
    if (hash) BCryptDestroyHash(hash); if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    return ok;
}
bool same_identity(HANDLE input, const FILE_ID_INFO& expected) {
    FILE_ID_INFO actual{};
    return GetFileInformationByHandleEx(input, FileIdInfo, &actual, sizeof(actual)) &&
        actual.VolumeSerialNumber == expected.VolumeSerialNumber && !std::memcmp(&actual.FileId, &expected.FileId, sizeof(actual.FileId));
}
// Used only with a fresh exact table comparison in the scoped gate. A remembered
// descriptor pointer never establishes ownership. The source handle here came
// from a native open of the pinned canonical filename through this proxy.
bool owns_source(void*, const void* device, uint64_t handle, uint64_t offset, uint64_t size) noexcept {
    try {
        if (device != &proxy || offset != 0 || size != candidate_pin::size || candidate_lock == INVALID_HANDLE_VALUE ||
            parent_locks.empty() || !same_identity(candidate_lock, candidate_identity)) return false;
        std::lock_guard lock(source_mutex);
        return owned_sources.contains(handle);
    } catch (...) { return false; }
}
void release_parent_locks() { for (const auto one : parent_locks) CloseHandle(one); parent_locks.clear(); }
bool pin_parents(const std::filesystem::path& filename) {
    for (auto parent = filename.parent_path(); !parent.empty();) {
        const auto held = CreateFileW(parent.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        FILE_ATTRIBUTE_TAG_INFO attributes{};
        if (held == INVALID_HANDLE_VALUE || !GetFileInformationByHandleEx(held, FileAttributeTagInfo, &attributes, sizeof(attributes)) ||
            !(attributes.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (attributes.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
            if (held != INVALID_HANDLE_VALUE) CloseHandle(held); release_parent_locks(); return false;
        }
        parent_locks.push_back(held);
        const auto next = parent.parent_path(); if (next == parent) break; parent = next;
    }
    return !parent_locks.empty();
}
bool lock_candidate(const Vm6SessionV1* session) {
    const auto candidate = ucp::release::directory() / L"archives" / candidate_pin::installed_name;
    if (!candidate.is_absolute()) return false;
    // A real read handle is required for Windows sharing to exclude writers.
    // Native LocalDevice Open uses share3 and OpenBulk share1 on this build,
    // both compatible with this immutable read-only lock.
    const auto held = CreateFileW(candidate.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (held == INVALID_HANDLE_VALUE) return false;
    FILE_ATTRIBUTE_TAG_INFO attributes{}; LARGE_INTEGER size{}; std::array<uint8_t, 32> hash{};
    bool ok = GetFileInformationByHandleEx(held, FileAttributeTagInfo, &attributes, sizeof(attributes)) &&
        !(attributes.FileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) && GetFileSizeEx(held, &size) &&
        static_cast<uint64_t>(size.QuadPart) == candidate_pin::size && sha256_handle(held, hash) && hash == candidate_pin::sha256 &&
        GetFileInformationByHandleEx(held, FileIdInfo, &candidate_identity, sizeof(candidate_identity));
    wchar_t final_name[32768]{};
    const auto final_count = ok ? GetFinalPathNameByHandleW(held, final_name, static_cast<DWORD>(std::size(final_name)), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS) : 0;
    ok = ok && final_count > 4 && final_count < std::size(final_name) && !std::wcsncmp(final_name, L"\\\\?\\", 4);
    const std::filesystem::path canonical(ok ? final_name + 4 : L"");
    ok = ok && canonical.is_absolute() && !canonical.root_name().wstring().starts_with(L"\\\\") && pin_parents(canonical);
    const auto check = ok ? CreateFileW(canonical.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr) : INVALID_HANDLE_VALUE;
    ok = ok && check != INVALID_HANDLE_VALUE && same_identity(check, candidate_identity);
    if (check != INVALID_HANDLE_VALUE) CloseHandle(check);
    const auto utf8 = canonical.u8string();
    std::string routed;
    ok = ok && !utf8.empty() && ucp::release::title_virtual_path(session, canonical, routed) && routed.size() < 250;
    if (!ok) { CloseHandle(held); release_parent_locks(); return false; }
    local_path.assign(reinterpret_cast<const char*>(utf8.data()), utf8.size());
    title_path = std::move(routed);
    candidate_lock = held; return true;
}
Vm6Result refuse(const char* reason) {
    if (host && host->log) host->log(host->context, VM6_LOG_ERROR, reason);
    return VM6_UNSUPPORTED;
}
#ifdef UCP_PROXY_PREPARE_ONLY
Vm6Result check_title(const Vm6ModApiV1* api) {
    if (!api || api->size < sizeof(Vm6ModApiV1) || api->abi_major != 1 || !api->session || !api->title_snapshot || !api->read_memory || !api->install_hook) return VM6_UNSUPPORTED_ABI;
    host = api;
    const auto session = host->session(host->context);
    if (!session || session->size < sizeof(Vm6SessionV1) || session->play_mode != VM6_PLAY_MODDED) return VM6_NOT_MODDED;
    Vm6TitleSnapshotV1 title{}; title.size = sizeof(title);
    if (api->title_snapshot(api->context, &title) != VM6_OK || title.image_size != 0x0b06d000 ||
        std::memcmp(title.executable_sha256, title_hash.data(), title_hash.size())) return refuse("UCP_ARCHIVE_PROXY wrong title");
    image_base = static_cast<uintptr_t>(title.image_base);
    std::array<uint8_t, 16> code{};
    if (api->read_memory(api->context, title.image_base + 0x00968480, code.data(), code.size()) != VM6_OK || code != get_signature ||
        !title.image_base)
        return refuse("UCP_ARCHIVE_PROXY native routing guard mismatch");
    return VM6_OK;
}
Vm6Result VM6_CALL load(const Vm6ModApiV1* api) {
    if(!api || host!=api || !image_base) return VM6_UNSUPPORTED;
    const auto session=api->session(api->context);
    if(!session || session->size<sizeof(Vm6SessionV1) || session->play_mode!=VM6_PLAY_MODDED) return VM6_NOT_MODDED;
#else
Vm6Result VM6_CALL load(const Vm6ModApiV1* api) {
    if (!api || api->size < sizeof(Vm6ModApiV1) || api->abi_major != 1 || !api->session || !api->title_snapshot || !api->read_memory || !api->install_hook) return VM6_UNSUPPORTED_ABI;
    host = api;
    const auto session = host->session(host->context);
    if (!session || session->size < sizeof(Vm6SessionV1) || session->play_mode != VM6_PLAY_MODDED) return VM6_NOT_MODDED;
    Vm6TitleSnapshotV1 title{}; title.size = sizeof(title);
    if (api->title_snapshot(api->context, &title) != VM6_OK || title.image_size != 0x0b06d000 ||
        std::memcmp(title.executable_sha256, title_hash.data(), title_hash.size())) return refuse("UCP_ARCHIVE_PROXY wrong title");
    image_base = static_cast<uintptr_t>(title.image_base);
    std::array<uint8_t, 16> code{};
    if (api->read_memory(api->context, title.image_base + 0x00968480, code.data(), code.size()) != VM6_OK || code != get_signature ||
        !title.image_base)
        return refuse("UCP_ARCHIVE_PROXY native routing guard mismatch");
#endif
    try {
        if (!lock_candidate(session)) return refuse("UCP_ARCHIVE_PROXY missing, changed, nonlocal or unlocked candidate");
#if UCP_ARCHIVE_GATE
        ucp::archive::scoped::Config gate{};
        gate.api = api; gate.canonical_path = local_path.c_str();
        gate.candidate_size = candidate_pin::size; gate.candidate_sha256 = candidate_pin::sha256;
        gate.original_toc = table_pins::original; gate.candidate_toc = table_pins::candidate;
        gate.owner_context = &proxy; gate.owns_source = &owns_source;
        if (ucp::archive::scoped::install(gate) != VM6_OK) return refuse("UCP_ARCHIVE_PROXY exact candidate gate refused");
#endif
#ifndef UCP_PROXY_PREPARE_ONLY
        if (api->install_hook(api->context, title.image_base + 0x00968480, reinterpret_cast<void*>(&get_device), reinterpret_cast<void**>(&original_get)) != VM6_OK)
            return refuse("UCP_ARCHIVE_PROXY GetDevice hook failed");
#endif
        log("READY pinned read-only candidate", candidate_pin::size);
        if (host->log) host->log(host->context, VM6_LOG_INFO, (std::string(candidate_pin::log_prefix)+" source="+local_path+" title="+title_path+" virtual="+target_path).c_str());
        return VM6_OK;
    } catch (...) { return refuse("UCP_ARCHIVE_PROXY initialization exception"); }
}
const Vm6ModDescriptorV1 descriptor{sizeof(descriptor), 1, "Urban exact-path transport proof", "0.3.2",
    VM6_CAP_MEMORY | VM6_CAP_HOOKS, VM6_PLUGIN_PROCESS_LIFETIME, 0, load, nullptr, nullptr};
}
#ifndef UCP_PROXY_NO_EXPORT
extern "C" VM6_MOD_EXPORT const Vm6ModDescriptorV1* VM6_CALL vm6_mod_query(uint32_t abi) { return abi == 1 ? &descriptor : nullptr; }
#endif

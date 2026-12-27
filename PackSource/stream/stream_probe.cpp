// Development prototype: registers NEW loose native resources, never stock overrides.
// Binding/layout facts independently checked in the local 1.0.2.1 executable,
// cross-referenced with MIT VISE's stream_hook.cpp. No VISE code is linked here.
// It deliberately does not claim model-info registration or vehicle spawning.
#include <vm6/mod_api.h>
#include <Windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "texture_bindings.hpp"
#include "pack_limits.hpp"

namespace {
const Vm6ModApiV1* host = nullptr;
uintptr_t base = 0;
struct Asset { HANDLE file; std::string path; std::string name; uint32_t type; uint8_t version; };
std::vector<Asset> assets;
std::vector<ucp::texture::Pair> texture_plan;
HANDLE texture_plan_lock=INVALID_HANDLE_VALUE;
std::atomic<int> stage{0}; // 0 waiting, 1 synchronizing, 2 registered, 3 refused
using Register = uint32_t* (*)(uint32_t*, uint32_t);
Register original = nullptr;
using Factory = uintptr_t (*)(uintptr_t, uint32_t);
Factory original_factory = nullptr;
using PoolSizeLookup = uint32_t (*)(const void*, uint32_t, uint32_t, uint32_t);
PoolSizeLookup original_pool_lookup = nullptr;
using ModelListCollect = void (*)(uint32_t, const void*, void*);
ModelListCollect original_model_list_collect = nullptr;
std::atomic<unsigned> registrations_in_flight{0};
std::atomic<bool> stock_registration_seen{false};
std::atomic<uint32_t> required_vehicle_pool{1024u};
std::atomic<bool> vehicle_pool_logged{false};
std::atomic<bool> model_list_clamped_logged{false};
constexpr uintptr_t register_rva = 0x0258e220;
// CVehicleTypeData's native model-info factory: RCX=this, EDX=flags, RAX=info.
// Its body resolves a fragment slot before the registry accepts the new info.
// The original caller supplies the title TLS/heap context; no worker/frame call.
constexpr uintptr_t factory_rva = 0x032e4a80;
constexpr std::array<uint8_t,16> factory_prologue{0x41,0x56,0x56,0x57,0x53,0x48,0x81,0xec,0x68,0x03,0x00,0x00,0x48,0x89,0xce,0xb9};
// data/gameconfig pool-size hash-table lookup: expands CVehicleModelInfo (0xCC6D84E1)
// above the stock 350 cap (327 stock vehicles -> 23 spare slots) for both fwPool init
// (0x05ABBD20) and the summed model-info counter (0x05CA7ECC).
constexpr uintptr_t pool_lookup_rva = 0x050cef40;
constexpr uint32_t vehicle_model_info_pool_hash = 0xcc6d84e1u;
constexpr uint32_t min_vehicle_model_info_pool = 1024u;
constexpr std::array<uint8_t,16> pool_lookup_prologue{0x85,0xd2,0x74,0x2a,0x41,0x89,0xd2,0x44,0x89,0xc0,0x31,0xd2,0x41,0xf7,0xf2,0x48};
// Collects matching vehicle fwModelIds into a caller's stack atFixedArray<uint32_t, 256>
// (0x004A21CC, 0x0128AFCC). The master build stripped the capacity check, so >256
// matching vehicles overflow the stack array and smash saved registers.
constexpr uintptr_t model_list_collect_rva = 0x052b2250;
constexpr uint32_t model_list_scratch_capacity = 8192u;
constexpr std::array<uint8_t,16> model_list_collect_prologue{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x28};
constexpr uintptr_t raw_pointer_rva = 0x07bc7fc0, raw_vtable_rva = 0x0631cdd0;
constexpr uintptr_t module_rva = 0x055aec90;
constexpr std::array<uint8_t,16> prologue{0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x48};
constexpr std::array<uint8_t,32> title_hash{0xe9,0x50,0x20,0xb2,0xfa,0x4a,0x72,0x1d,0xb3,0xdf,0x59,0xfd,0xec,0xf7,0x56,0x21,0x73,0x0a,0xc5,0x59,0xd8,0x83,0x52,0x52,0xf6,0xc3,0xb6,0x58,0xd5,0xa0,0x89,0x93};
void log(uint32_t level, const char* text) { if (host && host->log) host->log(host->context, level, text); }
template<class T> bool read(uintptr_t address, T& out) {
    return host->read_memory(host->context, address, &out, sizeof(out)) == VM6_OK;
}
// Fast SEH-guarded in-process data read for hot per-asset / per-binding loops.
// Avoids VM6Runtime::api_read's per-call VirtualQuery() PTE walk over multi-GB
// faulted Xbox heap regions, while retaining host->read_memory for all code
// guards and one-time static header validation.
bool read_data_bytes(uintptr_t address, void* out, size_t size) {
    if (address < 0x10000 || !out || !size || size > (std::numeric_limits<uintptr_t>::max)() - address) return false;
    __try { std::memcpy(out, reinterpret_cast<const void*>(address), size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
template<class T> bool read_data(uintptr_t address, T& out) {
    return read_data_bytes(address, &out, sizeof(out));
}
template<class T> T function(uintptr_t address) { return reinterpret_cast<T>(address); }
template<class T> T slot(uintptr_t vtable, size_t offset) {
    uintptr_t pointer = 0;
    return read(vtable + offset, pointer) ? function<T>(pointer) : nullptr;
}
template<class T> T data_slot(uintptr_t vtable, size_t offset) {
    uintptr_t pointer = 0;
    return read_data(vtable + offset, pointer) ? function<T>(pointer) : nullptr;
}
struct RawInfo { uint16_t index; uint32_t type, hash32; uint64_t hash64; uint8_t resource; };
struct Lookup { uint32_t kind, pad; uint64_t hash; };
static_assert(sizeof(Lookup) == 16);
struct RawSlots {
    uint16_t (*get_index)(void*,const char*) = nullptr;
    uint32_t (*get_type)(void*,uint32_t) = nullptr;
    uint32_t (*get32)(void*,uint32_t) = nullptr;
    uint64_t (*get64)(void*,uint32_t) = nullptr;
    uint8_t (*is_resource)(void*,uint32_t) = nullptr;
};
bool resolve_raw_slots(uintptr_t vt, RawSlots& out) {
    out.get_index = slot<uint16_t(*)(void*,const char*)>(vt,0x2a8);
    out.get_type = slot<uint32_t(*)(void*,uint32_t)>(vt,0x2c0);
    out.get32 = slot<uint32_t(*)(void*,uint32_t)>(vt,0x2b0);
    out.get64 = slot<uint64_t(*)(void*,uint32_t)>(vt,0x2b8);
    out.is_resource = slot<uint8_t(*)(void*,uint32_t)>(vt,0x308);
    return out.get_index && out.get_type && out.get32 && out.get64 && out.is_resource;
}
bool bind(uintptr_t raw, const RawSlots& slots, const char* filename, RawInfo* result) {
    __try {
        auto* self = reinterpret_cast<void*>(raw);
        result->index = slots.get_index(self,filename);
        if (result->index == 0xffff) return false;
        result->type = slots.get_type(self,result->index);
        result->hash32 = slots.get32(self,result->index);
        result->hash64 = slots.get64(self,result->index);
        result->resource = slots.is_resource(self,result->index);
        return result->type < 255 && result->resource != 0;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool module_for(uint32_t type, uintptr_t* output) {
    __try { *output = reinterpret_cast<uintptr_t>(function<void*(*)(uint32_t)>(base+module_rva)(type)); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool find(uintptr_t module, const RawInfo* raw, uint32_t* index) {
    uintptr_t vt = 0;
    if (!read_data(module,vt)) return false;
    const auto uses64 = data_slot<uint8_t(*)(void*)>(vt,0xc8);
    const auto find_slot = data_slot<void(*)(void*,uint32_t*,const Lookup*)>(vt,0x10);
    if (!uses64 || !find_slot) return false;
    __try {
        auto* self = reinterpret_cast<void*>(module);
        const bool wide = uses64(self) != 0;
        const Lookup key{wide ? 4u : 3u,0,wide ? raw->hash64 : raw->hash32};
        *index = 0x3fffff;
        find_slot(self,index,&key);
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool missing(uint32_t index) { return (index & 0x3fffff) == 0x3fffff; }
bool register_asset(uint32_t handle, uint32_t* index) {
    __try { original(index,handle); return true; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return false; }
}
#include "texture_runtime.hpp"
void refuse(const char* reason) { stage.store(3); log(VM6_LOG_ERROR, reason); }

struct TypeHash64Key {
    uint32_t type;
    uint64_t hash;
    bool operator==(const TypeHash64Key&) const = default;
};
struct TypeHash64KeyHash {
    size_t operator()(const TypeHash64Key& key) const noexcept {
        return std::hash<uint64_t>{}(key.hash ^ (static_cast<uint64_t>(key.type) * 0x9e3779b97f4a7c15ull));
    }
};
bool verbose_stream_logging() {
    wchar_t value[8]{};
    const auto count = GetEnvironmentVariableW(L"UCP_STREAM_VERBOSE_LOG", value, static_cast<DWORD>(std::size(value)));
    return count == 1 && value[0] == L'1';
}

void sync_on_definition_thread() {
    if (stage.load() != 0) return;
    int waiting = 0;
    if (!stage.compare_exchange_strong(waiting,1)) return;
    uintptr_t raw = 0, vt = 0;
    if (!read(base+raw_pointer_rva,raw) || !raw || !read(raw,vt) || vt != base+raw_vtable_rva) {
        stage.store(0); return;
    }
    RawSlots raw_slots{};
    if (!resolve_raw_slots(vt, raw_slots)) { refuse("UCP_STREAM_REFUSED raw streamer vtable slots unavailable"); return; }
    struct Pending { RawInfo info; uintptr_t module; };
    std::vector<Pending> pending;
    pending.reserve(assets.size());
    std::unordered_set<uint16_t> seen_raw;
    std::unordered_set<TypeHash64Key,TypeHash64KeyHash> seen_hash64;
    std::unordered_set<uint64_t> seen_hash32;
    seen_raw.reserve(assets.size());
    seen_hash64.reserve(assets.size());
    seen_hash32.reserve(assets.size());
    // Validate the entire set before registering any slot. A collision in a later
    // LOD must not leave the earlier LODs registered as a misleading success.
    for (const auto& asset : assets) {
        RawInfo info{};
        if (!bind(raw,raw_slots,asset.path.c_str(),&info) || info.type != asset.type) { refuse("UCP_STREAM_REFUSED native resource kind differs from checked extension"); return; }
        uintptr_t module = 0;
        if (!module_for(info.type,&module)) { refuse("UCP_STREAM_REFUSED module lookup fault"); return; }
        if (!module) { stage.store(0); return; }
        uint32_t expected = 0;
        if (!read_data(module+0x2c,expected) || expected != asset.version) { refuse("UCP_STREAM_REFUSED live module version differs from asset"); return; }
        uint32_t local = 0;
        if (!find(module,&info,&local)) { refuse("UCP_STREAM_REFUSED cannot check existing asset identity"); return; }
        if (!missing(local)) { refuse("UCP_STREAM_REFUSED identity already exists; no replacement performed"); return; }
        const uint64_t type_hash32 = (static_cast<uint64_t>(info.type) << 32) | info.hash32;
        if (!seen_raw.insert(info.index).second || !seen_hash64.insert({info.type,info.hash64}).second || !seen_hash32.insert(type_hash32).second) {
            refuse("UCP_STREAM_REFUSED duplicate asset identity within resource set"); return;
        }
        pending.push_back({info,module});
    }
    size_t added = 0;
    uint32_t first_created = 0, last_created = 0;
    const bool log_each = pending.size() <= 16 || verbose_stream_logging();
    std::vector<BindingSlot> new_slots;
    new_slots.reserve(pending.size());
    for (const auto& item : pending) {
        uint32_t created = 0x0fffffff, local = 0;
        if (!find(item.module,&item.info,&local) || !missing(local)) {
            refuse("UCP_STREAM_REFUSED identity changed after preflight; no replacement performed"); return;
        }
        if (!register_asset(item.info.index,&created) || created == 0x0fffffff || created == 0xffffffff) {
            refuse("UCP_STREAM_REFUSED engine registration failed; prior UCP_STREAM_ADDED entries may remain until process exit"); return;
        }
        if (!find(item.module,&item.info,&local) || missing(local)) { refuse("UCP_STREAM_REFUSED new slot absent after registration"); return; }
        if (added == 0) first_created = created;
        last_created = created;
        ++added;
        new_slots.push_back({item.info,item.module,local,created});
        if (log_each) {
            char text[320];
            std::snprintf(text,sizeof(text),"UCP_STREAM_ADDED key=%016llX type=%u version=%u raw=%u stream=%08X local=%u; streaming only, vehicle archetype unproven",
                static_cast<unsigned long long>(item.info.hash64),item.info.type,assets[added-1].version,item.info.index,created,local);
            log(VM6_LOG_INFO,text);
        }
    }
    if (!log_each && added > 0) {
        char text[224];
        std::snprintf(text,sizeof(text),"UCP_STREAM_ADDED count=%zu first_stream=%08X last_stream=%08X; streaming only, vehicle archetype unproven",
            added,first_created,last_created);
        log(VM6_LOG_INFO,text);
    }
    if(!texture_plan.empty()){
        std::vector<ucp::texture::Binding> bindings;
        if(!resolve_bindings(new_slots,bindings)){refuse("UCP_STREAM_BIND_REFUSED newly registered binding identities invalid; private slots may remain until process exit");return;}
        TextureBackend backend{new_slots};
        const auto result=ucp::texture::apply(bindings,backend);
        char status[256];std::snprintf(status,sizeof(status),"UCP_STREAM_BIND_%s attempted=%zu confirmed=%zu reason=%s batchedLock=%u; no rollback or retry",
            result.okay?"READY":"REFUSED",result.attempted,result.confirmed,result.reason,backend.batch_lock_supported?1u:0u);
        log(result.okay?VM6_LOG_INFO:VM6_LOG_ERROR,status);
        if(!result.okay){stage.store(3);return;}
    }
    stage.store(2);
    char text[160];
    std::snprintf(text,sizeof(text),"UCP_STREAM_SET_READY count=%zu; resource slots only, vehicle archetype unproven",added);
    log(VM6_LOG_INFO,text);
}
uint32_t pool_size_detour(const void* table, uint32_t buckets, uint32_t hash, uint32_t fallback) {
    uint32_t value = original_pool_lookup(table, buckets, hash, fallback);
    if (hash == vehicle_model_info_pool_hash && value > 0) {
        const uint32_t target = required_vehicle_pool.load(std::memory_order_relaxed);
        if (value < target) {
            const uint32_t original_value = value;
            value = target;
            if (!vehicle_pool_logged.exchange(true)) {
                char text[160];
                std::snprintf(text, sizeof(text), "UCP_POOL_EXPANDED pool=CVehicleModelInfo hash=CC6D84E1 original=%u expanded=%u", original_value, value);
                log(VM6_LOG_INFO, text);
            }
        }
    }
    return value;
}
struct FixedModelListHeader {
    uint32_t capacity;
    uint32_t count;
};
struct ModelListScratch {
    uint32_t capacity = model_list_scratch_capacity;
    uint32_t count = 0;
    uint32_t items[model_list_scratch_capacity]{};
};
void model_list_collect_detour(uint32_t key, const void* query, void* raw_out) {
    if (!raw_out) {
        original_model_list_collect(key, query, raw_out);
        return;
    }
    auto* header = reinterpret_cast<FixedModelListHeader*>(raw_out);
    const uint32_t capacity = header->capacity;
    const uint32_t existing = header->count;
    if (capacity == 0 || capacity >= model_list_scratch_capacity || existing > capacity) {
        original_model_list_collect(key, query, raw_out);
        return;
    }
    struct ThreadScratch {
        std::unique_ptr<ModelListScratch> buffer;
        bool in_use = false;
    };
    thread_local ThreadScratch tls{};
    std::unique_ptr<ModelListScratch> fallback;
    ModelListScratch* scratch = nullptr;
    struct ReleaseGuard {
        bool* flag = nullptr;
        ~ReleaseGuard() { if (flag) *flag = false; }
    } release_guard;
    if (!tls.in_use) {
        if (!tls.buffer) tls.buffer.reset(new (std::nothrow) ModelListScratch);
        scratch = tls.buffer.get();
        if (scratch) {
            tls.in_use = true;
            release_guard.flag = &tls.in_use;
        }
    } else {
        fallback.reset(new (std::nothrow) ModelListScratch);
        scratch = fallback.get();
    }
    if (!scratch) {
        original_model_list_collect(key, query, raw_out);
        return;
    }
    scratch->capacity = model_list_scratch_capacity;
    scratch->count = existing;
    auto* out_items = reinterpret_cast<uint32_t*>(header + 1);
    if (existing > 0) std::memcpy(scratch->items, out_items, static_cast<size_t>(existing) * sizeof(uint32_t));
    original_model_list_collect(key, query, scratch);
    const uint32_t found = scratch->count;
    const uint32_t clamped = found > capacity ? capacity : found;
    if (clamped > existing) {
        std::memcpy(out_items + existing, scratch->items + existing, static_cast<size_t>(clamped - existing) * sizeof(uint32_t));
    }
    header->count = clamped;
    if (found > capacity && !model_list_clamped_logged.exchange(true)) {
        char text[160];
        std::snprintf(text, sizeof(text), "UCP_MODEL_LIST_CLAMPED capacity=%u found=%u clamped=%u", capacity, found, clamped);
        log(VM6_LOG_INFO, text);
    }
}
uint32_t* detour(uint32_t* out, uint32_t handle) {
    struct InFlight {
        InFlight() { registrations_in_flight.fetch_add(1); }
        ~InFlight() { registrations_in_flight.fetch_sub(1); }
    } in_flight;
    uint32_t* result = original(out,handle); // Exact stock call and return pass through.
    stock_registration_seen.store(true);
    return result;
}
uintptr_t create_model_info(uintptr_t type_data, uint32_t flags) {
    // Register before the native factory looks up the body, while retaining the
    // caller's thread, TLS and heap context. Stock mounting calls stay unchanged.
    // This observes in-flight calls; it is not a global streaming lock against
    // another thread beginning a registration after the check.
    if (original && stock_registration_seen.load() && !registrations_in_flight.load()) {
        try { sync_on_definition_thread(); } catch (...) { refuse("UCP_STREAM_REFUSED unexpected synchronization exception"); }
    }
    return original_factory(type_data,flags);
}
std::filesystem::path own_directory() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&own_directory),&module)) return {};
    std::wstring name(32768,L'\0');
    const auto count = GetModuleFileNameW(module,name.data(),static_cast<DWORD>(name.size()));
    if (!count || count >= name.size()) return {};
    name.resize(count); return std::filesystem::path(name).parent_path();
}
bool stream_utf8_to_wide(const char* utf8, std::wstring& out) {
    out.clear();
    if (!utf8 || !utf8[0]) return false;
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, nullptr, 0);
    if (needed <= 1) return false;
    out.resize(static_cast<size_t>(needed - 1));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, out.data(), needed) == needed;
}
bool stream_wide_to_utf8(const std::wstring& wide, std::string& out) {
    out.clear();
    if (wide.empty()) return false;
    const int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return false;
    out.resize(static_cast<size_t>(needed));
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr) == needed;
}
bool stream_final_dos_path(HANDLE handle, std::wstring& out) {
    out.clear();
    if (handle == INVALID_HANDLE_VALUE) return false;
    std::wstring raw(32768, L'\0');
    const auto count = GetFinalPathNameByHandleW(handle, raw.data(), static_cast<DWORD>(raw.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (count <= 4 || count >= raw.size() || raw.compare(0, 4, L"\\\\?\\") != 0) return false;
    out.assign(raw.data() + 4, count - 4);
    return true;
}
std::wstring normalized_game_root(const Vm6SessionV1* session) {
    if (!session || !session->game_root || !session->game_root[0]) return {};
    std::wstring root_w;
    if (!stream_utf8_to_wide(session->game_root, root_w)) return {};
    const auto handle = CreateFileW(root_w.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        std::wstring resolved;
        if (stream_final_dos_path(handle, resolved)) root_w = std::move(resolved);
        CloseHandle(handle);
    }
    std::replace(root_w.begin(), root_w.end(), L'/', L'\\');
    while (!root_w.empty() && root_w.back() == L'\\') root_w.pop_back();
    return root_w;
}
bool stream_title_path(const std::wstring& game_root_w, HANDLE file_lock, const std::filesystem::path& filename, std::string& out) {
    out.clear();
    std::wstring file_w;
    if (!stream_final_dos_path(file_lock, file_w)) file_w = std::filesystem::absolute(filename).wstring();
    std::replace(file_w.begin(), file_w.end(), L'/', L'\\');
    if (!game_root_w.empty() && file_w.size() > game_root_w.size() + 1 && file_w[game_root_w.size()] == L'\\' &&
        CompareStringOrdinal(file_w.c_str(), static_cast<int>(game_root_w.size()), game_root_w.c_str(), static_cast<int>(game_root_w.size()), TRUE) == CSTR_EQUAL) {
        std::wstring rel = file_w.substr(game_root_w.size() + 1);
        std::replace(rel.begin(), rel.end(), L'\\', L'/');
        std::string rel_utf8;
        if (stream_wide_to_utf8(rel, rel_utf8)) {
            out = "g:/" + rel_utf8;
            return out.size() <= 250;
        }
    }
    return stream_wide_to_utf8(file_w, out) && out.size() <= 250;
}
void close_assets() {
    for (const auto& asset : assets) CloseHandle(asset.file);
    assets.clear();
    if(texture_plan_lock!=INVALID_HANDLE_VALUE){CloseHandle(texture_plan_lock);texture_plan_lock=INVALID_HANDLE_VALUE;}
    texture_plan.clear();
}
bool open_asset(const std::filesystem::path& filename, const std::wstring& game_root_w) {
    const auto stem = filename.stem().wstring();
    const auto extension = filename.extension();
    const uint32_t type = extension == L".zft" ? 3 : extension == L".zdr" ? 2 : extension == L".ztd" ? 5 : 0;
    const uint8_t expected_version = type == 3 ? 0x62 : type == 2 ? 0xb1 : type == 5 ? 0x03 : 0;
    if (stem.rfind(L"ucp_",0) != 0 || !type) return false;
    const auto file_lock = CreateFileW(filename.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file_lock == INVALID_HANDLE_VALUE) return false;
    std::string path;
    std::string name;
    if (!stream_title_path(game_root_w, file_lock, filename, path) || !stream_wide_to_utf8(filename.filename().wstring(), name)) {
        CloseHandle(file_lock);
        return false;
    }
    assets.push_back({file_lock,std::move(path),std::move(name),type,0});
    std::array<uint8_t,16> header{}; DWORD read_bytes = 0; LARGE_INTEGER size{};
    if (!ReadFile(file_lock,header.data(),16,&read_bytes,nullptr) || read_bytes != 16 || !GetFileSizeEx(file_lock,&size)) return false;
    uint32_t virtual_flags = 0, physical_flags = 0;
    std::memcpy(&virtual_flags,header.data()+8,4); std::memcpy(&physical_flags,header.data()+12,4);
    const auto resource_version = header[4];
    assets.back().version = resource_version;
    const uint64_t virtual_size = virtual_flags & 0x7ffffff0u, physical_size = physical_flags & 0xfffffff0u;
    return std::memcmp(header.data(),"RSC8",4) == 0 && resource_version == expected_version && header[5] == 0x1f && !header[6] && !header[7]
        && (((virtual_flags&15)<<4) | (physical_flags&15)) == resource_version && !(virtual_flags&0x80000000u)
        && virtual_size > 0 && virtual_size <= 0x0ffffff0 && physical_size <= 0x0ffffff0
        && static_cast<uint64_t>(size.QuadPart) == 16 + virtual_size + physical_size;
}
bool open_assets(const Vm6SessionV1* session) {
    assets.reserve(ucp::limits::max_resources);
    const auto directory = own_directory()/L"stream";
    if (!directory.is_absolute() || !std::filesystem::is_directory(directory)) return false;
    const auto game_root_w = normalized_game_root(session);
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto extension = entry.path().extension();
        if (!entry.is_regular_file() || (extension != L".zft" && extension != L".zdr" && extension != L".ztd")) continue;
        if (entry.path().stem().wstring().rfind(L"ucp_",0) != 0 || paths.size() == ucp::limits::max_resources) return false;
        paths.push_back(entry.path());
    }
    if (paths.empty()) return false;
    std::sort(paths.begin(),paths.end());
    for (const auto& path : paths) if (!open_asset(path, game_root_w)) return false;
    uint32_t dictionaries = 0;
    for (const auto& asset : assets) if (asset.type == 5) ++dictionaries;
    const uint32_t needed = 350u + dictionaries + 256u;
    required_vehicle_pool.store(needed > min_vehicle_model_info_pool ? needed : min_vehicle_model_info_pool, std::memory_order_relaxed);
    return open_texture_plan(directory);
}
Vm6Result VM6_CALL load(const Vm6ModApiV1* api) {
    if (!api || api->size < sizeof(Vm6ModApiV1) || api->abi_major != 1 || !api->session || !api->title_snapshot || !api->read_memory || !api->install_hook) return VM6_UNSUPPORTED_ABI;
    if (original || original_factory || original_pool_lookup || original_model_list_collect) return VM6_DUPLICATE_HOST;
    host = api;
    const auto* session = api->session(api->context);
    if (!session || session->size < sizeof(Vm6SessionV1)) return VM6_INVALID_SESSION;
    if (session->play_mode != VM6_PLAY_MODDED) return VM6_NOT_MODDED;
    Vm6TitleSnapshotV1 title{}; title.size = sizeof(title);
    if (api->title_snapshot(api->context,&title) != VM6_OK || title.image_size != 0x0b06d000 ||
        !std::equal(title_hash.begin(),title_hash.end(),title.executable_sha256)) return VM6_UNSUPPORTED;
    base = static_cast<uintptr_t>(title.image_base);
    std::array<uint8_t,16> actual{};
    if (!read(base+register_rva,actual) || actual != prologue) return VM6_UNSUPPORTED;
    std::array<uint8_t,16> actual_factory{};
    if (!read(base+factory_rva,actual_factory) || actual_factory != factory_prologue) return VM6_UNSUPPORTED;
    std::array<uint8_t,16> actual_pool_lookup{};
    if (!read(base+pool_lookup_rva,actual_pool_lookup) || actual_pool_lookup != pool_lookup_prologue) return VM6_UNSUPPORTED;
    std::array<uint8_t,16> actual_model_list{};
    if (!read(base+model_list_collect_rva,actual_model_list) || actual_model_list != model_list_collect_prologue) return VM6_UNSUPPORTED;
    try {
        if (!open_assets(session)) { close_assets(); return VM6_INVALID_REGISTRY; }
        if(!texture_plan_code_guards()){close_assets();return VM6_UNSUPPORTED;}
        if (api->install_hook(api->context,base+pool_lookup_rva,reinterpret_cast<void*>(&pool_size_detour),reinterpret_cast<void**>(&original_pool_lookup)) != VM6_OK || !original_pool_lookup) {
            close_assets(); return VM6_PLUGIN_FAILED;
        }
        if (api->install_hook(api->context,base+model_list_collect_rva,reinterpret_cast<void*>(&model_list_collect_detour),reinterpret_cast<void**>(&original_model_list_collect)) != VM6_OK || !original_model_list_collect) {
            return VM6_PLUGIN_FAILED;
        }
        if (api->install_hook(api->context,base+factory_rva,reinterpret_cast<void*>(&create_model_info),reinterpret_cast<void**>(&original_factory)) != VM6_OK || !original_factory) {
            return VM6_PLUGIN_FAILED;
        }
        if (api->install_hook(api->context,base+register_rva,reinterpret_cast<void*>(&detour),reinterpret_cast<void**>(&original)) != VM6_OK || !original) {
            // VM6 removes a failed owner's hook links. Handles/code stay resident
            // until process exit, including a callback already inside its relay.
            return VM6_PLUGIN_FAILED;
        }
        log(VM6_LOG_INFO,"UCP_STREAM_PENDING addition-only native resources armed before model-info creation");
        return VM6_OK;
    } catch (...) {
        if (!original && !original_factory && !original_pool_lookup && !original_model_list_collect) close_assets();
        return VM6_PLUGIN_FAILED;
    }
}
const Vm6ModDescriptorV1 descriptor{sizeof(descriptor),1,"Urban additive streaming research","0.8.0",VM6_CAP_MEMORY|VM6_CAP_HOOKS,
    VM6_PLUGIN_PROCESS_LIFETIME,0,load,nullptr,nullptr};
}
extern "C" VM6_MOD_EXPORT const Vm6ModDescriptorV1* VM6_CALL vm6_mod_query(uint32_t abi) { return abi == 1 ? &descriptor : nullptr; }

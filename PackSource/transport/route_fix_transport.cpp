// Serves three pinned archive files that only fit together: the vehicle archive whose cars use their own
// names and handling entries, its sport archive, and the data archive that holds those names and entries.
// Version 0.6.3 of ../../native-identity-transport/native/identity_proxy.cpp. Only the version and the ready line differ
// here; the correction itself is in nested_gate.cpp.
// One device hook, one table hook. Read-only, exact paths, exact files; nothing else is touched.
#include <vm6/mod_api.h>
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
#include "nested_gate.hpp"
#define UCP_ARCHIVE_GATE 0
#define UCP_PROXY_NO_EXPORT
#define UCP_PROXY_PREPARE_ONLY
#define UCP_PROXY_NAMESPACE vehicle_transport
#define UCP_CANDIDATE_PIN_HEADER "identity_vehicle_pin.hpp"
#define candidate_pin identity_vehicle_pin
#include "proxy.cpp"
#undef candidate_pin
#undef UCP_CANDIDATE_PIN_HEADER
#undef UCP_PROXY_NAMESPACE
#define UCP_PROXY_NAMESPACE sport_transport
#define UCP_CANDIDATE_PIN_HEADER "identity_sport_pin.hpp"
#define candidate_pin identity_sport_pin
#include "proxy.cpp"
#undef candidate_pin
#undef UCP_CANDIDATE_PIN_HEADER
#undef UCP_PROXY_NAMESPACE
#define UCP_PROXY_NAMESPACE data_transport
#define UCP_CANDIDATE_PIN_HEADER "identity_data_pin.hpp"
#define candidate_pin identity_data_pin
#include "proxy.cpp"
#undef candidate_pin
#undef UCP_CANDIDATE_PIN_HEADER
#undef UCP_PROXY_NAMESPACE
#include "identity_table_pins.hpp"
#include "identity_nested_pins.hpp"

#include "archive_startup.hpp"
namespace identity_transport {
ArchiveStartup startup;
using GetDevice=void* (*)(const char*,uint8_t);
using ucp::archive::nested::Data;
const Vm6ModApiV1* host=nullptr;
GetDevice original_get=nullptr;
void say(const char* text) { if(host&&host->log)host->log(host->context,VM6_LOG_INFO,text); }
void* passthrough(const char* path,uint8_t read_only) { return original_get?original_get(path,read_only):nullptr; }

// The title turns a handling name it does not know into entry 0 without an error. The cars are therefore served
// only after the title took the data archive that holds their entries. The first request decides for the whole
// process, so vehicle and sport archive always come from the same side.
enum class Cars : int { undecided=0, served=1, original=2 };
std::atomic<int> cars{0};
bool serve_cars() {
    auto now=cars.load();
    if(now==static_cast<int>(Cars::undecided)){
        const auto wanted=ucp::archive::nested::data_state()==Data::accepted?Cars::served:Cars::original;
        if(cars.compare_exchange_strong(now,static_cast<int>(wanted))){
            now=static_cast<int>(wanted);
            say(wanted==Cars::served?"UCP_IDENTITY_TRANSPORT cars=served data=accepted":"UCP_IDENTITY_TRANSPORT cars=original data=not-accepted; the changed car documents are not used in this process");
        }
    }
    return now==static_cast<int>(Cars::served);
}
void* get_device(const char* path,uint8_t read_only) {
    if(read_only && (data_transport::is_target(path)||vehicle_transport::is_target(path)||sport_transport::is_target(path))){
        if(!startup.available())return passthrough(path,read_only);
        if(data_transport::is_target(path))return data_transport::get_device(path,read_only);
        if(vehicle_transport::is_target(path)&&serve_cars())return vehicle_transport::get_device(path,read_only);
        if(sport_transport::is_target(path)&&serve_cars())return sport_transport::get_device(path,read_only);
    }
    return passthrough(path,read_only);
}
// The tables of the archives inside the data archive, from the very file handle whose digest was checked.
bool nested_tables(std::vector<ucp::archive::nested::Archive>& out) {
    for(const auto& pin:identity_nested_pins::archives){
        ucp::archive::nested::Archive one;one.name=pin.name;one.offset=pin.offset;one.table_sha256=pin.table_sha256;one.original_sha256=pin.original_sha256;
        one.table.resize(pin.table_bytes);OVERLAPPED at{};at.Offset=static_cast<DWORD>(pin.offset);at.OffsetHigh=static_cast<DWORD>(pin.offset>>32);DWORD done=0;
        if(!ReadFile(data_transport::candidate_lock,one.table.data(),pin.table_bytes,&done,&at)||done!=pin.table_bytes)return false;
        out.push_back(std::move(one));
    }
    return !out.empty();
}
Vm6Result VM6_CALL load(const Vm6ModApiV1* api) {
    if(original_get)return VM6_SERVICE_CONFLICT;
    for(const auto check:{&data_transport::check_title,&vehicle_transport::check_title,&sport_transport::check_title}){
        const auto result=check(api);if(result!=VM6_OK)return result;
    }
    host=api;
    if(vehicle_transport::image_base!=sport_transport::image_base||vehicle_transport::image_base!=data_transport::image_base)return VM6_UNSUPPORTED;
    startup.begin();
    struct ReleaseOnError { ~ReleaseOnError(){startup.cancel();} } release;
    vehicle_transport::original_get=&passthrough;sport_transport::original_get=&passthrough;data_transport::original_get=&passthrough;
    const auto hook=api->install_hook(api->context,vehicle_transport::image_base+0x00968480,reinterpret_cast<void*>(&get_device),reinterpret_cast<void**>(&original_get));
    if(hook!=VM6_OK||!original_get)return hook==VM6_OK?VM6_PLUGIN_FAILED:hook;
    say("UCP_STARTUP waiting for checks on three archives");
    for(const auto part:{&data_transport::load,&vehicle_transport::load,&sport_transport::load}){const auto result=part(api);if(result!=VM6_OK)return result;}
    host=api;
    if(vehicle_transport::image_base!=sport_transport::image_base||vehicle_transport::image_base!=data_transport::image_base)return VM6_UNSUPPORTED;
    std::array<ucp::archive::scoped::Config,3> scopes{};
    auto configure=[&](size_t index,const char* path,uint64_t size,const std::array<uint8_t,32>& digest,std::span<const uint8_t> original,
        std::span<const uint8_t> candidate,void* owner,bool (*owns)(void*,const void*,uint64_t,uint64_t,uint64_t) noexcept) {
        auto& scope=scopes[index];scope.api=api;scope.canonical_path=path;scope.candidate_size=size;scope.candidate_sha256=digest;
        scope.original_toc=original;scope.candidate_toc=candidate;scope.owner_context=owner;scope.owns_source=owns;
    };
    configure(0,vehicle_transport::local_path.c_str(),identity_vehicle_pin::size,identity_vehicle_pin::sha256,identity_table_pins::vehicle_original,identity_table_pins::vehicle_candidate,&vehicle_transport::proxy,&vehicle_transport::owns_source);
    configure(1,sport_transport::local_path.c_str(),identity_sport_pin::size,identity_sport_pin::sha256,identity_table_pins::sport_original,identity_table_pins::sport_candidate,&sport_transport::proxy,&sport_transport::owns_source);
    configure(2,data_transport::local_path.c_str(),identity_data_pin::size,identity_data_pin::sha256,identity_table_pins::data_original,identity_table_pins::data_candidate,&data_transport::proxy,&data_transport::owns_source);
    scopes[2].enable_mode1_data=true;
    std::vector<ucp::archive::nested::Archive> inside;
    try{if(!nested_tables(inside))return VM6_UNSUPPORTED;}catch(...){return VM6_UNSUPPORTED;}
    const auto gate=ucp::archive::nested::install(scopes,2,std::move(inside));
    if(gate!=VM6_OK)return gate;
    if(!startup.finish())return VM6_TIMEOUT;
    say(startup.waited()?"UCP_STARTUP ready after archive request waited":"UCP_STARTUP ready before first request");
    char text[256]{};
    std::snprintf(text,sizeof(text),"UCP_IDENTITY_TRANSPORT ready exactScopes=3 insideData=%zu deviceHooks=1 tableHooks=1 set=%s insideCallers=FA880A,FC2669",identity_nested_pins::archives.size(),identity_nested_pins::set);
    say(text);
    return VM6_OK;
}
const Vm6ModDescriptorV1 descriptor{sizeof(descriptor),1,"Urban exact three-archive identity transport","0.6.3",
    VM6_CAP_MEMORY|VM6_CAP_HOOKS,VM6_PLUGIN_PROCESS_LIFETIME,0,load,nullptr,nullptr};
}
extern "C" VM6_MOD_EXPORT const Vm6ModDescriptorV1* VM6_CALL vm6_mod_query(uint32_t abi) { return abi==1?&identity_transport::descriptor:nullptr; }

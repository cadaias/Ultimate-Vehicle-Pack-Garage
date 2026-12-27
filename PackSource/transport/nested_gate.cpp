// The shared gate is compiled in unchanged; this file uses its readers, guards and proofs.
#include "scoped_gate.cpp"
#include "nested_gate.hpp"

namespace ucp::archive::nested {
namespace {
// The title's object for a mounted archive. Its constructor at FC2540 stores this method table at +0 and the
// descriptor it was mounted from at +8. An archive inside another is mounted with that object as its device, the
// outer native handle, and its start inside the outer file. Exactly two places in the title call the table check:
//   FA880A  FA87E0, which checks the table of an object that exists already
//   FC2669  the constructor itself, when the descriptor's own method FC2490 makes a new object. The first language
//           archive came this way in the run of 2026-12-10; release 0.6.0 knew only the other place.
// Both build the context with the same function 87AEC0, and in mode 0 both have the complete stored table in one piece.
constexpr uintptr_t packfile_methods_rva=0x062fd480;
constexpr uintptr_t direct_mount_call_rva=0x00fc2664;
constexpr uint64_t reports=32;
std::vector<Archive> archives;
std::vector<std::string> digests;
const scoped::Scope* data=nullptr;
size_t data_at=0;
const Vm6ModApiV1* real=nullptr;
Vm6ModApiV1 through{};
std::atomic<int> state{0};
std::atomic<uint64_t> seen{0};
using scoped::read;using scoped::value;using scoped::number_hex;

// Whether the call came from one of the two places, and that place still holds the title's call to the check.
bool from_mount(uintptr_t caller) noexcept {
    return caller==scoped::base+copied_mount_return_rva||caller==scoped::base+direct_mount_call_rva+5;
}
bool same_call(uintptr_t caller) noexcept {
    return caller==scoped::base+copied_mount_return_rva?scoped::matches(copied_mount_return_rva-5,scoped::caller_guard):
        scoped::matches(direct_mount_call_rva,scoped::mode1_guards::mode1_caller_guard);
}
struct Parent { uintptr_t object=0,descriptor=0,device=0;uint64_t handle=0,offset=0; };
// The object through which the data archive itself is mounted, and the handle the data proxy opened.
bool parent(uintptr_t object,uint64_t handle,Parent& out) noexcept {
    std::array<uint8_t,16> head{};std::array<uint8_t,40> desc{};
    if(!data||!object||(object&7)||!read(object,head.data(),head.size())||value<uintptr_t>(head.data())!=scoped::base+packfile_methods_rva)return false;
    const auto at=value<uintptr_t>(head.data()+8);
    if(!at||(at&7)||!read(at,desc.data(),desc.size()))return false;
    out={object,at,value<uintptr_t>(desc.data()+0x10),value<uint64_t>(desc.data()+0x18),value<uint64_t>(desc.data()+0x20)};
    return out.handle==handle&&out.offset==0&&data->owner.owns_source(data->owner.owner_context,reinterpret_cast<const void*>(out.device),out.handle,0,data->owner.candidate_size);
}
const Archive* at_offset(uint64_t offset) noexcept { for(const auto& one:archives)if(one.offset==offset)return &one;return nullptr; }
// Returns the archive, or null with the reason. Nothing is remembered between calls.
const Archive* owned(uintptr_t caller,void* context,const void* descriptor,const char*& reason) noexcept {
    try {
        reason=nullptr;
        if(scoped::diagnosing)return nullptr;
        std::array<uint8_t,40> desc{};
        const auto descriptor_at=reinterpret_cast<uintptr_t>(descriptor),context_at=reinterpret_cast<uintptr_t>(context);
        if(!read(descriptor_at,desc.data(),desc.size()))return nullptr;
        const auto one=at_offset(value<uint64_t>(desc.data()+0x20));
        if(!one)return nullptr;
        const auto device=value<uintptr_t>(desc.data()+0x10);const auto handle=value<uint64_t>(desc.data()+0x18);
        Parent first;
        if(!parent(device,handle,first))return nullptr;
        // From here on the call is about this place in the pinned file, so a refusal is worth a line.
        if(state.load()!=static_cast<int>(Data::accepted)){reason="data-not-accepted";return nullptr;}
        if(!from_mount(caller)){reason="caller";return nullptr;}
        if(desc[8]!=0){reason="flags";return nullptr;}
        std::array<uint8_t,16> ctx{};
        if(!read(context_at,ctx.data(),ctx.size())){reason="context";return nullptr;}
        if(value<uint32_t>(ctx.data())!=0){reason="mode";return nullptr;}
        const auto table=value<uintptr_t>(ctx.data()+8);
        std::array<uint8_t,64> header{};
        if(!read(table,header.data(),header.size())||!std::equal(header.begin(),header.end(),one->table.begin())){reason="header";return nullptr;}
        std::vector<uint8_t> bytes(one->table.size()); // never a length from the header
        if(!read(table,bytes.data(),bytes.size())||!exact_bytes(bytes,one->table)){reason="table";return nullptr;}
        std::array<uint8_t,16> last_ctx{};std::array<uint8_t,40> last_desc{};Parent last;
        if(!read(context_at,last_ctx.data(),last_ctx.size())||last_ctx!=ctx||!read(descriptor_at,last_desc.data(),last_desc.size())||last_desc!=desc||
            !parent(device,handle,last)||last.descriptor!=first.descriptor||last.device!=first.device||
            !same_call(caller)||!scoped::matches(scoped::body_rva,scoped::body_guard)){reason="changed-during-check";return nullptr;}
        return one;
    }catch(...){return nullptr;}
}
std::string place(uintptr_t caller,void* context,const void* descriptor) {
    std::array<uint8_t,40> desc{};std::array<uint8_t,16> ctx{};
    const bool d=read(reinterpret_cast<uintptr_t>(descriptor),desc.data(),desc.size()),c=read(reinterpret_cast<uintptr_t>(context),ctx.data(),ctx.size());
    return " caller="+(caller>=scoped::base&&caller-scoped::base<scoped::image_size?number_hex(caller-scoped::base):std::string("outside"))+
        " mode="+(c?std::to_string(value<uint32_t>(ctx.data())):std::string("unreadable"))+" flags="+(d?std::to_string(desc[8]):std::string("unreadable"))+
        " offset="+(d?number_hex(value<uint64_t>(desc.data()+0x20)):std::string("unreadable"));
}
uint8_t wrapper(void* context,const void* descriptor) {
    const auto caller=reinterpret_cast<uintptr_t>(_ReturnAddress());
    const char* reason=nullptr;
    if(const auto one=owned(caller,context,descriptor,reason)){
        const auto index=static_cast<size_t>(one-archives.data());
        const auto result=scoped::body_validator(context,0);
        try{scoped::log("UCP_NESTED_GATE accepted name="+one->name+place(caller,context,descriptor)+" completeStoredTocSha256="+digests[index]+" nativeCheckSignature=false nativeReturnAL="+std::to_string(result));}catch(...){}
        return result;
    }
    scoped::Proof proof;
    if(scoped::is_owned_mode1(caller,context,descriptor,proof)){
        const auto result=scoped::body_validator(context,0);
        scoped::accepted.fetch_add(1);state.store(static_cast<int>(result?Data::accepted:Data::refused));
        try{scoped::log("UCP_NESTED_GATE data archive accepted caller=FC2669 mode=1 flags=0 completeStoredTocSha256="+proof.scope->table_hash_text+" nativeCheckSignature=false nativeReturnAL="+std::to_string(result));}catch(...){}
        return result;
    }
    const auto result=scoped::dispatch(caller,context,descriptor);
    if(reason&&seen.fetch_add(1)<reports)try{scoped::log("UCP_NESTED_GATE forwarded reason="+std::string(reason)+place(caller,context,descriptor)+" originalReturnAL="+std::to_string(result));}catch(...){}
    return result;
}
// The shared installer asks for its own wrapper. Only that one function is exchanged.
Vm6Result VM6_CALL hook(void* context,uint64_t address,void* detour,void** original) {
    if(detour!=reinterpret_cast<void*>(&scoped::wrapper))return VM6_UNSUPPORTED;
    data=&scoped::scopes[data_at]; // the shared installer has filled its list and changes it no more
    return real->install_hook(context,address,reinterpret_cast<void*>(&wrapper),original);
}
} // namespace

Data data_state() noexcept { return static_cast<Data>(state.load()); }
Vm6Result install(std::span<const scoped::Config> configs,size_t data_index,std::vector<Archive> wanted) noexcept {
    try {
        if(real||configs.empty()||data_index>=configs.size()||!configs[data_index].enable_mode1_data||wanted.empty()||wanted.size()>32)return VM6_UNSUPPORTED;
        const auto api=configs.front().api;
        if(!api||api->size<sizeof(Vm6ModApiV1)||!api->install_hook)return VM6_UNSUPPORTED_ABI;
        const auto size=configs[data_index].candidate_size;
        std::vector<std::string> names;
        for(size_t i=0;i<wanted.size();i++){
            const auto& one=wanted[i];std::array<uint8_t,32> digest{};
            if(one.name.empty()||!one.offset||(one.offset&4095)||!valid_stored_table(one.table)||one.offset>size||one.table.size()>size-one.offset||
                !scoped::sha256(one.table,digest)||digest!=one.table_sha256||digest==one.original_sha256)return VM6_UNSUPPORTED;
            for(size_t j=0;j<i;j++)if(wanted[j].name==one.name||wanted[j].offset==one.offset||wanted[j].table_sha256==one.table_sha256)return VM6_UNSUPPORTED;
            names.push_back(scoped::hex(digest));
        }
        std::vector<scoped::Config> own(configs.begin(),configs.end());
        for(const auto& one:own)if(one.api!=api)return VM6_UNSUPPORTED;
        real=api;through=*api;through.install_hook=&hook;data_at=data_index;archives=std::move(wanted);digests=std::move(names);
        for(auto& one:own)one.api=&through;
        const auto result=scoped::install_scopes(own);
        if(result==VM6_OK)for(size_t i=0;i<archives.size();i++)scoped::log("UCP_NESTED_GATE ready name="+archives[i].name+" offset="+number_hex(archives[i].offset)+" tableBytes="+std::to_string(archives[i].table.size())+" tableSha256="+digests[i]);
        return result;
    }catch(...){return VM6_UNSUPPORTED;}
}
} // namespace ucp::archive::nested

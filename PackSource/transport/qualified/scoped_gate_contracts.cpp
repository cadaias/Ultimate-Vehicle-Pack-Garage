#include "scoped_gate.cpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ucp::archive::scoped;
Vm6SessionV1 session_data{};Vm6TitleSnapshotV1 title_data{};
bool bad_guard=false,source_owned=true,unreadable=false,throw_original=false;
int hook_calls=0,original_calls=0,body_calls=0,source_calls=0;
void* expected_context=nullptr;const void* expected_descriptor=nullptr;
const void* expected_device=reinterpret_cast<const void*>(0x12345000);
uint8_t original_al=0xa5,body_al=0x7e;
std::vector<std::string> logs;
struct Region { uintptr_t at;size_t size; };std::vector<Region> regions;
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
const Vm6SessionV1* VM6_CALL session_mock(void*){return &session_data;}
Vm6Result VM6_CALL title_mock(void*,Vm6TitleSnapshotV1* out){*out=title_data;return VM6_OK;}
void VM6_CALL log_mock(void*,uint32_t,const char* text){logs.emplace_back(text);}
Vm6Result VM6_CALL read_mock(void*,uint64_t at,void* out,size_t count){
    auto code=[&](uintptr_t rva,const auto& guard){
        if(at!=title_data.image_base+rva||count!=guard.size())return false;
        std::memcpy(out,guard.data(),count);if(bad_guard)static_cast<uint8_t*>(out)[0]^=255;return true;
    };
    if(code(wrapper_rva,wrapper_guard)||code(body_rva,body_guard)||code(ucp::archive::copied_mount_return_rva-5,caller_guard))return VM6_OK;
    if(unreadable)return VM6_UNSUPPORTED;
    for(const auto& r:regions)if(at>=r.at&&count<=r.size&&at-r.at<=r.size-count){std::memcpy(out,reinterpret_cast<const void*>(at),count);return VM6_OK;}
    return VM6_UNSUPPORTED;
}
uint8_t original_mock(void* context,const void* descriptor){
    original_calls++;require(context==expected_context&&descriptor==expected_descriptor,"Original wrapper argument pointers changed");
    if(throw_original)throw std::runtime_error("original behavior");return original_al;
}
uint8_t body_mock(void* context,uint8_t check){
    body_calls++;require(context==expected_context&&check==0,"Native body must keep context and select only checkSignature=false");
    return body_al;
}
Vm6Result VM6_CALL hook_mock(void*,uint64_t at,void*,void** original){
    require(at==title_data.image_base+wrapper_rva,"Only signature wrapper can be hooked");
    hook_calls++;*original=reinterpret_cast<void*>(&original_mock);return VM6_OK;
}
bool owns_mock(void* context,const void* device,uint64_t handle,uint64_t offset,uint64_t size) noexcept {
    source_calls++;
    return source_owned&&context==&source_owned&&device==expected_device&&handle==0x56789000&&offset==0&&size==1000000;
}
template<class T,size_t N> void put(std::array<uint8_t,N>& data,size_t at,T number){std::memcpy(data.data()+at,&number,sizeof(number));}
}
int main(int argc,char** argv){
    try{
        require(argc==2,"Supply original stored TOC fixture");
        std::ifstream input(std::filesystem::path(argv[1]),std::ios::binary);
        std::vector<uint8_t> original((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
        require(original.size()==137024,"Original TOC fixture length");
        auto candidate=original;candidate[80]^=1;
        Vm6ModApiV1 api{};api.size=sizeof(api);api.abi_major=1;api.session=session_mock;api.title_snapshot=title_mock;
        api.read_memory=read_mock;api.install_hook=hook_mock;api.log=log_mock;
        session_data.size=sizeof(session_data);session_data.play_mode=VM6_PLAY_CLEAN;
        title_data.size=sizeof(title_data);title_data.image_base=0x140000000;title_data.image_size=image_size;
        std::copy(title_hash.begin(),title_hash.end(),title_data.executable_sha256);
        Config config;config.api=&api;config.canonical_path="C:/owned/vehicle_metadata.rpf";config.candidate_size=1000000;
        config.candidate_sha256[0]=1;config.original_toc=original;config.candidate_toc=candidate;config.owner_context=&source_owned;config.owns_source=owns_mock;
        require(install(Config{})==VM6_UNSUPPORTED_ABI&&hook_calls==0,"Absent API refuses without hook");
        require(install(config)==VM6_NOT_MODDED&&hook_calls==0,"Clean session refuses without hook");session_data.play_mode=VM6_PLAY_MODDED;
        title_data.executable_sha256[0]^=1;require(install(config)==VM6_UNSUPPORTED&&hook_calls==0,"Wrong title refuses");title_data.executable_sha256[0]^=1;
        bad_guard=true;require(install(config)==VM6_UNSUPPORTED&&hook_calls==0,"Wrong native guard refuses");bad_guard=false;
        auto bad=config;bad.candidate_toc=original;require(install(bad)==VM6_UNSUPPORTED&&hook_calls==0,"Original stored table cannot be an exception");
        bad=config;bad.original_toc=candidate;require(install(bad)==VM6_UNSUPPORTED&&hook_calls==0,"Unknown original pin refuses");
        bad=config;bad.candidate_sha256=original_archive_hash;require(install(bad)==VM6_UNSUPPORTED&&hook_calls==0,"Original whole archive cannot be an exception");
        bad=config;bad.owns_source=nullptr;require(install(bad)==VM6_UNSUPPORTED&&hook_calls==0,"Missing current source proof refuses");
        require(install(config)==VM6_OK&&hook_calls==1,"Verified configuration activates one VM6-owned wrapper hook");
        require(install(config)==VM6_SERVICE_CONFLICT&&hook_calls==1,"Repeated install cannot alter live pins");
        body_validator=&body_mock;
        std::array<uint8_t,16> context{};std::array<uint8_t,40> descriptor{};
        auto table=candidate;put(context,8,reinterpret_cast<uintptr_t>(table.data()));
        put(descriptor,0x10,reinterpret_cast<uintptr_t>(expected_device));put(descriptor,0x18,uint64_t{0x56789000});
        regions={{reinterpret_cast<uintptr_t>(context.data()),context.size()},{reinterpret_cast<uintptr_t>(descriptor.data()),descriptor.size()},{reinterpret_cast<uintptr_t>(table.data()),table.size()}};
        expected_context=context.data();expected_descriptor=descriptor.data();
        const auto initial_context=context;const auto initial_descriptor=descriptor;const auto initial_table=table;
        const auto caller=base+ucp::archive::copied_mount_return_rva;
        require(dispatch(caller,context.data(),descriptor.data())==0x7e&&body_calls==1&&original_calls==0,"Exact candidate uses native body and preserves non-bool-normalized AL");
        body_al=0;require(dispatch(caller,context.data(),descriptor.data())==0&&body_calls==2,"Native body failure is returned as failure");
        require(table==initial_table&&context==initial_context&&descriptor==initial_descriptor,"Gate never changes observed source bytes or flags");
        source_owned=false;require(dispatch(caller,context.data(),descriptor.data())==0xa5&&original_calls==1,"Revoked source ownership forwards exact original AL");source_owned=true;
        put(descriptor,0x20,uint64_t{1});require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Nonzero archive source offset forwards");put(descriptor,0x20,uint64_t{0});
        put(descriptor,0x18,uint64_t{0x56789001});require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Untracked native handle forwards");put(descriptor,0x18,uint64_t{0x56789000});
        put(descriptor,0x10,uintptr_t{0x12345001});require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Other native device forwards");put(descriptor,0x10,reinterpret_cast<uintptr_t>(expected_device));
        table[80]^=2;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Changed or decrypted candidate forwards");table[80]^=2;
        std::copy(original.begin(),original.end(),table.begin());require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Original table still forwards on an owned source");std::copy(candidate.begin(),candidate.end(),table.begin());
        const int before=source_calls;
        for(const auto mode:{1u,2u}){put(context,0,mode);require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Mode1 and mode2 forward");}put(context,0,0u);
        descriptor[8]=1;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Native already-skip-signature flag forwards");descriptor[8]=2;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Unknown flag forwards");descriptor[8]=0;
        require(dispatch(base+0xfc2669,context.data(),descriptor.data())==0xa5,"Ordinary Local mount caller forwards");
        require(source_calls==before,"Unsupported callers/modes/flags never consult ownership callback");
        unreadable=true;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Diagnostic read failure forwards");unreadable=false;
        diagnosing=true;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Diagnostic reentry forwards");diagnosing=false;
        throw_original=true;bool propagated=false;try{dispatch(base+0xfc2669,context.data(),descriptor.data());}catch(const std::runtime_error&){propagated=true;}throw_original=false;
        require(propagated,"Original faults are not swallowed into a successful result");
        candidate[80]^=4;original[80]^=4;body_al=0x19;
        require(dispatch(caller,context.data(),descriptor.data())==0x19&&body_calls==3,"Copied private pins survive producer mutation and preserve actual body result");
        const auto summary=stats();require(summary.accepted==3&&summary.forwarded==14&&summary.source_misses==4&&summary.table_misses==2,"Ownership/forwarding counters");
        require(std::any_of(logs.begin(),logs.end(),[](const auto& text){return text.find("nativeReturnAL=0 ")!=std::string::npos;}),"Native failure recorded without normalization");
        std::cout<<"PASS guarded one-owner hook, exact current source and whole TOC, native false-check body/result, original argument/result/fault forwarding and immutable private pins\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}

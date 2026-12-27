#include "scoped_gate.hpp"
#include "scoped_identity.hpp"
#include "mode1_guards.hpp"
#include <Windows.h>
#include <bcrypt.h>
#include <intrin.h>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <limits>
#include <mutex>
#include <string>
#include <vector>
#ifndef UCP_OBSERVE_FORWARDED_CANDIDATES
#define UCP_OBSERVE_FORWARDED_CANDIDATES 0
#endif

namespace ucp::archive::scoped {
namespace {
constexpr uintptr_t wrapper_rva=0x008ec200,body_rva=0x008ec210;
constexpr uint64_t image_size=0x0b06d000;
constexpr std::array<uint8_t,13> wrapper_guard{0x8a,0x42,0x08,0xa8,0x01,0x0f,0x94,0xc2,0xe9,0x03,0,0,0};
constexpr std::array<uint8_t,12> body_guard{0x56,0x57,0x53,0x48,0x83,0xec,0x20,0x89,0xd3,0x48,0x89,0xce};
constexpr std::array<uint8_t,5> caller_guard{0xe8,0xf6,0x39,0x94,0xff};
constexpr std::array<uint8_t,32> title_hash{
    0xe9,0x50,0x20,0xb2,0xfa,0x4a,0x72,0x1d,0xb3,0xdf,0x59,0xfd,0xec,0xf7,0x56,0x21,
    0x73,0x0a,0xc5,0x59,0xd8,0x83,0x52,0x52,0xf6,0xc3,0xb6,0x58,0xd5,0xa0,0x89,0x93};
constexpr std::array<uint8_t,32> original_toc_hash{
    0x7b,0xad,0x8d,0x9d,0x09,0xa8,0xba,0x0d,0x22,0x1c,0x0a,0xc8,0xe2,0x14,0xbf,0xa7,
    0x44,0x29,0x38,0xb5,0xd3,0xc4,0x9b,0x2f,0x2a,0x26,0x5e,0xda,0xef,0xc2,0x0e,0x63};
constexpr std::array<uint8_t,32> original_archive_hash{
    0x1f,0xbc,0xbd,0x14,0x52,0xe6,0xf4,0xcf,0xde,0xe7,0x46,0x18,0x0e,0xe2,0xa3,0x68,
    0x6c,0xac,0xdf,0x7d,0xdc,0x77,0x6f,0xcb,0x69,0x03,0x62,0xf0,0x26,0x20,0x8c,0x04};
// The only second supported original is the measured donor sport archive.
constexpr std::array<uint8_t,32> sport_toc_hash{
    0x78,0x15,0x5c,0x89,0xeb,0xd2,0x02,0x83,0xe4,0xbd,0xac,0x9d,0x5c,0xcc,0xca,0x35,
    0xb1,0xca,0x99,0x0c,0x87,0x9f,0x8a,0x7f,0x4a,0x06,0x62,0xbb,0x9a,0xe9,0xad,0xad};
constexpr std::array<uint8_t,32> sport_archive_hash{
    0x76,0x99,0x69,0x4b,0x56,0xd0,0x81,0xd4,0x0b,0x75,0xc9,0x00,0xe1,0x9c,0xfd,0xdd,
    0x10,0x86,0x99,0x93,0x6c,0x66,0x8b,0xfa,0x49,0x8d,0x8e,0x7b,0xea,0x0a,0xeb,0x4f};
// Measured top-level data.rpf. A third scope still requires this exact original
// table, an independently pinned candidate and its own live source proof.
constexpr std::array<uint8_t,32> data_toc_hash{
    0x29,0x4d,0xb4,0x09,0xd7,0x25,0xa2,0x80,0xca,0x51,0x0a,0xfe,0x9b,0x41,0xaf,0xc4,
    0x0e,0x4c,0x35,0x09,0x55,0x45,0xc9,0xf1,0x02,0x59,0x76,0x73,0x9e,0xda,0x7f,0x42};
constexpr std::array<uint8_t,32> data_archive_hash{
    0xe5,0xaf,0x62,0x9e,0xf4,0x58,0xbb,0x7b,0xe5,0x5c,0xae,0x3d,0xc8,0x90,0xc6,0x96,
    0x13,0xc8,0x02,0x80,0x60,0xac,0x76,0x5d,0x54,0xa4,0xcc,0xd7,0x39,0x91,0x64,0x0c};
using Wrapper=uint8_t (*)(void*,const void*);
using Body=uint8_t (*)(void*,uint8_t);
const Vm6ModApiV1* host=nullptr;
uintptr_t base=0;
struct Scope {
    Config owner;
    std::string canonical_path,table_hash_text;
    std::vector<uint8_t> original_table,candidate_table;
    bool original_is_data=false;
};
std::vector<Scope> scopes;
Wrapper original_wrapper=nullptr;
Body body_validator=nullptr;
std::mutex install_mutex;
std::atomic<bool> installed{false};
std::atomic<uint64_t> accepted{0},forwarded{0},source_misses{0},table_misses{0};
thread_local bool diagnosing=false;
#if UCP_OBSERVE_FORWARDED_CANDIDATES
constexpr uint64_t forward_observation_limit=16;
std::atomic<uint64_t> forward_observations{0};
#endif

template<class T> T value(const uint8_t* bytes) noexcept { T number{};std::memcpy(&number,bytes,sizeof(number));return number; }
std::string hex(std::span<const uint8_t> bytes) {
    static constexpr char digits[]="0123456789abcdef";
    std::string text(bytes.size()*2,'0');for(size_t i=0;i<bytes.size();i++){text[i*2]=digits[bytes[i]>>4];text[i*2+1]=digits[bytes[i]&15];}return text;
}
std::string number_hex(uint64_t number) {
    std::array<uint8_t,8> bytes{};for(size_t i=0;i<bytes.size();i++)bytes[bytes.size()-i-1]=static_cast<uint8_t>(number>>(i*8));return hex(bytes);
}
bool sha256(std::span<const uint8_t> bytes,std::array<uint8_t,32>& digest) noexcept {
    if(bytes.size()>(std::numeric_limits<ULONG>::max)())return false;
    BCRYPT_ALG_HANDLE algorithm=nullptr;
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
    const auto result=BCryptHash(algorithm,nullptr,0,const_cast<PUCHAR>(bytes.data()),static_cast<ULONG>(bytes.size()),digest.data(),static_cast<ULONG>(digest.size()));
    BCryptCloseAlgorithmProvider(algorithm,0);return result>=0;
}
void log(const std::string& text) noexcept {
    if(diagnosing||!host||!host->log)return;
    diagnosing=true;try{host->log(host->context,VM6_LOG_INFO,text.c_str());}catch(...){}diagnosing=false;
}
bool read(uintptr_t address,void* out,size_t count) noexcept {
    return host&&address&&count&&count<=maximum_table_size&&
        address<=(std::numeric_limits<uintptr_t>::max)()-count&&
        host->read_memory(host->context,address,out,count)==VM6_OK;
}
template<size_t N> bool matches(uintptr_t rva,const std::array<uint8_t,N>& expected) noexcept {
    std::array<uint8_t,N> observed{};
    return read(base+rva,observed.data(),observed.size())&&observed==expected;
}
struct Proof { uintptr_t device=0,table=0;uint64_t handle=0,offset=0;const Scope* scope=nullptr;uint8_t mode=0; };
using namespace mode1_guards;
struct Mode1Snapshot {
    std::array<uint8_t,72> context{};
    std::vector<uint8_t> main,external,raw_tail;
    uintptr_t main_begin=0,external_begin=0,external_records_begin=0;
    bool eligible=false,context_read=false,layout_guard=false,bounds=false,main_read=false,external_read=false,raw_tail_read=false;
    bool stored_main_match=false,stored_external_index_match=false,stored_raw_tail_match=false;
};
Mode1Snapshot capture_mode1(const Scope& scope,void* context,uintptr_t table) {
    Mode1Snapshot out;
    // This bounded capture makes no authorization decision. The separate
    // predicate requires exact data provenance, complete bytes and rereads.
    constexpr size_t main_size=62752,external_size=1400,raw_tail_size=6992,stored_size=69744;
    if(scope.original_table.size()!=69728||scope.candidate_table.size()!=stored_size||
        value<uint32_t>(scope.candidate_table.data()+8)!=main_size||
        value<uint16_t>(scope.candidate_table.data()+0x22)!=1||
        value<uint32_t>(scope.candidate_table.data()+0x24)!=699||scope.candidate_table[0x2c]!=2)return out;
    out.eligible=true;
    out.context_read=read(reinterpret_cast<uintptr_t>(context),out.context.data(),out.context.size());
    if(!out.context_read||value<uint32_t>(out.context.data())!=1||value<uintptr_t>(out.context.data()+8)!=table)return out;
    // 87B0B0 reads externalCount/entryCount/indexWidth from the pinned header.
    // 87B0F0 builds indexBegin=align(input,width), recordsBegin=align8(indexBegin+count*width).
    // The complete raw tail also contains the records after that index array.
    out.layout_guard=matches(0x87b0b0,mode1_external_guard)&&matches(0x87b0f0,mode1_extent_guard)&&
        matches(0x1fb26ec,mode1_tail_read_guard)&&matches(0x69da8,mode1_allocator_alignment_guard);
    out.main_begin=table;out.external_begin=value<uintptr_t>(out.context.data()+0x38);out.external_records_begin=value<uintptr_t>(out.context.data()+0x40);
    const auto fixed_bytes=uint64_t{1}*699*2;
    const auto rounded=(fixed_bytes+7)&~uint64_t{7};
    out.bounds=out.layout_guard&&rounded==external_size&&out.external_begin&&!(out.external_begin&15)&&
        out.external_records_begin>=out.external_begin&&out.external_records_begin-out.external_begin==external_size&&!(out.external_records_begin&7)&&
        out.external_begin<=(std::numeric_limits<uintptr_t>::max)()-raw_tail_size&&
        table<=(std::numeric_limits<uintptr_t>::max)()-main_size&&
        (out.external_begin+raw_tail_size<=table||out.external_begin>=table+main_size)&&
        value<uintptr_t>(out.context.data()+0x10)==table+64&&value<uintptr_t>(out.context.data()+0x18)==table+96&&
        value<uintptr_t>(out.context.data()+0x20)==table+432&&value<uintptr_t>(out.context.data()+0x28)==table+600&&
        value<uintptr_t>(out.context.data()+0x30)==table+8992;
    if(!out.bounds)return out;
    out.main.resize(main_size);out.external.resize(external_size);out.raw_tail.resize(raw_tail_size);
    out.main_read=read(table,out.main.data(),out.main.size());
    out.external_read=read(out.external_begin,out.external.data(),out.external.size());
    out.raw_tail_read=read(out.external_begin,out.raw_tail.data(),out.raw_tail.size());
    out.stored_main_match=out.main_read&&std::equal(out.main.begin(),out.main.end(),scope.candidate_table.begin());
    out.stored_external_index_match=out.external_read&&std::equal(out.external.begin(),out.external.end(),scope.candidate_table.begin()+main_size);
    out.stored_raw_tail_match=out.raw_tail_read&&std::equal(out.raw_tail.begin(),out.raw_tail.end(),scope.candidate_table.begin()+main_size);
    return out;
}
#if UCP_OBSERVE_FORWARDED_CANDIDATES
struct ForwardObservation { uint64_t ordinal=0; };
std::string mode1_snapshot_fields(const Mode1Snapshot& snapshot,uint64_t ordinal) {
    if(!snapshot.eligible)return " mode1SnapshotEligible=false";
    std::string fields=" mode1SnapshotEligible=true mode1ContextReadable="+std::string(snapshot.context_read?"true":"false")+
        " mode1ContextRaw72="+(snapshot.context_read?hex(snapshot.context):"unreadable")+
        " mode1LayoutGuards="+(snapshot.layout_guard?"true":"false")+" mode1Bounds="+(snapshot.bounds?"true":"false")+
        " mainBegin="+number_hex(snapshot.main_begin)+" mainBytes=62752 externalBegin="+number_hex(snapshot.external_begin)+
        " externalRecordsBegin="+number_hex(snapshot.external_records_begin)+" externalIndexBytes=1400 rawTailBytes=6992 mainReadable="+(snapshot.main_read?"true":"false")+
        " externalReadable="+(snapshot.external_read?"true":"false")+" mainMatchesStoredPrefix="+(snapshot.stored_main_match?"true":"false")+
        " externalIndexMatchesStoredAtSplit="+(snapshot.stored_external_index_match?"true":"false")+
        " rawTailReadable="+(snapshot.raw_tail_read?"true":"false")+" rawTailMatchesStoredAtSplit="+(snapshot.stored_raw_tail_match?"true":"false")+
        " completeRawStoredTocMatch="+((snapshot.stored_main_match&&snapshot.stored_raw_tail_match)?"true":"false");
    if(!snapshot.main_read||!snapshot.external_read||!snapshot.raw_tail_read)return fields;
    std::array<uint8_t,32> main_digest{},external_digest{},tail_digest{},whole_digest{};
    std::vector<uint8_t> whole=snapshot.main;whole.insert(whole.end(),snapshot.raw_tail.begin(),snapshot.raw_tail.end());
    if(!sha256(snapshot.main,main_digest)||!sha256(snapshot.external,external_digest)||!sha256(snapshot.raw_tail,tail_digest)||!sha256(whole,whole_digest))return fields+" mode1HashFailed=true";
    fields+=" mainSha256="+hex(main_digest)+" externalIndexSha256="+hex(external_digest)+" rawTailSha256="+hex(tail_digest)+" completeRawStoredTocSha256="+hex(whole_digest);
    const auto session=host->session(host->context);
    if(!session||!session->diagnostics_dir)return fields+" mode1FilesWritten=false";
    const std::filesystem::path directory(std::u8string(reinterpret_cast<const char8_t*>(session->diagnostics_dir)));
    if(!directory.is_absolute()||!std::filesystem::is_directory(directory))return fields+" mode1FilesWritten=false";
    const auto stem="ucp-mode1-before-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(ordinal);
    auto write_file=[&](const char* suffix,std::span<const uint8_t> bytes){
        const auto file=directory/(stem+suffix);
        const auto handle=CreateFileW(file.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle==INVALID_HANDLE_VALUE)return false;
        DWORD written=0;const auto ok=WriteFile(handle,bytes.data(),static_cast<DWORD>(bytes.size()),&written,nullptr)&&written==bytes.size();
        CloseHandle(handle);return ok;
    };
    const bool context_written=write_file("-context.bin",snapshot.context);
    const bool main_written=write_file("-main.bin",snapshot.main);
    const bool external_written=write_file("-external.bin",snapshot.external);
    const bool tail_written=write_file("-raw-tail.bin",snapshot.raw_tail);
    return fields+" mode1FileStem="+stem+" mode1ContextWritten="+(context_written?"true":"false")+
        " mode1MainWritten="+(main_written?"true":"false")+" mode1ExternalWritten="+(external_written?"true":"false")+" mode1RawTailWritten="+(tail_written?"true":"false");
}
ForwardObservation observe_forward(uintptr_t caller,void* context,const void* descriptor) noexcept {
    // This routine cannot authorize a call. It observes only the path whose
    // unchanged predicate has already selected the original wrapper.
    if(diagnosing||!host||forward_observations.load()>=forward_observation_limit)return {};
    struct Restore { bool previous=diagnosing;Restore(){diagnosing=true;}~Restore(){diagnosing=previous;} };
    try {
        std::string message;
        bool relevant=false;const Scope* mode1_scope=nullptr;uintptr_t mode1_table=0;
        {
            Restore restore;
            std::array<uint8_t,16> ctx{};std::array<uint8_t,40> desc{};std::array<uint8_t,64> header{};
            const bool context_read=read(reinterpret_cast<uintptr_t>(context),ctx.data(),ctx.size());
            const bool descriptor_read=read(reinterpret_cast<uintptr_t>(descriptor),desc.data(),desc.size());
            const auto device=descriptor_read?value<uintptr_t>(desc.data()+0x10):0;
            const auto handle=descriptor_read?value<uint64_t>(desc.data()+0x18):0;
            const auto offset=descriptor_read?value<uint64_t>(desc.data()+0x20):0;
            const auto table=context_read?value<uintptr_t>(ctx.data()+8):0;
            const bool header_read=table&&read(table,header.data(),header.size());
            std::string owners="[";
            for(size_t i=0;i<scopes.size();i++){
                const auto& scope=scopes[i];
                const bool owns=descriptor_read&&scope.owner.owns_source(scope.owner.owner_context,
                    reinterpret_cast<const void*>(device),handle,offset,scope.owner.candidate_size);
                const bool prefix=header_read&&std::equal(header.begin(),header.end(),scope.candidate_table.begin());
                bool full_read=false,full_match=false;
                if(prefix&&context_read&&value<uint32_t>(ctx.data())!=1){
                    // Fixed immutable pin length only. Never follow a current
                    // header's length, even for an unknown mode or caller.
                    std::vector<uint8_t> bytes(scope.candidate_table.size());
                    full_read=read(table,bytes.data(),bytes.size());
                    full_match=full_read&&exact_bytes(bytes,scope.candidate_table);
                }
                if(caller==base+0xfc2669&&owns&&prefix&&context_read&&value<uint32_t>(ctx.data())==1&&desc[8]==0&&scope.original_table.size()==69728){
                    mode1_scope=&scope;mode1_table=table;
                }
                relevant=relevant||owns||full_match;
                if(i)owners+=",";
                owners+="{index:"+std::to_string(i)+",callbackCalled:"+(descriptor_read?"true":"false")+
                    ",ownsSource:"+(owns?"true":"false")+",candidatePrefixMatch:"+(prefix?"true":"false")+
                    ",completeRead:"+(full_read?"true":"false")+",fullCandidateTocMatch:"+(full_match?"true":"false")+"}";
            }
            owners+="]";
            if(!relevant)return {};
            message=" actualCaller="+number_hex(caller)+" callerRva="+
                (caller>=base&&caller-base<image_size?number_hex(caller-base):"outside-title")+
                " contextReadable="+(context_read?"true":"false")+
                " descriptorReadable="+(descriptor_read?"true":"false")+
                " mode="+(context_read?std::to_string(value<uint32_t>(ctx.data())):"unreadable")+
                " flags="+(descriptor_read?std::to_string(desc[8]):"unreadable")+
                " device="+number_hex(device)+" nativeHandle="+number_hex(handle)+" offset="+number_hex(offset)+
                " table="+number_hex(table)+" contextRaw16="+(context_read?hex(ctx):"unreadable")+
                " descriptorRaw40="+(descriptor_read?hex(desc):"unreadable")+
                " headerRaw64="+(header_read?hex(header):"unreadable")+" sources="+owners;
        }
        auto ordinal=forward_observations.load();
        while(ordinal<forward_observation_limit&&!forward_observations.compare_exchange_weak(ordinal,ordinal+1)){}
        if(ordinal>=forward_observation_limit)return {};
        if(mode1_scope){
            Restore restore;
            try{message+=mode1_snapshot_fields(capture_mode1(*mode1_scope,context,mode1_table),ordinal+1);}catch(...){message+=" mode1SnapshotFailed=true";}
        }
        log("UCP_FORWARD_OBSERVE before ordinal="+std::to_string(ordinal+1)+message);
        return {ordinal+1};
    }catch(...){return {};}
}
void observe_forward_result(ForwardObservation observation,uint8_t result) noexcept {
    if(!observation.ordinal)return;
    try{log("UCP_FORWARD_OBSERVE after ordinal="+std::to_string(observation.ordinal)+" originalReturnAL="+std::to_string(result));}catch(...){}
}
#endif
bool is_owned(uintptr_t caller,void* context,const void* descriptor,Proof& proof) noexcept {
    try {
        if(diagnosing||caller!=base+copied_mount_return_rva)return false;
        std::array<uint8_t,16> ctx{};std::array<uint8_t,40> desc{};
        if(!read(reinterpret_cast<uintptr_t>(context),ctx.data(),ctx.size())||value<uint32_t>(ctx.data())!=0||
            !read(reinterpret_cast<uintptr_t>(descriptor),desc.data(),desc.size())||desc[8]!=0)return false;
        const auto device=value<uintptr_t>(desc.data()+0x10);
        const auto handle=value<uint64_t>(desc.data()+0x18),offset=value<uint64_t>(desc.data()+0x20);
        const Scope* selected=nullptr;
        for(const auto& scope:scopes)if(scope.owner.owns_source(scope.owner.owner_context,reinterpret_cast<const void*>(device),handle,offset,scope.owner.candidate_size)){
            if(selected)return false; // ambiguous source ownership never authorizes
            selected=&scope;
        }
        if(!selected){
            if(source_misses.fetch_add(1)<8)log("UCP_SCOPED_GATE source-miss device="+number_hex(device)+" nativeHandle="+number_hex(handle)+" offset="+number_hex(offset));return false;
        }
        const auto& candidate_table=selected->candidate_table;
        const auto& original_table=selected->original_table;
        const auto pointer=value<uintptr_t>(ctx.data()+8);
        std::array<uint8_t,64> header{};
        if(!read(pointer,header.data(),header.size())||!std::equal(header.begin(),header.end(),candidate_table.begin())){
            if(table_misses.fetch_add(1)<8)log("UCP_SCOPED_GATE table-miss reason=header-or-read");return false;
        }
        // The size comes from the immutable private pin, never a current header.
        std::vector<uint8_t> table(candidate_table.size());
        if(!read(pointer,table.data(),table.size())){if(table_misses.fetch_add(1)<8)log("UCP_SCOPED_GATE table-miss reason=complete-read");return false;}
        const Prerequisites requirements{true,true,true};
        const TablePins pins{candidate_table,original_table};
        const Observation observed{caller-base,0,true,desc[8],table};
        if(qualify(requirements,pins,observed)!=Ownership::exact_owned_candidate){if(table_misses.fetch_add(1)<8)log("UCP_SCOPED_GATE table-miss reason=complete-comparison");return false;}
        proof={device,pointer,handle,offset,selected};
        return true;
    }catch(...){return false;}
}
bool separate(uintptr_t a,size_t an,uintptr_t b,size_t bn) noexcept {
    const auto maximum=(std::numeric_limits<uintptr_t>::max)();
    return a&&b&&an&&bn&&a<=maximum-an&&b<=maximum-bn&&(a+an<=b||b+bn<=a);
}
bool mode1_disjoint_inputs(uintptr_t table,uintptr_t tail,uintptr_t context_at,uintptr_t descriptor_at) noexcept {
    return separate(table,62752,tail,6992)&&separate(context_at,72,table,62752)&&separate(context_at,72,tail,6992)&&
        separate(descriptor_at,40,table,62752)&&separate(descriptor_at,40,tail,6992)&&separate(context_at,72,descriptor_at,40);
}
const Scope* unique_source(uintptr_t device,uint64_t handle,uint64_t offset) noexcept {
    const Scope* selected=nullptr;
    for(const auto& scope:scopes)if(scope.owner.owns_source(scope.owner.owner_context,
        reinterpret_cast<const void*>(device),handle,offset,scope.owner.candidate_size)){
        if(selected)return nullptr;
        selected=&scope;
    }
    return selected;
}
bool is_owned_mode1(uintptr_t caller,void* context,const void* descriptor,Proof& proof) noexcept {
    try{
        if(diagnosing||caller!=base+0xfc2669||
            std::none_of(scopes.begin(),scopes.end(),[](const auto& scope){return scope.owner.enable_mode1_data;}))return false;
        std::array<uint8_t,72> ctx{};std::array<uint8_t,40> desc{};
        const auto context_at=reinterpret_cast<uintptr_t>(context),descriptor_at=reinterpret_cast<uintptr_t>(descriptor);
        if(!read(context_at,ctx.data(),ctx.size())||value<uint32_t>(ctx.data())!=1||value<uint32_t>(ctx.data()+4)!=0||
            !read(descriptor_at,desc.data(),desc.size())||desc[8]!=0)return false;
        const auto device=value<uintptr_t>(desc.data()+0x10),table=value<uintptr_t>(ctx.data()+8);
        const auto handle=value<uint64_t>(desc.data()+0x18),offset=value<uint64_t>(desc.data()+0x20);
        const auto selected=unique_source(device,handle,offset);
        if(!selected||!selected->owner.enable_mode1_data||!selected->original_is_data||offset!=0)return false;
        // VM6 owns and patches the wrapper entry after installation. Only the
        // unhooked body/caller/layout bytes can be rechecked during dispatch.
        if(!matches(0xfc2664,mode1_caller_guard)||!matches(body_rva,body_guard))return false;
        std::array<uint8_t,64> header{};
        if(!table||(table&15)||!read(table,header.data(),header.size())||
            !std::equal(header.begin(),header.end(),selected->candidate_table.begin()))return false;
        const auto tail=value<uintptr_t>(ctx.data()+0x38);
        if(!mode1_disjoint_inputs(table,tail,context_at,descriptor_at))return false;
        // Two complete native input captures must independently match immutable
        // pins. No header-derived read lengths or partially compared tail exist.
        const auto first=capture_mode1(*selected,context,table);
        if(!first.bounds||!first.stored_main_match||!first.stored_raw_tail_match||first.context!=ctx)return false;
        const auto fresh=capture_mode1(*selected,context,table);
        if(!fresh.bounds||!fresh.stored_main_match||!fresh.stored_raw_tail_match||fresh.context!=ctx)return false;
        std::array<uint8_t,72> final_ctx{};std::array<uint8_t,40> final_desc{};
        if(!read(context_at,final_ctx.data(),final_ctx.size())||final_ctx!=ctx||
            !read(descriptor_at,final_desc.data(),final_desc.size())||final_desc!=desc||
            !matches(0xfc2664,mode1_caller_guard)||!matches(body_rva,body_guard)||
            unique_source(device,handle,offset)!=selected)return false;
        proof={device,table,handle,offset,selected,1};return true;
    }catch(...){return false;}
}
uint8_t dispatch(uintptr_t caller,void* context,const void* descriptor) {
    Proof proof;
    if(!is_owned(caller,context,descriptor,proof)&&!is_owned_mode1(caller,context,descriptor,proof)){
        forwarded.fetch_add(1);
#if UCP_OBSERVE_FORWARDED_CANDIDATES
        const auto observation=observe_forward(caller,context,descriptor);
#endif
        // The original call is outside every diagnostic catch. Unknown
        // arguments, exact AL values and native faults keep their behavior.
        const auto result=original_wrapper(context,descriptor);
#if UCP_OBSERVE_FORWARDED_CANDIDATES
        observe_forward_result(observation,result);
#endif
        return result;
    }
    const auto ordinal=accepted.fetch_add(1)+1;
    if(proof.mode==1){
        // No log or other native callback intervenes after the final context,
        // table and source checks. Keep every native preparation/decryption
        // stage and its exact AL/fault. Only the optional signature stage is off.
        const auto result=body_validator(context,0);
        try{log("UCP_SCOPED_GATE accepted="+std::to_string(ordinal)+" caller=FC2669 mode=1 flags=0 sourceScope=data completeStoredTocSha256="+
            proof.scope->table_hash_text+" mainBytes=62752 rawTailBytes=6992 nativeCheckSignature=false nativeReturnAL="+std::to_string(result)+
            " device="+number_hex(proof.device)+" nativeHandle="+number_hex(proof.handle)+" source="+proof.scope->canonical_path);}catch(...){}
        return result;
    }
    try{log("UCP_SCOPED_GATE accepted="+std::to_string(ordinal)+" caller=FA880A mode=0 flags=0 device="+number_hex(proof.device)+" nativeHandle="+number_hex(proof.handle)+" offset="+number_hex(proof.offset)+" table="+number_hex(proof.table)+" completeStoredTocSha256="+proof.scope->table_hash_text+" source="+proof.scope->canonical_path+" nativeCheckSignature=false");}catch(...){}
    // Outside all diagnostics catches. Keep all native preparation/parsing and
    // propagate its actual AL, including false or a non-normalized return byte.
    const auto result=body_validator(context,0);
    try{log("UCP_SCOPED_GATE nativeReturnAL="+std::to_string(result)+" accepted="+std::to_string(ordinal)+" originalForwarded="+std::to_string(forwarded.load()));}catch(...){}
    return result;
}
uint8_t wrapper(void* context,const void* descriptor) {
    return dispatch(reinterpret_cast<uintptr_t>(_ReturnAddress()),context,descriptor);
}
} // namespace

Vm6Result install(const Config& config) noexcept { return install_scopes(std::span<const Config>(&config,1)); }
Vm6Result install_scopes(std::span<const Config> configs) noexcept {
    try {
        std::lock_guard lock(install_mutex);
        if(installed.load())return VM6_SERVICE_CONFLICT;
        if(configs.empty()||configs.size()>3)return VM6_UNSUPPORTED;
        const auto api=configs.front().api;
        if(!api||api->size<sizeof(Vm6ModApiV1)||api->abi_major!=1||!api->session||!api->title_snapshot||
            !api->read_memory||!api->install_hook||!api->log)return VM6_UNSUPPORTED_ABI;
        const auto session=api->session(api->context);
        if(!session||session->size<sizeof(Vm6SessionV1)||session->play_mode!=VM6_PLAY_MODDED)return VM6_NOT_MODDED;
        Vm6TitleSnapshotV1 title{};title.size=sizeof(title);
        if(api->title_snapshot(api->context,&title)!=VM6_OK||!title.image_base||title.image_size!=image_size||
            !std::equal(title_hash.begin(),title_hash.end(),title.executable_sha256))return VM6_UNSUPPORTED;
        std::vector<Scope> prepared;prepared.reserve(configs.size());
        for(const auto& config:configs){
        if(config.api!=api||!config.canonical_path||!config.canonical_path[0]||!config.owns_source||
            !valid_stored_table(config.original_toc)||!valid_stored_table(config.candidate_toc)||
            config.candidate_size<config.candidate_toc.size()||exact_bytes(config.original_toc,config.candidate_toc)||
            config.candidate_sha256==std::array<uint8_t,32>{}||config.candidate_sha256==original_archive_hash||
            config.candidate_sha256==sport_archive_hash||config.candidate_sha256==data_archive_hash)
            return VM6_UNSUPPORTED;
        std::array<uint8_t,32> original_digest{},candidate_digest{};
        if(!sha256(config.original_toc,original_digest)||
            !((config.original_toc.size()==137024&&original_digest==original_toc_hash)||
              (config.original_toc.size()==175456&&original_digest==sport_toc_hash)||
              (config.original_toc.size()==69728&&original_digest==data_toc_hash))||
            !sha256(config.candidate_toc,candidate_digest))return VM6_UNSUPPORTED;
        const bool original_is_data=config.original_toc.size()==69728&&original_digest==data_toc_hash;
        if(config.enable_mode1_data&&(!original_is_data||config.candidate_toc.size()!=69744||
            !std::equal(config.original_toc.begin(),config.original_toc.begin()+4,config.candidate_toc.begin())||
            !std::equal(config.original_toc.begin()+12,config.original_toc.begin()+64,config.candidate_toc.begin()+12)||
            value<uint32_t>(config.candidate_toc.data()+4)!=69744||
            value<uint32_t>(config.candidate_toc.data()+8)!=62752||value<uint16_t>(config.candidate_toc.data()+0x22)!=1||
            value<uint32_t>(config.candidate_toc.data()+0x24)!=699||config.candidate_toc[0x2c]!=2))return VM6_UNSUPPORTED;
        for(const auto& previous:prepared)if(previous.canonical_path==config.canonical_path||
            previous.owner.candidate_sha256==config.candidate_sha256||exact_bytes(previous.original_table,config.original_toc)||
            exact_bytes(previous.candidate_table,config.candidate_toc)||exact_bytes(previous.original_table,config.candidate_toc)||
            exact_bytes(previous.candidate_table,config.original_toc))return VM6_UNSUPPORTED;
        Scope scope;scope.owner=config;scope.canonical_path=config.canonical_path;scope.table_hash_text=hex(candidate_digest);
        scope.original_is_data=original_is_data;
        scope.original_table.assign(config.original_toc.begin(),config.original_toc.end());
        scope.candidate_table.assign(config.candidate_toc.begin(),config.candidate_toc.end());prepared.push_back(std::move(scope));
        }
        host=api;base=static_cast<uintptr_t>(title.image_base);
        if(!matches(wrapper_rva,wrapper_guard)||!matches(body_rva,body_guard)||!matches(copied_mount_return_rva-5,caller_guard))return VM6_UNSUPPORTED;
        if(std::any_of(prepared.begin(),prepared.end(),[](const auto& scope){return scope.owner.enable_mode1_data;})&&
            (!matches(0xfc2664,mode1_caller_guard)||!matches(0x87b0b0,mode1_external_guard)||!matches(0x87b0f0,mode1_extent_guard)||
             !matches(0x1fb26ec,mode1_tail_read_guard)||!matches(0x69da8,mode1_allocator_alignment_guard)))return VM6_UNSUPPORTED;
        scopes=std::move(prepared);
        for(auto& scope:scopes){scope.owner.canonical_path=scope.canonical_path.c_str();scope.owner.original_toc=scope.original_table;scope.owner.candidate_toc=scope.candidate_table;}
        body_validator=reinterpret_cast<Body>(base+body_rva);
        const auto result=api->install_hook(api->context,base+wrapper_rva,reinterpret_cast<void*>(&wrapper),reinterpret_cast<void**>(&original_wrapper));
        if(result!=VM6_OK||!original_wrapper)return result==VM6_OK?VM6_PLUGIN_FAILED:result;
        installed.store(true);
        for(const auto& scope:scopes)log("UCP_SCOPED_GATE ready candidateFileSha256="+hex(scope.owner.candidate_sha256)+" candidateTocSha256="+scope.table_hash_text+" source="+scope.canonical_path+" policy=exact-owned-table-only");
        return VM6_OK;
    }catch(...){return VM6_UNSUPPORTED;}
}
Stats stats() noexcept { return {accepted.load(),forwarded.load(),source_misses.load(),table_misses.load()}; }
} // namespace ucp::archive::scoped

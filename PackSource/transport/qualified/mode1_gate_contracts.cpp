#define main unused_default_gate_contracts_main
#include "scoped_gate_contracts.cpp"
#undef main

namespace {
bool bad_mode1_guard=false,cross_source=false,throw_body=false;
unsigned tail_reads=0,mode1_reads=0,revoke_at=0;
enum class Mutation { none,tail_before_second,context_after_second,descriptor_after_second } mutation=Mutation::none;
std::vector<uint8_t>* active_tail=nullptr;
std::array<uint8_t,72>* active_context=nullptr;
std::array<uint8_t,40>* active_descriptor=nullptr;
Vm6Result VM6_CALL mode1_read(void* c,uint64_t at,void* out,size_t count){
    ++mode1_reads;
    if(hook_calls&&at==title_data.image_base+wrapper_rva&&count==wrapper_guard.size()){
        // Real VM6 hook installation replaces this prologue. A fixture that
        // always returns pristine bytes would hide an always-refuse live bug.
        std::memset(out,0xcc,count);return VM6_OK;
    }
    auto code=[&](uintptr_t rva,const auto& guard){
        if(at!=title_data.image_base+rva||count!=guard.size())return false;
        std::memcpy(out,guard.data(),count);if(bad_mode1_guard)static_cast<uint8_t*>(out)[0]^=255;return true;
    };
    if(code(0xfc2664,mode1_caller_guard)||code(0x87b0b0,mode1_external_guard)||code(0x87b0f0,mode1_extent_guard)||
       code(0x1fb26ec,mode1_tail_read_guard)||code(0x69da8,mode1_allocator_alignment_guard))return VM6_OK;
    if(count==6992){
        ++tail_reads;
        if(tail_reads==2&&mutation==Mutation::tail_before_second)active_tail->back()^=1;
    }
    const auto result=read_mock(c,at,out,count);
    if(count==6992&&tail_reads==2){
        if(mutation==Mutation::context_after_second)(*active_context)[4]=1;
        if(mutation==Mutation::descriptor_after_second)(*active_descriptor)[8]=2;
    }
    return result;
}
bool data_owns(void* owner,const void* device,uint64_t handle,uint64_t offset,uint64_t size) noexcept {
    const bool live=owns_mock(owner,device,handle,offset,size);
    return live&&(!revoke_at||static_cast<unsigned>(source_calls)<revoke_at);
}
bool other_owns(void*,const void* device,uint64_t handle,uint64_t offset,uint64_t size) noexcept {
    return cross_source&&device==expected_device&&handle==0x56789000&&offset==0&&size==1000000;
}
uint8_t mode1_body(void* context,uint8_t check){
    if(throw_body)throw std::runtime_error("native body fault");
    return body_mock(context,check);
}
std::vector<uint8_t> load(const char* name){std::ifstream input(std::filesystem::path(name),std::ios::binary);return {(std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>()};}
}
int main(int argc,char** argv){
    try{
        require(argc==4,"Supply original data TOC, original vehicle TOC, enabled/default-off");
        const bool enabled=std::strcmp(argv[3],"enabled")==0;
        require(enabled||std::strcmp(argv[3],"default-off")==0,"Explicit fixture state");
        auto original=load(argv[1]),vehicle=load(argv[2]);
        require(original.size()==69728&&vehicle.size()==137024,"Exact supported original fixtures");
        auto candidate=original,vehicle_candidate=vehicle;candidate.insert(candidate.begin()+62736,16,0);
        const uint32_t candidate_size=69744,candidate_main=62752;std::memcpy(candidate.data()+4,&candidate_size,4);std::memcpy(candidate.data()+8,&candidate_main,4);candidate[80]^=1;vehicle_candidate[80]^=1;
        Vm6ModApiV1 api{};api.size=sizeof(api);api.abi_major=1;api.session=session_mock;api.title_snapshot=title_mock;
        api.read_memory=mode1_read;api.install_hook=hook_mock;api.log=log_mock;
        session_data.size=sizeof(session_data);session_data.play_mode=VM6_PLAY_MODDED;
        title_data.size=sizeof(title_data);title_data.image_base=0x140000000;title_data.image_size=image_size;
        std::copy(title_hash.begin(),title_hash.end(),title_data.executable_sha256);
        Config config;config.api=&api;config.canonical_path="C:/owned/data.rpf";config.candidate_size=1000000;config.candidate_sha256[0]=1;
        config.original_toc=original;config.candidate_toc=candidate;config.owner_context=&source_owned;config.owns_source=data_owns;
        require(!config.enable_mode1_data,"Public configuration is default off");config.enable_mode1_data=enabled;
        auto other=config;other.canonical_path="C:/owned/vehicle.rpf";other.candidate_sha256[0]=2;
        other.original_toc=vehicle;other.candidate_toc=vehicle_candidate;other.owner_context=&cross_source;other.owns_source=other_owns;other.enable_mode1_data=false;
        if(enabled){
            auto wrong=other;wrong.enable_mode1_data=true;
            require(install(wrong)==VM6_UNSUPPORTED&&hook_calls==0,"A non-data original cannot opt in");
            bad_mode1_guard=true;require(install(config)==VM6_UNSUPPORTED&&hook_calls==0,"Mode1 native guard failure prevents installation");bad_mode1_guard=false;
            for(size_t byte=0;byte<64;byte++){auto changed_header=candidate;changed_header[byte]^=1;wrong=config;wrong.candidate_toc=changed_header;
                require(install(wrong)==VM6_UNSUPPORTED&&hook_calls==0,"Each exact candidate header byte is mandatory");}
            auto stale=original;stale[80]^=1;wrong=config;wrong.candidate_toc=stale;require(install(wrong)==VM6_UNSUPPORTED&&hook_calls==0,"Stale six-car data layout refuses before hooks");
        }
        const std::array<Config,2> configured{config,other};
        require(install_scopes(configured)==VM6_OK&&hook_calls==1,"Single owned hook with separate data and vehicle scopes");body_validator=&mode1_body;
        std::vector<uint8_t> main(candidate.begin(),candidate.begin()+62752),tail(candidate.begin()+62752,candidate.end());
        const auto table=reinterpret_cast<uintptr_t>(main.data()),external=reinterpret_cast<uintptr_t>(tail.data());
        require(!(table&15)&&!(external&15),"Native aligned memory fixtures");
        std::array<uint8_t,72> context{};std::array<uint8_t,40> descriptor{};
        put(context,0,uint32_t{1});put(context,8,table);put(context,0x10,table+64);put(context,0x18,table+96);put(context,0x20,table+432);
        put(context,0x28,table+600);put(context,0x30,table+8992);put(context,0x38,external);put(context,0x40,external+1400);
        put(descriptor,0x10,reinterpret_cast<uintptr_t>(expected_device));put(descriptor,0x18,uint64_t{0x56789000});
        expected_context=context.data();expected_descriptor=descriptor.data();active_context=&context;active_descriptor=&descriptor;active_tail=&tail;
        regions={{reinterpret_cast<uintptr_t>(context.data()),context.size()},{reinterpret_cast<uintptr_t>(descriptor.data()),descriptor.size()},{table,main.size()},{external,tail.size()}};
        const auto initial_context=context;
        const auto initial_descriptor=descriptor;
        const auto initial_main=main,initial_tail=tail;const auto caller=base+0xfc2669;
        auto invoke=[&](){tail_reads=0;return dispatch(caller,context.data(),descriptor.data());};
        if(!enabled){
            const auto owners=source_calls;
            require(invoke()==0xa5&&body_calls==0&&original_calls==1&&source_calls==owners,"Default off preserves original arguments/AL without source probes");
            throw_original=true;bool propagated=false;try{invoke();}catch(const std::runtime_error&){propagated=true;}
            require(propagated&&body_calls==0,"Default off original faults propagate");
            std::cout<<"PASS default-off mode1 original arguments, AL and faults; no data exception\n";return 0;
        }
        require(mode1_disjoint_inputs(table,external,reinterpret_cast<uintptr_t>(context.data()),reinterpret_cast<uintptr_t>(descriptor.data())),"Actual separate input regions qualify");
        for(size_t suffix=62736;suffix<62752;suffix++){
            require(!mode1_disjoint_inputs(table,external,table+suffix,reinterpret_cast<uintptr_t>(descriptor.data())),"Context overlapping each new main suffix byte is rejected by production range predicate");
            require(!mode1_disjoint_inputs(table,external,reinterpret_cast<uintptr_t>(context.data()),table+suffix),"Descriptor overlapping each new main suffix byte is rejected by production range predicate");
        }
        require(separate(table,62752,table+62752,72)&&separate(table,62752,table+62752,40),"Main range ends exactly at 62752");
        body_al=0x7e;
        require(invoke()==0x7e&&body_calls==1&&original_calls==0&&tail_reads==2,"Exact complete split candidate calls native body once and preserves full AL");
        body_al=0;require(invoke()==0&&body_calls==2,"Native body false remains failure");
        throw_body=true;bool body_fault=false;try{invoke();}catch(const std::runtime_error& e){body_fault=std::strcmp(e.what(),"native body fault")==0;}throw_body=false;
        require(body_fault&&original_calls==0,"Native body faults escape all diagnostic/proof catches");
        auto refused=[&](const char* reason){const auto bodies=body_calls,originals=original_calls;require(invoke()==original_al&&body_calls==bodies&&original_calls==originals+1,reason);};
        main[80]^=2;refused("Changed main segment forwards original");main[80]^=2;
        tail[5]^=2;refused("Changed external index forwards original");tail[5]^=2;
        tail.back()^=2;refused("Changed external record beyond1400 bytes forwards original");tail.back()^=2;
        std::fill(main.begin(),main.end(),uint8_t{0});std::copy(original.begin(),original.begin()+62736,main.begin());std::copy(original.begin()+62736,original.end(),tail.begin());
        refused("Original full table is never treated as a candidate");main=initial_main;tail=initial_tail;
        source_owned=false;refused("Revoked native source forwards");source_owned=true;
        cross_source=true;refused("Ambiguous cross-scope source cannot borrow authorization");cross_source=false;
        put(descriptor,0x18,uint64_t{0x56789001});refused("Unknown/reused source handle forwards");put(descriptor,0x18,uint64_t{0x56789000});
        put(descriptor,0x20,uint64_t{1});refused("Nonzero source offset forwards");put(descriptor,0x20,uint64_t{0});
        put(descriptor,0x10,uintptr_t{0x12345001});refused("Wrong source device forwards");put(descriptor,0x10,reinterpret_cast<uintptr_t>(expected_device));
        for(const auto flags:{1u,2u,255u}){descriptor[8]=static_cast<uint8_t>(flags);refused("Every nonzero descriptor flag forwards");}descriptor[8]=0;
        put(context,0,uint32_t{2});refused("Other modes forward");put(context,0,uint32_t{1});
        context[4]=1;refused("Unknown context padding/state forwards");context[4]=0;
        put(context,0x30,table+8993);refused("Wrong main pointer layout forwards");put(context,0x30,table+8992);
        put(context,0x40,external+1399);refused("Wrong external index end forwards");put(context,0x40,external+1400);
        put(context,0x38,external+2);put(context,0x40,external+1402);refused("Misaligned external allocation forwards");put(context,0x38,external);put(context,0x40,external+1400);
        put(context,0x38,table+16);put(context,0x40,table+1416);refused("Overlapping main/tail allocations forward");put(context,0x38,external);put(context,0x40,external+1400);
        put(context,0x38,reinterpret_cast<uintptr_t>(context.data()));put(context,0x40,reinterpret_cast<uintptr_t>(context.data())+1400);refused("Tail cannot overlap typed context");put(context,0x38,external);put(context,0x40,external+1400);
        bad_mode1_guard=true;refused("Changed current native guard forwards");bad_mode1_guard=false;
        unreadable=true;refused("Unreadable native input forwards");unreadable=false;
        regions.back().size=1400;refused("Only index-readable tail cannot authorize record payload");regions.back().size=tail.size();
        mutation=Mutation::tail_before_second;refused("A changed second complete tail capture forwards");tail.back()^=1;mutation=Mutation::none;
        mutation=Mutation::context_after_second;refused("Final context reread detects change after full capture");context[4]=0;mutation=Mutation::none;
        mutation=Mutation::descriptor_after_second;refused("Final descriptor reread detects source changes");descriptor[8]=0;mutation=Mutation::none;
        revoke_at=static_cast<unsigned>(source_calls)+2;refused("Final current source revocation forwards");revoke_at=0;
        const auto owners=source_calls;
        require(dispatch(caller+1,context.data(),descriptor.data())==original_al&&source_calls==owners,"Other callers never consult mode1 source ownership");
        throw_original=true;source_owned=false;bool original_fault=false;try{invoke();}catch(const std::runtime_error& e){original_fault=std::strcmp(e.what(),"original behavior")==0;}throw_original=false;source_owned=true;
        require(original_fault,"Refused invocation preserves original faults");
        candidate[80]^=4;original[80]^=4;body_al=0x19;
        require(invoke()==0x19,"Privately copied immutable pins survive producer mutation");
        require(context==initial_context&&descriptor==initial_descriptor&&main==initial_main&&tail==initial_tail,"Gate itself mutates no input/source bytes");
        std::cout<<"PASS opt-in exact data mode1 split proof, complete record tail, unique current source, races/refusals and native false/fullAL/fault propagation\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}

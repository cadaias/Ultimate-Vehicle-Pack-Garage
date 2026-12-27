// Preserve all earlier one-source contracts; then qualify all nine source /
// complete-table pairs independently. This process never opens a game process.
#define main single_scope_contracts_main
#include "scoped_gate_contracts.cpp"
#undef main

namespace {
bool sport_owned=true;
const void* sport_device=reinterpret_cast<const void*>(0x22345000);
bool owns_sport(void* context,const void* device,uint64_t handle,uint64_t offset,uint64_t size) noexcept {
    return sport_owned&&context==&sport_owned&&device==sport_device&&handle==0x66789000&&offset==0&&size==2000000;
}
std::vector<uint8_t> fixture(const char* path){
    std::ifstream input(std::filesystem::path(path),std::ios::binary);
    return {(std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>()};
}
bool data_owned=true;
const void* data_device=reinterpret_cast<const void*>(0x32345000);
bool owns_data(void* context,const void* device,uint64_t handle,uint64_t offset,uint64_t size) noexcept {
    return data_owned&&context==&data_owned&&device==data_device&&handle==0x76789000&&offset==0&&size==3000000;
}
}
int main(int argc,char** argv){
    if(argc!=4){std::cerr<<"Supply original vehicle, sport and data stored TOC fixtures\n";return 1;}
    char* previous[]{argv[0],argv[1]};if(single_scope_contracts_main(2,previous))return 1;
    try{
        installed.store(false);scopes.clear();hook_calls=0;bad_guard=false;source_owned=true;sport_owned=true;data_owned=true;
        std::array<std::vector<uint8_t>,3> original{fixture(argv[1]),fixture(argv[2]),fixture(argv[3])};
        auto candidate=original;for(auto& table:candidate)table[80]^=1;
        Vm6ModApiV1 api{};api.size=sizeof(api);api.abi_major=1;api.session=session_mock;api.title_snapshot=title_mock;
        api.read_memory=read_mock;api.install_hook=hook_mock;api.log=log_mock;
        const std::array<const char*,3> paths{"C:/owned/vehicle_metadata.rpf","C:/owned/vehicles_cars_sport.rpf","C:/owned/data.rpf"};
        const std::array<void*,3> owners{&source_owned,&sport_owned,&data_owned};
        const std::array<decltype(&owns_mock),3> callbacks{&owns_mock,&owns_sport,&owns_data};
        const std::array<const void*,3> devices{expected_device,sport_device,data_device};
        const std::array<uint64_t,3> handles{0x56789000,0x66789000,0x76789000};
        std::array<Config,3> configs{};
        for(size_t i=0;i<configs.size();i++){
            auto& c=configs[i];c.api=&api;c.canonical_path=paths[i];c.candidate_size=(i+1)*1000000;
            c.candidate_sha256[0]=static_cast<uint8_t>(i+1);c.original_toc=original[i];c.candidate_toc=candidate[i];c.owner_context=owners[i];c.owns_source=callbacks[i];
        }
        const std::array<Config,4> four{configs[0],configs[1],configs[2],configs[0]};
        require(install_scopes(four)==VM6_UNSUPPORTED&&hook_calls==0,"Fourth scope never installs");
        auto bad=configs;bad[2].candidate_sha256=data_archive_hash;
        require(install_scopes(bad)==VM6_UNSUPPORTED&&hook_calls==0,"Original data whole-file identity refuses");
        bad=configs;bad[2].original_toc=candidate[2];
        require(install_scopes(bad)==VM6_UNSUPPORTED&&hook_calls==0,"Unknown third original table refuses");
        bad=configs;bad[2].canonical_path=bad[0].canonical_path;
        require(install_scopes(bad)==VM6_UNSUPPORTED&&hook_calls==0,"Third duplicate canonical source refuses");
        bad=configs;bad[2].candidate_toc=original[1];
        require(install_scopes(bad)==VM6_UNSUPPORTED&&hook_calls==0,"Third cannot authorize another original table");
        require(install_scopes(configs)==VM6_OK&&hook_calls==1,"Three current source scopes install one native wrapper hook");
        body_validator=&body_mock;body_al=0x7e;original_al=0xa5;
        std::array<uint8_t,16> context{};std::array<uint8_t,40> descriptor{};
        std::vector<uint8_t> table;expected_context=context.data();expected_descriptor=descriptor.data();
        const auto caller=base+ucp::archive::copied_mount_return_rva;
        auto choose_table=[&](const std::vector<uint8_t>& bytes){
            table=bytes;put(context,8,reinterpret_cast<uintptr_t>(table.data()));
            regions={{reinterpret_cast<uintptr_t>(context.data()),context.size()},{reinterpret_cast<uintptr_t>(descriptor.data()),descriptor.size()},{reinterpret_cast<uintptr_t>(table.data()),table.size()}};
        };
        for(size_t i=0;i<configs.size();i++){
            put(descriptor,0x10,reinterpret_cast<uintptr_t>(devices[i]));put(descriptor,0x18,handles[i]);
            for(size_t j=0;j<configs.size();j++){
                choose_table(candidate[j]);
                require(dispatch(caller,context.data(),descriptor.data())==(i==j?0x7e:0xa5),"All nine current source / table pairs require the exact matching owner");
                choose_table(original[j]);require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Every original table forwards under every owned source");
            }
            choose_table(candidate[i]);body_al=0;
            require(dispatch(caller,context.data(),descriptor.data())==0,"Each native body false result remains false");body_al=0x7e;
            table.back()^=1;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Every complete-table tail is checked");table.back()^=1;
            regions.back().size=table.size()-1;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Each short table read forwards");regions.back().size=table.size();
        }
        choose_table(candidate[2]);put(descriptor,0x10,reinterpret_cast<uintptr_t>(data_device));put(descriptor,0x18,handles[2]);
        data_owned=false;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Revoked third native source forwards");data_owned=true;
        put(descriptor,0x18,handles[0]);require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Third device with first handle forwards");put(descriptor,0x18,handles[2]);
        put(descriptor,0x20,uint64_t{1});require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Third nonzero archive offset forwards");put(descriptor,0x20,uint64_t{0});
        put(context,0,uint32_t{2});require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Third unsupported mode forwards");put(context,0,uint32_t{0});
        descriptor[8]=1;require(dispatch(caller,context.data(),descriptor.data())==0xa5,"Third preflagged descriptor forwards");descriptor[8]=0;
        require(dispatch(base+0xfc2669,context.data(),descriptor.data())==0xa5,"Third scope never broadens caller acceptance");
        for(auto& c:candidate)c[80]^=4;
        for(auto& o:original)o[80]^=4;
        require(dispatch(caller,context.data(),descriptor.data())==0x7e,"Third copied private table pin is immutable after producer mutation");
        require(install_scopes(configs)==VM6_SERVICE_CONFLICT&&hook_calls==1,"Three-scope installation cannot be rebound");
        std::cout<<"PASS three source scopes, all nine table/source pairs, all nine original forwarding pairs, tail/read/lifetime/context refusal and exact native return bytes\n";
        return 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}

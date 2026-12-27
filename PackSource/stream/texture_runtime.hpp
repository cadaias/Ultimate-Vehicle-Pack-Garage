// Included inside the registrar's private namespace after the checked native
// registration helpers. All writes remain inside the measured native setter.
constexpr uintptr_t texture_setter_rva=0x023d5f20;
constexpr uintptr_t drawable_texture_setter_rva=0x023d57d0;
constexpr uintptr_t streaming_lock_acquire_rva=0x000e8f70;
constexpr uintptr_t streaming_lock_release_rva=0x000e8c30;
constexpr uintptr_t streaming_tls_set_rva=0x055ae0a0;
constexpr uintptr_t streaming_tls_clear_rva=0x055ae050;
struct StreamingLock { uint32_t mode=0; uint8_t acquired=0; uint8_t pad[3]{}; uint32_t bits=0; };
static_assert(sizeof(StreamingLock)==12);
bool texture_guard(uintptr_t rva,const char* hex){
    std::array<uint8_t,32> bytes{};if(!read(base+rva,bytes))return false;
    auto digit=[](char c){return c<='9'?c-'0':c-'a'+10;};
    for(size_t i=0;i<bytes.size();++i)if(bytes[i]!=static_cast<uint8_t>((digit(hex[i*2])<<4)|digit(hex[i*2+1])))return false;
    return true;
}
bool texture_code_guards(uint32_t owner_type=3){
    if(owner_type!=2&&owner_type!=3)return false;
    const bool setter=owner_type==3?
        texture_guard(texture_setter_rva,"4156565755534881ec4002000089ce8b0d73895508488d5c243489d74889da41"):
        (texture_guard(drawable_texture_setter_rva,"4156565755534881ec4002000089ce8b0df38f5508488d5c243489d74889da41")&&
         texture_guard(0x05bbd880,"4883ec28e8376820fc488d05900f6100c5f857c0488905350fd704c5fc1105dd")&&
         texture_guard(0x0054bb90,"41565657534881ec380200004c89c689d74889cbe8770cdb044c8d7424304889"));
    return setter&&
        texture_guard(0x050e6310,"56574883ec280fb715eb6eae0589ce488b0dda6eae054189f0e802c1cbff4863")&&
        texture_guard(0x04e51f40,"564883ec2089cee854cef4ff81e6ffffff0f81feffffff0f744589f14869c9cd");
}
bool texture_batch_lock_guards(){
    return texture_guard(streaming_lock_acquire_rva,"4157415641554154565755534883ec388911c64104004889ce89d78b059bfbd1")&&
        texture_guard(streaming_lock_release_rva,"4156565755534883ec30807904010f851a0300008b41084889cea801740a31c9")&&
        texture_guard(streaming_tls_set_rva,"564883ec208b0581aa850165488b142558000000488b04c280b8080000000074")&&
        texture_guard(streaming_tls_clear_rva,"564883ec208b05d1aa850165488b142558000000488b04c280b8080000000074");
}
bool texture_plan_code_guards(){
    bool checked_draw=false,checked_frag=false;
    for(const auto& pair:texture_plan){
        if(pair.owner_type==2){if(!checked_draw){if(!texture_code_guards(2))return false;checked_draw=true;}}
        else if(pair.owner_type==3){if(!checked_frag){if(!texture_code_guards(3))return false;checked_frag=true;}}
        else return false;
    }
    return true;
}
bool open_texture_plan(const std::filesystem::path& directory){
    const auto file=directory/L"stream-bindings.txt";
    const auto handle=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE)return GetLastError()==ERROR_FILE_NOT_FOUND;
    texture_plan_lock=handle;
    FILE_ATTRIBUTE_TAG_INFO attributes{};LARGE_INTEGER size{};DWORD count=0;
    if(!GetFileInformationByHandleEx(handle,FileAttributeTagInfo,&attributes,sizeof(attributes))||
        (attributes.FileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))||!GetFileSizeEx(handle,&size)||size.QuadPart<=0||static_cast<uint64_t>(size.QuadPart)>ucp::limits::max_plan_bytes)return false;
    std::string text(static_cast<size_t>(size.QuadPart),'\0');
    if(!ReadFile(handle,text.data(),static_cast<DWORD>(text.size()),&count,nullptr)||count!=text.size()||!ucp::texture::parse(text,texture_plan))return false;
    std::unordered_map<std::string_view,const Asset*> by_name;
    by_name.reserve(assets.size());
    for(const auto& asset:assets)by_name.emplace(asset.name,&asset);
    for(const auto& pair:texture_plan){
        const auto owner_it=by_name.find(pair.owner),dict_it=by_name.find(pair.dictionary);
        if(owner_it==by_name.end()||dict_it==by_name.end())return false;
        const auto* owner=owner_it->second;const auto* dict=dict_it->second;
        if(owner->type!=pair.owner_type||owner->version!=(pair.owner_type==2?0xb1:0x62)||dict->type!=5||dict->version!=3)return false;
    }
    return true;
}
struct BindingSlot {RawInfo raw;uintptr_t module;uint32_t local,global;};
bool resolve_bindings(const std::vector<BindingSlot>& slots,std::vector<ucp::texture::Binding>& out){
    std::unordered_map<std::string_view,size_t> by_name;
    by_name.reserve(assets.size());
    for(size_t i=0;i<assets.size();++i)by_name.emplace(assets[i].name,i);
    out.reserve(texture_plan.size());
    for(const auto& pair:texture_plan){
        const auto owner_it=by_name.find(pair.owner),dict_it=by_name.find(pair.dictionary);
        if(owner_it==by_name.end()||dict_it==by_name.end())return false;
        const size_t owner=owner_it->second,dictionary=dict_it->second;
        if(owner>=slots.size()||dictionary>=slots.size()||owner==dictionary||slots[owner].raw.type!=pair.owner_type||slots[dictionary].raw.type!=5||
            missing(slots[owner].local)||missing(slots[dictionary].local))return false;
        out.push_back({owner,dictionary,slots[owner].local,slots[dictionary].local,slots[dictionary].global,pair.owner_type});
    }return true;
}
bool texture_bit(uintptr_t bitmap,uint32_t index,bool& out){uint8_t byte=0;if(!bitmap||!read_data(bitmap+(index>>3),byte))return false;out=(byte&(1u<<(index&7)))!=0;return true;}
bool texture_predicate(uintptr_t rva,uint32_t global,bool& out){
    __try{out=function<uint8_t(*)(uint32_t)>(base+rva)(global)!=0;return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool texture_set(uint32_t owner_type,uint32_t owner,uint32_t dictionary){
    if(owner_type!=2&&owner_type!=3)return false;
    const uintptr_t setter=owner_type==2?drawable_texture_setter_rva:texture_setter_rva;
    __try{function<void(*)(uint32_t,uint32_t)>(base+setter)(owner,dictionary);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool texture_wide(uintptr_t module,uintptr_t vt){
    const auto uses64=slot<uint8_t(*)(void*)>(vt,0xc8);if(!uses64)return false;
    __try{return uses64(reinterpret_cast<void*>(module))!=0;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool acquire_batch_streaming_lock(StreamingLock& lock,bool& set_bit8){
    lock=StreamingLock{};set_bit8=false;
    __try{
        function<StreamingLock*(*)(StreamingLock*,uint32_t)>(base+streaming_lock_acquire_rva)(&lock,8u);
        if(!lock.acquired)return false;
        set_bit8=function<uint8_t(*)(uint32_t)>(base+streaming_tls_set_rva)(8u)!=0;
        return true;
    }__except(EXCEPTION_EXECUTE_HANDLER){
        if(set_bit8){__try{function<void(*)(uint32_t)>(base+streaming_tls_clear_rva)(8u);}__except(EXCEPTION_EXECUTE_HANDLER){}}
        if(lock.acquired){__try{function<void(*)(StreamingLock*)>(base+streaming_lock_release_rva)(&lock);}__except(EXCEPTION_EXECUTE_HANDLER){}}
        lock=StreamingLock{};set_bit8=false;return false;
    }
}
void release_batch_streaming_lock(StreamingLock& lock,bool& set_bit8){
    if(set_bit8){__try{function<void(*)(uint32_t)>(base+streaming_tls_clear_rva)(8u);}__except(EXCEPTION_EXECUTE_HANDLER){} set_bit8=false;}
    if(lock.acquired){__try{function<void(*)(StreamingLock*)>(base+streaming_lock_release_rva)(&lock);}__except(EXCEPTION_EXECUTE_HANDLER){} lock=StreamingLock{};}
}
struct CachedModule {
    bool valid=false;
    uintptr_t module=0,pool=0,bitmap=0;
    uint32_t first=0,generation=0,limit=0,stride=0;
};
bool prepare_module(uint32_t kind,CachedModule& out){
    const uintptr_t object_rva=kind==2?0x0a92e7d0:kind==3?0x0a92e8a0:kind==5?0x0ab42e88:0;
    const uintptr_t vt_rva=kind==2?0x061ce820:kind==3?0x061ceb40:0x061cf7c0;
    const uint32_t expected_version=kind==2?0xb1:kind==3?0x62:3;
    uintptr_t module=0,vt=0,pool=0,bitmap=0;uint32_t version=0,type=0,first=0,generation=0,limit=0,stride=0;
    if(!object_rva||!read(base+0x0764aa10+kind*8,module)||module!=base+object_rva||
        !read(module,vt)||vt!=base+vt_rva||!texture_wide(module,vt)||!read(module+0x2c,version)||version!=expected_version||
        !read(module+0x30,type)||type!=kind||!read(module+8,first)||!read(module+12,generation)||generation>=64||
        !read(module+0x10,limit)||!limit||limit>1048576||
        !read(module+0x38,pool)||!pool||!read(module+0x40,stride)||stride<8||stride>1024||!read(module+0x60,bitmap))return false;
    out={true,module,pool,bitmap,first,generation,limit,stride};
    return true;
}
bool texture_slot_cached(const CachedModule& mod,const BindingSlot& item,uintptr_t& root){
    if(!mod.valid||item.module!=mod.module)return false;
    const uint32_t slot_index=item.local&0x3fffff;
    if(slot_index>=mod.limit||(item.local>>22)!=mod.generation)return false;
    const auto global=static_cast<uint64_t>(mod.first)+slot_index;bool occupied=false;
    return global<0x0fffffff&&global==item.global&&texture_bit(mod.bitmap,slot_index,occupied)&&occupied&&
        read_data(mod.pool+static_cast<uintptr_t>(slot_index)*mod.stride,root);
}
bool texture_edges(uintptr_t manager,uint32_t global,ucp::texture::State& out,bool locked,
    std::vector<std::array<uint32_t,2>>& rows,std::vector<std::array<uint32_t,2>>& again){
    const auto bucket=manager+(global%503)*160;
    std::array<uint8_t,32> header{};
    if(!read_data_bytes(bucket+0x78,header.data(),header.size()))return false;
    uintptr_t bitmap=0,edges=0;uint32_t count=0;
    std::memcpy(&bitmap,header.data()+0x00,sizeof(bitmap));
    std::memcpy(&count,header.data()+0x14,sizeof(count));
    std::memcpy(&edges,header.data()+0x18,sizeof(edges));
    if(!texture_bit(bitmap,global/503,out.bucket_occupied)||count>65536||(count&&!edges))return false;
    rows.resize(count);
    if(count&&!read_data_bytes(edges,rows.data(),rows.size()*8))return false;
    for(const auto& row:rows)if((row[0]&0x0fffffffu)==global)out.edges.push_back(row[1]);
    if(!out.edges.empty()&&!out.bucket_occupied)return false;
    if(locked)return true;
    // Outside the exclusive streaming lock, reread to refuse unstable snapshots rather than retry.
    std::array<uint8_t,32> header2{};
    if(!read_data_bytes(bucket+0x78,header2.data(),header2.size())||header2!=header)return false;
    bool occupied2=false;
    if(!texture_bit(bitmap,global/503,occupied2)||occupied2!=out.bucket_occupied)return false;
    if(!count)return true;
    again.resize(count);
    return read_data_bytes(edges,again.data(),again.size()*8)&&again==rows;
}
struct TextureBackend {
    const std::vector<BindingSlot>& slots;
    std::array<CachedModule,6> modules{};
    uintptr_t manager=0,ready=0;
    bool prepared=false,batch_lock_supported=false,batch_locked=false,outer_set_bit8=false;
    StreamingLock outer_lock{};
    std::vector<std::array<uint32_t,2>> scratch_rows,scratch_again;
    bool begin_preflight(const std::vector<ucp::texture::Binding>& bindings){
        if(registrations_in_flight.load())return false;
        bool need_draw=false,need_frag=false;
        for(const auto& b:bindings){
            if(b.owner_type==2)need_draw=true;
            else if(b.owner_type==3)need_frag=true;
            else return false;
        }
        if(need_draw&&!texture_code_guards(2))return false;
        if(need_frag&&!texture_code_guards(3))return false;
        if(!read(base+0x0764b240,manager)||!manager||!read(manager+0x16850,ready)||!ready)return false;
        if(!prepare_module(5,modules[5]))return false;
        if(need_draw&&!prepare_module(2,modules[2]))return false;
        if(need_frag&&!prepare_module(3,modules[3]))return false;
        batch_lock_supported=texture_batch_lock_guards();
        prepared=true;
        return true;
    }
    bool begin_apply(){
        if(!prepared||registrations_in_flight.load())return false;
        if(!batch_lock_supported)return true;
        batch_locked=acquire_batch_streaming_lock(outer_lock,outer_set_bit8);
        return batch_locked;
    }
    void end_apply(){
        if(batch_locked){release_batch_streaming_lock(outer_lock,outer_set_bit8);batch_locked=false;}
    }
    bool inspect(const ucp::texture::Binding& binding,ucp::texture::State& state){
        if(!prepared||registrations_in_flight.load()||binding.owner>=slots.size()||binding.dictionary>=slots.size())return false;
        const auto& owner=slots[binding.owner];const auto& dictionary=slots[binding.dictionary];
        uintptr_t root=0,dict_root=0,root2=0;bool ready2=false;
        if((binding.owner_type!=2&&binding.owner_type!=3)||owner.raw.type!=binding.owner_type||dictionary.raw.type!=5||binding.owner_local!=owner.local||binding.dictionary_local!=dictionary.local||
            binding.dictionary_global!=dictionary.global||!texture_slot_cached(modules[binding.owner_type],owner,root)||!texture_slot_cached(modules[5],dictionary,dict_root)||
            !texture_bit(ready,owner.global,state.owner_ready)||!texture_edges(manager,owner.global,state,batch_locked,scratch_rows,scratch_again)||
            !texture_predicate(0x050e6310,owner.global,state.first_guard)||!texture_predicate(0x04e51f40,owner.global,state.second_guard))return false;
        if(!batch_locked&&(!texture_slot_cached(modules[binding.owner_type],owner,root2)||root2!=root||!texture_bit(ready,owner.global,ready2)||ready2!=state.owner_ready))return false;
        state.owner_unloaded=root==0;return true;
    }
    bool set(const ucp::texture::Binding& binding){return texture_set(binding.owner_type,binding.owner_local,binding.dictionary_local);}
};

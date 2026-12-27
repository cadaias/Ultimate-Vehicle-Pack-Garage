#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>
#include "pack_limits.hpp"

namespace ucp::texture {
struct Pair { std::string owner,dictionary; uint32_t owner_type=3; };
inline bool filename(std::string_view text,std::string_view extension){
    if(text.size()>ucp::limits::max_filename_bytes||!text.starts_with("ucp_")||!text.ends_with(extension)||text.size()<=4+extension.size())return false;
    for(const char c:text.substr(0,text.size()-extension.size()))if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))return false;
    return true;
}
inline bool parse(std::string_view text,std::vector<Pair>& out){
    out.clear();if(text.empty()||text.size()>ucp::limits::max_plan_bytes)return false;
    size_t line=0;bool drawables=false;
    std::unordered_set<std::string_view> seen_owners;
    while(!text.empty()){
        const auto end=text.find('\n');auto row=text.substr(0,end);
        text=end==text.npos?std::string_view{}:text.substr(end+1);
        if(row.ends_with('\r'))row.remove_suffix(1);
        if(!line++){
            if(row=="UCP_STREAM_BINDINGS_V2")drawables=true;
            else if(row!="UCP_STREAM_BINDINGS_V1")return false;
            continue;
        }
        const auto space=row.find(' ');
        if(space==row.npos||row.find(' ',space+1)!=row.npos||out.size()==ucp::limits::max_bindings)return false;
        const auto a=row.substr(0,space),b=row.substr(space+1);
        const uint32_t owner_type=filename(a,".zft")?3u:(drawables&&filename(a,".zdr")?2u:0u);
        if(!owner_type||!filename(b,".ztd"))return false;
        if(!seen_owners.insert(a).second)return false;
        out.push_back({std::string(a),std::string(b),owner_type});
    }
    return !out.empty();
}
struct State {
    bool owner_unloaded=false,owner_ready=true,first_guard=true,second_guard=true;
    bool bucket_occupied=false;
    std::vector<uint32_t> edges;
};
struct Binding { size_t owner=0,dictionary=0;uint32_t owner_local=0,dictionary_local=0,dictionary_global=0,owner_type=3; };
struct Result { bool okay=false;size_t attempted=0,confirmed=0;const char* reason="none"; };
inline bool empty_owner(const State& state){
    return state.owner_unloaded&&!state.owner_ready&&!state.first_guard&&!state.second_guard&&state.edges.empty();
}
// Backend inspection validates ownership/identity and snapshots the COMPLETE
// owner list. Preflight every pair before the first setter, then recheck each
// immediately before its one call. No retry, clearing or rollback is implied.
template<class Backend> Result apply(const std::vector<Binding>& bindings,Backend& backend){
    Result result;
    if constexpr(requires{backend.begin_preflight(bindings);}){
        if(!backend.begin_preflight(bindings)){result.reason="preflight";return result;}
    }
    for(const auto& binding:bindings){State state;if(!backend.inspect(binding,state)||!empty_owner(state)){result.reason="preflight";return result;}}
    if constexpr(requires{backend.begin_apply();}){
        if(!bindings.empty()&&!backend.begin_apply()){result.reason="changed-before-call";return result;}
    }
    struct BatchGuard {
        Backend& backend;
        bool active;
        ~BatchGuard(){
            if constexpr(requires{backend.end_apply();}){if(active)backend.end_apply();}
        }
    } guard{backend,!bindings.empty()};
    for(const auto& binding:bindings){
        State before;if(!backend.inspect(binding,before)||!empty_owner(before)){result.reason="changed-before-call";return result;}
        ++result.attempted;
        if(!backend.set(binding)){result.reason="native-call-fault";return result;}
        State after;
        if(!backend.inspect(binding,after)||!after.owner_unloaded||after.owner_ready||after.first_guard||after.second_guard||
            !after.bucket_occupied||after.edges.size()!=1||(after.edges[0]&0x0fffffffu)!=binding.dictionary_global){result.reason="readback";return result;}
        ++result.confirmed;
    }
    result.okay=true;return result;
}
}

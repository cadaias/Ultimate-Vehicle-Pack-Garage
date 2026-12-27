#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "NativeLayout.h"

#include <bcrypt.h>
#include <intrin.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <atomic>
#include <cstring>
#include <vm6/loader_api.h>
#pragma comment(lib,"bcrypt.lib")
namespace fs=std::filesystem;
static HMODULE self;
static Vm6TitleSnapshotV1 image{};
static DWORD *tls_index;
static fs::path logfile;
static SRWLOCK guard=SRWLOCK_INIT;
static std::atomic<bool> trainerLocked{false};
static void VM6_CALL report(void*,uint32_t level,const char* msg) noexcept {
    if(msg && std::strstr(msg,"vehicle natives locked")) trainerLocked.store(true);
    AcquireSRWLockExclusive(&guard);
    try { std::ofstream(logfile,std::ios::app)<<GetCurrentProcessId()<<" ["<<level<<"] "<<(msg?msg:"")<<"\n"; } catch(...) {}
    ReleaseSRWLockExclusive(&guard);
}
static int VM6_CALL current(void*,uint64_t* out){
    if(!out)return VM6_INVALID_ARGUMENT;
    *out=0;
    // The native title is the main PE module. Use its Windows static TLS slot.
    auto slots=reinterpret_cast<uintptr_t*>(__readgsqword(0x58));
    if(!slots || !tls_index || *tls_index>=1088)return VM6_NOT_READY;
    *out=slots[*tls_index];
    return *out?VM6_OK:VM6_NOT_READY;
}
static int VM6_CALL query(void*,Vm6TitleSnapshotV1* out){
    if(!out)return VM6_INVALID_ARGUMENT;
    *out=image;
    uint64_t block;
    if(current(nullptr,&block)==VM6_OK)out->flags|=VM6_TITLE_TLS_AVAILABLE;
    return VM6_OK;
}
static const Vm6LoaderApiV1 api={sizeof(api),1,31,nullptr,query,current,report};
static std::string sha(const fs::path& p,uint8_t* save=nullptr){
    std::ifstream f(p,std::ios::binary);
    if(!f)throw "Missing pack file";
    BCRYPT_HASH_HANDLE h=nullptr;
    if(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&h,nullptr,0,nullptr,0,0)<0)throw "SHA256 unavailable";
    struct Close{ BCRYPT_HASH_HANDLE h; ~Close(){BCryptDestroyHash(h);} } close{h};
    std::vector<UCHAR> buf(256*1024);
    while(f.read((char*)buf.data(),buf.size())||f.gcount())
        if(BCryptHashData(h,buf.data(),(ULONG)f.gcount(),0)<0)throw "Hash failed";
    UCHAR digest[32];
    if(!f.eof()||BCryptFinishHash(h,digest,32,0)<0)throw "Read failed";
    if(save)memcpy(save,digest,32);
    std::string result;
    const char* hex="0123456789abcdef";
    for(auto b:digest){result+=hex[b>>4];result+=hex[b&15];}
    return result;
}
static fs::path modulePath(HMODULE m){
    wchar_t name[32768];
    DWORD n=GetModuleFileNameW(m,name,32768);
    if(!n||n>=32768)throw "Module path unavailable";
    return fs::path(name);
}
// Compare the local build's known function entries only. Do not invoke or modify them.
static void checkTrainerEntries(uintptr_t base){
#ifndef GARAGE_TRAINER_DIAGNOSTICS
    (void)base;
#else
    static const struct Entry { DWORD offset,signature; const char* name; } entries[]={
#include "TrainerChecks.inc"
    };
    unsigned changed=0,skipped=0,matched=0;
    for(const auto& e:entries){
        auto ptr=reinterpret_cast<const unsigned char*>(base+e.offset);
        MEMORY_BASIC_INFORMATION info{};
        if(e.offset>image.image_size-16 || !VirtualQuery(ptr,&info,sizeof(info)) ||
           info.AllocationBase!=(void*)base || info.State!=MEM_COMMIT ||
           (info.Protect & (PAGE_GUARD|PAGE_NOACCESS)) ||
           !(info.Protect & (PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY|PAGE_READONLY|PAGE_READWRITE|PAGE_WRITECOPY)) ||
           base+e.offset+16>(uintptr_t)info.BaseAddress+info.RegionSize){++skipped;continue;}
        DWORD sig=2166136261u;
        for(int i=0;i<16;++i)sig=(sig^ptr[i])*16777619u;
        if(sig==e.signature){++matched;continue;}
        if(++changed<=64 || !std::strcmp(e.name,"GET_FRAME_COUNT"))
            report(nullptr,0,(std::string("Trainer comparison: entry differs ")+e.name).c_str());
    }
    report(nullptr,0,("Trainer comparison: matched="+std::to_string(matched)+" changed="+std::to_string(changed)+" unreadable="+std::to_string(skipped)).c_str());
#endif
}
static void start(bool check,bool checkNative=false){
    auto dir=modulePath(self).parent_path()/L"UVP-Tequila";
    logfile=dir/L"runtime.log";
    auto base=(uintptr_t)GetModuleHandleW(nullptr);
    const bool classic=!check && !GetModuleHandleW(L"tequila_native.dll");
    const bool native=check?checkNative:!classic;
    if(classic){
        wchar_t mode[8]{};
        if(GetEnvironmentVariableW(L"UVP_TEQUILA_CLASSIC",mode,8)!=1 || mode[0]!=L'1')
            throw "Requires Tequila 0.7.2 Native PC renderer or Classic selected in Garage";
        if(sha(modulePath(nullptr))!="2aaedbfb34686cb1d699311137c44df45506fc2c263fd9bdc5811ef1208c916c")
            throw "Unsupported Tequila Classic host";
        report(nullptr,0,"Tequila Classic: waiting for mapped title");
        for(int i=0;i<120;++i){
            auto title=GetModuleHandleW(L"larp-image-b99f876b74d4a77f.dll");
            if(title){base=(uintptr_t)title;break;}
            Sleep(250);
        }
        if(base==(uintptr_t)GetModuleHandleW(nullptr))throw "Classic title not found";
        MEMORY_BASIC_INFORMATION info{};
        if(!VirtualQuery((void*)(base+0x56a1ec8),&info,sizeof(info)) ||
            info.AllocationBase!=(void*)base || info.State!=MEM_COMMIT ||
            !(info.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))
            throw "Classic title not executable";
    }
    auto pe=(IMAGE_NT_HEADERS64*)(base+((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto& opt=pe->OptionalHeader;
    if(!check){

        if(pe->FileHeader.TimeDateStamp!=0x6AF783D4 ||
           opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress!=0x6771dd0)
            throw "Unsupported native title build";
        // Tequila temporarily presents the original title layout during plugin discovery.
        // Observe the change from the worker thread, never from DllMain.
        if(classic){
            if(!classicLayout({opt.SizeOfImage,opt.AddressOfEntryPoint},pe->FileHeader.Characteristics))
                throw "Unexpected Classic title layout";
        }else if(!awaitNativeLayout([&]{
            const volatile auto& live=pe->OptionalHeader;
            return Layout{live.SizeOfImage,live.AddressOfEntryPoint};
        },[]{ Sleep(10); }))throw "Native title layout not restored after plugin discovery";
        report(nullptr,0,classic?"Classic title layout verified":"Native PC title layout verified");
        auto tls=(IMAGE_TLS_DIRECTORY64*)(base+opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress);
        if(tls->AddressOfIndex<base || tls->AddressOfIndex>base+opt.SizeOfImage-sizeof(DWORD))throw "Unexpected title TLS";
        tls_index=(DWORD*)tls->AddressOfIndex;
        if(classic && (*tls_index==0 || *tls_index>=1088))throw "Classic title TLS index unavailable";
        // VM6 expects the original game metadata, even when the loaded DLL has no entry point.
        image={sizeof(image),3,base,184995840,0x56a1ec8,{}};
    }
    // Garage verifies the prepared executable outside the title's redirected filesystem.
    // In process the actual mapped PE was checked above, including its TLS and entry.
    if(native && check && sha(dir.parent_path().parent_path()/L"native/tequila.exe")!="bb4c1baa52d57f73a6fb9b33044c17c56529d716809ab54d94c2be384b7826e2")
        throw "Unsupported Tequila Native PC executable for trainer 0.3.0";
    std::ifstream config(dir/(native?L"native.txt":L"session.txt"));
    std::string game,id,checksum;
    if(!std::getline(config,game)||!std::getline(config,id)||!std::getline(config,checksum))throw "Missing session settings";
    auto root=fs::u8path(game);
    if(!root.is_absolute()||!root.has_root_name())throw "Invalid game directory";
    auto vm=root/L"vicemods", reg=vm/(native?L"session/uvp-native.json":L"session/uvp-tequila.json");
    if(native && sha(vm/L"plugins/vicemods/vehicles-trainer/ViceModsVehiclesNative.dll")!="aca0328f7b64204245faa0b0facdd68f316bb1b15aa09d0832509715acd58dd0")
        throw "Native trainer missing or changed";
    report(nullptr,0,native?"Native PC trainer selected (0xb073000)":"Classic trainer selected (0xb06d000)");
    auto dll=vm/L"loader-support/vm6-runtime/1.0.0/VM6Runtime.dll";
    if(sha(root/L"game_scarlett_master.exe",image.executable_sha256)!="e95020b2fa4a721db3df59fdecf75621730ac559d8835252f6c3b658d5a08993" ||
       sha(dll)!="dc20e48b2960ddd25735e13179a427022d0f77c278731c3c13190d1ade495505" ||
       sha(reg)!=checksum)throw "Changed title, runtime or registry. Run the installer again.";
    if(check){report(nullptr,0,"Offline session check passed");return;}
    if(GetModuleHandleW(L"VM6Runtime.dll"))throw "VM6 already active";
    auto plugins=(vm/L"plugins").u8string(),registry=reg.u8string(),diag=(vm/L"diagnostics/tequila").u8string();
    Vm6SessionV1 session{sizeof(session),1,1,60000,id.c_str(),game.c_str(),reinterpret_cast<const char*>(plugins.c_str()),reinterpret_cast<const char*>(registry.c_str()),reinterpret_cast<const char*>(diag.c_str()),"1.0.2.1"};
    if(!SetEnvironmentVariableW(L"VM6_EXTERNAL_WINDOW",L"1"))throw "External menu setup failed";
    HMODULE vm6=LoadLibraryExW(dll.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if(!vm6)throw "VM6 load failed";
    auto init=(decltype(&vm6_runtime_start))GetProcAddress(vm6,"vm6_runtime_start");
    auto poll=(decltype(&vm6_runtime_status))GetProcAddress(vm6,"vm6_runtime_status");
    if(!init||!poll)throw "Missing VM6 API";
    auto rc=init(&api,&session);
    if(rc!=VM6_OK && rc!=VM6_NOT_READY)throw std::runtime_error("VM6 start code "+std::to_string(rc));
    Vm6RuntimeStatusV1 s{sizeof(s)};
    for(int i=0;i<650;i++){
        if(poll(&s)<0 || s.state>=VM6_RUNTIME_FAILED)throw std::runtime_error("VM6 status code "+std::to_string(s.result));
        if(s.state==VM6_RUNTIME_READY && s.loaded_plugins==3){
            report(nullptr,0,"VM6 ready with three pack components");
            for(int j=0;j<1800 && !trainerLocked.load();++j)Sleep(100);
            if(trainerLocked.load())checkTrainerEntries(base);
            return;
        }
        Sleep(100);
    }
    throw "VM6 did not report three components in time";
}
static DWORD WINAPI run(void*){
    try{start(false);}catch(const char* e){report(nullptr,2,e);}catch(const std::exception& e){report(nullptr,2,e.what());}catch(...){report(nullptr,2,"Unexpected host error");}
    return 0;
}
extern "C" __declspec(dllexport) int UVP_Check(){
    try{start(true);start(true,true);return 0;}catch(...){return 1;}
}
BOOL WINAPI DllMain(HMODULE m,DWORD why,LPVOID){
    if(why==DLL_PROCESS_ATTACH){
        self=m;
        if(GetModuleHandleW(L"tequila.exe")==GetModuleHandleW(nullptr)){
            HANDLE t=CreateThread(nullptr,0,run,nullptr,0,nullptr);
            if(t)CloseHandle(t);
        }
    }
    return TRUE;
}


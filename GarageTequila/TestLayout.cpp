#include "NativeLayout.h"
#include <cassert>
#include <fstream>
#include <windows.h>
int wmain(int argc,wchar_t** argv){
 assert(classicLayout({0xb06d000,0},IMAGE_FILE_DLL));
 assert(!classicLayout({0xb06d000,0},0));
 assert(!classicLayout({0xb06d000,0x56a1ec8},IMAGE_FILE_DLL));
 assert(!classicLayout({0xb073000,0},IMAGE_FILE_DLL));
 if(argc==3)for(int i=1;i<=2;i++){
    std::ifstream f(argv[i],std::ios::binary);
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 pe{};
    assert(f.read((char*)&dos,sizeof(dos)) && dos.e_magic==IMAGE_DOS_SIGNATURE);
    f.seekg(dos.e_lfanew);
    assert(f.read((char*)&pe,sizeof(pe)) && pe.Signature==IMAGE_NT_SIGNATURE);
    auto &opt=pe.OptionalHeader;
    assert(pe.FileHeader.TimeDateStamp==0x6af783d4 && opt.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].VirtualAddress==0x6771dd0);
    assert(classicLayout({opt.SizeOfImage,opt.AddressOfEntryPoint},pe.FileHeader.Characteristics)==(i==1));
    if(i==2)assert(opt.AddressOfEntryPoint==0x56a1ec8);
 }
 Layout real{0xb073000,0xb072000}, temp{0xb06d000,0x56a1ec8};
 int n=0;auto tick=[&]{++n;};
 assert(awaitNativeLayout([&]{return real;},tick)&&n==0);
 assert(awaitNativeLayout([&]{return n<5?temp:real;},tick)&&n==5);
 assert(!awaitNativeLayout([]{return Layout{1,2};},tick)&&n==5);
 assert(!awaitNativeLayout([&]{return temp;},tick)&&n==305);
}

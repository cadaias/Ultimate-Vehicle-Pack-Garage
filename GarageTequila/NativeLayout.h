#pragma once
#include <cstdint>
struct Layout { std::uint32_t size,entry; };
template<class Read,class Wait> bool awaitNativeLayout(Read read,Wait wait){
    for(int i=0;i<=300;i++){
        auto x=read();
        if(x.size==0xb073000 && x.entry==0xb072000)return true;
        if((x.size!=0xb06d000 && x.size!=0xb073000) ||
           (x.entry!=0x56a1ec8 && x.entry!=0xb072000) || i==300)return false;
        wait();
    }
    return false;
}

// Classic maps this build as a DLL with its original entry point cleared.
constexpr bool classicLayout(Layout x, std::uint16_t characteristics){
    return x.size==0xb06d000 && x.entry==0 && (characteristics & 0x2000)!=0;
}

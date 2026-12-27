#pragma once
#include <atomic>
#include <windows.h>
// Only first reads of the three exact pack paths can wait. All other paths continue normally.
// On an error, reentrant load or deadline, the session must consistently use original files.
class ArchiveStartup {
    enum State {pending,ready,stock};
    std::atomic<State> state{pending};
    std::atomic<bool> seen{false};
    DWORD owner=0;
    bool decide(State desired){
        State expected=pending;
        return state.compare_exchange_strong(expected,desired);
    }
public:
    void begin(){owner=GetCurrentThreadId();}
    bool finish(){return decide(ready);}
    void cancel(){decide(stock);}
    bool waited() const{return seen.load();}
    bool available(DWORD limitMs=8000){
        auto current=state.load();
        if(current!=pending)return current==ready;
        seen.store(true);
        const auto started=GetTickCount64();
        while(state.load()==pending){
            if(GetCurrentThreadId()==owner || GetTickCount64()-started>=limitMs){
                cancel();break;
            }
            Sleep(1);
        }
        return state.load()==ready;
    }
};

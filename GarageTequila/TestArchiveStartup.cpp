#include "../PackSource/transport/archive_startup.hpp"
#include <thread>
#include <cassert>
int main(){
 ArchiveStartup a;a.begin();bool result=false;
 std::thread first([&]{result=a.available(2000);});
 while(!a.waited())Sleep(1);
 assert(a.finish());first.join();assert(result && a.available());
 ArchiveStartup b;b.begin();std::thread deadline([&]{result=b.available(10);});deadline.join();
 assert(!result && !b.finish() && !b.available());
 ArchiveStartup c;c.begin();assert(!c.available()&&!c.finish());
 ArchiveStartup d;d.begin();d.cancel();assert(!d.available()&&!d.finish());
 ArchiveStartup e;e.begin();assert(e.finish());e.cancel();assert(e.available()&&!e.waited());
}

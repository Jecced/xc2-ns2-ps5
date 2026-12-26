// SPDX-License-Identifier: GPL-3.0-or-later
#include "nx_link.hpp"
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iostream>
using namespace xc::compiler::nx;
struct Heap {
    size_t allocated=0,freed=0;
    bool deny=false,far=false;
    static int alloc(void* p,size_t size,size_t align,void** rw,uintptr_t* rx) {
        auto& self=*static_cast<Heap*>(p);
        if(self.deny || posix_memalign(rw,align,size)) return 0;
        ++self.allocated;
        *rx=uintptr_t(*rw)+(self.far?(1ULL<<34):0);
        return 1;
    }
    static void release(void* p,void* rw,size_t) {
        ++static_cast<Heap*>(p)->freed;
        free(rw);
    }
    GameLinkAllocator allocator(){return {this,alloc,release};}
};

static void callback(Ctx*) {std::abort();}
int main(int argc,char** argv) {
    assert(argc==5);
    Heap heap;
    std::vector<char> data[4];
    GameLinkObject obj[4];
    for(int i=0;i<4;i++) {
        std::ifstream file(argv[i+1],std::ios::binary);
        data[i].assign(std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>());
        assert(data[i].size()>64);
        obj[i]={data[i].data(),data[i].size(),argv[i+1]};
    }
    GameExport exports[]={{"xc_test_callback",reinterpret_cast<void*>(&callback)}};
    {
        NativeImage image({obj,2},exports,heap.allocator());
        const auto layout=image.layout();
        assert(layout.valid() && layout.data<layout.got && layout.got<=layout.total);
        const auto tables=image.tables(0);
        assert(image.bytes() && heap.allocated==1 && !heap.freed);
        assert(image.functions()==1 && image.resumes()==1);
        assert(tables.abi==3 && tables.functions.size()==1 && tables.resume.size()==1);
        assert(tables.functions[0].addr==0x1000 && tables.resume[0].pad==0x1010);
        assert(uintptr_t(tables.functions[0].fn)==image.resolve("f_1000"));
        assert(uintptr_t(tables.resume[0].fn)==image.resolve("u_1000"));
        assert(!image.resolve("f_1004") && !image.resolve("f_1001") && !image.resolve("u_01000"));
        try {image.tables(1); assert(false);} catch(const std::runtime_error&) {}
    }
    assert(heap.freed==1);
    auto reject=[&](GameLinkObject a,GameLinkObject b,std::span<const GameExport> api,std::string_view why) {
        GameLinkObject input[]={a,b};
        try {NativeImage image(input,api,heap.allocator()); image.tables(0); assert(false);}
        catch(const std::exception& e) {
            if(std::string_view(e.what()).find(why)==std::string_view::npos) throw;
        }
        assert(heap.allocated==heap.freed);
    };
    reject(obj[0],obj[1],{},"unresolved symbol");
    reject(obj[0],obj[0],exports,"duplicate strong");
    reject(obj[0],obj[2],exports,"invalid linked ABI");
    reject(obj[3],obj[1],exports,"invalid native symbol");
    assert(heap.freed==3);
    // 使用不可执行堆，仅让链接器计算相隔 16 GiB 的两个地址，不访问远端地址。
    heap.far=true;
    reject(obj[0],obj[1],exports,"PC-relative relocation out of range");
    heap.far=false;
    heap.deny=true;
    reject(obj[0],obj[1],exports,"allocat");
    std::cout<<"链接、登记、错误拒绝及释放验证通过\n";
}

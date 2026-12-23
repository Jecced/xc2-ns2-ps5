"""提取生成后的实际映射循环，模拟跨块分配失败、重试和重复映射。"""
from pathlib import Path
import subprocess
import sys
import tempfile

src = Path(sys.argv[1]) / "port/xc2/third_party/fefw-recomp/runtime/src"
s = next(src.rglob("svc_memory.cpp")).read_text(encoding="utf-8")
bits = s[s.index("uint16_t page_bits("):s.index("bool granule_free(")]
body = s[s.index("    struct PhysicalChange"):s.index("void unmap_physical_memory(")]
setup = r"""
#include <bit>
#include <cassert>
#include <cstdint>
#include <map>
#include <set>
#include <vector>
#define NXLOG_E(...) ((void)0)
#define NXLOG_D(...) ((void)0)
using SIZE_T=uint64_t;
enum { MEM_RESERVE=1,MEM_WRITE_WATCH=2,MEM_COMMIT=4,MEM_RELEASE=8,MEM_DECOMMIT=16,PAGE_READWRITE=32 };
namespace kernel {enum {kOk,kOutOfMemory};}
constexpr uint64_t kGranule=65536,kGranulePages=16,base=65536;
std::map<uint64_t,uint16_t> g_phys;
uint64_t g_phys_pages;
std::set<uint64_t> reservations,live,book;
int seq,stop,c,kPermRW;
void svc_ret(int&,int status){c=status;}
namespace mem {
constexpr uint64_t kPage=4096;
enum {kMemFree,kMemAlias};
namespace ww {void forget(uint64_t,uint64_t,bool){}}
void vm_set(uint64_t a,uint64_t n,int kind,int){
    for(uint64_t i=a;i<a+n;i+=kPage){
        if(kind==kMemAlias) assert(book.insert(i).second);
        else book.erase(i);
    }
}
}
void* VirtualAlloc(void* p,uint64_t n,int type,int){
    if(++seq==stop) return nullptr;
    uint64_t a=uintptr_t(p);
    if(type&MEM_RESERVE) assert(reservations.insert(a).second);
    else for(uint64_t i=a;i<a+n;i+=mem::kPage) assert(live.insert(i).second);
    return p;
}
bool VirtualFree(void* p,uint64_t n,int type){
    uint64_t a=uintptr_t(p);
    if(type==MEM_RELEASE){assert(reservations.erase(a)==1);n=kGranule;}
    for(uint64_t i=a;i<a+n;i+=mem::kPage)live.erase(i);
    return true;
}
"""
test = r"""
int main(){
    reservations.insert(base);
    live=book={base+4096,base+12288};
    g_phys[base]=10;g_phys_pages=2;
    for(stop=1;stop<=9;++stop){
        seq=0;run(base,4*kGranule-4096);
        assert(c==kernel::kOutOfMemory && seq==stop);
        assert(reservations.size()==1 && reservations.count(base));
        assert(g_phys_pages==2 && g_phys.size()==1 && g_phys.at(base)==10);
        assert(book==live && live.size()==2 && live.count(base+4096) && live.count(base+12288));
    }
    stop=0;
    for(int i=0;i<2;++i){
        run(base,4*kGranule-4096);
        assert(c==kernel::kOk && g_phys_pages==63 && g_phys.size()==4);
        assert(book==live && live.size()==63 && reservations.size()==4);
    }
}
"""
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "physical-test"
    code = setup + bits + "void run(uint64_t addr,uint64_t size){const auto end=addr+size;\n" + body + test
    subprocess.run(["c++", "-std=c++20", "-x", "c++", "-", "-o", str(binary)],
                   input=code, encoding="utf-8", check=True)
    subprocess.run([str(binary)], check=True)
print("通过 9 处跨块故障注入、保留旧页、重试和重复映射")

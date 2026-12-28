"""用主机端替身对已生成的 PS5 提交函数注入内存申请及映射故障。"""
from pathlib import Path
import subprocess
import sys
import tempfile

work = Path(sys.argv[1])
source = (work / "port/ps5base/ps5/xc3n2_memory_ps5.cpp").read_text(encoding="utf-8")
mask = source[source.index("uint16_t vamm_mask("):source.index("bool vamm_reserve_unit_locked(")]
commit = source[source.index("int xc3n2_vamm_commit("):source.index("int xc3n2_vamm_decommit(")]
setup = r"""
#include "temporal.hpp"
#include "vamm_commit.hpp"
#include "memory_relief.hpp"
#include <cassert>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#define __PROSPERO__ 1
#define NXLOG_E(...) ((void)0)
constexpr int PS5_KERNEL_DIRECT_TYPE_CPU=1, PS5_KERNEL_PROT_CPU_READ=2,
              PS5_KERNEL_PROT_CPU_WRITE=4, PS5_KERNEL_MAP_FIXED=8;
constexpr uint64_t kVammUnit=65536;
alignas(65536) char area[kVammUnit*6];
const uint64_t kVammBase=reinterpret_cast<uintptr_t>(area), kVammEnd=kVammBase+sizeof area;
std::mutex g_vamm_mu;
bool vamm_ready=true;
void vamm_init_locked(){}
struct VammUnit { int64_t phys; uint16_t mask; };
std::map<uint64_t,VammUnit> g_vamm_units;
int fail_alloc=-1,fail_map=-1,seq=0,fail_count=0;
std::set<int64_t> physical;
std::set<uint64_t> mapped;
constexpr int64_t limit=12ll<<30;
int high=0,queries=0;
int64_t sceKernelGetDirectMemorySize(){return limit;}
int sceKernelAllocateDirectMemory(int64_t lo,int64_t hi,uint64_t,uint64_t,int,int64_t* p) {
    assert(hi==limit);
    if(lo) {
        assert(lo==limit-int64_t(xc::ps5::guest_span));
        if(++high>1) return -1;
    }
    ++seq;
    if (fail_alloc>0 && seq>=fail_alloc && seq<fail_alloc+fail_count) return -1;
    *p=seq;assert(physical.insert(*p).second);return 0;
}
int sceKernelAvailableDirectMemorySize(int64_t,int64_t,uint64_t,int64_t* start,size_t* n){
    ++queries; *start=1ll<<30; *n=limit-*start; return 0;
}
int sceKernelMapDirectMemory(void** p,uint64_t,int,int,int64_t id,uint64_t) {
    if (id==fail_map) return -1;
    assert(mapped.insert(uintptr_t(*p)).second);return 0;
}
int sceKernelMunmap(void* p,uint64_t){assert(mapped.erase(uintptr_t(p))==1);return 0;}
int sceKernelReleaseDirectMemory(int64_t p,uint64_t){assert(physical.erase(p)==1);return 0;}
bool vamm_reserve_unit_locked(uint64_t va){return !mapped.count(va);}
"""
checks = r"""
int main() {
    assert(!xc3n2_vamm_commit(kVammEnd-4096,8192));
    assert(xc3n2_vamm_commit(kVammBase+4096,4096));
    assert(high==1 && queries==1);
    area[4096]=32;
    for (int i=1;i<=5;++i) {
        for (int api=0;api<2;++api) {
            fail_alloc=api?-1:seq+i;
            fail_count=2;
            fail_map=api?seq+i:-1;
            assert(!xc3n2_vamm_commit(kVammBase,sizeof area));
            assert(physical.size()==1 && mapped.size()==1 && g_vamm_units.size()==1);
            assert(area[4096]==32 && g_vamm_units.at(kVammBase).mask==2 && vamm_ready);
        }
    }
    assert(xc::ps5::dmem_failures==5);
    assert(xc::ps5::relief.events==5 && xc::ps5::relief.pageHits==0);
    // 再注入一次瞬时故障，在同一轮提交中恢复，不增加最终失败数。
    fail_alloc=seq+3;
    fail_count=1;
    fail_map=-1;
    assert(xc3n2_vamm_commit(kVammBase,sizeof area));
    assert(xc::ps5::relief.events==6 && xc::ps5::relief.pageHits==1 && xc::ps5::dmem_failures==5);
    assert(physical.size()==6 && mapped.size()==6 && area[4096]==32);
    // 首次命中，其余每段只尝试一次高区。高区拒绝不应误报内存耗尽。
    assert(high==12 && queries==6);
    for (auto& [key,v]:g_vamm_units) assert(v.mask==65535);
}
"""
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "vamm-test"
    subprocess.run(["c++", "-std=c++20", "-I", str(Path(__file__).resolve().parents[1]/"engine"),
                    "-x", "c++", "-", "-o", str(binary)], input=setup+mask+commit+checks,
                   encoding="utf-8", check=True)
    subprocess.run([str(binary)], check=True)
print("通过 10 组持续申请失败或映射失败回退、越界拒绝及一次瞬时失败重试")

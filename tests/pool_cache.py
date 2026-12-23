"""验证 PS5 生成源码的渲染池查询在地址复用与线程切换时正确失效。"""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(sys.argv[1]) / "port/xc2/third_party/fefw-recomp/runtime/src/gfx/nvn"
code = (root/"nvn_objects.cpp").read_text(encoding="utf-8")
functions = code[code.index("void pool_register("):code.index("\n}", code.index("PoolHit pool_lookup("))+2]
pre = r"""
#include <atomic>
#include <cassert>
#include <cstdint>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <thread>
#define NXLOG_W(...) assert(false)
namespace nxrt { bool config_get_bool(const char*,const char*,bool fallback){ return fallback; } }
struct MemoryPool { uint64_t gpu_base,size; };
struct PoolHit { MemoryPool* pool; uint64_t offset; };
std::shared_mutex g_pool_mu;
std::map<uint64_t,MemoryPool*> g_pools;
std::atomic<uint64_t> g_pool_gen{0};
"""
check = r"""
int main(){
    constexpr uint64_t base=0x8000000;
    MemoryPool a{base,4096},b{base+(64ull<<20),4096},c{base,1024};
    assert(!pool_lookup(base).pool);
    pool_register(&a);pool_register(&b);
    auto run=[&]{
        for(unsigned i=0;i<4096;i++){
            for(auto m:{&a,&b}){
                auto hit=pool_lookup(m->gpu_base+i);
                assert(hit.pool==m && hit.offset==i);
            }
        }
    };
    std::thread worker(run);
    run();
    worker.join();
    assert(!pool_lookup(base-1).pool && !pool_lookup(base+4096).pool);
    assert(pool_lookup(base).pool==&a);
    std::thread update([&]{pool_unregister(&a);pool_register(&c);});
    update.join();
    assert(pool_lookup(base).pool==&c && !pool_lookup(base+1024).pool);
    pool_unregister(&c);
    assert(!pool_lookup(base).pool);
}
"""
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "pool-test"
    subprocess.run(["c++", "-std=c++20", "-O3", "-pthread", "-x", "c++", "-", "-o", str(binary)],
                   input=pre+functions+check, encoding="utf-8", check=True)
    subprocess.run([str(binary)], check=True)
print("渲染池缓存通过线程隔离、冲突地址、范围边界、跨线程注销和原址复用测试")

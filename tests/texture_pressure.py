"""对生成后的调度与失败收尾逻辑注入内存分配失败，模拟等待和重试。"""
from pathlib import Path
import subprocess
import sys
import tempfile

source = (Path(sys.argv[1]) / "src/gfx/nvn/nvn_texprep.cpp").read_text(encoding="utf-8")


def part(start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]


code = r'''
#include "texture_pressure.hpp"
#include <cassert>
#include <algorithm>
#include <thread>
#include <mutex>
#include <memory>
#include <condition_variable>
#include <unordered_map>
#include <vector>
namespace gfx { struct Buffer { explicit operator bool() const { return false; } }; }
namespace gpu { struct Device { void destroy_buffer(gfx::Buffer) {} }; Device device(){return {};} }
struct PreparedTexture { std::vector<char> data; };
template<class T> struct Ref {
    T* t=nullptr;
    static Ref share(T* p) { return {p}; }
    T* get() const { return t; }
};
struct Format { bool astc; int block_w,block_h; };
enum class AstcQuality { Uncompressed };
auto astc_quality(){ return AstcQuality::Uncompressed; }
struct Texture {
    std::atomic<unsigned> prep_sched{0x80000007u},prep_gen{7},prep_prov{0x80000007u};
    std::atomic<bool> cpu_dirty{},destroyed{};
    Format* fmt=nullptr;
    bool vpool=false;
    uint64_t storage_size=20;
};
''' + part('struct Entry {', 'struct Job {') + r'''
struct Job { Ref<Texture> keep; uint64_t seq; };
struct State {
    std::mutex mu;
    std::condition_variable cv_done,cv_work;
    std::unordered_map<Texture*,Entry> map;
    uint64_t seq=0,held_bytes=0,budget=24;
    struct { bool astc=false; } caps;
    struct { int failed=0,evicted=0,skipped_budget=0,scheduled=0,crashes=0,stale=0; } st;
    std::vector<Job> q;
    std::vector<Texture*> waiting;
};
State state;
State& S() { return state; }
uint64_t now_ns() { return 100; }
constexpr uint64_t kDebounceNs=10;
#define NXLOG_W(...) ((void)0)
bool fail=true;
''' + part('void drop_result(', 'void log_summary_locked(') + part(
    'void leave_waiting_locked(', 'void worker_main()').replace(
    's.q.push_back(', 'if(fail) throw std::bad_alloc();\n    s.q.push_back(').replace(
    's.waiting.push_back(', 'if(fail) throw std::bad_alloc();\n    s.waiting.push_back(') + r'''
void finish(Texture* t) {
    auto& s=S();
    std::unique_lock lk(s.mu);
    auto& e=s.map.at(t);
    e.st=Entry::Running;
    e.again=true;
    const unsigned gen=e.job_gen=7;
    lk.unlock();
    std::unique_ptr<PreparedTexture> res;
    bool skipped=false,ok=false,crashed=false;
    uint64_t staged_size=0,h0=0;
    gfx::Buffer stage;
    const bool oom=!xc::ps5::with_memory([] { throw std::bad_alloc(); });
''' + part('        if (oom) { xc::ps5::relief.signal();', '        // results of textures the game') + r'''
}
int main() {
    Texture t,other;
    auto& s=S();
    schedule_locked(&t);
    assert(!s.held_bytes && s.map.empty() && s.q.empty() && !t.prep_sched);
    debounce_locked(&t);
    assert(s.waiting.empty() && s.map.empty() && s.st.failed==2);
    fail=false;
    auto& old=s.map[&t];
    old.st=Entry::Done; old.held=1; old.seq=1;
    auto& victim=s.map[&other];
    victim.st=Entry::Done; victim.held=23; victim.seq=2;
    s.held_bytes=24;
    schedule_locked(&t);
    assert(s.map.size()==1 && s.map.count(&t) && s.held_bytes==20 && s.st.evicted==1);
    s.q.clear();
    t.prep_sched=0x80000008u;
    t.cpu_dirty=false;
    std::unique_lock lk(s.mu);
    std::thread worker(finish,&t);
    assert(s.cv_done.wait_for(lk,std::chrono::seconds(2),[&] { return s.map.empty(); }));
    lk.unlock();
    worker.join();
    assert(t.cpu_dirty && t.prep_sched==0x80000008u && s.held_bytes==0 && s.q.empty());
    assert(xc::ps5::relief.events==1 && xc::ps5::prep_blocked(500000100));
    assert(xc::ps5::relief.requested.exchange(false));
    assert(xc::ps5::prep_blocked(101) && !xc::ps5::prep_blocked(500000100));
    schedule_locked(&t);
    assert(s.q.size()==1 && s.map.at(&t).st==Entry::Queued);
}
'''
with tempfile.TemporaryDirectory() as out:
    exe = str(Path(out) / "check")
    subprocess.run(["g++", "-std=c++20", "-pthread", "-fsanitize=address,undefined",
                    "-no-pie", "-Iengine", "-x", "c++", "-", "-o", exe],
                   input=code, encoding="utf-8", check=True)
    subprocess.run([exe], check=True)
    print("纹理入队、等待表和工作线程分配失败、并发唤醒与重试通过")

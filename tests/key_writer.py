"""从生成的预热源码提取实际落盘路径，独立验证合批、重启和正常退出。"""
from pathlib import Path
import subprocess
import sys
import tempfile


def main(runtime):
    source = (runtime / "src/gfx/nvn/nvn_prewarm.cpp").read_text(encoding="utf-8")
    writer = source[source.index("bool append_records("):source.index("void worker_main()")]
    loop = source[source.index("    size_t saved=g_stats.loaded;"):source.index("        if (std::chrono::steady_clock::now()<next_report)")]
    code = r'''
#include "first_use.hpp"
#include <cassert>
#include <condition_variable>
#include <chrono>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>
#define NXLOG_W(...) ++errors
struct Rec { uint64_t id; };
constexpr char kMagic[]="testkey1";
constexpr uint32_t kRestBytes=8;
std::string g_path="keys";
std::vector<Rec> g_recs;
struct { size_t loaded; } g_stats{};
unsigned errors=0;
std::condition_variable g_cv;
std::mutex g_mu;
bool g_stop=false;
''' + writer + '''
void save() {
    std::unique_lock<std::mutex> lk(g_mu);
''' + loop + '''
    }
}
void run(size_t total,bool periodic) {
    g_stop=false;
    g_stats.loaded=g_recs.size();
    std::thread worker(save);
    {
        std::lock_guard lock(g_mu);
        while (g_recs.size()<total) g_recs.push_back({g_recs.size()});
    }
    if (periodic) {
        for (int n=0;n<200;++n) {
            std::ifstream f(g_path,std::ios::binary|std::ios::ate);
            if (f && f.tellg()==std::streamoff(16+total*sizeof(Rec))) break;
            assert(n<199);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    {
        std::lock_guard lock(g_mu);
        g_stop=true;
    }
    g_cv.notify_all();
    worker.join();
}
int main() {
    run(98,true);
    run(401,false);
    run(401,false);
    std::ifstream f(g_path,std::ios::binary);
    char header[16];
    assert(f.read(header,16) && !std::memcmp(header,kMagic,8));
    for (uint64_t i=0;i<401;++i) {
        Rec r{};
        assert(f.read(reinterpret_cast<char*>(&r),sizeof r) && r.id==i);
    }
    assert(f.peek()==EOF && errors==0);
    g_path="missing/keys";
    run(700,false);
    assert(errors==1);
}
'''
    with tempfile.TemporaryDirectory() as folder:
        target = Path(folder) / "check"
        subprocess.run(["g++", "-std=c++20", "-pthread", "-Iengine", "-x", "c++",
                        "-", "-o", target], input=code, encoding="utf-8", check=True)
        subprocess.run([target], cwd=folder, timeout=10, check=True)
    print("管线键定时合批、退出排空、复用、错误停写通过")


if __name__ == "__main__":
    main(Path(sys.argv[1]))

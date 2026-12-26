"""在已适配的过场音频代码上验证结束、交叠、迟到通知和资源释放。"""
from pathlib import Path
import subprocess
import sys
import tempfile


def main(runtime, media=None, include=None, library=None, header=None):
    source = (Path(runtime) / "src/media/movie_adec.cpp").read_text(encoding="utf-8")

    def part(start, end):
        pos = source.index(start)
        return source[pos:source.index(end, pos)]

    code = r'''
#include "movie_audio.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>
#if REAL_CODEC
#include <vorbis/codec.h>
#endif
#define NXLOG_I(...) ((void)0)
#define NXLOG_W(...) ((void)0)
#define RET(...) ((void)0)
#define A(i) (c->args[i])
struct Ctx { uint64_t args[8]{}; };
bool g_log=false;
namespace services {
struct ServiceEvent {
    uint32_t new_handle() { return 7; }
    void signal() {}
};
}
struct Fns { uint64_t create_event=1,attach_event=2,destroy_event=3; } api;
const Fns& fns(){return api;}
std::mutex events_mu;
std::set<uint64_t> events;
std::atomic<int> signals{};
void gcall(Ctx*,uint64_t call,uint64_t p,uint64_t=0,uint64_t=0,uint64_t=0) {
    std::lock_guard lk(events_mu);
    if (call==1) assert(events.insert(p).second);
    if (call==2) assert(events.count(p));
    if (call==3) assert(events.erase(p)==1);
}
namespace kernel {
void signal_system_event(uint64_t p) {
    std::lock_guard lk(events_mu);
    assert(events.count(p));
    ++signals;
}
}
void wr64(uint64_t,uint64_t){}
''' + part("struct Sound {", "// One line a second") + part("AudioRef adec_of(", "void adec_configure") + r'''
#if REAL_CODEC
''' + part("bool open_vorbis", "\n#endif\n\nvoid adec_start") + r'''
#endif
int main(int argc,char** argv) {
    using xc::ps5::movie_audio_active;
    Ctx a{},b{};
    adec_initialize(&a);
    assert(!movie_audio_active && g_reg.empty());
    a.args[0]=42;
    b.args[0]=43;
#if REAL_CODEC
    assert(argc==2);
    std::ifstream input(argv[1],std::ios::binary);
    const std::vector<uint8_t> header((std::istreambuf_iterator<char>(input)),{});
    assert(header.size()>100);
#endif
    for (unsigned i=0;i<128;++i) {
        adec_initialize(&a);
        assert(events.size()==2 && movie_audio_active);
        auto d=adec_of(42);
        assert(d && g_reg.size()==1);
#if REAL_CODEC
        if (!(i%3)) {
            d->config={1,0,0,0,0,0,0,0};
            assert(!open_vorbis(*d));
        }
        d->config=header;
        assert(open_vorbis(*d));
#endif
        d->frames.resize(8);
        d->gated=true;
        d->in_paused=true;
        d->ready.push_back(1);
        d->sound.emplace_back().pcm.resize(4096);
        std::weak_ptr<AudioDecoder> weak=d;
        std::atomic<bool> go=false;
        std::thread callback([held=d,&go] {
            while (!go.load()) std::this_thread::yield();
            for (int j=0;j<20;++j) signal_output_ready(*held);
        });
        go=true;
        adec_finalize(&a);
        callback.join();
        assert(!adec_of(42) && g_reg.empty() && !movie_audio_active);
        assert(d->finalized && d->events_closed && d->sound.empty() && events.empty());
        const int before=signals;
        signal_output_ready(*d);
        assert(signals==before);
        adec_finalize(&a);
        assert(!weak.expired());
        d.reset();
        assert(weak.expired());
    }
    adec_initialize(&a);
    auto old=adec_of(42);
    adec_initialize(&b);
    assert(g_reg.size()==2 && events.size()==4);
    adec_initialize(&a);
    assert(old->finalized && old!=adec_of(42) && events.size()==4 && g_reg.size()==2);
    old.reset();
    adec_finalize(&a);
    assert(movie_audio_active && adec_of(43) && events.size()==2);
    adec_finalize(&b);
    assert(!movie_audio_active && g_reg.empty() && events.empty());
    api={0,0,0};
    adec_initialize(&a);
    assert(events.empty() && adec_of(42));
    adec_finalize(&a);
    assert(!movie_audio_active && g_reg.empty() && events.empty());
}
'''
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        binary = work / "lifetime"
        args = ["g++", "-std=c++20", "-pthread", "-O1", "-g", "-fno-omit-frame-pointer",
                "-fsanitize=address,undefined", "-no-pie", "-Iengine", "-o", binary]
        link = []
        test = [binary]
        if media:
            media = Path(media)
            args += ["-DREAL_CODEC=1", "-DNXRT_HAVE_VORBIS=1", "-I", media / "ogg/include",
                     "-I", media / "vorbis/include", "-I", include]
            link = ["-x", "none", library]
            test.append(header)
        subprocess.run(args + ["-x", "c++", "-"] + link, input=code, encoding="utf-8", check=True)
        subprocess.run(test, check=True, timeout=60)
    print("过场音频 128 轮初始化、并发通知、交叠、重复结束与替换通过", "Vorbis" if media else "事件替身")


if __name__ == "__main__":
    main(*sys.argv[1:])

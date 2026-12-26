"""提取移植后的音频入队和送出函数，用已知字节测试描述符、二次映射检查和静音回退。"""
from pathlib import Path
import subprocess
import sys
import tempfile

source = (Path(sys.argv[1]) / "src/services/audio_out.cpp").read_text(encoding="utf-8")


def part(start, end):
    pos = source.index(start)
    return source[pos:source.index(end, pos)]


code = r'''
#include "movie_audio.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <vector>
#define NXLOG_W(...) ((void)0)
#define NXLOG_I(...) ((void)0)
using HostMark=int;
constexpr int kMaxBuffers=16, kResBufferCountFull=8;
struct Counter { void add(int){} } g_buffers_queued;
alignas(4096) uint8_t bytes[8192];
const auto base=reinterpret_cast<uint64_t>(bytes);
bool mapped=true;
size_t mapped_size=sizeof bytes;
namespace nxrt::mem {
bool is_mapped(uint64_t a,uint64_t n) {
    return mapped && n<=mapped_size && a>=base && a-base<=mapped_size-n;
}
}
bool guest_readable(uint64_t a,uint64_t n) { return nxrt::mem::is_mapped(a,n); }
std::vector<uint8_t> result;
HostMark play_host(unsigned rate,unsigned chans,int16_t* data,uint32_t frames) {
    assert(rate==48000 && chans==2);
    result.resize(frames*4);
    std::memcpy(result.data(),data,result.size());
    return 1;
}
''' + part("struct Desc {", "// ---- guest memory") + part("enum class Dir {", "// An open audio out") + r'''
struct Stream {
    Dir dir_=Dir::Out;
    uint32_t rate_=48000,channels_=2;
    const bool movie_stream_=xc::ps5::movie_audio_active.load();
    uint64_t movie_fixed_=0,movie_unreadable_=0;
    std::deque<Entry> queue_,released_;
    std::mutex mu_;
    std::condition_variable cv_;
    uint32_t append(uint64_t,const Desc&);
    HostMark play(const Entry&);
};
''' + part("uint32_t Stream::append(", "uint32_t Stream::take_released(") + \
    part("HostMark Stream::play(", "// The stream thread.") + r'''
int main() {
    using xc::ps5::movie_samples;
    constexpr uint64_t marker=0x3f800000;
    auto bad=[](uint64_t ptr,uint64_t cap,uint64_t len,uint64_t offset) {
        assert(!movie_samples(true,48000,2,ptr,cap,len,offset).addr);
    };
    bad(base,8192,128,marker+1);
    bad(base,8192,8193,marker);
    bad(base,8192,3199,marker);
    bad(base+8,8192,3200,marker);
    bad(base,16384,3200,marker);
    bad(base,8192,4096,4097);
    bad(base,8192,0,marker);
    bad(0,8192,3200,marker);
    bad(UINT64_MAX-512,8192,3200,1024);
    bad(UINT64_MAX-512,8192,3200,0);
    assert(!movie_samples(false,48000,2,base,8192,3200,marker).addr);
    assert(!movie_samples(true,44100,2,base,8192,3200,marker).addr);
    assert(!movie_samples(true,48000,1,base,8192,3200,marker).addr);
    assert(!movie_samples(true,48000,6,base,8192,3200,marker).addr);
    constexpr uint64_t other=0x456789abc0ull;
    bad(base,8192,3200,marker);
    bad(base,8192,3200,other);
    assert(!movie_samples(false,48000,2,base,8192,3200,marker,true).addr);
    assert(!movie_samples(true,44100,2,base,8192,3200,marker,true).addr);
    assert(!movie_samples(true,48000,1,base,8192,3200,other,true).addr);
    assert(!movie_samples(true,48000,2,base,8192,3196,other,true).addr);
    assert(!movie_samples(true,48000,2,base,8192,3200,4993,true).addr);
    assert(!movie_samples(true,48000,2,base,8192,3200,8192,true).addr);
    assert(!movie_samples(true,48000,2,base+8,8192,3200,other,true).addr);
    assert(!movie_samples(true,48000,2,base,16384,7680,other,true).addr);
    assert(!movie_samples(true,48000,2,UINT64_MAX-4095,8192,3200,other,true).addr);
    Stream ordinary;
    xc::ps5::movie_audio_active=true;
    Stream s;
    assert(ordinary.append(3,Desc{0,base,8192,3200,marker})==0);
    assert(!ordinary.queue_.front().samples);
    for (size_t i=0;i<sizeof bytes;++i) bytes[i]=uint8_t(i*7+11);
    auto send=[&](uint64_t size,uint64_t offset,bool valid=true,bool remove=false) {
        assert(s.append(1,Desc{0,base,8192,size,offset})==0);
        const auto e=s.queue_.front();
        s.queue_.pop_front();
        if (remove) mapped=false;
        result.clear();
        assert(s.play(e)==1 && result.size()==size);
        if (valid) assert(!std::memcmp(result.data(),bytes+(offset>8192?0:offset),size));
        else assert(std::all_of(result.begin(),result.end(),[](auto v){return !v;}));
        mapped=true;
    };
    send(7680,marker);
    for (unsigned i=0;i<80;++i) send(3200,marker);
    send(3200,0);
    send(3200,16);
    send(3200,4992);
    send(3200,4993,false);
    send(7680,other);
    for (unsigned i=0;i<391;++i) send(3200,other);
    send(3196,other,false);
    mapped_size=4096;
    send(3200,other,false);
    mapped_size=sizeof bytes;
    mapped=false;
    send(3200,marker,false);
    send(3200,marker,false,true);
    xc::ps5::movie_audio_active=false;
    send(3200,marker,false);
    assert(s.movie_fixed_==81+392 && s.movie_unreadable_==6);
}
'''
with tempfile.TemporaryDirectory() as name:
    binary = Path(name) / "check"
    subprocess.run(["g++", "-std=c++20", "-O1", "-fno-omit-frame-pointer", "-fsanitize=address,undefined",
                    "-no-pie", "-Iengine", "-x", "c++", "-", "-o", binary],
                   input=code, encoding="utf-8", check=True)
    subprocess.run([binary], check=True, timeout=20)
print("过场 PCM 首包、连续输出、合法偏移、输入设备、越界和撤销映射验证通过")

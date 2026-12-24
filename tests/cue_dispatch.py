# SPDX-License-Identifier: GPL-3.0-or-later
"""模拟原生窗口门控和消息提交，验证生成的发送函数不会改变调用者寄存器。"""
from pathlib import Path
import subprocess
import sys
import tempfile

engine = Path(__file__).resolve().parents[1] / "engine"
sys.path.insert(0, str(engine))
from native_sites import ISSUE

test = r"""
#include "cue_sync.hpp"
#include <cassert>
#include <cstring>
struct Ctx { uint64_t x[32]; };
constexpr uint64_t obj=0x10000;
uint32_t flags=0x85;
bool blocked=false, accepted=false;
unsigned calls=0;
xc::ps5::CueSync cue;
namespace nx { template<class T> T ld_acq(uint64_t a) { assert(a==1); return 1; } }
uint64_t rd64(uint64_t a) {
    if (a==0x7100e66390ULL) return 1;
    if (a==0x7100e66398ULL) return 2;
    assert(a==obj+904); return 42;
}
uint32_t rd32(uint64_t a) {
    if (a==obj+16) return flags;
    if (a==obj+888) return 0;
    assert(a==obj+912); return 9;
}
uint8_t rd8(uint64_t a) { if (a==18) return blocked; assert(a==obj+984); return 1; }
void wr32(uint64_t a,uint32_t v) { assert(a==obj+16); flags=v; }
extern "C" uint32_t xc_voice_edge(uint32_t s,uint64_t v,uint32_t a) {
    if (s==2) return cue.ready(v,a);
    if (s==3) return 1;
    if (s==4) { cue.submit(); return 0; }
    assert(s==5); return cue.finish();
}
void f_710010df10(Ctx* c) {
    assert(c->x[0]==obj && c->x[1]==obj+984 && c->x[2]==42 && c->x[3]==9);
    ++calls;
    c->x[19]=0;
    flags|=0x20;
    if (accepted) cue.note_post();
}
""" + ISSUE + r"""
int main() {
    Ctx c{};
    c.x[19]=obj;
    auto issue=[&] {
        Ctx saved=c;
        cue.begin(true); cue.play(7);
        xc_issue_cue(&c);
        assert(!std::memcmp(&saved,&c,sizeof(c)));
    };
    blocked=true; issue(); assert(calls==0 && flags==0x85);
    blocked=false; issue(); assert(calls==1 && flags==0xa5);
    accepted=true; issue(); assert(calls==2 && flags==0x1a5);
    issue(); assert(calls==2 && flags==0x1a5);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "check"
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-I", engine,
                    "-x", "c++", "-", "-o", exe], input=test, encoding="utf-8", check=True)
    subprocess.run([exe], check=True)
print("原生字幕门控、拒绝重试、单次提交及调用上下文保护通过")

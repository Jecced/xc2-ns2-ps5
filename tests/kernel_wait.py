# SPDX-License-Identifier: GPL-3.0-or-later
"""提取实际构建的互斥交接路径，检查优先级、通知顺序和最后一个引用。"""
from pathlib import Path
import subprocess
import sys
import tempfile

kernel = Path(sys.argv[1]) / "port/xc2/third_party/fefw-recomp/runtime/src/kernel"
text = (kernel / "kernel_sync.cpp").read_text(encoding="utf-8")


def function(name):
    start = text.index(name)
    if name == "void remove_from(":
        return text[start:text.index("\n", start)] + "\n"
    return text[start:text.index("\n}", start) + 2] + "\n"


assert "unlock_mutex(mutex);" in function("uint32_t wait_process_wide_key(")
code = r"""
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>
struct KThread {
    std::weak_ptr<KThread> self;
    uint64_t wait_mutex=8;
    uint32_t wait_tag=0, wait_result=42;
    int prio=10, occ_group=0;
    bool wake=false;
};
constexpr uint32_t kOk=0, kInvalidAddress=1, kHandleWaitMask=1u<<30;
bool locked=false, expect_locked=false, g_occ_on=false;
std::atomic<bool> g_stats{false};
std::unordered_map<KThread*,int> g_woken_at;
std::vector<KThread*> g_mutex_waiters;
std::shared_ptr<KThread> owner;
uint32_t word=0, notices=0;
struct Guard {
    Guard(){ assert(!locked); locked=true; }
    ~Guard(){ assert(locked); locked=false; owner.reset(); }
};
int qpc_now(){return 1;}
void occ_main_woken(){assert(locked);}
void store32(uint64_t addr,uint32_t value){assert(locked && addr==8); word=value;}
KThread* thread_cv(KThread& t){return &t;}
void WakeConditionVariable(KThread* t) {
    assert(locked==expect_locked && t->wake && t->wait_result==0);
    assert((word & ~kHandleWaitMask)==t->wait_tag);
    ++notices;
}
void wake_thread(KThread&,uint32_t = 0);
"""
for marker in ("void remove_from(", "KThread* pick_best(", "static void publish_wake(KThread& t, uint32_t result) {",
               "void wake_thread(", "void unlock_mutex(", "uint32_t arbitrate_unlock("):
    code += function(marker)

code += r"""
int main() {
    assert(arbitrate_unlock(9)==kInvalidAddress && notices==0);
    KThread slow, peer;
    slow.wait_tag=3; slow.prio=30;
    peer.wait_tag=2;
    owner=std::make_shared<KThread>();
    owner->self=owner;
    owner->wait_tag=1;
    std::weak_ptr<KThread> check=owner;
    g_mutex_waiters={&slow,owner.get(),&peer};
    assert(arbitrate_unlock(8)==kOk && notices==1 && check.expired());
    assert(word==(1|kHandleWaitMask) && !peer.wake && !slow.wake);
    expect_locked=true;
    assert(arbitrate_unlock(8)==kOk && notices==2 && peer.wake);
    assert(word==(2|kHandleWaitMask));
    { Guard g; unlock_mutex(8); }
    assert(word==3 && notices==3 && slow.wake);
    assert(arbitrate_unlock(8)==kOk && word==0 && notices==3);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "kernel_wait"
    subprocess.run(["c++", "-std=c++20", "-O2", "-x", "c++", "-", "-o", exe],
                   input=code, encoding="utf-8", check=True)
    subprocess.run([exe], check=True)
print("互斥交接、同优先级顺序、通知时机与线程引用检查通过")

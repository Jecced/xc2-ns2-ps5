# SPDX-License-Identifier: GPL-3.0-or-later
"""对构建实际使用的上传、回收、尺寸切换代码注入分配失败和未完成的提交。"""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
nvn = Path(sys.argv[1]) / "port/xc2/third_party/fefw-recomp/runtime/src/gfx/nvn"
gpu = (nvn / "nvn_gpu.cpp").read_text(encoding="utf-8")
present = (nvn / "nvn_present.cpp").read_text(encoding="utf-8")
assert "present_batch_done(pre, merged);\n    xc_finish_resize();" in present
assert "if (!tex_gpu(t)) { xc_finish_resize(); return; }" in present
assert gpu.count("b.size==kUploadBytes && g->upload_pool.size()") == 2


def extract(start, end):
    i = gpu.index(start)
    return gpu[i:gpu.index(end, i)]


source = r"""
#include "dynamic_resolution.hpp"
#include "submission_memory.hpp"
#include "temporal.hpp"
#include <cassert>
#include <mutex>
#include <vector>
#include <array>
#define NXLOG_E(...) (++errors)
#define NXLOG_W(...)
#define NXLOG_I(...)
using namespace xc::ps5;
using XcUpload=UploadMemory;
using VkDeviceSize=uint64_t;
using VkBufferUsageFlags=unsigned;
constexpr uint64_t kUploadBytes=XcUpload::chunk;
enum {VK_SUCCESS, VK_ERROR_OUT_OF_DEVICE_MEMORY, VK_ERROR_OUT_OF_HOST_MEMORY,
    VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
    VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, VK_BUFFER_USAGE_INDEX_BUFFER_BIT};
unsigned errors=0,tries=0,drained=0,retired=0,freed=0,writes=0,waits=0;
uint64_t largest=0,completed=0,available=0;
int saved=-1;
namespace xc::ps5 {
uint64_t movie_available(){return available;}
void scene_cut(){}
bool write_resolution(int i){++writes;saved=i;return true;}
}
namespace gfx {
enum class MemoryUse {Upload};
struct Buffer { int buffer{};uint64_t size{};void* mapped{}; };
}
struct Slot {
    VkDeviceSize upload_off=XcUpload::base,overflow_off=0;
    UploadAttempt xc_upload;
    gfx::Buffer upload{};
    std::vector<gfx::Buffer> upload_overflow;
};
struct Device {
    std::mutex mu;
    std::mutex& queue_mutex(){return mu;}
    int device(){return 1;}
    bool device_lost(){return false;}
    void destroy_buffer(gfx::Buffer&){++freed;}
    int create_buffer(uint64_t n,unsigned,gfx::MemoryUse,gfx::Buffer* b,const char*){
        ++tries;
        if(n>largest) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
        static std::array<unsigned char,512<<10> memory;
        assert(n<=memory.size());
        *b={42,n,memory.data()};
        return VK_SUCCESS;
    }
} dev;
struct Gpu {
    Device* dev;
    std::vector<gfx::Buffer> upload_pool;
    std::vector<int> batch;
    bool recording=false;
    uint64_t flushed=1;
} gpu{&dev},*g=&gpu;
void retire(){++retired;}
int vkDeviceWaitIdle(int){++waits;return VK_SUCCESS;}
bool on_render_thread(){return true;}
uint64_t read_completed(){return completed;}
extern "C" void xc_drop_resize_images(){++drained;}
struct UploadAlloc { int buffer{};uint64_t offset{};void* ptr{};uint64_t size{}; };
struct Frame {
    void* slot;
    UploadAlloc upload(VkDeviceSize,VkDeviceSize);
    UploadAlloc staging(VkDeviceSize){assert(false);return {};}
};
""" + extract("std::atomic<uint64_t> g_staging_overflows", "UploadAlloc Frame::staging(") + \
    extract('extern "C" void xc_finish_resize()', "void submit_recorded() {") + r"""
int main(){
    auto& d=dynamic_resolution;
    temporal_mode=2;
    auto change=[&]{d.pending=native_4k;d.after_present=true;xc_finish_resize();};
    available=1024ull<<20;
    gpu.upload_pool.push_back({});
    gpu.recording=true;change();
    assert(!drained && !freed && !waits && saved==0);
    gpu.recording=false;gpu.batch.push_back(1);change();
    assert(!drained && !freed && !waits);
    gpu.batch.clear();change();
    assert(waits==1 && !drained && !freed && saved==0);
    completed=1;available=512ull<<20;change();
    assert(drained==1 && freed==1 && d.current==0 && saved==0);
    available=1024ull<<20;change();
    assert(d.current==native_4k && d.target==2160 && drained==2);
    Slot s;
    Frame f{&s};
    auto before=retired;
    for(int i=0;i<26436;++i) assert(!f.upload(1024,256).buffer);
    assert(d.failed_4k && errors==1 && tries==4 && retired==before+1);
    xc_finish_resize();
    assert(d.current==0 && d.target==1440 && drained==3 && saved==0 && writes==5);
    xc_finish_resize();assert(writes==5 && drained==3);
    s={};largest=512ull<<10;
    auto a=f.upload(200,256),b=f.upload(512,256);
    assert(a.buffer==42 && b.buffer==42 && b.offset==256 && tries==7);
    assert(s.upload_overflow.size()==1 && s.upload_overflow.back().size==largest);
    assert(!f.upload(600ull<<10,256).buffer && !d.failed_4k && tries==7);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "resize"
    subprocess.run(["c++", "-std=c++20", "-I", str(root / "engine"), "-x", "c++", "-", "-o", str(exe)],
                   input=source, text=True, encoding="utf-8", check=True)
    subprocess.run([exe], check=True)
print("通过 4K 切档、提交保护、回退和 26,436 次上传失败模拟")

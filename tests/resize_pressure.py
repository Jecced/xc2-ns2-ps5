# SPDX-License-Identifier: GPL-3.0-or-later
"""对构建实际使用的上传、回收、尺寸切换代码注入分配失败和未完成的提交。"""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
nvn = Path(sys.argv[1]) / "port/xc2/third_party/fefw-recomp/runtime/src/gfx/nvn"
gpu = (nvn / "nvn_gpu.cpp").read_text(encoding="utf-8")
textures = (nvn / "nvn_gpu_texture.cpp").read_text(encoding="utf-8")
scratch = textures.index('extern "C" void xc_release_untile_scratch() {')
present = (nvn / "nvn_present.cpp").read_text(encoding="utf-8")
vk = (nvn.parent / "vk_device.cpp").read_text(encoding="utf-8")
assert "aci.preferredLargeHeapBlockSize = 4ull << 20;" in vk
assert "kStreamTextureBlock = 4ull << 20;" in vk
assert "xc::ps5::dedicated_target(ci.extent.width,ci.extent.height)" in vk
assert "ai.flags|=VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;" in vk
assert "present_batch_done(pre, merged);\n    xc_finish_resize();" in present
assert "if (!tex_gpu(t)) { xc_finish_resize(); return; }" in present
assert gpu.count("b.size==kUploadBytes && g->upload_pool.size()") == 2
assert "constexpr uint32_t kSlots = xc::ps5::UploadMemory::slots;" in gpu
assert "g->next_slot = (g->next_slot + 1) % kSlots;" in gpu
assert "wait_serial_blocking(s.serial);" in gpu
assert "if (serial > g->flushed && on_render_thread()) flush_batch();" in gpu
assert "g->last_area=area;" in gpu and "area=g->last_area;" in gpu
assert "[keep, index, area, span" in gpu and "[keep, index, area]" in gpu
assert "present_on_render_thread(window, index, area);" in gpu
assert "present_on_render_thread(keep.get(), index, area, true);" in gpu
assert "const GameViewportInfo& gvi = area.viewport;" in present and "w->crop[" not in present


def extract(start, end):
    i = gpu.index(start)
    return gpu[i:gpu.index(end, i)]


source = r"""
#include "dynamic_resolution.hpp"
#include "submission_memory.hpp"
#include "temporal.hpp"
#include "resize_targets.hpp"
#include <cassert>
#include <functional>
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
int64_t sceKernelGetDirectMemorySize(){return 2ll<<30;}
int sceKernelAvailableDirectMemorySize(int64_t lo,int64_t hi,int64_t,int64_t* pos,size_t* bytes){
    if(lo || !available) return -1;
    *pos=0;*bytes=available;
    return 0;
}
int saved=-1;
namespace xc::ps5 {
uint64_t movie_available(){return available;}
void scene_cut(){}
bool write_resolution(int i){++writes;saved=i;return true;}
}
namespace gfx {
enum class MemoryUse {Upload};
struct Buffer { int buffer{};uint64_t size{};void* mapped{};explicit operator bool() const{return buffer!=0;} };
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
    std::mutex qmu;
    bool stop=false;
    bool output_ok=true;
    struct {unsigned released{};void release_spatial_idle(){++released;}} output;
    std::vector<std::function<void()>> queue;
    struct {void notify_one(){}} qcv;
} gpu{&dev},*g=&gpu;
struct {void add(int){}} g_gauge_render_queue;
void flush_batch(){g->batch.clear();}
void retire(){++retired;}
int vkDeviceWaitIdle(int){++waits;return VK_SUCCESS;}
bool on_render_thread(){return true;}
uint64_t read_completed(){return completed;}
uint64_t completed_serial(){return completed;}
Device& device(){return dev;}
struct Untiler {
    struct Entry { int set; gfx::Buffer scratch; uint64_t serial; };
    Entry ring[3]={{1,{21,4096},1},{2,{22,8192},2},{3,{},0}};
} g_untile;
extern "C" void xc_drop_resize_images(){++drained;}
unsigned retries=0;
int outgoing=-1;
extern "C" void xc_fsr_retry(){++retries;}
extern "C" void xc_retire_scene_targets(bool native){outgoing=int(native);}
unsigned trimmed=0;
extern "C" void xc_retire_dynamic_targets(unsigned mask){trimmed|=mask;}
struct UploadAlloc { int buffer{};uint64_t offset{};void* ptr{};uint64_t size{}; };
struct Frame {
    void* slot;
    UploadAlloc upload(VkDeviceSize,VkDeviceSize);
    UploadAlloc staging(VkDeviceSize){assert(false);return {};}
};
""" + textures[scratch:textures.index("\n}", scratch)+2] + "\n" + \
    extract("std::atomic<uint64_t> g_staging_overflows", "UploadAlloc Frame::staging(") + \
    extract('extern "C" void xc_queue_resize(bool native)', "void submit_recorded() {") + r"""
int main(){
    auto& d=dynamic_resolution;
    temporal_mode=2;
    auto change=[&]{d.pending=native_4k;d.after_present=true;xc_finish_resize();};
    d.history.old=step_bit(1224);
    d.history.frames=ResizeHistory::grace;
    gpu.recording=true;d.after_present=true;xc_finish_resize();
    assert(!trimmed && !waits);
    gpu.recording=false;gpu.batch.push_back(1);d.after_present=true;xc_finish_resize();
    assert(!trimmed && !waits);
    gpu.batch.clear();d.after_present=true;xc_finish_resize();
    assert(trimmed==step_bit(1224) && !d.history.old && !waits);
    available=1024ull<<20;
    gpu.upload_pool.push_back({});
    gpu.recording=true;change();
    assert(!drained && !freed && !waits && saved==0);
    gpu.recording=false;gpu.batch.push_back(1);change();
    assert(!drained && !freed && !waits);
    gpu.batch.clear();change();
    assert(waits==1 && !drained && !freed && saved==0);
    completed=1;available=512ull<<20;change();
    assert(!drained && freed==2 && d.current==0 && saved==0);
    assert(!g_untile.ring[0].scratch && !g_untile.ring[0].serial && g_untile.ring[0].set==1);
    assert(g_untile.ring[1].scratch && g_untile.ring[1].serial==2);
    available=1024ull<<20;change();
    assert(freed==2 && g_untile.ring[1].scratch);
    completed=2;
    xc_release_untile_scratch();
    assert(freed==3 && !g_untile.ring[1].scratch && !g_untile.ring[1].serial);
    assert(d.current==native_4k && d.target==2160 && !drained);
    assert(d.crosses_native(d.target.exchange(-1)));
    xc_queue_resize(true);
    assert(gpu.queue.size()==1 && !drained && outgoing==-1);
    auto run=[](){auto job=gpu.queue.back();gpu.queue.pop_back();job();};
    run();
    assert(drained==1 && outgoing==0 && retries==1 && gpu.output.released==1);
    assert(!d.crosses_native(2160));
    Slot s;
    Frame f{&s};
    auto before=retired;
    for(int i=0;i<26436;++i) assert(!f.upload(1024,256).buffer);
    assert(d.failed_4k && errors==1 && tries==4 && retired==before+1);
    xc_finish_resize();
    assert(d.current==0 && d.target==1440 && drained==1 && saved==0 && writes==5);
    assert(d.crosses_native(d.target.exchange(-1)));
    xc_queue_resize(false);run();
    assert(outgoing==1 && retries==2 && !d.crosses_native(720) && !d.crosses_native(0));
    xc_finish_resize();assert(writes==5 && drained==2);
    completed=0;xc_queue_resize(true);run();
    completed=1;gpu.recording=true;xc_queue_resize(true);run();
    gpu.recording=false;gpu.stop=true;xc_queue_resize(true);
    assert(drained==2 && outgoing==1 && retries==2 && gpu.queue.empty() && gpu.output.released==1);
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

# 直接执行渲染线程的释放实现。只清理完整别名组和对应尺寸上的显存失败标记。
targets = r"""
#include "resize_targets.hpp"
#include <algorithm>
#include <cassert>
#include <atomic>
#include <functional>
#include <vector>
#define NXLOG_I(...)
enum {VK_IMAGE_TYPE_2D=1,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT=2,
      VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT=4,VK_IMAGE_USAGE_STORAGE_BIT=8};
struct TexGpu {
    bool sparse{},cube{},transcoded{},failed{},xc_image_oom{},gpu_written=true;
    unsigned xc_levels{},xc_last_use{};
    struct { unsigned width=2560,height=1440,depth=1; } base;
    int layers=1,type=VK_IMAGE_TYPE_2D,refs=1;
    unsigned usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    struct { int allocation=1; } img;
};
struct Texture {
    TexGpu* gpu{};
    bool is_display{},vpool{};
    std::atomic<bool> destroyed{},cpu_dirty{};
};
struct Ref {
    Texture* t;
    Texture* get() const{return t;}
    Texture* operator->() const{return t;}
};
Texture textures[16];
TexGpu images[16];
auto texture_registry_collect(bool (*match)(const Texture&,void*),void* arg) {
    std::vector<Ref> out;
    for (auto& t:textures) if(match(t,arg)) out.push_back({&t});
    return out;
}
unsigned invalidated{},freed_images{};
struct VmaAllocationInfo {size_t size;};
struct Device {int allocator(){return 1;}} dev;
Device& device(){return dev;}
void vmaGetAllocationInfo(int,int alloc,VmaAllocationInfo* out){assert(alloc);out->size=1<<20;}
void pool_texture_remade(Texture* t){assert(!t->gpu);++invalidated;}
void tex_destroy(TexGpu* g){assert(g->refs>0);if (!--g->refs) ++freed_images;}
std::vector<std::function<void()>> delayed;
void defer_destroy(std::function<void()> fn){delayed.push_back(fn);}
struct Stats {std::atomic<unsigned> presents{34};} stats;
Stats& counters(){return stats;}
#include "resize_targets.inc"
int main(){
    auto& t=textures;auto& m=images;
    for(unsigned i=0;i<16;++i)t[i].gpu=&m[i];
    t[9].gpu=&m[0];m[0].refs=2;
    t[1].is_display=true;
    t[2].vpool=true;
    t[3].gpu=&m[4];m[4].refs=2;t[3].cpu_dirty=true;
    m[5].gpu_written=false;
    m[6].refs=2;
    m[7].base={3840,2160,1};
    m[8].base={2048,2048,1};
    m[10].failed=true;m[10].xc_image_oom=true;m[10].img.allocation=0;
    m[11].failed=true;
    m[12].sparse=true;
    m[13].usage=0;
    t[14].destroyed=true;
    m[15].base={1280,720,1};m[15].usage=VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    xc_retire_scene_targets(false);
    assert(!t[0].gpu && !t[9].gpu && !t[10].gpu && !t[15].gpu);
    assert(invalidated==4 && freed_images==3);
    xc_retire_scene_targets(false);
    assert(invalidated==4);
    xc_retire_scene_targets(true);
    assert(!t[7].gpu && invalidated==5 && freed_images==4);
    t[3].cpu_dirty=false;xc_retire_scene_targets(false);
    assert(!t[3].gpu && !t[4].gpu && invalidated==7 && freed_images==5);
    auto old=xc::ps5::step_bit(1224);
    TexGpu old_image{},recent{},other{},wrapped{};
    old_image.xc_levels=recent.xc_levels=old;
    old_image.refs=2;
    recent.xc_last_use=32;
    other.xc_levels=xc::ps5::step_bit(936);
    t[0].gpu=t[9].gpu=&old_image;
    t[3].gpu=&recent;t[4].gpu=&other;
    wrapped.xc_levels=old;wrapped.xc_last_use=UINT32_MAX-2;
    t[7].gpu=&wrapped;stats.presents=1;
    recent.xc_last_use=1;
    xc_retire_dynamic_targets(old);
    // 帧编号回绕后只过了 4 帧，共用图像仍要保留。
    assert(t[7].gpu && !delayed.size());
    t[7].gpu=nullptr;stats.presents=34;recent.xc_last_use=32;
    xc_retire_dynamic_targets(0);
    assert(!delayed.size() && invalidated==7);
    xc_retire_dynamic_targets(old);
    assert(!t[0].gpu && !t[9].gpu && t[3].gpu && t[4].gpu);
    assert(delayed.size()==1 && invalidated==9 && freed_images==5 && old_image.refs==2);
    delayed.front()();
    assert(freed_images==6 && old_image.refs==0);
    // 从自动或动态档直接进入原生 4K，旧档可能还没经过延迟回收的宽限期。
    recent.base={1120,632,1};other.base={1664,936,1};
    recent.xc_levels=xc::ps5::step_targets(1120,632);
    xc_retire_scene_targets(true);
    assert(t[3].gpu && t[4].gpu);
    xc_retire_scene_targets(false);
    assert(!t[3].gpu && !t[4].gpu && freed_images==8);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "targets"
    subprocess.run(["c++", "-std=c++20", "-I", str(root / "engine"), "-x", "c++", "-", "-o", str(exe)],
                   input=targets, text=True, encoding="utf-8", check=True)
    subprocess.run([exe], check=True)
print("通过尺寸隔离、共享纹理别名、显示缓冲和失败标记回收测试")

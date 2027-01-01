// SPDX-License-Identifier: GPL-3.0-or-later
// 正式版入口。只链接运行时及编译工具，模块和着色器均在主机上准备。
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "lift_imm.h"
#include "ranges.hpp"
#include "nx_program.hpp"
#include "nx_exports.hpp"
#include "native_session.hpp"
#include "../storage.hpp"
#include <ps5platform/exec.h>
#include <ps5platform/heap.h>
#include "startup_heaps.hpp"
#include "../memory_relief.hpp"
#include "nxrt/log.h"
#include <cstdio>
#include <cstdlib>
#define XC_NATIVE_TITLE 1
#define XC_MANAGED_HOME 1
#include "launch.hpp"

// 只在独立版链接中登记 SDK 的常驻堆，分配、释放仍全部使用 SDK 自己的实现。
static constinit xc::compiler::StartupHeaps startup_heaps;
extern "C" void* __real_create_mspace(size_t,int);
extern "C" int mspace_trim(void*,size_t);
extern "C" int mspace_mallopt(int,int);
using TitleHeap=xc::compiler::HeapTuning<mspace_mallopt>;
extern "C" void* __wrap_create_mspace(size_t capacity,int locked) {
    TitleHeap::before_create();
    auto* space=__real_create_mspace(capacity,locked);
    startup_heaps.remember(space,capacity,locked);
    return space;
}

extern "C" bool xc_pauth_init();
extern "C" const char _binary_headers_cpp_start[],_binary_headers_cpp_end[];
namespace xc::compiler {
std::string prepare_shaders(const std::string&,std::atomic<unsigned>&,const std::atomic<unsigned>&);
namespace {
struct Title {
    std::string directory,shaderPath;
    ps5_exec_region region{};
    nx::Program program;
    std::atomic<bool> inputsReady{};
    std::atomic<unsigned> finished{};

    // 两轮收缩分别在原包转换完成、图形部件编译资源销毁后执行。
    void prepared() {
        if(++finished==2) trim(false);
    }
    static void trim(bool parts) {
        struct ps5_heap_stats before{},after{};
        ps5_heap_stats(&before);
        const auto start=std::chrono::steady_clock::now();
        const auto stats=startup_heaps.trim(mspace_trim);
        const auto elapsed=std::chrono::steady_clock::now()-start;
        ps5_heap_stats(&after);
        if(parts) {
            NXLOG_I("package","shader heap trim visited=%u released=%u before_mib=%zu after_mib=%zu time_ms=%.2f",
                stats.visited,stats.released,before.mapped_bytes>>20,after.mapped_bytes>>20,
                std::chrono::duration<double,std::milli>(elapsed).count());
            return;
        }
        NXLOG_I("program","heap policy active=%d grow_mib=%d direct_mib=%d segments=%u after=%u",
            int(TitleHeap::applied),TitleHeap::growMiB,TitleHeap::directMiB,before.segments,after.segments);
        NXLOG_I("program","heap trim visited=%u released=%u before_mib=%zu after_mib=%zu time_ms=%.2f",
            stats.visited,stats.released,before.mapped_bytes>>20,after.mapped_bytes>>20,
            std::chrono::duration<double,std::milli>(elapsed).count());
    }

    static int allocate(void* self,size_t bytes,size_t alignment,void** rw,uintptr_t* rx) {
        auto& r=static_cast<Title*>(self)->region;
        if(!bytes || bytes>(256u<<20) || !alignment || alignment>65536 || r.base) return 0;
        ps5_exec_request request{bytes,0,uintptr_t(&allocate),PS5_EXEC_NEAR|PS5_EXEC_TOGGLED};
        const auto rc=ps5_exec_alloc(&request,&r);
        if(rc) {
            NXLOG_E("program","allocation failed code=%#x",unsigned(rc));
            return 0;
        }
        if(!r.base || r.base!=r.write_view || r.bytes<bytes ||
           uintptr_t(r.base)%alignment || uintptr_t(r.base)%nx::NativeImage::Layout::page) {
            ps5_exec_free(&r);
            return 0;
        }
        *rw=r.write_view;
        *rx=uintptr_t(r.base);
        return 1;
    }
    static bool seal(void* self,nx::NativeImage::Layout layout) {
        auto& r=static_cast<Title*>(self)->region;
        if(!r.base || !layout.valid() || layout.total>r.bytes) return false;
        // 整块内存初始只读写。代码和跳板改为只读执行，数据页始终不可执行。
        auto rc=ps5_exec_protect(&r,0,layout.data,false);
        if(!rc && layout.got<layout.total) rc=ps5_exec_protect(&r,layout.got,layout.total-layout.got,false);
        if(rc) NXLOG_E("program","protection failed code=%#x",unsigned(rc));
        return !rc;
    }
    static void release(void* self,void*,size_t) {
        ps5_exec_free(&static_cast<Title*>(self)->region);
    }
    static bool cpu(void* owner,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop) try {
        auto& self=*static_cast<Title*>(owner);
        if(!xc_pauth_init()) {
            NXLOG_E("program","system entropy unavailable");
            nxrt::log_flush();
            return false;
        }
        const size_t n=uintptr_t(_binary_headers_cpp_end)-uintptr_t(_binary_headers_cpp_start);
        if(!n || n>(8u<<20)) return false;
        // CPU 对象按编译选项隔离，图形缓存仍走原路径。切回标准版时可直接复用旧对象。
        auto cpu_dir=self.directory;
#if XC_MAIN_O2
        NativeCache::ensure_directory(cpu_dir);
        cpu_dir+="/main-o2";
#endif
        const auto report=self.program.prepare(cpu_dir,std::string(_binary_headers_cpp_start,n),XC2_BUILD_STAMP,
            nx::engine_exports(),{owner,allocate,release},progress,stop,titleWorkers,seal,&self.inputsReady);
        NXLOG_I("program","functions=%zu resume=%zu image=%zu hits=%u/%u direct=%d repaired=%d "
                "read_ms=%.0f prepare_ms=%.0f link_ms=%.0f bind_ms=%.0f",
                report.functions,report.resumes,report.bytes,report.hits,NativeCache::count,
                int(report.direct),int(report.repaired),report.read_ms,report.prepare_ms,report.link_ms,report.bind_ms);
        self.prepared();
        nxrt::log_flush();
        return !stop;
    } catch(const std::exception& e) {
        NXLOG_E("program","preparation failed %.180s",e.what());
        nxrt::log_flush();
        return false;
    }
    static bool graphics(void* owner,std::atomic<unsigned>& progress,const std::atomic<unsigned>& stop) try {
        auto& self=*static_cast<Title*>(owner);
        self.shaderPath=prepare_shaders(self.directory,progress,stop);
        if(self.shaderPath.empty() || stop) return false;
        self.prepared();
        return !stop;
    } catch(const std::exception& e) {
        NXLOG_E("program","shader preparation failed %.180s",e.what());
        nxrt::log_flush();
        return false;
    }
    static bool unwind(void* owner,unsigned i,const void* rows,uint32_t index,uint64_t cfa,
                       const uint64_t* before,uint64_t* after) {
        return static_cast<Title*>(owner)->program.unwind(i,rows,index,cfa,before,after);
    }
};
}
}
// 早期配置在主函数之前装入，此时 local_session 尚未建立。
extern "C" bool xc2_native_nup_only() {return true;}
int xc2_registered_main(int argc,char** argv) try {
    using namespace xc::compiler;
    const auto* stamp=xc2_rt_build_stamp();
    if(!stamp || std::strcmp(stamp,XC2_BUILD_STAMP) || xc::boot::local_session) return 3;
    // 在创建 Vulkan 实例之前关闭本进程的 Mesa 磁盘库。首轮生成的驱动缓存可能让
    // 图形管线缺少顶点阶段。保留着色器包、引擎管线键和 VkPipelineCache 的复用。
    if(setenv("MESA_SHADER_CACHE_DISABLE","true",1)!=0)
        throw std::runtime_error("cannot set driver cache policy");
    Title title;
    xc::ps5::relief.trim.store(+[]{ startup_heaps.trim(mspace_trim); });
    title.directory=xc::storage::cache(xc3n2_ps5_writable_root())+"/nup-runtime-v1";
    xc::boot::NativeSession session{&title,Title::cpu,Title::graphics,&title.shaderPath,Title::unwind,&title.inputsReady,
                                    []{ Title::trim(true); }};
    xc::boot::local_session=&session;
    struct Reset {~Reset(){xc::boot::local_session=nullptr;}} reset;
    std::fprintf(stderr,"XC2: native startup build=%s\n",stamp);
    return xc2_rt_main(argc,argv);
} catch(const std::exception& e) {
    std::fprintf(stderr,"XC2: native startup failed %.256s\n",e.what());
    return 8;
}

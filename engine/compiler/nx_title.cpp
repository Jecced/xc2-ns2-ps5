// SPDX-License-Identifier: GPL-3.0-or-later
// 正式版入口。只链接运行时及编译工具，模块和着色器均在主机上准备。
#define S9_PARSER_ONLY
#include "dump.cpp"
#include "lift_imm.h"
#include "ranges.hpp"
#include "nx_program.hpp"
#include "nx_exports.hpp"
#include "native_session.hpp"
#include <ps5platform/exec.h>
#include "nxrt/log.h"
#include <cstdio>
#include <cstdlib>
#define XC_NATIVE_TITLE 1
#define XC_MANAGED_HOME 1
#include "launch.hpp"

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
        const auto report=self.program.prepare(self.directory,std::string(_binary_headers_cpp_start,n),XC2_BUILD_STAMP,
            nx::engine_exports(),{owner,allocate,release},progress,stop,5,seal,&self.inputsReady);
        NXLOG_I("program","functions=%zu resume=%zu image=%zu hits=%u/%u direct=%d repaired=%d "
                "read_ms=%.0f prepare_ms=%.0f link_ms=%.0f bind_ms=%.0f",
                report.functions,report.resumes,report.bytes,report.hits,NativeCache::count,
                int(report.direct),int(report.repaired),report.read_ms,report.prepare_ms,report.link_ms,report.bind_ms);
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
        return !self.shaderPath.empty() && !stop;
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
int xc2_registered_main(int argc,char** argv) try {
    using namespace xc::compiler;
    const auto* stamp=xc2_rt_build_stamp();
    if(!stamp || std::strcmp(stamp,XC2_BUILD_STAMP) || xc::boot::local_session) return 3;
    // 在创建 Vulkan 实例之前关闭本进程的 Mesa 磁盘库。首轮生成的驱动缓存可能让
    // 图形管线缺少顶点阶段。保留着色器包、引擎管线键和 VkPipelineCache 的复用。
    if(setenv("MESA_SHADER_CACHE_DISABLE","true",1)!=0)
        throw std::runtime_error("cannot set driver cache policy");
    Title title;
    title.directory=std::string(xc3n2_ps5_writable_root())+"/nup-runtime-v1";
    xc::boot::NativeSession session{&title,Title::cpu,Title::graphics,&title.shaderPath,Title::unwind,&title.inputsReady};
    xc::boot::local_session=&session;
    struct Reset {~Reset(){xc::boot::local_session=nullptr;}} reset;
    std::fprintf(stderr,"XC2: native startup build=%s\n",stamp);
    return xc2_rt_main(argc,argv);
} catch(const std::exception& e) {
    std::fprintf(stderr,"XC2: native startup failed %.256s\n",e.what());
    return 8;
}

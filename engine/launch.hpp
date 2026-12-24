// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "paths.hpp"
#ifdef XC_MANAGED_HOME
#include "home_art.hpp"
extern "C" int sceAppInstUtilInitialize();
extern "C" int sceAppInstUtilAppInstallTitleDir(const char*,const char*,void*);
extern "C" int sceAppInstUtilTerminate();
static int register_home_art() {
    int rc=sceAppInstUtilInitialize();
    if(rc) return rc;
    rc=sceAppInstUtilAppInstallTitleDir("PPSA89202","/data/homebrew/",nullptr);
    sceAppInstUtilTerminate();
    std::fprintf(stderr,"XC2: home registration result=%08x\n",unsigned(rc));
    return rc;
}
#endif
#include <cstdlib>
#include <unistd.h>
#include <cerrno>
#include <limits.h>

// 仅供标题内的 libc++ 查询目录缓冲区。失败保持 POSIX 的无限制或未知语义。
extern "C" long __wrap_pathconf(const char*, int name) {
    if (name == _PC_PATH_MAX) return PATH_MAX;
    if (name == _PC_NAME_MAX) return NAME_MAX;
    errno = EINVAL;
    return -1;
}

extern "C" const char* xc3n2_ps5_writable_root();
int xc2_registered_main(int argc,char** argv);

// 由上游 xc2_stub.cpp 的模块表提供链接和构建版本校验。
int main(int,char**) {
#ifdef XC_MANAGED_HOME
    xc::art::register_title=register_home_art;
#endif
    auto root=xc3n2_ps5_writable_root();
    if (!root || !*root) return 4;
    auto paths=xc::host::select_input(root,"/app0");
    if (paths.exefs.empty()) {
        std::fprintf(stderr,"XC2: no compatible XC2 3.0.1 package or Program 1 in %s\n",root);
        return 4;
    }
    for (const auto& module:kModules) {
        if (*module.abi!=NXRECOMP_ABI_VERSION || module.nx->nfns<=0 || !module.nx->fns) {
            std::fprintf(stderr,"XC2: incompatible module %s\n",module.file);
            return 5;
        }
    }
    if (setenv("NXRT_FS_ROMFS",paths.romfs.c_str(),1)!=0) return 6;
    // 上游 3.0.1 的启动器负责设置这些开关。只在已核验七个模块的标题入口启用。
    for (auto name : {"XC2_301_BOOTPARAM","XC2_301_VAMM","XC2_301_OPUS","XC2_301_AUDIO"})
        if (setenv(name,"1",1)!=0) return 6;
    auto log=std::string(root)+"/logs/xc2_boot.log";
    char title[]="xc2ns2", exefs[]="--exefs", log_flag[]="--log";
    char* args[]={title,exefs,paths.exefs.data(),log_flag,log.data(),nullptr};
    return xc2_registered_main(5,args);
}

// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "paths.hpp"
#ifdef XC_MANAGED_HOME
#include "home_art.hpp"
#include "home_register.hpp"
extern "C" int sceAppInstUtilInitialize();
extern "C" int sceAppInstUtilAppInstallTitleDir(const char*,const char*,void*);
extern "C" int sceAppInstUtilTerminate();
static int register_home_art() {
    // 通过易失槽读取实际函数地址，避免优化器依据非弱函数声明折叠空值检查。
    xc::art::Init volatile init=sceAppInstUtilInitialize;
    xc::art::Submit volatile submit=sceAppInstUtilAppInstallTitleDir;
    xc::art::Term volatile term=sceAppInstUtilTerminate;
    const int rc=xc::art::refresh({init,submit,term});
    std::fprintf(stderr,"XC2: home registration result=%08x\n",unsigned(rc));
    return rc;
}
#endif
#include <cstdlib>
#include <unistd.h>
#include <cerrno>
#include <limits.h>

#include "pathconf.hpp"

extern "C" const char* xc3n2_ps5_writable_root();
int xc2_registered_main(int argc,char** argv);

// 静态版通过上游模块表校验。独立启动器在挂载原包、编译并绑定后校验同一组入口。
int main(int,char**) {
#ifdef XC_MANAGED_HOME
    xc::art::register_title=register_home_art;
#endif
    auto root=xc3n2_ps5_writable_root();
    if (!root || !*root) return 4;
#ifdef XC_NATIVE_TITLE
    auto package=xc::host::find_nup(root,true);
    xc::host::Paths paths{package,package};
#else
    auto paths=xc::host::select_input(root,"/app0");
#endif
    if (paths.exefs.empty()) {
        std::fprintf(stderr,"XC2: no compatible XC2 3.0.1 package or Program 1 in %s\n",root);
        return 4;
    }
#ifndef XC_NATIVE_TITLE
    for (const auto& module:kModules) {
        if (*module.abi!=NXRECOMP_ABI_VERSION || module.nx->nfns<=0 || !module.nx->fns) {
            std::fprintf(stderr,"XC2: incompatible module %s\n",module.file);
            return 5;
        }
    }
#endif
    if (setenv("NXRT_FS_ROMFS",paths.romfs.c_str(),1)!=0) return 6;
    // 上游 3.0.1 的启动器负责设置这些开关。只在已核验七个模块的标题入口启用。
    for (auto name : {"XC2_301_BOOTPARAM","XC2_301_VAMM","XC2_301_OPUS","XC2_301_AUDIO"})
        if (setenv(name,"1",1)!=0) return 6;
    auto log=std::string(root)+"/logs/xc2_boot.log";
    char title[]="xc2ns2", exefs[]="--exefs", log_flag[]="--log";
    char* args[]={title,exefs,paths.exefs.data(),log_flag,log.data(),nullptr};
    return xc2_registered_main(5,args);
}

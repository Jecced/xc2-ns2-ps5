// SPDX-License-Identifier: GPL-3.0-or-later
// 仅供对照测试。正式程序不链接此入口，不设置输入脚本。
#include <cstdlib>
#include <cstdio>
#include <string>
#include <thread>
#include <unistd.h>
#include "storage.hpp"
extern "C" const char* xc3n2_ps5_writable_root();
#ifdef XC_TURN_CAPTURE
#include "turn_flip.hpp"
#endif
#ifdef XC_TRAIN
#include "pgo_snapshot.hpp"
#endif

extern "C" int __real_main(int, char**);
extern "C" int __wrap_main(int argc, char** argv) {
    const std::string root = xc3n2_ps5_writable_root();
    auto f = std::fopen(xc::storage::config(root).c_str(), "rb");
    if (!f) return 7;
    char buf[8192];
    const size_t len = std::fread(buf, 1, sizeof(buf), f);
    const bool complete = std::feof(f) && !std::ferror(f);
    std::fclose(f);
    // Windows 测试配置可能使用 CRLF。只接受成对的回车换行，拒绝内嵌零和孤立回车。
    std::string ini;
    ini.reserve(len);
    for (size_t i=0;i<len;++i) {
        if (buf[i]=='\0') return 7;
        if (buf[i]=='\r') {
            if (i+1==len || buf[i+1]!='\n') return 7;
            continue;
        }
        ini+=buf[i];
    }
    const std::string dir = root + "/" + XC_BENCH_DIR;
    const std::string save = "\nsave_dir = " + dir + "/bench-save\n";
    if (!complete || ini.find(save) == std::string::npos ||
        ini.find("save_dir") != ini.rfind("save_dir") ||
        ini.find("\nbench_enabled = 1\n") == std::string::npos) return 7;
    if (setenv("XC2_PRESS", XC_BENCH_KEYS, 1) != 0) return 7;
    // 隔离现场摇杆输入，保证静止窗口可复现。正式程序不链接该入口。
    if (setenv("XC2_NO_INPUT", "1", 1) != 0) return 7;
#ifdef XC_TURN_CAPTURE
    if (setenv("XC2_TURN_RUN",dir.c_str(),1)!=0) return 7;
    // 在已验证的测试目录先置空上轮的三个输出。启动中断时，报告工具会拒绝空文件。
    for (auto name : {"/turn.bin","/turn.cpu","/turn.flip"}) {
        auto* out=std::fopen((dir+name).c_str(),"wb");
        if (!out || std::fclose(out)!=0) return 7;
    }
    std::thread(xc::turn::sample_flips,dir).detach();
#endif
#ifdef XC_TRAIN
    std::thread([dir] {
        sleep(75);
        if (!snapshot(dir + "/field.profraw"))
            std::fprintf(stderr, "XC2: profile write failed\n");
    }).detach();
#endif
    return __real_main(argc, argv);
}

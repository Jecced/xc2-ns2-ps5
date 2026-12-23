// SPDX-License-Identifier: GPL-3.0-or-later
// 仅供对照测试。正式程序不链接此入口，不设置输入脚本。
#include <cstdlib>
#include <cstdio>
#include <string>
#include <thread>
#include <unistd.h>
#ifdef XC_TRAIN
#include "pgo_snapshot.hpp"
#endif

extern "C" int __real_main(int, char**);
extern "C" int __wrap_main(int argc, char** argv) {
    constexpr auto root = "/data/xc2-ns2-ps5/";
    auto f = std::fopen((std::string(root) + "xc2ns2.ini").c_str(), "rb");
    if (!f) return 7;
    char buf[8192];
    const size_t len = std::fread(buf, 1, sizeof(buf), f);
    const bool complete = std::feof(f) && !std::ferror(f);
    std::fclose(f);
    const std::string ini(buf, len);
    const std::string dir = std::string(root) + XC_BENCH_DIR;
    const std::string save = "\nsave_dir = " + dir + "/bench-save\n";
    if (!complete || ini.find(save) == std::string::npos ||
        ini.find("save_dir") != ini.rfind("save_dir") ||
        ini.find("\nbench_enabled = 1\n") == std::string::npos) return 7;
    if (setenv("XC2_PRESS", XC_BENCH_KEYS, 1) != 0) return 7;
    // 隔离现场摇杆输入，保证静止窗口可复现。正式程序不链接该入口。
    if (setenv("XC2_NO_INPUT", "1", 1) != 0) return 7;
    // 隔离存档、关闭补帧且显式要求测吞吐量时才准许暂时释放软件限速。
    if (ini.find("\nprobe_uncap = 1\n") != std::string::npos) {
        if (ini.find("\nframegen = 0\n")==std::string::npos ||
            setenv("XC2_FIELD_PROBE","1",1)!=0) return 7;
    }
#ifdef XC_TRAIN
    std::thread([dir] {
        sleep(75);
        if (!snapshot(dir + "/field.profraw"))
            std::fprintf(stderr, "XC2: profile write failed\n");
    }).detach();
#endif
    return __real_main(argc, argv);
}

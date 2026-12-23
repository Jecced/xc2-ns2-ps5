// SPDX-License-Identifier: GPL-3.0-or-later
// 仅从玩家自己的原包预计算纹理识别特征。不导出纹理或游戏文件。
#include "package.hpp"
#include "prompt_cache.hpp"
#include "xc2_nav_mesh.h"
#include "nxrt/log.h"
#include <cstring>
namespace nxrt { void logf(LogLevel,const char*,const char*,...) {} }

int main(int argc,char** argv) {
    using namespace xc::prompt;
    if (argc!=3 || !xc::pack::mount(argv[1])) return 1;
    auto& id=xc::pack::catalog().archive_id;
    if (!known(id)) return 2;
    xc2::nav::mesh_init(argv[1]);
    Features features{},loaded{};
    const char* names[]={"button","font_icon","mnu032_button_icon","mnu314_special_base01",
                         "mnu032_button_push_main"};
    for (size_t i=0;i<5;++i) {
        std::vector<uint8_t> raw;
        if (!xc2::nav::read_archive_file(std::string("/menu/image/")+names[i]+".wilay",raw)) return 3;
        for (size_t slot=0;slot<(i==4?8:1);++slot) {
            size_t off=i==4?0x2000+(slot+2)*0xd000:0x1000;
            size_t n=i==4?push_length:lengths[i];
            if (raw.size()<off+n) return 4;
            features[i+slot]=identify(raw.data()+off,n);
            if (!features[i+slot].matches(raw.data()+off,n)) return 5;
        }
    }
    xc2::nav::mesh_shutdown();
    if (!save(argv[2],id,features) || !load(argv[2],id,loaded) ||
        std::memcmp(&features,&loaded,sizeof features)) return 6;
    std::puts("已从原包预计算并回读 12 项按键特征");
}

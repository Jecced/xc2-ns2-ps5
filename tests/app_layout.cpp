// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/app_layout.hpp"
#include "package_fixture.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs=std::filesystem;
using namespace xc::storage;
static void put(const fs::path& path,const std::string& value) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path,std::ios::binary);
    out<<value;
    assert(out.good());
}
static std::string read(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);
    assert(in.good());
    return {std::istreambuf_iterator<char>(in),{}};
}
static std::string fixture() {
    auto b=xc::fixture::fixture();
    return {reinterpret_cast<const char*>(b.data()),b.size()};
}
int main() {
    const auto temp=fs::temp_directory_path()/("xc2-app-"+std::to_string(getpid()));
    assert(fs::create_directory(temp));
    const auto here=temp/"PPSA89202", old=temp/"old", user=here/"user";
    auto seed=here/"xc2ns2.ini";
    auto boot=[&]{ return prepare(here,old,seed.c_str()); };
    auto reset=[&]{
        fs::remove_all(here); fs::remove_all(old);
        put(seed,"[xc2]\nfps = 60\n");
    };
    const std::string settings="[fs]\r\nsave_dir = /data/xc2-ns2-ps5/save\r\n[ps5]\r\nframegen = 2\r\n";
    const std::string nup="增强版 游戏.NuP";
    const std::string account="account/first/";
    const auto profile=account+"bf2savefile.sav";
    const auto blob=std::string(135000,'s')+std::string("\0save\0",6);
    const auto active=user/"xc2ns2.ini";
    reset();
    // 无有效包不能提前初始化用户目录，否则后放入的老包会看不到存档。
    assert(!boot() && !fs::exists(user));
    put(here/nup,fixture());
    fs::create_directory(user);
    assert(boot() && read(active)==read(seed));
    assert(origin(here)==Origin::installed);
    assert(!fs::exists(old));
    put(active,"personal");
    put(seed,"replacement template");
    assert(boot() && read(active)=="personal");
    put(user/"layout-v1","invalid\n");
    assert(!boot() && read(active)=="personal");
    reset();
    put(old/nup,fixture());put(old/"xc2ns2.ini",settings);
    for(auto name:{"save","save-game","save-301"}) {
        put(old/name/profile,blob);
        put(old/name/account/"bf2option.sav","options");
        put(old/name/"account/other/progress","second");
        put(old/name/"state.commit","transaction");
        put(old/(std::string(name)+".xc2-history")/"first/1.xc2save","backup");
    }
    put(old/"save.xc2-history/first/pending","request");
    for(auto name:{"network.fgw","lsfg_spirv.cache","mods/a","logs/previous.log"})
        put(old/name,name);
    for(auto name:{"input.nup.pages-v1.cache","input.nup.boot-v1.cache","input.nup.prompts-v1.cache",
                   "input.nup.audio-v2.cache","input.nup.blocks-v1-123","input.nup.home/cover",
                   "nup-runtime-v1/cpu/ready","nup-runtime-v1/shader-nup-1/pipeline","shader_cache/key"})
        put(old/name,name);
    for(auto name:{"pre-123/eboot.bin","input.nup.blocks-v1-123.bak","nup-runtime-v1.tested-286/old",
                   "xc2ns2.ini.bak","unknown.bin","foreign.nup"}) put(old/name,name);
    put(here/"network.fgw","new");
    struct stat a{},b{};
    assert(!stat((old/nup).c_str(),&a));
    assert(boot() && read(here/nup)==fixture() && !fs::exists(old/nup));
    assert(origin(here)==Origin::imported);
    assert(!stat((here/nup).c_str(),&b) && a.st_ino==b.st_ino);
    assert(read(active)==settings && read(old/"xc2ns2.ini")==settings);
    for(auto name:{"save","save-game","save-301"}) {
        assert(read(user/name/profile)==blob && read(old/name/profile)==blob);
        assert(!fs::equivalent(user/name/profile,old/name/profile));
        assert(read(user/name/account/"bf2option.sav")=="options");
        assert(read(user/name/"account/other/progress")=="second");
        assert(read(user/name/"state.commit")=="transaction");
        assert(read(user/(std::string(name)+".xc2-history")/"first/1.xc2save")=="backup");
    }
    assert(read(user/"save.xc2-history/first/pending")=="request");
    assert(read(here/"network.fgw")=="new" && read(old/"network.fgw")=="network.fgw");
    for(auto name:{"lsfg_spirv.cache","mods/a","logs/previous.log"})
        assert(read(here/name)==name);
    for(auto name:{"input.nup.pages-v1.cache","input.nup.boot-v1.cache","input.nup.prompts-v1.cache",
                   "input.nup.audio-v2.cache","input.nup.blocks-v1-123","input.nup.home/cover",
                   "nup-runtime-v1/cpu/ready","nup-runtime-v1/shader-nup-1/pipeline","shader_cache/key"})
        assert(read(here/"cache"/name)==name);
    for(auto name:{"pre-123/eboot.bin","input.nup.blocks-v1-123.bak","nup-runtime-v1.tested-286/old",
                   "xc2ns2.ini.bak","unknown.bin","foreign.nup"}) assert(read(old/name)==name);
    put(user/"save"/profile,"new progress");put(active,"latest");
    assert(boot() && read(user/"save"/profile)=="new progress" && read(active)=="latest");
    assert(read(old/"save"/profile)==blob);
    fs::remove(active);
    assert(!boot() && !fs::exists(active) && read(user/"save"/profile)=="new progress");

    // 已有新进度、原包同名冲突和符号链接都不得被覆盖。
    reset();put(old/nup,fixture());put(old/"save"/profile,"legacy");
    put(user/"save"/profile,"modern");
    assert(!boot() && read(user/"save"/profile)=="modern" && read(old/"save"/profile)=="legacy");
    assert(fs::exists(old/nup) && !fs::exists(active));
    reset();put(old/nup,fixture());put(here/nup,"damaged");
    assert(!boot() && read(here/nup)=="damaged" && fs::exists(old/nup));
    reset();put(old/nup,fixture());put(old/"save"/profile,blob);
    fs::create_symlink(old/nup,old/"save/unsafe");
    assert(!boot() && !fs::exists(user) && read(old/"save"/profile)==blob);
    fs::remove(old/"save/unsafe");
    // 模拟移动索引后失败，纠正冲突再启动。不能因目标目录已有缓存而丢档。
    put(old/"input.nup.blocks-v1-919","index");
    put(old/"network.fgw","model");
    fs::create_symlink(old/nup,here/"network.fgw");
    assert(!boot() && !fs::exists(user) && fs::exists(old/nup));
    for(auto& d:fs::directory_iterator(here))
        assert(!d.path().filename().string().starts_with(".user-import-"));
    fs::remove(here/"network.fgw");
    fs::rename(old/nup,here/nup);
    assert(boot() && read(user/"save"/profile)==blob && read(here/"cache/input.nup.blocks-v1-919")=="index");
    reset(); put(old/nup,fixture());put(old/"xc2ns2.ini","");
    assert(!boot() && !fs::exists(active) && fs::exists(old/nup));
    reset(); put(here/"input.nup",fixture());put(old/nup,fixture());
    put(old/"save"/profile,"original");
    assert(boot() && fs::exists(old/nup) && read(user/"save"/profile)=="original");

    auto home=std::string(app);
    assert(config(app)==home+"/user/xc2ns2.ini");
    assert(save_path(app,"",false)==home+"/user/save");
    assert(save_path(app,"/data/xc2-ns2-ps5/save",true)==home+"/user/save");
    assert(save_path(app,"./save-game/",true)==home+"/user/save-game");
    assert(save_path(app,"save-301",true)==home+"/user/save-301");
    assert(save_path(app,"/mnt/usb0/my-save",true)=="/mnt/usb0/my-save");
    assert(save_path(app,"test/my-save",true)==std::string(legacy)+"/test/my-save");
    assert(save_path(app,"user/other",true)==home+"/user/other");
    assert(save_path(legacy,"",false)==std::string(legacy)+"/save");
    assert(xc::pack::cache_prefix(home+"/game.nup")==home+"/cache/input.nup");
    assert(cache(app)==home+"/cache" && cache(legacy)==legacy);
    fs::remove_all(temp);
}

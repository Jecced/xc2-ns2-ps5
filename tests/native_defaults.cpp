// SPDX-License-Identifier: GPL-3.0-or-later
// 使用真实 INI 解析器验证无模板、公开模板和玩家已有设置三种路径。
#include "../engine/defaults.hpp"
#include <cassert>
#include <cstdio>
#include <span>
#include <filesystem>
#include <fstream>
#include "../engine/restore_settings.hpp"

// 用实际的合并器读写临时 INI。确认不会替换存档、缓存路径或未知项。
static void test_restore(const std::filesystem::path& dir) {
    namespace fs=std::filesystem;
    using namespace nxrt;
    using namespace xc::ps5;
    auto read=[](const fs::path& p) {
        std::ifstream in(p,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in),{});
    };
    fs::create_directory(dir);
    const auto path=dir/"xc2ns2.ini", link=dir/"link.ini";
    std::ofstream(path)<<"# keep\n[FS]\nsave_dir = /keep/progress\n[system]\nlanguage = ja\n"
        "[XC2]\nnative_res = 0\nfps = 30\nparty_switch = true\n[ps5]\nframegen = 2 ; keep note\n"
        "[unknown]\nitem = a\n[nvn]\nprewarm_boot = false\nshader_cache = /keep/cache\n[ps5]\nframegen = 1\n";
    assert(config_load_file(path.c_str()));
    config_set("memory","custom","runtime-only");
    assert(restore_menu_settings());
    assert(config_get_str("memory","custom")=="runtime-only");
    assert(config_get_int("ps5","framegen")==0 && resolution_index()==0);
    const auto first=read(path);
    assert(first.find("# keep")!=std::string::npos && first.find("; keep note")!=std::string::npos);
    assert(first.find("runtime-only")==std::string::npos);
    assert(config_load_file(path.c_str()));
    for (auto v:menu_defaults) assert(config_get_str(v.section,v.key)==v.value);
    for (auto v:display_defaults) assert(config_get_str(v.section,v.key)==v.value);
    assert(config_get_str("fs","save_dir")=="/keep/progress");
    assert(config_get_str("nvn","shader_cache")=="/keep/cache");
    assert(config_get_str("nvn","prewarm_boot")=="false");
    assert(config_get_str("unknown","item")=="a");
    assert(restore_menu_settings() && read(path)==first);
    fs::create_symlink(path,link);
    assert(config_load_file(link.c_str()));
    config_set("ps5","framegen","2");
    assert(!restore_menu_settings() && config_get_int("ps5","framegen")==2 && read(path)==first);
    assert(fs::is_symlink(link));
    fs::remove(link);
    const std::string corrupt("a\0b",3);
    std::ofstream(path,std::ios::binary)<<corrupt;
    assert(config_load_file(path.c_str()));
    config_set("ps5","framegen","2");
    assert(!restore_menu_settings() && read(path)==corrupt && config_get_int("ps5","framegen")==2);
    fs::remove(path);
    assert(restore_menu_settings() && config_load_file(path.c_str()));
    for (auto v:menu_defaults) assert(config_get_str(v.section,v.key)==v.value);
    for (auto v:display_defaults) assert(config_get_str(v.section,v.key)==v.value);
    assert(!config_has("fs","save_dir") && !config_has("nvn","shader_cache"));
    fs::remove(path);
    assert(fs::is_empty(dir));
    fs::remove(dir);
    config_set("ps5","framegen","1");
    assert(!restore_menu_settings() && config_get_int("ps5","framegen")==1 && !fs::exists(dir));
}

int main(int argc,char** argv) {
    using namespace nxrt;
    using namespace xc::ps5;
    assert(argc==3);
    test_restore(argv[2]);
    for(bool seed:{false,true}) {
        config_clear();
        if(seed) assert(config_load_file(argv[1]));
        auto check_profile=[] {
            for (auto group:{std::span{menu_defaults}.subspan(0),std::span{display_defaults}.subspan(0)})
                for (auto v:group) assert(config_get_str(v.section,v.key)==v.value);
        };
        if(seed) check_profile();
        apply_defaults(true);
        assert(config_get_bool("nvn","prewarm_boot",false));
        check_profile();
        assert(config_get_str("system","language")=="auto" && config_get_bool("fs","require_nup",false));
        assert(!config_has("fs","save_dir") && !config_has("nvn","shader_cache"));
        assert(!config_has("fs","exefs") && !config_has("fs","romfs") && !config_has("aoc","dir"));
        assert(resolution_index()==0 && config_get_int("xc2","fps")==60);
        assert(live_settings.interval(60)==60 && live_settings.interval(30)==30);
        assert(live_settings.interval(0)==30 && config_get_int("nvn","present_interval_hz")==60);
        assert(config_get_int("gfx","window_width")==3840 && config_get_int("gfx","window_height")==2160);
        assert(config_get_int("nvn","present_ahead")==1 && config_get_bool("nvn","acquire_wait",false));
        assert(config_get_bool("nvn","snapshot_instances",false) && !config_get_bool("nvn","auto_prepare",true));
        assert(config_get_int("ps5","fps_hud_pos")==0 && config_get_bool("ps5","debug_log",false));
        assert(!config_get_bool("ps5","detailed_log",false) && !config_get_int("ps5","framegen"));
        assert(temporal_mode==1 && anti_ghost==2 && !config_get_bool("xc2","nav_overlay",true));
    }
    config_clear();
    config_load_string("[system]\nlanguage = ja\n[fs]\nsave_dir = /custom/save\n[xc2]\nnative_res = 0\n"
                       "nav_overlay = true\n[ps5]\ndebug_log = true\nframegen = 2\nfps_hud_pos = 4\n"
                       "button_layout = 2\ntemporal_mode = 2\nanti_ghost = 3\n[nvn]\npresent_ahead = 0\n");
    apply_defaults(true);
    assert(config_get_str("system","language")=="ja" && config_get_str("fs","save_dir")=="/custom/save");
    assert(resolution_index()==automatic && config_get_bool("xc2","nav_overlay",false));
    assert(config_get_int("ps5","framegen")==2 && config_get_int("ps5","button_layout")==2);
    assert(config_get_bool("ps5","debug_log",false) && config_get_int("ps5","fps_hud_pos")==4);
    assert(temporal_mode==2 && anti_ghost==3 && !config_get_int("nvn","present_ahead"));
    config_clear();
    config_load_string("[xc2]\nnative_res = 2\nres_class = 1\n[ps5]\nbutton_layout = 1\ndebug_log = false\n"
                       "[nvn]\npresent_interval_hz = 50\n");
    apply_defaults(true);
    assert(live_settings.interval(0)==0 && config_get_int("nvn","present_interval_hz")==50);
    assert(resolution_index()==native_4k && config_get_int("ps5","button_layout")==1);
    assert(!config_get_bool("ps5","debug_log",true));
    for(int old:{1,2}) {
        config_clear();
        config_load_string("[xc2]\nres_class=1\nnative_w=3200\nnative_h=1800\n[ps5]\nframegen=2\n");
        config_set("xc2","native_res",old==1?"1":"2");
        apply_defaults(true);
        assert(resolution_index()==0 && config_get_int("xc2","native_h")==1440);
        assert(config_get_int("ps5","framegen")==2 && config_get_int("gfx","window_height")==2160);
    }
    config_clear();
    apply_defaults(false);
    assert(resolution_index()==automatic && !config_has("fs","require_nup"));
    std::puts("内置默认值、原包安装模板、已有配置和旧静态版兼容检查通过");
}

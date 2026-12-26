// SPDX-License-Identifier: GPL-3.0-or-later
// 使用真实 INI 解析器验证无模板、公开模板和玩家已有设置三种路径。
#include "../engine/defaults.hpp"
#include <cassert>
#include <cstdio>
#include <span>

int main(int argc,char** argv) {
    using namespace nxrt;
    using namespace xc::ps5;
    assert(argc==2);
    for(bool seed:{false,true}) {
        config_clear();
        if(seed) assert(config_load_file(argv[1]));
        auto check_profile=[] {
            for (auto group:{std::span{menu_defaults}.subspan(0),std::span{display_defaults}.subspan(0)})
                for (auto v:group) assert(config_get_str(v.section,v.key)==v.value);
        };
        if(seed) check_profile();
        apply_defaults(true);
        check_profile();
        assert(config_get_str("system","language")=="auto" && config_get_bool("fs","require_nup",false));
        assert(!config_has("fs","save_dir") && !config_has("nvn","shader_cache"));
        assert(!config_has("fs","exefs") && !config_has("fs","romfs") && !config_has("aoc","dir"));
        assert(resolution_index()==0 && config_get_int("xc2","fps")==60);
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
    config_load_string("[xc2]\nnative_res = 2\nres_class = 1\n[ps5]\nbutton_layout = 1\ndebug_log = false\n");
    apply_defaults(true);
    assert(resolution_index()==2 && config_get_int("ps5","button_layout")==1);
    assert(!config_get_bool("ps5","debug_log",true));
    config_clear();
    apply_defaults(false);
    assert(resolution_index()==automatic && !config_has("fs","require_nup"));
    std::puts("内置默认值、原包安装模板、已有配置和旧静态版兼容检查通过");
}

"""让标题现有的模块加载器和 RomFS 布局共用原包索引。"""


def apply(path, s, once, section):
    name = path.name
    if name == "xc2_boot.cpp":
        anchor = '    if (!nxrt::init(opt)) die("runtime start-up failed (address-space layout)");'
        s = once(s, anchor, anchor + '''
    if (exefs.ends_with(".nup")) {
        if (!xc::pack::mount(exefs)) die("invalid XC2 Program 1 package");
        const auto& cat=xc::pack::catalog();
        NXLOG_I("package","NUP direct: modules=%zu images=%zu base=%zu no directory fallback",
                cat.modules.size(),cat.images.size(),cat.images.at(0).size());
    } else if (nxrt::config_get_bool("fs","require_nup",false)) die("input.nup required");''')
        s = once(s, "if (!file_exists(path))", "if (!xc::pack::active() && !file_exists(path))")
        s = once(s, "nxrt::Module *m = nxrt::module_load_nso_file(path.c_str(), lo, &err);", '''
        nxrt::Module *m=nullptr;
        if (xc::pack::active()) {
            std::vector<uint8_t> bytes;
            if (!xc::pack::module(g.file,bytes)) die("NUP module read failed: %s",g.file);
            m=nxrt::module_load_nso_memory(bytes.data(),bytes.size(),lo,&err);
        } else m=nxrt::module_load_nso_file(path.c_str(),lo,&err);'''.lstrip())
    elif name in ("xc2_nav_mesh.cpp", "xc2_toon_grad.cpp"):
        # 这两处使用流迭代器、末尾定位和 64 位绝对定位，不经过游戏文件服务。
        patterns = ("f(arh_path,", "ard(arh.ard_path,", "ard(ard_path,") if name == "xc2_nav_mesh.cpp" else (
            "f(path,", "f(ard_path,", "(ard,")
        for token in patterns:
            s = once(s, "std::ifstream" + ("" if token.startswith("(") else " ") + token,
                     "xc::pack::ArchiveInput" + ("" if token.startswith("(") else " ") + token)
        return '#include "archive_input.hpp"\n' + s
    elif name == "xc2_nav_overlay.cpp":
        s = once(s, 'const std::string romfs = nxrt::config_get_str("fs", "romfs", "game/romfs");',
                 'const std::string romfs = xc::pack::active() ? xc::pack::source() : nxrt::config_get_str("fs", "romfs", "game/romfs");')
    elif name == "xc3n2_stubs_ps5.cpp":
        anchor = "    for (const char *r : kRoots) {"
        return once(s, anchor, '''    for (const char *r : kRoots) {
        char candidate[256];
        std::snprintf(candidate,sizeof candidate,"%s/input.nup",r);
        if (access(candidate,F_OK)==0) {
            std::snprintf(g_wroot,sizeof g_wroot,"%s",r);
            return g_wroot;
        }
    }
''' + anchor)
    elif path.parent.name != "services":
        return s
    elif name == "common.cpp":
        s = once(s,'std::string romfs_dir() { return config_get_str(',
                 'std::string romfs_dir() { if (xc::pack::active()) return xc::pack::source(); return config_get_str(')
    elif name == "fs.cpp":
        s = once(s,'std::string dir = base + "/romfs";',
                 'std::string dir = xc::pack::active() ? xc::pack::addon(id) : base + "/romfs";')
        s = once(s,'        // Some dumps keep', '''        if (xc::pack::active()) {
            NXLOG_W("package","add-on unavailable: %s",name.c_str());
            cache[id]=nullptr;
            return nullptr;
        }
        // Some dumps keep''')
        s = once(s,"if (nup::is_nup(romfs_dir()))", "if (xc::pack::active() || nup::is_nup(romfs_dir()))")
    elif name == "misc.cpp":
        s = once(s,"    const std::string dir = aoc_romfs_dir();",
                 "    const std::string dir = xc::pack::active() ? xc::pack::source() : aoc_romfs_dir();")
        s = once(s,"    } else {\n        const std::filesystem::path dir_path = aoc_path_from_str(dir);",
                 '''    } else if (xc::pack::active()) {
        for (const auto& pair:xc::pack::catalog().images) {
            if (!pair.first) continue;
            const int index=aoc_index_of_id(pair.first);
            if (index>=0 && !aoc_is_incompatible_pack(pid,index)) v.push_back(index);
        }
    } else {
        const std::filesystem::path dir_path = aoc_path_from_str(dir);''')
    elif name == "fs_romfs.cpp":
        # 沿用上游目录排序和镜像合成，文件路径保持相对，只有实际读取时才解释压缩跨度。
        s = once(s, "struct Layout {", "struct Layout {\n    const xc::pack::Tree* package=nullptr;")
        s = once(s, "    const bool packaged = nup::is_nup(host_dir);", '''
    L.package=xc::pack::image(host_dir);
    if (xc::pack::active() && !L.package) {
        if (err) *err="missing NUP image";
        return false;
    }
    const bool packaged = L.package || nup::is_nup(host_dir);''')
        s = once(s,"    if (!nup::open(nup_path, c, &msg)) return false;",'''
    if (const auto* tree=xc::pack::image(nup_path)) {
        c.romfs.reserve(tree->size());
        for (const auto& [key,entry]:*tree) c.romfs.push_back({key,entry.size,0});
    } else if (!nup::open(nup_path, c, &msg)) return false;''')
        s = once(s,"        std::shared_ptr<HandleBox> box = acquire(idx);",'''
        if (l.package) {
            const mem::ww::OsWriteScope ws(out,n);
            const auto& key=l.files[idx].path;
            const bool ok=xc::pack::read(*l.package,key.substr(1),ofs,out,n);
            static std::atomic<bool> reported{false};
            if (ok && !reported.exchange(true)) NXLOG_I("package","first RomFS read from NUP");
            if (!ok) NXLOG_E("package","read failed %s at %llu",key.c_str(),(unsigned long long)ofs);
            return ok;
        }
        std::shared_ptr<HandleBox> box = acquire(idx);''')
    else:
        return s
    return '#include "package.hpp"\n#include <atomic>\n' + s

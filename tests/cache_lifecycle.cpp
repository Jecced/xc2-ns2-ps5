// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/cache_lifecycle.hpp"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs=std::filesystem;
using namespace xc::cache;

int main() {
    char tmp[]="/tmp/xc2-cache-check-XXXXXX";
    const char* dir=mkdtemp(tmp);
    assert(dir);
    fs::path root=dir;
    struct Scope {fs::path owned; ~Scope(){fs::remove_all(owned);}} cleanup{root};
    const auto now=std::time(nullptr);
    auto write=[](fs::path file,const char* text="test",bool stale=true) {
        fs::create_directories(file.parent_path());
        std::ofstream out(file,std::ios::binary);
        out << text;
        out.close();
        assert(out);
        if(stale) fs::last_write_time(file,fs::file_time_type::clock::now()-std::chrono::hours(48));
    };
    auto shader=[&](const std::string& name){
        fs::path path=root/name;
        write(path/"spirv"/"results.tsv","hash\tresources\n");
        write(path/"spirv.preload.pack","NXSPACK1");
        return path;
    };
    auto managed=[](std::string_view s){return s=="rtld.nxobj";};
    write(root/"rtld.nxobj.part.a1B2c3");
    write(root/"rtld.nxobj.part.abcdef","new",false);
    write(root/"rtld.nxobj.part.1");
    write(root/"save.part.X2Z334");
    write(root/"keep");
    fs::create_symlink(root/"keep",root/"rtld.nxobj.part.aaaaaa");
    fs::create_hard_link(root/"keep",root/"rtld.nxobj.part.bbbbbb");
    fs::create_symlink(root,root/"alias");
    assert(!discard_temporary(root/"alias",managed));
    {
        Directory lock(root);
        assert(lock.exclusive() && !discard_temporary(root,managed));
    }
    assert(discard_temporary(root,managed)==1 && !fs::exists(root/"rtld.nxobj.part.a1B2c3"));
    for(auto keep:{"rtld.nxobj.part.abcdef","rtld.nxobj.part.1","save.part.X2Z334","keep",
                   "rtld.nxobj.part.aaaaaa","rtld.nxobj.part.bbbbbb"})
        assert(fs::exists(root/keep));
    for(unsigned i=0;i<16;++i) fs::create_directory(ShaderSlots::path(root,i));
    for(auto name:{"shader-nup-17","shader-nup-016","shader-nup-16.old","shader-nup-16.part.0",
                   "shader-nup-16.part.64","shader-nup-16.part.4096","shader-nup-16.part.test",
                   "shader-nup-16.part.0.save","shader-nup-16.part.0x3","shader-nup-99999999999"})
        fs::create_directory(root/name);
    ShaderSlots slots(root);
    assert(slots.complete && slots.gap==16 && slots.occupied.size()==17 && slots.partial.size()==2);
    auto good=shader("shader-nup-16.part.0");
    assert(!discard_shader(root,"shader-nup-16.part.0",true,now-48*3600));
    assert(discard_shader(root,"shader-nup-16.part.0",true,now) && !fs::exists(good));
    auto other=shader("shader-nup-16.part.64");
    write(other/"save"/"slot01.sav");
    assert(!discard_shader(root,"shader-nup-16.part.64",true,now));
    assert(fs::exists(other/"save"/"slot01.sav") && fs::exists(other/"spirv.preload.pack"));
    auto foreign=shader("shader-nup-4.part.5");
    write(foreign/"spirv.preload.pack","not a shader cache");
    assert(!discard_shader(root,"shader-nup-4.part.5",true,now));
    auto incomplete=shader("shader-nup-5");
    assert(!discard_shader(root,"shader-nup-5",false,now));
    write(incomplete/"source.bin");
    write(incomplete/"pipeline_cache.bin.xc2-v1");
    write(incomplete/"shader_parts.bin.xc2-v1");
    assert(discard_shader(root,"shader-nup-5",false,now));
    assert(ShaderSlots(root).gap==5);
    auto linked=shader("shader-nup-6");
    write(linked/"source.bin");
    fs::create_symlink(root/"keep",linked/"programs.bin");
    assert(!discard_shader(root,"shader-nup-6",false,now));
    fs::create_symlink(other/"spirv",root/"shader-nup-7/spirv");
    write(root/"shader-nup-7/source.bin");
    assert(!discard_shader(root,"shader-nup-7",false,now));
    assert(fs::exists(other/"spirv/results.tsv"));
    assert(!discard_shader(root,"shader-nup-17/../keep",false,now));
    assert(!discard_shader(root,"shader-nup-6",true,now));
    assert(!discard_shader(root,"shader-nup-016",false,now));
    std::cout << "缓存目录、同名链接、近期文件、锁冲突、存档与中断清理检查通过\n";
}

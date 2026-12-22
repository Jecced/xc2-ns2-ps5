// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/metrics.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <unistd.h>
int main() {
    namespace fs=std::filesystem;
    using namespace xc::ps5;
    Monitor m;
    for (unsigned i=0;i<=50;++i)
        assert(m.sample(i*20000000ull+1,true,i%5==1,i%10==2,i==4)==(i==50));
    assert(m.real==45 && m.gen==10 && m.rep==5 && m.out==60 && m.deferred==1);
    auto root=fs::temp_directory_path()/("xc-monitor-"+std::to_string(getpid()));
    assert(fs::create_directory(root));
    auto file=root/"perf.log";
    assert(!m.report(file.c_str(),1,"hit") && !fs::exists(file));
    m.logging=true;
    note_render(2560,1440);
    note_render(-1,0);
    m.width=3840; m.height=2160;
    for (int i=0;i<6;i++) assert(m.report(file.c_str(),1,"hit",256));
    assert(fs::exists(file.string()+".prev") && fs::file_size(file)<768);
    std::ifstream in(file);
    std::string row;
    std::getline(in,row);
    assert(row.find("render=2560x1440")!=std::string::npos && row.find("out=3840x2160")!=std::string::npos);
    in.close();
    fs::remove_all(root);
}

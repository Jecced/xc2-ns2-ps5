// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/pipeline_resume.hpp"
#include <cassert>
#include <filesystem>
#include <cstdlib>

int main() {
    using namespace xc::ps5::resume;
    Parts p{60,27,0,33,1};
    assert(p.valid());
    p.done=61;assert(!p.valid());
    p.done=128;p.cs=32;assert(!p.valid());
    p.cs=33;assert(p.valid());
    p.done=10937;assert(!p.valid());
    char tmp[]="/tmp/xc-resume-XXXXXX";
    assert(mkdtemp(tmp));
    auto path=std::string(tmp)+"/pipeline_cache.bin.xc2-v1";
    Ledger a,b;
    assert(!a.open(tmp,42,30,false));
    std::array<uint8_t,4> data{1,2,3,4};
    assert(xc::save_cache(path.c_str(),{1,2,3},data)!=xc::WriteResult::failed);
    assert(!xc::load_cache(path.c_str(),partial({1,2,3}),data));
    a.prepare(std::array{11ull,12ull},false);
    assert(a.write(path) && !b.open(tmp,42,30,true) && b.rows.size()==4);
    a.prepare(std::array{11ull,12ull},true);
    assert(a.write(path) && b.open(tmp,42,30,true));
    assert(!b.open(tmp,42,31,true) && b.rows.size()==4);
    assert(!b.open(tmp,43,30,true) && b.rows.empty());
    assert(!b.open(tmp,42,30,false));
    ++data[0];
    assert(xc::save_cache(path.c_str(),{1,2,3},data)!=xc::WriteResult::failed);
    assert(!b.open(tmp,42,30,true));
    assert(a.write(path) && b.open(tmp,42,30,true));
    std::filesystem::resize_file(a.path,51);
    assert(!b.open(tmp,42,30,true));
    std::filesystem::remove(a.path);
    std::filesystem::remove(path);
    std::filesystem::remove(tmp);
}

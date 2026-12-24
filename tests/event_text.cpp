// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/event_text.hpp"
#include <cassert>
int main() {
    using namespace xc::ps5;
    uint8_t chunk[40]={0,0,0,0,1,0,0,0,0x3c,2,0,0,12,0,0,0,'B','D','A','T',2};
    chunk[32]=4;
    assert(event_read("/bf2.ard",21964,chunk,40)==EventRead::chinese);
    assert(event_read("/bf2.ard",21964,chunk,35)==EventRead::none);
    assert(event_read("/bf2.ard",22000,chunk,40)==EventRead::none);
    assert(event_read("/bf2.ard",0,chunk,40)==EventRead::none);
    chunk[32]=5;
    assert(event_read("/bf2.ard",21964,chunk,40)==EventRead::none);
    assert(event_read("/stream/movie/a.webm",0,chunk,40)==EventRead::movie);
    assert(event_read("/stream/movie/a.webm",10,chunk,40)==EventRead::none);
    assert(event_read("/stream/sev/us/test/b.nop",0,chunk,40)==EventRead::speech);
    assert(event_read("/stream/bgm/b.nop",0,chunk,40)==EventRead::none);
}

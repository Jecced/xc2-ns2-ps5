// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/story.hpp"
#include <cassert>
#include <string>
#include <thread>

int main() {
    xc::story::Captions c;
    xc::story::Line l;
    auto put=[&](const std::string& s,bool on=true,bool mapped=true) {
        return c.accept(on,1,[&](size_t i,char& b){
            if (!mapped && i>=3) return false;
            b=s.c_str()[i];
            return true;
        });
    };
    assert(!put("开场"));
    c.ready=true;
    assert(!put(""));
    assert(!put("关闭",false));
    assert(!put("未映射",true,false));
    assert(!put("截断\xe5"));
    assert(!put("过长"+std::string(512,'a')));
    assert(!put("[ML:undisp]不显示"));
    assert(!put("普通\xed\xa0\x80"));
    assert(!put("非规范\xe0\x80\x80"));
    assert(!put("一\n二\n三\n四"));
    assert(!put("English"));
    assert(put("一行！\r\n第二行……"));
    assert(c.snapshot(2,true,l) && std::string_view(l.text)=="一行!\n第二行......");
    assert(!c.snapshot(3,false,l));
    for (auto v:{2,0x45,0x101}) {
        assert(put("场景测试"));
        c.command(v);
        assert(!c.snapshot(4,true,l));
    }
    assert(put("时钟"));
    assert(c.snapshot(1,true,l) && !c.snapshot(31000000000ull,true,l));
    std::thread writer([&]{
        for (int i=0;i<10000;++i) {
            put("字幕测试");
            c.command(0x101);
        }
    });
    for (int i=0;i<10000;++i)
        if (c.snapshot(2,true,l)) assert(std::string_view(l.text)=="字幕测试");
    writer.join();
    assert(!c.snapshot(2,true,l));
}

"""运行适配后的样式选择、按键映射和图标绘制，检查两个尺寸的地图提示。"""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

source = Path(sys.argv[1]) / "port/xc2/xc2/src/xc2_prompts.cpp"
s = source.read_text(encoding="utf-8")
enums = s[s.index("enum PromptMode : int"):s.index("// Switch slot index")]
begin = s.index("EffectiveStyle resolve_effective_style(")
end = s.index("\n}", begin) + 2
test = "#include <cassert>\n" + enums + s[begin:end] + r"""
int main() {
    auto pick=resolve_effective_style;
    assert(pick(kPromptAuto,-1,false,-1)==kStylePlayStation);
    assert(pick(kPromptAuto,-1,false,2)==kStylePlayStation);
    assert(pick(kPromptAuto,-1,true,2)==kStyleXbox);
    assert(pick(kPromptAuto,2,false,1)==kStyleKeyboard);
    assert(pick(kPromptAuto,2,false,2)==kStylePlayStation);
    assert(pick(kPromptAuto,1,false,2)==kStyleXbox);
    assert(pick(kPromptAuto,3,false,2)==kStyleSwitch);
    for (int i=0;i<4;i++) {
        assert(pick(i,-1,false,2)==i);
        assert(pick(i,2,true,1)==i);
    }
}
"""
with TemporaryDirectory() as d:
    subprocess.run(["c++", "-std=c++20", "-x", "c++", "-", "-o", "check"], cwd=d,
                   input=test, text=True, encoding="utf-8", check=True)
    subprocess.run(["./check"], cwd=d, check=True)
print("通过 15 项手柄提示选择断言")

# 从成品提取实际槽位分配和像素绘制，避免只检查枚举名而漏掉错位或空白图标。
glyphs = s[s.index("struct RGBA {"):s.index("void render_qte_ps_orb(")]
start = s.index("GlyphKind gk = kGlyphMenu;")
slots = s[start:s.index("render_ui_badge(cell, glow, gk,", start)]
test = r"""
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
""" + glyphs + """
GlyphKind icon(int slot, bool xbox) {
    """ + slots + """
    return gk;
}
int main() {
    assert(icon(4,false)==kGlyphTouchpad && icon(4,true)==kGlyphView);
    assert(icon(5,false)==kGlyphMenu && icon(5,true)==kGlyphMenu);
    assert(icon(6,false)==kGlyphL1 && icon(7,false)==kGlyphR1);
    for (unsigned size:{48u,64u}) {
        std::vector<uint8_t> pixels;
        render_ui_badge(size,size==64,icon(4,false),4,nullptr,pixels);
        auto ink=[&](float x,float y) {
            unsigned i=unsigned((y+0.5f)*size)*size+unsigned((x+0.5f)*size);
            return pixels[4*i]<150 && pixels[4*i+3]>235;
        };
        assert(!ink(0,0));
        for (auto sign:{-1,1}) {
            assert(ink(sign*0.254f,0) && ink(0,sign*0.145f));
            for(float x:{-0.138f,-0.046f,0.046f,0.138f}) assert(ink(x,sign*0.043f));
        }
    }
}
"""
with TemporaryDirectory() as d:
    subprocess.run(["c++", "-std=c++20", "-x", "c++", "-", "-o", "badge"], cwd=d,
                   input=test, text=True, encoding="utf-8", check=True)
    subprocess.run(["./badge"], cwd=d, check=True)
print("触摸板图标通过 48 和 64 像素绘制检查，保留 Options、肩键和 Xbox 映射")

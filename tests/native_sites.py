# SPDX-License-Identifier: GPL-3.0-or-later
"""核对外部 3.0.1 转换结果是否仍调用原生控件及其默认布局。"""
from pathlib import Path
import sys

root = Path(sys.argv[1])
def body(addr):
    key = f"void f_7100{addr}(Ctx *__restrict c) {{"
    path, = (p for p in root.glob("c_*.cpp") if key.encode() in p.read_bytes())
    return path.read_text(encoding="utf-8").split(key)[1].split("\n}")[0]


s = body("480010")
assert "xc_story" not in s and "story_native" not in s
assert "c->x[1] = (uint32_t)(0x1ULL);\n  c->x[30] = 0x7100480310ULL; f_71007896c0(c);" in s
assert s.index("xc_native_caption(3,") < s.index("f_71003e2540(c)") < s.index("xc_native_caption(4,")
assert s.count("goto L_7100480354;") == 1
f = body("77b8a0")
assert "if (xc_native_caption(5, 0)) goto L_710077b964;" in f
assert f.count("xc_native_caption(6,") == 2
assert f.count("f_710090e730(c);") == f.count("f_710090e710(c);") == 1
print("原生控件可见性、选项、样式与默认排版路径通过")
voice = body("10e1c0")
assert voice.index("xc_voice_edge(0,") < voice.index("f_710010eca0(c)") < voice.index("xc_issue_cue(c)")
assert body("113520").count("xc_voice_edge(1,") == 2
assert body("112880").count("xc_voice_cursor(") == 1
assert "xc_voice_edge(1," not in body("112880")
assert "f_7100788100(c);\n  xc_native_caption(7, 0);\nL_7100480428:" in body("480360")
assert "f_710010df10(c);" in body("10d6c0")
print("语音触发、播放游标、原生队列与原路径回退通过")

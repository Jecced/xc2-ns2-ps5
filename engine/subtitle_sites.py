# SPDX-License-Identifier: GPL-3.0-or-later
"""仅在已通过 3.0.1 校验的个人模块中转接原生剧情字幕消息。"""
from pathlib import Path


def once(s, key, replacement):
    if s.count(key) != 1:
        raise ValueError(f"字幕位置发生变化 {key}")
    return s.replace(key, replacement)


def adapt(target: Path):
    key = "void f_7100480010(Ctx *__restrict c) {"
    path, = (p for p in target.glob("c_*.cpp") if key.encode() in p.read_bytes())
    s = path.read_text(encoding="utf-8")
    start = s.index(key)
    stop = s.index("\n}", start)
    f = once(s[start:stop], key, key + """
  uint64_t story_text = 0;
  uint32_t story_native = 1;""")
    # mnu036 已解析的指令。保留原始的隐藏、关闭及清屏时序。
    cmd = "(void)(adds32(c, (uint32_t)c->x[8], ~(uint32_t)68ULL, 1));"
    f = once(f, cmd, "xc_story_command((uint32_t)c->x[8]);\n  " + cmd)
    # 第二次解析结果只在当前调用内使用。原生 undisp、竖排、双栏均不走普通行的选项分支。
    resolve = "c->x[30] = 0x7100480254ULL; f_710078d6a0(c);"
    f = once(f, resolve, resolve + "\n  story_text = c->x[0];")
    gate = "if ((uint32_t)c->x[8] == 0) goto L_7100480354;"
    f = once(f, gate, "story_native = xc_story_line(story_text, (uint32_t)c->x[8]);\n  " + gate)
    # 只有最终层接受了本行才隐藏原控件。照常传递文本、释放句柄，避免重复显示和泄漏。
    show = "c->x[30] = 0x7100480310ULL; f_71007896c0(c);"
    f = once(f, show, "c->x[1] = story_native;\n  " + show)
    decl = ('extern "C" void xc_story_command(uint32_t);\n'
            'extern "C" uint32_t xc_story_line(uint64_t, uint32_t);\n')
    if "xc_story_line" in s:
        raise ValueError("已接入剧情字幕")
    path.write_text(s[:start] + decl + f + s[stop:], encoding="utf-8", newline="\n")
    return path

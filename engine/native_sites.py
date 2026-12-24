# SPDX-License-Identifier: GPL-3.0-or-later
"""对已核验的 3.0.1 个人主模块增加原生字幕观测点。"""
from pathlib import Path


def once(s, key, replacement):
    if s.count(key) != 1:
        raise ValueError(f"3.0.1 位置不唯一 {key}")
    return s.replace(key, replacement)


def modify(target, address, fn, decl):
    key = f"void f_7100{address}(Ctx *__restrict c) {{"
    path, = (p for p in target.glob("c_*.cpp") if key.encode() in p.read_bytes())
    s = path.read_text(encoding="utf-8")
    if "xc_story_line" in s or decl in s:
        raise ValueError("需使用未修改的转换结果")
    start = s.index(key)
    stop = s.index("\n}", start)
    path.write_text(s[:start] + decl + "\n" + fn(s[start:stop]) + s[stop:],
                    encoding="utf-8", newline="\n")
    return path


def window(s):
    # 不改原生文字、选项、纵排、双栏、显示及清屏指令。
    cmd = "(void)(adds32(c, (uint32_t)c->x[8], ~(uint32_t)68ULL, 1));"
    s = once(s, cmd, "xc_native_caption(0, c->x[8]);\n  " + cmd)
    option = "if ((uint32_t)c->x[8] == 0) goto L_7100480354;"
    s = once(s, option, "xc_native_caption(1, c->x[8]);\n  " + option)
    hidden = "c->x[30] = 0x71004801ecULL; f_7100783d20(c);"
    s = once(s, hidden, hidden + "\n  xc_native_caption(2, c->x[0]);")
    apply = "c->x[30] = 0x710048031cULL; f_71003e2540(c);"
    return once(s, apply, "xc_native_caption(3, c->x[22]);\n  " + apply +
                "\n  xc_native_caption(4, 0);")


def layout(s):
    # 指定样式查找失败时原函数直接退出。仅字幕提交期间走游戏已有的默认排版分支。
    miss = "if (c->x[0] == 0) goto L_710077b950;"
    s = once(s, miss, """if (c->x[0] == 0) {
    if (xc_native_caption(5, 0)) goto L_710077b964;
    goto L_710077b950;
  }""")
    for pc in ("91c", "97c"):
        update = f"c->x[30] = 0x710077b{pc}ULL; f_7100789040(c);"
        s = once(s, update, update + "\n  xc_native_caption(6, c->x[19]);")
    return s


def adapt(target: Path):
    decl = 'extern "C" uint32_t xc_native_caption(uint32_t, uint64_t);'
    return [modify(target, "480010", window, decl), modify(target, "77b8a0", layout, decl)]

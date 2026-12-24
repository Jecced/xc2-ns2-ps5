# SPDX-License-Identifier: GPL-3.0-or-later
"""对已核验的 3.0.1 个人主模块增加原生字幕观测点。"""
from pathlib import Path
import os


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
    if os.getenv("XC_DIAG165") == "1":
        bind = "c->x[30] = 0x710077b8d0ULL; f_710090e610(c);"
        s = once(s, bind, bind + "\n  xc_native_caption(8, c->x[19]);")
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


def voice(s):
    start = "c->x[30] = 0x710010e6e4ULL; f_710010eca0(c);"
    return once(s, start, "xc_voice_edge(0,0,0);\n  " + start + "\n  xc_issue_cue(c);")


def voice_sites(path):
    s = path.read_text(encoding="utf-8")
    for pc, fn, handle in (("36f0","199c10","c->x[22]"), ("375c","198c40","rd64(c->x[20]+1232ULL)")):
        play = f"c->x[30] = 0x710011{pc}ULL; f_7100{fn}(c);"
        s = once(s, play, play + f"\n  xc_voice_edge(1,{handle},0);")
    cursor = """c->x[30] = 0x7100112ac8ULL; f_7100199970(c);
  if (((c->x[0] >> 0) & 1) == 0) goto L_7100112a8c;
  {  uint64_t a = c->x[26] + 76ULL; c->v[1] = rdv(a, 4);  }
  {  uint64_t a = c->x[31] + 8ULL; c->v[0] = rdv(a, 4);  }"""
    s = once(s, cursor, cursor + "\n  xc_voice_cursor(c->v[1].f[0],c->v[0].f[0]);")
    path.write_text(s, encoding="utf-8", newline="\n")


# 原生更新在倒计时严格小于零时才发送。零等待的即时语音复用相同的窗口门控和发送函数。
# 已确认位 0 为事件窗口时不使用另一路的说话人参数。只改写已送入消息系统的状态位。
ISSUE = """extern "C" uint32_t xc_voice_edge(uint32_t,uint64_t,uint32_t);
extern "C" void xc_voice_cursor(float,float);
static void xc_issue_cue(Ctx* c) {
    const uint64_t obj=c->x[19];
    if (!xc_voice_edge(2,rd32(obj+16),rd32(obj+888))) return;
    const uint64_t init=rd64(0x7100e66390ULL);
    if (!xc_voice_edge(3,init,1) || !(nx::ld_acq<uint8_t>(init)&1)) return;
    const uint64_t gate=rd64(0x7100e66398ULL);
    if (!xc_voice_edge(3,gate,17) || (rd8(gate+16)&1)) return;
    const uint64_t table=rd64(obj+904);
    const uint32_t row=rd32(obj+912);
    if (!table || (row>>31) || !rd8(obj+984)) return;
    Ctx local=*c;
    local.x[0]=obj; local.x[1]=obj+984; local.x[2]=table; local.x[3]=row;
    local.x[30]=0x710010d838ULL;
    xc_voice_edge(4,0,0);
    f_710010df10(&local);
    if (xc_voice_edge(5,0,0)) wr32(obj+16,rd32(obj+16)|0x100u);
}"""


def adapt(target: Path):
    decl = 'extern "C" uint32_t xc_native_caption(uint32_t, uint64_t);'
    widget = modify(target, "480010", window, decl)
    post = "c->x[30] = 0x7100480428ULL; f_7100788100(c);"
    s = once(widget.read_text(encoding="utf-8"), post, post + "\n  xc_native_caption(7, 0);")
    widget.write_text(s, encoding="utf-8", newline="\n")
    talk = modify(target, "10e1c0", voice, ISSUE)
    voice_sites(talk)
    mods = [widget, modify(target, "77b8a0", layout, decl), talk]
    if os.getenv("XC_DIAG165") == "1":
        from diag165 import sites
        mods += sites(target, once)
    return mods

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在私有构建目录生成头文件。仅扩展已核对的模式，其他模式交给上游拒绝。"""
from pathlib import Path
import hashlib
import sys

source=Path(sys.argv[1]).read_bytes()
if hashlib.sha256(source).hexdigest()!="6ee3e24d23f18c907e2d9b5437e44a533c277d39857e5c77c8c9d21d2ad17684":
    raise ValueError("未知 Eglantine 源版本")
text=source.decode("utf-8")

def insert(marker,code):
    global text
    if text.count(marker)!=1:
        raise ValueError(marker)
    text=text.replace(marker,code+marker)

insert("uses_uniform_bank |= op == ", "uses_uniform_bank |= op == 0xc11;\n        ")
insert("        case 0x304: {",r"""
        case 0xc11: {
            // LEA 低位，无进位，第二个操作数取自统一寄存器。
            if (insn.words[2]!=0x0f8e08ff || insn.words[1]>63)
                return fail(index,"uniform address variant");
            const auto reg=operand(1,false);
            emit(base(0x5c18000000000000ULL) | (u64{insn.Bits(24,8)}<<8) |
                 (u64{reg}<<20) | (u64{insn.Bits(75,5)}<<39));
            break;
        }
        case 0xa19: {
            // SHF.L.W.U32 的高源是零，常量缓冲区的移位量按 32 取模。
            if (insn.words[2]!=0xeff || !valid_cbuf() || insn.Bits(59,5))
                return fail(index,"constant shift variant");
            emit(base(0x4c48000000000000ULL) | (u64{insn.Bits(24,8)}<<8) |
                 cbuf() | (u64{1}<<39));
            break;
        }
""")
insert('            if (dest != 255 || insn.words[1] || (insn.words[2] & ~0xc000U)',r"""
            // 固定共享地址上的按活跃线程计数，不读取旧值。
            if (dest==255 && insn.Bits(24,8)==255 && insn.words[2]==0x0d00003f &&
                insn.words[1]!=0 && !(insn.words[1]&0x3ff) && !insn.Bits(63,1)) {
                mov_imm(250,1);
                emit(0xec00000000000000ULL | predicate | 255 | (u64{255}<<8) |
                     (u64{250}<<20) | (u64{insn.Bits(42,22)}<<30));
                break;
            }
""")
insert('            if (insn.words[2] || (offset & 3))',r"""
            // 共享内存上的无符号原子最小值和最大值，保持字偏移与谓词。
            if ((insn.words[2]==0x800000 || insn.words[2]==0x1000000) && !(offset&3)) {
                emit(base(0xec00000000000000ULL) | (u64{insn.Bits(24,8)}<<8) |
                     (u64{insn.Bits(32,8)}<<20) | (u64{offset>>2}<<30) | (u64{insn.Bits(87,4)}<<52));
                break;
            }
""")
insert("            // Only the captured 1D unsigned-add",r"""
            // 二维无符号图像原子或。与上游一样保留设备内存屏障和资源槽冲突检测。
            if (insn.words[2]==0x031ee000 && insn.Bits(61,3)==3 && coordinate<254 &&
                binding<18 && offset<=0x1fff && !insn.Bits(59,2)) {
                if(result.required_texture_buffer!=~0U && result.required_texture_buffer!=binding)
                    return fail(index,"surface buffer conflict");
                result.required_texture_buffer=binding;
                const auto fence=0xef98000000000000ULL | predicate | (u64{1}<<8);
                emit(fence);
                emit(base(0xea00000000000000ULL) | (u64{coordinate}<<8) | (u64{value}<<20) |
                     (u64{6}<<29) | (u64{3}<<33) | (u64{offset}<<36));
                emit(fence);
                break;
            }
""")
# 目标端专用的中间操作。保留源寄存器和谓词，沿用上游格式及边界验证。
insert('            if (tensor_mode == "stub")',r"""
            if (tensor_mode == "xc-packed") {
                emit(base(0xfc91000000000000ULL) | (u64{a}<<8) | (u64{b}<<20) | (u64{c}<<28));
                break;
            }
""")
Path(sys.argv[2]).write_text(text,encoding="utf-8",newline="\n")

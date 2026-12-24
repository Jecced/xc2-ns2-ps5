#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在私有临时目录对照原始 nxrecomp 动态符号表。参数为增强版 NUP 和旧版转换工作目录。"""
from pathlib import Path
import tempfile
import struct
import subprocess as sp
import sys

repo = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(repo / 'engine'))
from module_input import module_input
from module_table import omit_symbols
from check_title import profile

old = Path(sys.argv[2]).resolve()
tool = old / 'tool/third_party/fefw-recomp/recomp'
sys.path.insert(0, str(tool))
from nxrecomp.image import Image

ids, modules = profile(tool / 'games/xc2ns2/config.py')
with tempfile.TemporaryDirectory() as temp, module_input(Path(sys.argv[1])) as src:
    tmp = Path(temp)
    cpp = tmp / 'expected.cpp'
    with cpp.open('w', encoding='utf-8', newline='\n') as f, (tmp/'input.bin').open('wb') as stream:
        f.write('#include "module_bind.cpp"\nint main(){\n')
        for idx, (name, base) in enumerate(modules):
            text = (old/'lift'/name/f'module_{name}.cpp').read_text(encoding='utf-8')
            assert 'static const DynSym syms' not in omit_symbols(text)
            table = text[text.index('static const DynSym syms'):text.index('static const NxResume resume')]
            f.write('{\n' + table + f'check({idx},syms);\n}}\n')
            raw = (src/name).read_bytes()
            stream.write(raw[:256])
            img = Image.from_nso(raw, base)
            for s, typ, bind, section, value, size in img.symbols():
                stream.write(struct.pack('<BHQ', typ, section, value) + s.encode('utf-8') + b'\0')
        f.write('assert(std::cin.peek()==EOF);\n}\n')
    sp.run(['c++','-std=c++20','-I',tool/'include','-I',repo/'engine','-I',repo/'tests',cpp,'-o',tmp/'check'],check=True)
    with (tmp/'input.bin').open('rb') as stream:
        sp.run([tmp/'check'],stdin=stream,check=True)

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""用自建顶点程序检查整数输入、类型顺序和 SPIR-V 1.4 前后的入口接口。"""
from pathlib import Path
import subprocess
import sys
import tempfile

backend = Path(sys.argv[1]).resolve() / "port/xc2/third_party/fefw-recomp/runtime/src/gfx/nvn"
with tempfile.TemporaryDirectory() as temp:
    def run(*cmd):
        subprocess.run(cmd, check=True, cwd=temp)

    root = Path(temp)
    (root / "rewrite.cpp").write_text(r'''
#include "nvn_spirv_patch.h"
#include <cassert>
#include <cstdio>
namespace nxrt::nvn::be::gpu {
std::vector<SpvIntSlot> xc_predict_inputs(const std::vector<uint32_t>&,uint32_t&);
}
using namespace nxrt::nvn::be::gpu;
int main(int argc,char**) {
    std::vector<uint32_t> input(65536),out,init;
    auto* f=std::fopen("original.spv","rb");assert(f);
    input.resize(std::fread(input.data(),4,input.size(),f));
    assert(std::feof(f));std::fclose(f);
    uint32_t mask=~0u;
    xc_predict_inputs(input,mask);
    if(argc==2) {
        assert(mask==2u);
        assert(spirv_int_attributes(input,{{1,false}},out));
    } else {
        assert(mask==0);
        assert(spirv_int_attributes(input,{{0,false},{1,true}},out));
    }
    if(spirv_init_outputs(out,init)) out.swap(init);
    f=std::fopen("result.spv","wb");assert(f);
    assert(std::fwrite(out.data(),4,out.size(),f)==out.size());
    assert(!std::fclose(f));
}''', encoding="utf-8")
    run("c++", "-std=c++20", "-O2", "-I", backend, "-I", Path(__file__).resolve().parents[1] / "engine",
        "rewrite.cpp", backend / "nvn_spirv_patch.cpp", "-o", "rewrite")
    for env in ["vulkan1.1", "vulkan1.2", "vulkan1.3"]:
        for inputs in (
            "layout(location=0) in vec4 a;\nlayout(location=1) in vec4 b;",
            "layout(location=0) in vec4 pair[2];\n#define a pair[0]\n#define b pair[1]\n",
        ):
            (root / "sample.vert").write_text("""#version 450
""" + inputs + """
void main(){
    vec4 x=a+b;
    uvec4 u=floatBitsToUint(a);
    ivec4 i=floatBitsToInt(b);
    gl_Position=x+vec4(u)+vec4(i);
}
""", encoding="utf-8")
            run("glslc", "--target-env="+env, "sample.vert", "-o", "original.spv")
            run("spirv-val", "--target-env", env, "original.spv")
            run("./rewrite")
            run("spirv-val", "--target-env", env, "result.spv")
        (root / "sample.vert").write_text("""#version 450
layout(location=0) in vec4 a;
layout(location=1) in vec4 b;
uint to_word(float f){ return floatBitsToUint(f); }
void main(){
    uint u=to_word(b.x);
    gl_Position=a+vec4(float(u<<1));
}
""", encoding="utf-8")
        run("glslc", "--target-env="+env, "sample.vert", "-o", "original.spv")
        run("spirv-val", "--target-env", env, "original.spv")
        run("./rewrite", "scalar")
        run("spirv-val", "--target-env", env, "result.spv")
print("通过 9 组顶点输入改写，覆盖单分量经函数转整数、有符号、无符号、数组和三个 Vulkan 版本")

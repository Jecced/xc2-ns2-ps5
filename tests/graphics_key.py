"""用实际图形管线键与两个版本的查找函数做本机 CPU 对照。"""
from pathlib import Path
import subprocess
import tempfile
import sys

work = Path(sys.argv[1])
root = Path("xc2/third_party/fefw-recomp/runtime/src/gfx/nvn")
header = (work/"port"/root/"nvn_pipeline.h").read_text(encoding="utf-8")
types = header[header.index("struct KeyAttr {"):header.index("\n};", header.index("struct GraphicsKey {"))+3]
types = types.replace("uint64_t hash() const;", "uint64_t old() const; uint64_t hash() const;")


def body(folder):
    code = (work/folder/root/"nvn_pipeline.cpp").read_text(encoding="utf-8")
    start = code.index("uint64_t GraphicsKey::hash() const")
    return code[start:code.index("\n}", start)+2]


source = """
#include <nmmintrin.h>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <set>
struct ShaderInfo;
""" + types + body("source").replace("::hash()", "::old()") + body("port") + r"""
int main(){
    GraphicsKey keys[512]{};
    std::set<uint64_t> seen;
    for(unsigned i=0;i<512;++i) {
        keys[i].attr[i%16].format=i;
        keys[i].uint_samplers=i*17u;
        assert(seen.insert(keys[i].hash()).second);
    }
    auto test=[](const auto& k,auto fn){
        uint64_t sum=0;
        auto a=std::chrono::steady_clock::now();
        for(unsigned i=0;i<2000000;++i)sum+=fn(k[i%512]);
        auto b=std::chrono::steady_clock::now();
        std::printf("%.2f ns / key (%llu)\n",std::chrono::duration<double,std::nano>(b-a).count()/2000000,
                    (unsigned long long)sum);
    };
    test(keys,[](auto& key){return key.old();});
    test(keys,[](auto& key){return key.hash();});
}
"""
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "lookup"
    subprocess.run(["c++", "-std=c++20", "-O3", "-msse4.2", "-x", "c++", "-", "-o", str(binary)],
                   input=source, encoding="utf-8", check=True)
    subprocess.run([str(binary)], check=True)

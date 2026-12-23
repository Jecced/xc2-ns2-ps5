"""用本机已生成的结算片段验证回调与原逻辑衔接。临时编译，无游戏资源入库。"""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
modules = Path(sys.argv[1]).resolve()
include = modules / "tool/third_party/fefw-recomp/recomp/include"
parts = {}
for file in (modules / "lift/main").glob("c_*.cpp"):
    data = file.read_text(encoding="utf-8")
    for key, address, stop in [("money", "33c5dc", "0x710033c5f8ULL"),
                               ("exp", "33d038", "0x710033d058ULL"),
                               ("damage", "5fe180", "goto L_71005fe20c;")]:
        marker = "nx_site_inline(c, 0x7100" + address + "ULL)"
        if marker not in data:
            continue
        assert key not in parts and data.count(marker) == 1
        pos = data.index(marker)
        start = data.rfind("\n", 0, pos)
        if key == "damage":
            parts[key] = data[start:data.index(stop, pos)] + "return 0; return c->x[9];"
        else:
            start = data.rfind("\n", 0, start)
            end = data.rfind("\n", 0, data.index(stop, pos))
            parts[key] = data[start:end] + ("\nreturn c->x[0];" if key == "money" else "\nreturn c->x[1];")
assert len(parts) == 3
source = """
#include <cassert>
#include <nxrecomp/ctx.h>
#include "builtin.hpp"
using namespace xc::builtin;
void nx_site_inline(Ctx* c,uint64_t addr) {
    apply(session,addr-0x7100000000ULL,c->x,[](auto,auto){return true;});
}
"""
for name, code in parts.items():
    source += "uint32_t "+name+"(Ctx* c) {"+code+"}\n"
source += """
int main() {
    Ctx c{};
    session.ready=true;
    for (auto k:factors) {
        session.money=k;
        session.exp=k;
        for (auto fn:{money,exp}) {
            c.x[0]=100; c.x[19]=37;
            assert(fn(&c)==100+37*k);
            c.x[0]=100; c.x[19]=uint32_t(-40);
            assert(fn(&c)==60);
            c.x[0]=3; c.x[19]=uint32_t(-40);
            assert(fn(&c)==0);
            c.x[0]=cap-5; c.x[19]=4;
            assert(fn(&c)==std::min(cap,cap-5+4*k));
        }
    }
    alignas(8) uint32_t actor[6]{0,0,1,0,80,40};
    c.x[8]=reinterpret_cast<uintptr_t>(actor);
    for (auto side:{1u,2u}) for (auto hit:{1u,40u,500u}) for (bool on:{true,false}) {
        actor[2]=side; c.x[9]=40; c.x[21]=hit;
        session.protect=on;
        assert(damage(&c)==(on && side==1 ? 40 : hit>=40 ? 0 : 40-hit));
    }
}
"""
with tempfile.TemporaryDirectory() as out:
    subprocess.run(["c++", "-std=c++20", "-I", str(include), "-I", str(root / "engine"),
                    "-x", "c++", "-", "-o", "check"], cwd=out,
                   input=source, text=True, encoding="utf-8", check=True)
    subprocess.run(["./check"], cwd=out, check=True)
print("通过 40 组实际收益结算片段和 12 组受伤条件测试（模拟角色与寄存器）")

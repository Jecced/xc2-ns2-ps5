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
                               ("damage", "5fe180", "goto L_71005fe20c;"),
                               ("trust", "33ed24", None), ("wp", "296788", None),
                               ("pickup", "2e0548", None)]:
        marker = "nx_site_inline(c, 0x7100" + address + "ULL)"
        if marker not in data:
            continue
        assert key not in parts and data.count(marker) == 1
        pos = data.index(marker)
        start = data.rfind("\n", 0, pos)
        if key=="trust":
            parts[key] = data[start:data.index("\n",pos)] + "\nreturn c->x[20];"
        elif key=="wp":
            for _ in range(3):
                start = data.rfind("\n", 0, start)
            parts[key] = "\n".join(data[start+1:].splitlines()[:9]) + "\nreturn c->x[8];"
        elif key=="pickup":
            start = data.rfind("\n",0,start)
            parts[key] = data[start:data.index("\n",pos)] + "\nreturn c->x[1];"
        elif key == "damage":
            parts[key] = data[start:data.index(stop, pos)] + "return 0; return c->x[9];"
        else:
            start = data.rfind("\n", 0, start)
            end = data.rfind("\n", 0, data.index(stop, pos))
            parts[key] = data[start:end] + ("\nreturn c->x[0];" if key == "money" else "\nreturn c->x[1];")
assert len(parts) == 6
source = """
#include <cassert>
#include <nxrecomp/ctx.h>
#include "builtin.hpp"
using namespace xc::builtin;
uint64_t received{};
uint64_t party[23]{},table=uintptr_t(party);
void f_71006446a0(Ctx* c) {received=c->x[1];}
void nx_site_inline(Ctx* c,uint64_t addr) {
    apply(session,addr-0x7100000000ULL,c->x,[](auto,auto){return true;},uintptr_t(&table));
}
"""
for name, code in parts.items():
    source += "uint32_t "+name+"(Ctx* c) {"+code+"}\n"
source += """
int main() {
    Ctx c{};
    session.ready=true;
    alignas(8) uint32_t drop[34]{};
    drop[31]=333;
    for (auto k:factors) {
        session.wp=k;
        session.trust=k;
        session.pickup=k;
        c.x[0]=100;c.x[20]=37;
        assert(trust(&c)==100+37*k);
        c.x[0]=trust_cap-4;c.x[20]=3;
        assert(trust(&c)==std::min(trust_cap,trust_cap-4+3*k));
        c.x[8]=100;c.x[9]=200;c.x[19]=37;
        assert(wp(&c)==100+37*k && c.x[9]==200+37*k);
        c.x[8]=wp_cap-3;c.x[9]=INT32_MAX-3;c.x[19]=2;
        assert(wp(&c)==std::min(wp_cap,wp_cap-3+2*k) && c.x[9]==std::min(unsigned(INT32_MAX),INT32_MAX-3+2*k));
        c.x[0]=333;c.x[22]=reinterpret_cast<uintptr_t>(drop);
        drop[30]=0x97;
        assert(pickup(&c)==k && received==k);
        drop[30]=0xa0;
        assert(pickup(&c)==1 && received==1);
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
    uint64_t owner[32]{},component[]{0,uintptr_t(owner),c.x[8]};
    c.x[20]=uintptr_t(component);
    party[2]=101;party[12]=102;party[22]=103;
    for (auto target:{101u,102u,103u,104u}) for (auto refs:{1u,2u,257u})
    for (auto hit:{1u,40u,500u}) for (bool on:{true,false}) {
        owner[31]=target; actor[2]=refs; c.x[9]=40; c.x[21]=hit;
        session.protect=on;
        assert(damage(&c)==(on && target!=104 ? 40 : hit>=40 ? 0 : 40-hit));
    }
}
"""
with tempfile.TemporaryDirectory() as out:
    subprocess.run(["c++", "-std=c++20", "-I", str(include), "-I", str(root / "engine"),
                    "-x", "c++", "-", "-o", "check"], cwd=out,
                   input=source, text=True, encoding="utf-8", check=True)
    subprocess.run(["./check"], cwd=out, check=True)
print("六处实际结算片段通过倍率、上限、普通拾取、贵重品和受伤测试（模拟角色与寄存器）")

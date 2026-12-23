"""隔离执行适配后的条目管理函数，只用内存中的模拟条目。"""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
src = Path(sys.argv[1]) / "port/xc2/third_party/fefw-recomp/runtime/src/core/cheats.cpp"
text = src.read_text(encoding="utf-8")
functions = text[text.index("void tick_with_buttons("):text.index("void tick() {")]
functions += text[text.index("std::vector<RuntimeEntry> runtime_entries()"):text.index("size_t loaded_count()")]
program = """
#include "runtime_entries.hpp"
#include <cassert>
#include <mutex>
#include <set>
using namespace nxrt::cheats;
struct Program { std::string mod_name,title; };
struct State {
    std::mutex mu;
    std::vector<Program> programs;
    std::set<size_t> paused;
    unsigned cfg{};
};
State& state() { static State s; return s; }
unsigned calls{};
void exec_program(const Program&,unsigned,uint64_t) { ++calls; }
namespace nxrt::cheats {
""" + functions + """
}
int main() {
    assert(runtime_entries().empty());
    state().programs={{"one","a"},{"two","b"}};
    auto entries=runtime_entries();
    assert(entries.size()==2 && entries[0].running);
    entries[0].running=false;
    assert(!set_running(1,entries[0]) && !set_running(2,entries[0]));
    assert(set_running(0,entries[0]) && !runtime_entries()[0].running);
    tick_with_buttons(0);
    assert(calls==1);
    entries[0].running=true;
    assert(set_running(0,entries[0]));
    tick_with_buttons(0);
    assert(calls==3);
}
"""
with tempfile.TemporaryDirectory() as out:
    subprocess.run(["c++", "-std=c++20", "-I", str(root / "engine"), "-x", "c++", "-", "-o", "test"],
                   input=program, text=True, encoding="utf-8", cwd=out, check=True)
    subprocess.run(["./test"], cwd=out, check=True)
print("金手指列表、暂停、恢复与过期选择测试通过")

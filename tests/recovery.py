"""在临时目录运行生成树中实际的日志重放函数。"""
from pathlib import Path
from tempfile import TemporaryDirectory
import sys
import subprocess

source = Path(sys.argv[1]) / "port/xc2/third_party/fefw-recomp/runtime/src/services/fs_volume.cpp"
text = source.read_text(encoding="utf-8")
a = text.index("int apply_marker(")
b = text.index("\n}", a) + 2
test = r"""
#include <cassert>
#include <filesystem>
#include <fstream>
#include <string>
namespace stdfs=std::filesystem;
stdfs::path u8(const std::string& p) {return stdfs::path(p);}
#define NXLOG_E(...)
""" + text[a:b] + r"""
int main() {
    stdfs::create_directories("pending");
    std::ofstream("pending/a")<<"a";
    std::ofstream("pending/b")<<"b";
    std::ofstream("marker")<<"W pending\nR current\nF a\nF b\n";
    assert(apply_marker("marker",1)==1 && stdfs::exists("marker"));
    assert(apply_marker("marker")==2 && !stdfs::exists("marker"));
    assert(stdfs::file_size("current/a")==1 && stdfs::file_size("current/b")==1);
    std::ofstream("marker")<<"W pending\nR current\nF missing\n";
    assert(apply_marker("marker")==-1 && stdfs::exists("marker"));
    stdfs::create_directories("pending/sub");
    const auto rel=stdfs::path("pending/sub/bf2option.sav").lexically_relative("pending");
    assert(rel=="sub/bf2option.sav");
    std::ofstream("pending/sub/bf2option.sav")<<"options";
    for (auto bad : {"F .","D .","M ../escape","F sub/../other","F /absolute"}) {
        std::ofstream("marker")<<"W pending\nR current\n"<<bad<<"\n";
        assert(apply_marker("marker")==-1 && stdfs::exists("marker"));
        assert(stdfs::exists("pending/sub/bf2option.sav") && stdfs::exists("current/a"));
    }
    std::ofstream("marker")<<"W pending\nR current\nM sub\nF "<<rel.string()<<"\n";
    assert(apply_marker("marker")==2 && stdfs::file_size("current/sub/bf2option.sav")==7);
}
"""
with TemporaryDirectory() as d:
    subprocess.run(["c++", "-std=c++20", "-x", "c++", "-", "-o", "check"], cwd=d,
                   input=test, text=True, check=True)
    subprocess.run(["./check"], cwd=d, check=True)
print("事务中断、再次重放与缺失文件保护通过")

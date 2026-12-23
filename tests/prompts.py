"""使用适配后的真实提示选择函数，核验自动模式与手动覆盖。"""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import sys

source = Path(sys.argv[1]) / "port/xc2/xc2/src/xc2_prompts.cpp"
s = source.read_text(encoding="utf-8")
enums = s[s.index("enum PromptMode : int"):s.index("// Switch slot index")]
begin = s.index("EffectiveStyle resolve_effective_style(")
end = s.index("\n}", begin) + 2
test = "#include <cassert>\n" + enums + s[begin:end] + r"""
int main() {
    auto pick=resolve_effective_style;
    assert(pick(kPromptAuto,-1,false,-1)==kStylePlayStation);
    assert(pick(kPromptAuto,-1,false,2)==kStylePlayStation);
    assert(pick(kPromptAuto,-1,true,2)==kStyleXbox);
    assert(pick(kPromptAuto,2,false,1)==kStyleKeyboard);
    assert(pick(kPromptAuto,2,false,2)==kStylePlayStation);
    assert(pick(kPromptAuto,1,false,2)==kStyleXbox);
    assert(pick(kPromptAuto,3,false,2)==kStyleSwitch);
    for (int i=0;i<4;i++) {
        assert(pick(i,-1,false,2)==i);
        assert(pick(i,2,true,1)==i);
    }
}
"""
with TemporaryDirectory() as d:
    subprocess.run(["c++", "-std=c++20", "-x", "c++", "-", "-o", "check"], cwd=d,
                   input=test, text=True, encoding="utf-8", check=True)
    subprocess.run(["./check"], cwd=d, check=True)
print("通过 15 项手柄提示选择断言")

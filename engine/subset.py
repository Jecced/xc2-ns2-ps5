"""使用 fonttools 生成可嵌入的简体中文菜单字体。只在更改文案时运行。"""
from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
from pathlib import Path
import hashlib
import sys

source = Path(sys.argv[1])
if hashlib.sha256(source.read_bytes()).hexdigest() != "a3041811a78c361b1de50f953c805e0244951c21c5bd412f7232ef0d899af0da":
    raise ValueError("请使用已核验的 Google Fonts Noto Sans SC 字体")
engine = Path(__file__).resolve().parent
text = "".join(p.read_text(encoding="utf-8") for p in engine.iterdir() if p.suffix in (".hpp", ".inc", ".py"))
codes = set(range(32, 127)) | {ord(c) for c in text if ord(c) >= 0x3000 or c in "×○□△"}
font = TTFont(source, recalcTimestamp=False)
instantiateVariableFont(font, {"wght": 450}, inplace=True)
opts = subset.Options()
opts.hinting = False
sub = subset.Subsetter(opts)
sub.populate(unicodes=codes)
sub.subset(font)
missing = codes - font.getBestCmap().keys()
if missing:
    raise ValueError(sorted(map(chr, missing)))
font.save(engine/"menu.ttf")

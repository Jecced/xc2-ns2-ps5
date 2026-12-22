"""将字体或编译后的着色器嵌入本机构建目录。"""
from pathlib import Path
import sys

src, dest, name = sys.argv[1:]
data = Path(src).read_bytes()
text = "alignas(4) static unsigned char " + name + "[]={\n" + "".join(
    ",".join(map(str, data[i:i+32])) + ",\n" for i in range(0, len(data), 32)) + "};\n"
p = Path(dest)
p.parent.mkdir(parents=True, exist_ok=True)
if not p.exists() or p.read_text(encoding="utf-8") != text:
    p.write_text(text, encoding="utf-8", newline="\n")

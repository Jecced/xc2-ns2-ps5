# SPDX-License-Identifier: GPL-3.0-or-later
"""核对回调列表版本以及六处辅助回调的缺项和重复。"""
from pathlib import Path
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "engine/compiler"))
from embed_sites import build, EXPECTED

source = Path(sys.argv[1])
expected = build(source)
assert expected.count("sites.assist.emplace") == len(EXPECTED) == 6
assert expected.count("sites.middle.insert") == 6
assert expected.count("sites.entry.insert") == 82
assert expected.count("sites.before.insert") == 112
assert expected.count("sites.before.insert(0x7100be517cULL);") == 1
assert "0x7100be517cULL" in expected.split("case 1:")[0]
with tempfile.TemporaryDirectory() as tmp:
    directory = Path(tmp)
    for file in source.glob("sites-*.txt"):
        shutil.copyfile(file, directory / file.name)
    main = directory / "sites-main.txt"
    extra = [f"inline {0x7100000000 + off:x}" for off in EXPECTED]
    original = "\n".join(row for row in main.read_text(encoding="utf-8").splitlines() if row.strip() not in extra)
    for added in ([], extra):
        main.write_text(original + "\n" + "\n".join(added), encoding="utf-8")
        assert build(directory) == expected
    for added in (extra[:1], extra[:3], extra + extra, ["inline 0"], ["entryhook 8"]):
        main.write_text(original + "\n" + "\n".join(added), encoding="utf-8")
        try:
            build(directory)
        except ValueError:
            continue
        raise AssertionError("错误的回调表未被拒绝")
print("回调表版本、增补和拒绝路径通过")

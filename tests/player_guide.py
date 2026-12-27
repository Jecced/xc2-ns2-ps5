#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""两份玩家说明须匹配构建与安装入口。"""
from pathlib import Path
import configparser
import re
import sys

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "tools"))
import package_beta as package
from check_release import TEMPLATE

for name in ("README.md", "README.en.md", "BUILDING.md", "SOURCES.md", "RELEASE.md", "CONTRIBUTING.md", "RELEASE_NOTES.md"):
    text = (root / name).read_text(encoding="utf-8")
    assert not text.startswith("\ufeff")
    for rel in re.findall(r"\]\(([^)]+)\)", text):
        if "://" not in rel:
            p = (root / rel.split("#")[0]).resolve()
            assert p.is_relative_to(root) and p.exists(), (name, rel)
    if not name.startswith("README"):
        continue
    assert ("恢复默认值" if name == "README.md" else "Restore defaults") in text
    # 首装当场淡入，后续直接复用。两份说明都要覆盖这两条路径。
    phases = (("首次启动先准备图标和背景", "封面就绪后直接淡入", "以后启动直接复用封面") if name == "README.md"
              else ("icon and background are the first step", "cover fades in as soon as it is ready",
                    "Later launches reuse the cover"))
    for phase in phases:
        assert phase in text, (name, phase)
    for term in (package.TITLE, package.VERSION, "0.65", "network.fgw", "lsfg_spirv.cache", "11.60", "3.0.1",
                 "install.zip", "update.zip", "source.zip", "SHA256SUMS", "NUP", "2560×1440", "3840×2160",
                 "L1", "R1", "sce_module/libc.prx", "sce_sys/param.json", "/data/homebrew/PPSA89202/user/save/",
                 "user/xc2ns2.ini", "/data/xc2-ns2-ps5/"):
        assert term in text, (name, term)
    assert "/data/xc2-ns2-ps5/save/" not in text and "/data/xc2-ns2-ps5/xc2ns2.ini" not in text
config = configparser.ConfigParser()
config.read(root / TEMPLATE, encoding="utf-8")
for section, key, value in (("xc2","native_w","2560"), ("xc2","native_h","1440"), ("xc2","fps","60"),
                            ("xc2","nav_overlay","false"), ("ps5","temporal_mode","1"), ("ps5","anti_ghost","2"),
                            ("ps5","framegen","0"), ("ps5","fps_hud_pos","0"), ("ps5","pause_on_home","true"),
                            ("ps5","button_layout","2"), ("ps5","debug_log","true"), ("ps5","detailed_log","false"),
                            ("upscale","mode","fsr1"), ("upscale","sharpness","0.8"), ("audio","volume","1.0"),
                            ("gfx","window_width","3840"), ("gfx","window_height","2160")):
    assert config[section][key] == value, (section, key)
print("已核对中英文安装步骤、目录、常用按键、版本号、默认配置及本地链接")

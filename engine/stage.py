#!/usr/bin/env python3
"""从两个固定提交读取公开源码。只使用 Git 对象，绝不打包工作树中的本地输入。"""
from pathlib import Path
import argparse
import subprocess as sp
import tempfile
import json

SOURCES = {
    "xc2": ("xc2-ns2-recomp", "1e1c3e2264b5ec66dbea72978fe20acb41ade0e0",
            ["xc2/src", "xc2/sites", "xc2/release/CMakeLists.txt", "xc2/LICENSE",
             "third_party/fefw-recomp/runtime", "third_party/fefw-recomp/recomp/include",
             "third_party/miniz", "config/keys.tsv", "LICENSE", "THIRD_PARTY_NOTICES.md"]),
    "ps5base": ("xc3n2-ps5-recomp", "3ae0941783fcdae24b4ab4eeb5479ac116e10729",
                ["ps5", "third_party/nxrt", "third_party/imgui", "third_party/textures",
                 "third_party/tiling", "third_party/vma", "third_party/volk", "third_party/zstd",
                 "third_party/vulkan-headers", "scripts/build_xc3n2_ps5.py",
                 "LICENSE", "NOTICE", "THIRD_PARTY_NOTICES.md"]),
}


def stage(refs, dest):
    pins = {k: v[1] for k, v in SOURCES.items()}
    manifest = dest / "sources.json"
    if dest.exists():
        if not manifest.is_file() or json.loads(manifest.read_text(encoding="utf-8")) != pins:
            raise SystemExit("目录已存在且版本不符，请用新目录")
        return
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        tmp = Path(tmp)
        stage_dir = tmp / "source"
        for name, (folder, revision, paths) in SOURCES.items():
            repo, output = refs / folder, stage_dir / name
            output.mkdir(parents=True)
            tar = tmp / (name + ".tar")
            sp.run(["git", "-C", repo, "archive", "--format=tar", "-o", tar, revision,
                    "--", *paths], check=True)
            sp.run(["tar", "xf", tar, "-C", output, "--no-same-owner"], check=True)
            for path in paths:
                if not (output / path).exists():
                    raise SystemExit(f"缺少 {path}")
            print(name, revision)
        (stage_dir / "sources.json").write_text(json.dumps(pins, indent=2)+"\n", encoding="utf-8")
        stage_dir.rename(dest)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("refs", type=Path)
    p.add_argument("output", type=Path)
    a = p.parse_args()
    stage(a.refs.resolve(), a.output.resolve())

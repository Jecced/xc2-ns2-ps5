#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""检查 Git 暂存区、可达历史或本地更新包。只读，不跟随链接，不自动发布。"""
import argparse
import configparser
import hashlib
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
FONT = "engine/menu.ttf"
FONT_HASH = "6c92d3f5526d364f532220872760556fd2e0d76b589ced449431a8124b8171dc"
TEMPLATE = "examples/1440p-4k.ini.example"
QUERY_TESTS = ("tests/query_test.vert", "tests/query_test.frag")
TEXT = frozenset(".h .hpp .c .cpp .S .py .sh .cmake .inc .ld .comp .md".split())
NOTICE_HASHES = {
    "NOTICE": "94bdbef094040675bb44abd24afe0454aa2fcca75a8b256661e0877c776f99ff",
    "licenses/ThirdParty.txt": "7aa2d0251e486df1ce907a0906f3fcc038286e3e9e2200a0a0765fd86d3fcd96",
}
NOTICES = ("LICENSE", "SOURCES.md", "licenses/SavageWind-MIT.txt", "licenses/NotoSansSC-OFL.txt", *NOTICE_HASHES)
LINK_NOTICES = ("BC7ENC-LICENSE.txt", "FidelityFX-LICENSE.txt")
PRIVATE = re.compile(r"(?:^|/)(?:save(?:s|-.*)?|logs|local|secrets?|keys?|private|game|romfs|exefs|"
                     r"PPSA89202|user|cache|\.user-import-[^/]+|[^/]+\.xc2-history|"
                     r"nup-runtime-v[^/]*|native-run-[^/]*|shader[-_]cache|radv-shader-cache|"
                     r"shader-nup-[^/]*|sce_sys|spirv|\.env[^/]*)(?:/|$)|"
                     r"\.(?:nup|nxobj|nsp|nso|sav|xc2save|profraw|profdata|trial|cache|bin|log|spv|elf|dll|prx|fgw|nca|xci|xc2pack|key|pem|pfx)(?:\.|$)", re.I)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT)


def valid_name(name):
    p = PurePosixPath(name)
    return (not PRIVATE.search(name) and not p.is_absolute() and ".." not in p.parts
            and "\\" not in name and str(p) == name and not any(ord(c) < 32 for c in name)
            and (name in (FONT, TEMPLATE, ".gitignore", ".gitattributes", *NOTICES, *QUERY_TESTS)
                 or p.suffix in TEXT or p.name == "CMakeLists.txt"))


def entries(history):
    for line in git("ls-files", "--stage", "-z").split(b"\0")[:-1]:
        info, name = line.split(b"\t", 1)
        mode, digest, stage = info.split()
        require(stage == b"0", "有未解决的合并冲突")
        yield name.decode("utf-8"), mode, digest, False
    if history:
        changes = git("log", "--all", "-m", "--raw", "--no-abbrev", "--no-renames", "--format=", "-z").split(b"\0")
        require(changes[-1] == b"" and len(changes) % 2, "历史记录格式不完整")
        for i in range(0, len(changes) - 1, 2):
            _, mode, _, digest, action = changes[i].split()
            if action != b"D":
                yield changes[i + 1].decode("utf-8"), mode, digest, True


def check_data(name, data, historic):
    if name in NOTICE_HASHES and not historic:
        require(hashlib.sha256(data).hexdigest() == NOTICE_HASHES[name], f"来源声明已变，需重新核对 {name}")
    if name == FONT:
        require(data.startswith(b"\0\1\0\0") and all(t in data[:1024] for t in (b"name", b"cmap", b"OS/2")),
                "菜单字体文件格式异常")
        require(historic or hashlib.sha256(data).hexdigest() == FONT_HASH, "菜单字体已变，请核对来源与许可")
        return
    require(b"\0" not in data and not data.startswith((b"\x7fELF", b"PK\x03\x04", b"\xef\xbb\xbf")),
            f"有二进制文件或 BOM，请检查 {name}")
    try:
        data.decode("utf-8")
    except UnicodeError:
        raise ValueError(f"非 UTF-8 文件，请检查 {name}") from None


def template_check(path):
    ini = configparser.ConfigParser(interpolation=None)
    text = path.read_text(encoding="utf-8")
    require("/" not in text and "\\" not in text and ".nup" not in text.lower(), "安装模板含私人路径")
    ini.read_string(text)
    require(not ini.defaults() and set(ini.sections()) == {"system", "fs", "am", "gfx", "xc2",
            "nvn", "ps5", "media", "threads", "upscale", "audio"}, "安装模板出现额外配置节或缺项")
    require(dict(ini["fs"]) == {"require_nup": "true"} and ini["system"].get("language") == "auto",
            "安装模板必须自动选区且不能指定存档或游戏路径")
    require(all(ini["ps5"].get(k) == v for k, v in (("debug_log", "true"), ("detailed_log", "false"),
            ("framegen", "0"), ("fps_hud_pos", "0"), ("compact_hud", "true"), ("button_layout", "2"))),
            "安装模板的日志、按键或帧生成默认值有误")
    require(dict(ini["upscale"]) == {"mode": "fsr1", "sharpness": "0.8"} and
            dict(ini["audio"]) == {"volume": "1.0"}, "默认锐度或音量有误")
    for section in ini.sections():
        for key in ini[section]:
            require(key != "show_boot_credit", "模板不得控制作者声明")
            require(not key.startswith(("bench", "probe", "test_", "trace", "shader_cache", "pipeline_")),
                    "模板含测试开关或缓存定位")


def source_check(history=False):
    items = {}
    current = set()
    for name, mode, digest, old in entries(history):
        require(mode in (b"100644", b"100755") and valid_name(name), f"不在源码清单内的路径或类型 {name}")
        if not old:
            current.add(name)
        items.setdefault((name, digest), old)
    require(set((TEMPLATE, FONT, *NOTICES)).issubset(current), "缺少安装模板、菜单字体或来源文件")
    if history:
        require(git("rev-parse", "--is-shallow-repository").strip() == b"false", "浅克隆无法完成历史检查")
    with subprocess.Popen(["git", "cat-file", "--batch"], cwd=ROOT,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        try:
            for (name, digest), old in items.items():
                proc.stdin.write(digest + b"\n")
                proc.stdin.flush()
                got, kind, size = proc.stdout.readline().split()
                require(got == digest and kind == b"blob", "Git 对象类型异常")
                limit = (8 if name == FONT else 2) << 20
                require(int(size) <= limit, f"超出源码体积限制 {name}")
                data = proc.stdout.read(int(size))
                require(len(data) == int(size) and proc.stdout.read(1) == b"\n", "Git 对象读取不完整")
                check_data(name, data, old)
        finally:
            proc.stdin.close()
            if sys.exc_info()[0] is not None:
                proc.kill()
        require(proc.wait() == 0, "读取 Git 对象失败")
    template_check(ROOT / TEMPLATE)
    print(f"源码检查通过，暂存区 {len(current)} 个文件，核对 {len(items)} 个文件版本，含可达历史 {int(history)}")


def sha(path):
    require(not path.is_symlink() and path.is_file(), f"缺少文件或存在链接 {path.name}")
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def expected_files(link, compiler):
    for name, digest in NOTICE_HASHES.items():
        require(sha(ROOT / name) == digest, f"缺少经核对的第三方声明 {name}")
    result = {name: ROOT / name for name in NOTICES}
    result["xc2ns2.ini"] = ROOT / TEMPLATE
    result.update({name: link / name for name in LINK_NOTICES})
    result["ZSTD-LICENSE.txt"] = compiler / "ZSTD-LICENSE.txt"
    return result


def update_check(folder, program_hash, link, compiler):
    # 限定为已有安装的更新包，安装目录中的图标、背景、系统组件和个人缓存都不会被复制。
    require(not folder.is_symlink() and folder.is_dir(), "需要独立的更新包目录")
    require(re.fullmatch(r"[a-f0-9]{64}", program_hash), "需要刚刚封装所得的程序摘要")
    template_check(ROOT / TEMPLATE)
    expected = expected_files(link, compiler)
    permitted = {"eboot.bin", "licenses", *expected}
    remaining = set(permitted)
    for dirname in (folder, folder / "licenses"):
        require(dirname.is_dir() and not dirname.is_symlink(), "缺少许可目录或发现目录链接")
        for item in dirname.iterdir():
            key = item.relative_to(folder).as_posix()
            require(key in remaining and not item.is_symlink(), f"更新包出现额外文件或链接 {key}")
            remaining.remove(key)
            if key == "licenses":
                continue
            require(item.is_file() and item.stat().st_nlink == 1 and item.stat().st_size,
                    f"更新包文件类型或长度不符 {key}")
            reference = program_hash if key == "eboot.bin" else sha(expected[key])
            require(sha(item) == reference, f"与本次封装结果、模板或声明不一致 {key}")
    require(not remaining, f"更新包缺项 {sorted(remaining)}")
    print(f"更新目录通过，{len(permitted)-1} 个文件，程序 {(folder/'eboot.bin').stat().st_size} 字节")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--history", action="store_true", help="连同本地可达分支和标签扫描")
    parser.add_argument("--update", type=Path, help="复查独立更新包，须同时提供程序摘要、链接目录和编译器目录")
    parser.add_argument("--sha256")
    parser.add_argument("--link", type=Path)
    parser.add_argument("--compiler", type=Path)
    args = parser.parse_args()
    if args.update is not None:
        if not (args.link and args.compiler and args.sha256):
            parser.error("请提供 --sha256、--link 和 --compiler")
        update_check(args.update, args.sha256, args.link, args.compiler)
    if args.history or args.update is None:
        source_check(args.history)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, configparser.Error, subprocess.SubprocessError) as error:
        sys.exit(f"检查未通过，{error}")

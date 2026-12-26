#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在新的本地 main 建立已提交源码的快照。既不修改开发历史，也不设置远端。"""
import argparse
import os
from pathlib import Path
import re
import subprocess as sp
import sys

from check_release import FONT, ROOT, check_data, require, source_check, valid_name

NAME = "XC2 NS2 PS5 contributors"
CONTACT = "source@xc2-ns2-ps5.invalid"
# 不打印命中内容，避免潜在敏感信息进入诊断输出。
RULES = {
    "私有路径": rb"(?:\b[a-z]:[/\\]|/h[o]me/|/mnt/[a-z]/|/U[s]ers/|/V[o]lumes/|\.codex[/\\])",
    "设备标识": rb"\b(?:(?:[a-f0-9]{2}:){5}[a-f0-9]{2}|[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12})\b",
    "局域网地址": rb"(?<![.\d])(?:192\.168|10\.\d{1,3}|172\.(?:1[6-9]|2\d|3[01]))\.\d{1,3}\.\d{1,3}(?![.\d])",
    "授权信息": (rb"(?:\w+://[^\s/@:]+:[^\s@]+@|gh[pousr]_[a-z0-9]{27,}|github_pat_[a-z0-9_]{20,}|"
               rb"AKIA[A-Z0-9]{16}|-----BEGIN [^-\n]*PRIVATE KEY-----|sk-[a-z0-9_-]{33,}|"
               rb"\b(?:token|secret|password|passwd|api_key)\s*[:=]\s*[\x22\x27]?[\w+/\-_.]{10,})"),
    "私人链接": rb"(?:pan\.baidu\.com|pan\.quark\.cn/|magnet:\?|\.baiduyun\.|xc2-private-\d+)",
    "存档标识": rb"(?<![0-9a-f])0100000[0-9a-f]{25}(?![0-9a-f])",
}
PATTERNS = [(name, re.compile(p, re.I)) for name, p in RULES.items()]
EMAIL = re.compile(rb"[a-z0-9_+\-.]+@[a-z0-9_\-.]+\.[a-z]{2,}", re.I)


def git(where, *args, data=None):
    return sp.check_output(["git", "-C", str(where), *args], input=data)


def scan(label, data):
    if label == FONT:
        return
    for name, pattern in PATTERNS:
        require(not pattern.search(data), f"{label} 含疑似{name}")
    # 合集内保留第三方的公开版权联系方式，文件摘要由 check_release 校验。
    if label != "licenses/ThirdParty.txt":
        require(b"git-lfs." + b"github.com/spec/" not in data, "不接受隐式的 Git LFS 外部文件")
        for found in EMAIL.findall(data):
            require(found == CONTACT.encode() or found.endswith(b"@users.noreply.github.com"),
                    f"{label} 含待核对的邮箱")


def records(repo, tree):
    seen = set()
    for entry in git(repo, "ls-tree", "-r", "-z", tree).split(b"\0")[:-1]:
        info, raw = entry.split(b"\t", 1)
        mode, kind, oid = info.split()
        name = raw.decode("utf-8")
        require(valid_name(name) and kind == b"blob" and mode in (b"100644", b"100755"),
                "源码含非普通文件或非白名单路径")
        require(name.casefold() not in seen and ":" not in name, "路径冲突")
        seen.add(name.casefold())
        yield name, mode, oid


def check_tree(repo, ref="HEAD", dest=None):
    paths = []
    with sp.Popen(["git", "-C", str(repo), "cat-file", "--batch"], stdin=sp.PIPE, stdout=sp.PIPE) as p:
        try:
            for name, mode, oid in records(repo, ref):
                p.stdin.write(oid + b"\n")
                p.stdin.flush()
                got, kind, size = p.stdout.readline().split()
                require(got == oid and kind == b"blob" and int(size) <= (8 if name == FONT else 2) << 20,
                        "源码对象异常")
                data = p.stdout.read(int(size))
                require(len(data) == int(size) and p.stdout.read(1) == b"\n", "Git 文件读取失败")
                check_data(name, data, False)
                scan(name, data)
                paths.append(name)
                if dest:
                    out = dest / name
                    out.parent.mkdir(parents=True, exist_ok=True)
                    with out.open("xb") as f:
                        f.write(data)
                    if mode == b"100755":
                        out.chmod(0o755)
        finally:
            p.stdin.close()
            if sys.exc_info()[0] is not None:
                p.kill()
        require(p.wait() == 0, "读取 Git 文件失败")
    return paths


def audit(repo, origin=None):
    require(git(repo, "branch", "--show-current").strip() == b"main", "公开候选必须来自 main")
    if origin is None:
        require(not git(repo, "remote").strip(), "本机导出候选不允许预设远端")
    else:
        require(re.fullmatch(r"(?:git@" + r"github\.com:|https://github\.com/)[\w.-]+/[\w.-]+\.git", origin),
                "请明确指定不含个人凭据的 GitHub 仓库地址")
        require(git(repo, "remote").splitlines() == [b"origin"], "发布仓库只允许单一 origin")
        for push in ([], ["--push"]):
            require(git(repo, "remote", "get-url", *push, "--all", "origin").splitlines() == [origin.encode()],
                    "仓库拉取或推送地址与指定地址不符")
    require(not git(repo, "status", "--porcelain", "--untracked-files=all", "--ignored=matching"),
            "候选目录残留未提交或被忽略的文件")
    ids = git(repo, "log", "--all", "--format=%ae%n%ce").splitlines()
    require(ids and all(i == CONTACT.encode() or i.endswith(b"@users.noreply.github.com") for i in ids),
            "公开历史含非匿名提交身份")
    scan("提交说明", git(repo, "log", "--all", "--format=%B"))
    for ref in git(repo, "rev-list", "--all").splitlines():
        check_tree(repo, ref.decode("ascii"))
    return git(repo, "rev-parse", "HEAD^{tree}").strip()


def snapshot(dest, version):
    require(re.fullmatch(r"v\d+\.\d+\.\d+(?:-beta\.\d+)?", version), "版本号格式不符")
    require(not dest.is_symlink() and not dest.exists(), "输出目录须为仓库外新路径")
    dest = dest.resolve()
    require(not dest.is_relative_to(ROOT), "禁止导出到开发仓库内")
    require(not git(ROOT, "status", "--porcelain", "--untracked-files=all"), "开发树有未提交内容")
    require(not any(k in os.environ for k in ("GIT_DIR", "GIT_INDEX_FILE", "GIT_WORK_TREE",
              "GIT_OBJECT_DIRECTORY", "GIT_ALTERNATE_OBJECT_DIRECTORIES")), "请使用独立 Git 环境")
    expected = git(ROOT, "rev-parse", "HEAD^{tree}").strip()
    check_tree(ROOT, expected.decode())
    dest.mkdir()
    paths = check_tree(ROOT, expected.decode(), dest)
    git(dest, "init", "--quiet", "--initial-branch=main", "--template=")
    for k, v in (("user.name", NAME), ("user.email", CONTACT), ("core.autocrlf", "false")):
        git(dest, "config", "--local", k, v)
    git(dest, "--literal-pathspecs", "add", "-f", "--pathspec-from-file=-", "--pathspec-file-nul",
        data=b"".join(n.encode() + b"\0" for n in paths))
    require(git(dest, "write-tree").strip() == expected, "快照与已验收源码树不符")
    identity = {f"GIT_{role}_{key}": val for role in ("AUTHOR", "COMMITTER")
                for key, val in (("NAME", NAME), ("EMAIL", CONTACT))}
    sp.run(["git", "-C", str(dest), "commit", "-q", "-m", f"准备 {version} 独立原包版公开候选源码",
            "-m", "包含主机端生成器、界面、渲染、测试、安装脚本及上游声明。请自备兼容原包。"],
           check=True, env={**os.environ, **identity})
    require(git(dest, "rev-list", "--all", "--count").strip() == b"1" and audit(dest) == expected,
            "候选历史或源码树不符合预期")
    print("本地 main 已核对", len(paths), "个文件，树", expected.decode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--export", type=Path)
    mode.add_argument("--audit", action="store_true")
    mode.add_argument("--scan", action="store_true")
    parser.add_argument("--version", default="v0.1.0-beta.1")
    parser.add_argument("--origin", help="可选，仅用于复查已公开仓库的确切远端")
    args = parser.parse_args()
    if args.origin and not args.audit:
        parser.error("--origin 只可与 --audit 一起使用")
    source_check(True)
    if args.export:
        snapshot(args.export, args.version)
    elif args.audit:
        print("公开候选历史及文件核对通过", audit(ROOT, args.origin).decode())
    else:
        print("当前提交通过敏感信息检查", len(check_tree(ROOT)))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, sp.CalledProcessError) as e:
        sys.exit(f"公开检查失败，{e}")

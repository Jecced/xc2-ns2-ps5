# 构建主机独立版 / Building the standalone runtime

## 准备

只安装程序的玩家不需要开发电脑。以下步骤用于编译公开源码。构建过程不读取游戏包、存档、已安装的程序或玩家的着色器。请使用区分大小写的 Linux 文件系统，源目录和输出路径不要含空格。

1. 安装 Git、tar、Python 3.10+ 和 pyelftools、CMake、Ninja、NASM、g++、Clang/LLVM 和 LLD 18、zlib 开发包、glslc、glslangValidator、spirv-val。使用 Bash 5。
2. 根据 [来源表](SOURCES.md) 在同一个外部目录分别克隆 `xc2-ns2-recomp` 和 `xc3n2-ps5-recomp`，保留 [清单](engine/stage.py) 指定的 Git 提交。构建仅从指定提交导出白名单源码。
3. 单独准备 [Savage Wind](https://github.com/bizkut/SavageWindRecomp/tree/9abe0fb672ad3394cef85037640ef05edefb1183) 的开源工具链及目标静态库。设置 `SW_SOURCE`，保留该固定提交。按[依赖清单](tools/build_inputs.py)准备 LLVM/Clang 18.1.8 的宿主工具、头文件及目标库，Capstone 5.0.9 的头和库，以及 shaderc、开源 ps5-payload-sdk、RADV 和 MihawkGen。默认路径见[构建脚本](tools/build-beta.sh)。本项目不提供这些预编译工具，不需要其他游戏或其编译产物。
4. 将 `XC_QEMU_PAUTH` 指向 QEMU 9.2.0 中的 pauth_helper.c，将 `XC_ZSTD_ARCHIVE` 指向 Zstandard 1.5.7 源码归档。具体版本及摘要见[预检](tools/build_inputs.py)。可选设置 `BC7ENC_ROOT` 以及 `XC_MEDIA_MIRROR`，后者是包含 ogg 和 vorbis 两个 Git 仓库的父目录。没有本地副本时，相关步骤需要访问上游。
5. 使用默认的正式构建开关，不传入实验参数。先检查依赖，再指定仓库外一个尚不存在的输出目录。请为每次构建更换输出目录。

```bash
bash tools/build-beta.sh "$REFS" --check
bash tools/build-beta.sh "$REFS" "$OUT"
```

预检可同时列出缺失项。构建会从固定平台源码生成启动对象、导入描述和运行库，核对运行库摘要，再编译与链接。通过检查后，初装和更新包位于 `$OUT/release/`。复查可运行 `python3 -B tools/package_beta.py "$OUT" "$OUT/release" --check`。不要发布完整构建目录。它包含中间文件、依赖和调试资料。

## English

Use a clean checkout on a case-sensitive Linux filesystem, Bash 5 and Python 3.10+ with pyelftools. Install the host tools listed above. Place the two Git repositories named in [stage.py](engine/stage.py) under `REFS` at the pinned revisions. Prepare the external open-source toolchain under `SW_SOURCE` using the pinned Savage Wind sources. Its host tools and target libraries must already exist. See [the preflight](tools/build_inputs.py) for exact paths, revisions and checksums, and [the driver](tools/build-beta.sh) for variable overrides.

Set `XC_QEMU_PAUTH` and `XC_ZSTD_ARCHIVE` to the required QEMU source file and Zstandard archive. Optionally point `BC7ENC_ROOT` and `XC_MEDIA_MIRROR` at local dependencies. Run the two commands above with a new output directory outside every checkout. No game data, personal caches, commercial library or prior installation is used. The two binary archives are in `$OUT/release/`. Recheck them with the command above. Keep the build tree private. See [the release checklist](RELEASE.md) for what can be staged.

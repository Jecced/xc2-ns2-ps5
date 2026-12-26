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

## 固定工具链来源 / Pinned toolchain sources

实际构建分为宿主工具和 PS5 目标库两层。固定上游版本以 [ps5/deps.lock](https://github.com/bizkut/SavageWindRecomp/blob/9abe0fb672ad3394cef85037640ef05edefb1183/ps5/deps.lock) 和 [来源记录](https://github.com/bizkut/SavageWindRecomp/blob/9abe0fb672ad3394cef85037640ef05edefb1183/ps5/release/SOURCE.txt) 为依据。本项目只取所需组件。下表给出目标库源码与构建脚本，完整的上游游戏构建步骤无需执行。

The table lists public inputs for the host tools and target libraries. Use the specified revisions. You only need these components and their dependencies. Do not copy another game's installation into the build tree.

| 组件 / Component | 来源和构建入口 / Source and recipe |
| --- | --- |
| SDK | [v0.42 的源码](https://github.com/ps5-payload-dev/sdk/tree/4eb701204fc3f8d31e84cf8ca272974e2be9c867) 和 [平台层](https://github.com/bizkut/ps5-forever-sdk/tree/fdb2763789a50a4fcc9a98dcae13f5e336c6a1ee)。按锁文件放在 `SW_SOURCE` 的同级目录 `forever/PS5_PayloadSDK`，使用 [setup-deps.sh](https://github.com/bizkut/SavageWindRecomp/blob/9abe0fb672ad3394cef85037640ef05edefb1183/ps5/tools/setup-deps.sh)。保留可核验的 Git 对象 |
| Mesa RADV | [Mesa](https://github.com/bizkut/ps5-forever-mesa/tree/f10c4bac9b71c45a4c794ecc3c227eb6f6a56361) 加 [构建说明及三个补丁](https://github.com/bizkut/ps5-forever/tree/a5f0b29e31153afa13d6462481fb651cfaac650a/ps5/radv)、[交叉编译参数](https://github.com/bizkut/ps5-forever-vulkan/tree/2cf759774168c9f99e9af1b1d87934fb98d8229e) 和 [路径处理](https://github.com/bizkut/SavageWindRecomp/blob/9abe0fb672ad3394cef85037640ef05edefb1183/ps5/tools/meson-radv.sh)。校验 `libvulkan_radeon.ps5.a` |
| 编译器 / Compiler | [LLVM 和 Clang 18.1.8 构建脚本](https://github.com/bizkut/SavageWindRecomp/blob/9abe0fb672ad3394cef85037640ef05edefb1183/ps5/tools/build-llvm-ps5.sh)。另需 [compiler-rt](https://github.com/llvm/llvm-project/tree/llvmorg-18.1.3/compiler-rt)，本次宿主机为 Ubuntu 的 `libclang-rt-18-dev` 版本 `1:18.1.3-1ubuntu1` |
| 编译依赖 / Compiler libraries | [Capstone](https://github.com/bizkut/SavageWindRecomp/blob/9abe0fb672ad3394cef85037640ef05edefb1183/ps5/tools/build-capstone-ps5.sh) 取 5.0.9 源码发行版。[shaderc](https://github.com/bizkut/SavageWindRecomp/blob/9abe0fb672ad3394cef85037640ef05edefb1183/ps5/tools/build-shaderc.sh) 取 v2026.3 和其 DEPS 指定的三个依赖 |
| 其他输入 / Other inputs | [QEMU 9.2.0 源文件](https://github.com/qemu/qemu/blob/v9.2.0/target/arm/tcg/pauth_helper.c)、[Zstandard 1.5.7 标签归档](https://github.com/facebook/zstd/archive/refs/tags/v1.5.7.tar.gz)、[MihawkGen 的 framegen 源码](https://github.com/mihawk-99/PS5_MihawkGen/tree/c57232a9f16bcb6df5fe07c9bb631518f2b1cc0e/framegen)。`MIHAWK_ROOT` 指向含 framegen 的父目录，不使用模型文件 |

## 回归测试 / Local regression

```bash
bash tools/check-beta.sh "$OUT" "$NEW_TEST_DIR"
```

设置 `XC_TEST_SHADERS=1` 可同时检测着色器条件输出。该测试需要 Linux 宿主的 `libshaderc.so.1`、`spirv-opt` 和 `spirv-val`。它从合成指令开始，经过正式转换和编译，再检查实际写入的六组深度值，不读取原包或截图。

Set `XC_TEST_SHADERS=1` to test shader predicates with host `libshaderc.so.1`, `spirv-opt` and `spirv-val`. The test compiles synthetic fragment programs and checks six depth results without game data.

可选的 Vulkan 回退测试还需要可用的宿主 Vulkan 驱动。设置 `XC_TEST_VULKAN=1`、`MIHAWK_ROOT` 和 `VK_INCLUDE` 即可。检查程序仅在电脑运行，不连接主机。链接图和静态库抽取记录包含本机路径，留在构建目录。可公开的 `linked-libraries.tsv` 只含最终链接图中的库名、成员名计数以及摘要。静态库中同名成员只计一次，直接输入的对象及早期合并对象不在此表内。署名和对应源码另按 [来源表](SOURCES.md) 核对。

For the optional host Vulkan fallback test, set `XC_TEST_VULKAN=1`, `MIHAWK_ROOT` and `VK_INCLUDE`. The suite runs locally without a console or a game. Keep raw maps private. The sanitized TSV lists archive names, distinct member name counts and hashes from the final link only. Earlier combined inputs and loose objects are covered separately in [SOURCES.md](SOURCES.md).

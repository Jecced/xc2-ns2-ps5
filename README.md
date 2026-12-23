# xc2-ns2-ps5

基于 xc2-ns2-recomp 的 PS5 运行时移植。直接编译上游 XC2 增强版的 nxrt、NVN、启动器和专用模块，配合 XC3 PS5 平台代码与 Savage Wind 的通用渲染组件。PS5 11.60 已完成四轮无窗口组件自测，详见[验收目标](ACCEPTANCE.md)和[验证记录](VALIDATION.md)。完整标题的验证进展单独记录。仓库不提供游戏文件、个人模块、密钥或安装包。与任天堂、MONOLITHSOFT 和索尼无隶属关系。

[开发计划与版本识别](PLAN.md) · [第 1–29 批迁移对照](PORTS.md) · [来源与依赖](SOURCES.md) · [测试报告](VALIDATION.md)

## 真机状态

第 40 至 58 批已接入增强版 3.0.1 原始 `.nup`，第 59 至 62 批增加[可选分块包](XC2PACK.md)。PS5 11.60 禁用目录回退，日志确认分块包的本体、七组追加内容和 1440p 到 4K 的时域合成。首次生成分块版启动缓存时约 9.24 秒开始 3D 合成。当前使用独立测试存档，实际进档与切区仍待验证。详见[实测记录](VALIDATION.md)。

### 分块包模式

第 59 批起可在电脑上将自备原包转换为单个 `input.xc2pack`，主归档每 256 KiB 独立解码。转换时保留原始 NUP，无需展开游戏目录。分块包和原包任选其一即可。两者同时存在时优先使用分块包，文件损坏会报错。详见[生成、切换与实测方法](XC2PACK.md)。

分块包使用独立的同名缓存。主归档不需要后台解压预热或临时定位文件。其余压缩资源和按键图集沿用下述启动缓存机制。分块模式下的 `require_nup = true` 同样禁止回退到散文件。

### 原包模式

将自备的完整单文件原包放在可写根目录下，内置存储路径为 `/data/xc2-ns2-ps5/input.nup`。程序、着色器缓存、配置、日志和存档继续单独管理。只读挂载原包，不会创建完整资源树。首次验证时在现有配置的 `[fs]` 节中加入 `require_nup = true`，使用独立测试存档目录。缺包时拒绝从目录版启动。原包本身损坏时不会改用目录中的数据。

资源按需读取。未压缩文件直接定位，单帧 Zstd 文件首次向后远距离跳读需要解压至目标位置。前台解码每约 16 MiB 设置一个定位点，解码表只在进程内保留。音频优先用最多 64 MiB 内存保存历史窗口，四组历史窗口临时文件合计上限 4 GiB，进程退出后释放。临时空间不足时仍可从已有定位点或帧头重新读取，耗时可能增加。原包内的七组追加内容随包枚举。其他版本、分卷和独立外部追加包尚未验证。

如需切回原包，退出应用，将分块包改为其他文件名，确认 `input.nup` 仍在原位。只有旧目录完整时才可切回目录版。

### 按键特征与启动预热

PS5 首次读取五张图集后会在原包同目录写入 `input.nup.prompts-v1.cache`。这个 272 字节的文件只含版本、归档标识、12 项识别摘要及校验值。缓存命中后跳过按键图集扫描，继续在运行时生成 PS 图标。若缓存缺失、版本错误、内容损坏或原包目录中的 `bf2.arh`、`bf2.ard` 摘要变化，程序按原路径读取图集并尝试重建。写入失败仍可显示按键。目录版沿用原匹配逻辑。

如需首启前生成，可在完成引擎构建的 Linux 环境运行 `bash tools/prompt-cache.sh "$work" "$XC_EXEFS"`，其中 `XC_EXEFS` 指向原包。脚本末行输出缓存文件路径。部署时将它放在主机的 `input.nup` 旁边。平时更新程序无需重做缓存。

### 启动读取缓存

程序在原包同目录自动管理 `input.nup.boot-v1.cache`。首次启动收集前 2,700 次画面回调中实际读取的压缩资源片段，最多 192 MiB 数据和 32,768 条记录。这个文件含本地游戏数据，留在自己的设备上。写入期间使用 `.partial` 临时文件，完整写入后再替换旧版。启动日志出现 `startup cache records=` 和 `saved=1` 表示缓存已生成。提前退出可能使下次启动重新采集。

命中时日志显示 `startup cache ready`。程序核对归档标识、条目版本、请求范围和摘要，未命中时回到原包读取。主资源、音频、追加内容和其他资源分别使用独立读取器。每组缓存八个 64 KiB 数据页来合并相邻小读。第 58 批起，16 KiB 以内的小请求按完整页持久化，尾页截到文件末尾，跨页请求分别校验。大请求仍按实际范围缓存。第 57 批旧缓存会自动重建一次，以后格式和资源版本一致即可复用。

七个程序模块注册后，首次建缓存时后台预热主归档到最多 3840 MiB。缓存命中后，后台按主归档大小和解码窗口选择定位点间隔，定位点的历史数据最多占用 256 MiB 内存，避免顺序扫描时大量写临时文件。前台读取可以抢占后台任务，并在访问过的区间补充约 16 MiB 间隔的定位点。首次访问未缓存区间时可能需要从更远的定位点开始解码。可在 `[fs]` 节设置 `startup_cache = false` 关闭启动读取缓存，或设置 `archive_warmup = false` 关闭后台预热。两项相互独立，均默认开启。

第 39 批在 PS5 11.60 上使用 2560×1440 内部渲染、3840×2160 输出。玩家确认 3D 背景、音乐、界面、振动和 PS 面键及肩键提示正常。启动选项已成功写入，剧情进度的保存和读回仍待实测。详见[实测记录](VALIDATION.md)。

[1440p 真机配置片段](examples/1440p-4k.ini.example) 来自第 39 批重启后的回读。备份现有配置后按节合并需要的键，保留原本的存档、游戏、语言与缓存路径。`[am] resolution` 是来宾显示设置，实际内部尺寸由 `[xc2]` 控制，输出尺寸由 `[gfx]` 控制。片段开启调试与帧率显示，`framegen = 0` 时不生成额外帧。

## 第三十至三十二批

完成下方引擎构建后，可用自备的增强版 3.0.1 Program 1 与预加载缓存核验个人构建。所有输出放在仓库外的新目录。测试环境为 Linux、Python 3.13、capstone 5.0.9、lz4 4.4.5、pyelftools 0.33 和 zstandard 0.26.0。需要 Git、patch、PS5_PAYLOAD_SDK 和引擎所用工具链。

将 `XC_EXEFS` 指向原始 `.nup` 的绝对路径或 Program 1 的 exefs 目录。原包构建要求 Linux 或 WSL2 支持 memfd 和 /proc，按需将程序模块送到匿名内存描述符，退出后释放。无需预先展开 ExeFS 或 RomFS。`XC_CACHE` 指向含 spirv.preload.pack 与 spirv/results.tsv 的 shader_cache 目录。`SW_SOURCE` 指向 Savage Wind 本地参考源码，`RADV_ARCHIVE` 指向固定版本静态库，`TITLE_BUILD` 指向含 obj/app_crt.o 和 stubs 的控制台构建目录。沿用引擎构建中的 `work`，激活上述 Python 环境后执行。

```bash
private=$(mktemp -d "$HOME/xc2-build-XXXXXXXX")
python3 -B engine/lift_modules.py ../xc2-ps5-references/xc2-ns2-recomp "$XC_EXEFS" "$private/modules" --jobs 8
export XC_CONFIG="$private/modules/tool/third_party/fefw-recomp/recomp/games/xc2ns2/config.py"
bash engine/link_title.sh "$work" "$private/modules" "$private/title"
```

输出的 xc2.elf 是用于检查的本地链接文件，仍需平台打包。不要发布个人模块、缓存、游戏数据、生成的代码或成品。

## 第二十至二十九批

本轮已完成本地组件验证和独立复编。`005` 是无窗口自测程序，尚未在 PS5 上运行。前四轮回执对应旧版本。

- 默认存档在可写根目录的 `save` 子目录。保留显式路径，默认最近 5 份和按天保留 7 天。事务恢复失败会保留标记和工作文件，排查时请先备份整个目录。
- 单次基础帧取图最多等待 250 毫秒，槽位围栏最多等待 2 秒。已有心跳后连续 6 秒未更新，监控线程尝试写入 `logs/ps5_gpu_hang.log`。超时本身不能证明 GPU 故障。
- 调试日志通过独立线程写入。P50、P95、P99 和 1% Low 基于最近最多 240 个真实帧间隔。1% Low 取最慢 1% 间隔的平均值再换算 FPS。`avg_ms` 为各阶段每秒累计时间增量除以同期真实帧数，阶段可能重叠，首个采样窗口没有可用差值。
- 首次加载补帧后端时继续提交基础帧。加载失败间隔 5 秒重试。没有额外交换链图像时跳过生成计算。相邻有效投影矩阵的观察方向变化超过 45° 时清除历史，缺少相机数据时依赖事件、暂停、分辨率和上采样重置信号。
- HUD 分离成功时按输出尺寸合成。4K 下比原有四张 1440p 工作图多约 81 MiB 的 RGBA8 像素存储，另计对齐和后端资源。需测量带宽和实际显存占用。
- 普通菜单退出前请求写回管线缓存和待写日志。紧急退出不等待驱动。自动预热用 1–4 个工作线程，可用 `[nvn] prewarm_threads` 覆盖。

## 组件

| 目标 | 作用 |
| --- | --- |
| `libxc_engine.a` | 32 个 XC2 发布源文件、核心资料、nxrt、NVN、Vulkan、PS5 平台与手柄菜单 |
| `libxc_launcher.a` | 上游七模块入口，校验目录与模块 ABI，要求外部提供七个描述符及对应 ABI |
| `libxc_dav1d.a`、`libxc_vorbis.a` | AV1 与 Ogg/Vorbis 软解码 |
| `xc_pacing` | 真实帧优先的自适应调度、固定双倍请求、队列背压和统计 |
| `libxc_framegen.a` | 从两张输入画面生成中间图。支持 MihawkGen 与 LSFG Performance，默认关闭 |
| `libxc_runtime.a` | 双频触觉 PCM、帧时间窗口、按输入和 ABI 区分的缓存及安全文件替换 |

## 构建验证

使用 Linux 或 WSL2、支持 C++20 的编译器、CMake 3.20+、Ninja 和 Bash。命令从仓库根执行。首次只测核心逻辑，无需游戏、Vulkan 或 PS5。

```bash
bash tools/verify.sh core
```

构建 Vulkan 版本还需 glslc 和 Python 3。完整验证另需与[来源清单](SOURCES.md)一致的外部依赖。环境变量放在本地终端。`MIHAWK_ROOT` 指向固定提交的原始检出根目录（含 `framegen/include`、`framegen/src` 和 `framegen/models`）。`VK_INCLUDE` 指向含 `vulkan/vulkan.h` 的目录。本机回读测试需 Vulkan 加载器和具备计算队列、FP16、扩展存储图像格式、无格式写与空描述符支持的驱动。可用 Mesa lavapipe。只在有自己的合规缓存时设置 `LSFG_CACHE` 为其绝对路径。

```bash
bash tools/verify.sh host
```

PS5 构建另需外部 `PS5_PAYLOAD_SDK` 目录下的 prospero-clang++、LLVM 工具及固定的 RADV 头文件。`tools/verify.sh` 校验依赖、构建两个目标库、合并可重定位对象并检查内部符号。默认输出到 `build/ps5`。也可在任一模式后指定新的独立构建目录。切换工具链或平台时请用新目录。

```bash
bash tools/verify.sh ps5
```

## 编译引擎

按钮图集依赖 [bc7enc_rdo](SOURCES.md)。首次配置时自动下载固定版本，也可以设置 `BC7ENC_ROOT` 指向同版本源码。打包时保留链接目录的 `BC7ENC-LICENSE.txt`。

在 Linux 或 WSL 使用 Python 3.10+，沿用上面的三个依赖变量。把 [来源清单](SOURCES.md) 中的 xc2-ns2-recomp 和 xc3n2-ps5-recomp 放入同级 xc2-ps5-references。确保克隆包含固定提交。选一个全新的 Linux 工作目录。初次执行会下载固定版本 Ogg 与 Vorbis，可按 [media.sh](engine/media.sh) 预置干净克隆。

```bash
work="$HOME/build/xc2-local"
bash engine/build.sh ../xc2-ps5-references "$work"
```

默认检查可重定位链接、渲染调用和外部游戏符号。若本机已有 PS5 图形导入库，把 `AGC_IMPORTS` 设为含 libSceAgc.so 和 libSceAgcDriver.so 的绝对路径。可选项 `CLANG_BUILTINS` 和 `RADV_ARCHIVE` 分别指定 Clang 18 内建库和 RADV 静态库。构建脚本会额外执行严格共享链接，结果在 `$work/bin/xc2-runtime.so`。这是供链接核验的共享对象，没有应用程序入口。禁止将其重命名为 eboot.bin。外部应用需要使用启动器、运行时、平台依赖以及对应的个人模块完成最终链接。

完成引擎构建后，自测样本使用 FFmpeg 的 libaom-av1 与 libvorbis 编码器生成。以下命令使用新测试编号，并仅在本机构建。也可在 Windows 执行 `python engine/fixture.py build/fixture.inc`，随后在 WSL 把 `XC_FIXTURE` 指向该文件。

```bash
bash engine/smoke.sh "$work" 005
```

自测程序只向对应的空测试目录 `/data/xc2-ns2-ps5/check-005/` 写入结果、合成缓存和测试配置。使用新的编号保留上次记录。它不运行游戏。验证范围详见 [真机记录](VALIDATION.md)。

## 运行时配置与限制

平台从可写目录中的 `xc2ns2.ini` 加载选项。程序组合键为映射后的 L + R + Plus 或 Minus + Plus。菜单持久化已经独立测试，手柄操作、出图和实际显示链仍待验证。

| 配置 | 取值 |
| --- | --- |
| `[ps5] framegen` | 0 关闭，1 MihawkGen，2 LSFG Performance。相应文件为工作目录的 network.fgw 或个人 lsfg_spirv.cache |
| `[ps5] adaptive` | 默认开启，按刷新率补到最高 60 帧。关闭后请求固定倍频，游戏帧率单独控制 |
| `[ps5] low_latency` | 默认开启，队列繁忙时更早放弃生成帧 |
| `[xc2] fps`、`native_res`、`res_class`、`native_w`、`native_h` | 游戏帧率及内部渲染尺寸，重启应用。独立于输出模式 |
| `[system] language` | 默认 zh-Hans，菜单提供自动和 11 个语言选项。沿用上游兼容清单，美式英语转为英式英语，拉美西班牙语转为西班牙语。切换后重启，实际游戏文本取决于资源和支持列表，语音另计 |
| `[audio] volume`、`[ps5] vibration` | 主音量 0 到 1，振动强度 0 到 100。测试按钮请求 180 毫秒振动。优先双频触觉，端口或输出失败回退双马达，重连后再试 |
| `[ps5] split_hud` | 默认打开。设置菜单、键盘和游戏暂停时停用生成，恢复后重置历史 |
| `[ps5] fps_hud_pos`、`show_frametime` | 位置 0 到 5，依次为关闭、左上、顶部居中、右上、左下、右下。帧时间默认显示 |
| `[ps5] debug_log` | 性能日志默认关闭。开启后每秒记录到 `logs/xc2-performance.log`，约 512 KiB 轮换，保留前一份。引擎启动和故障日志独立 |
| `[nvn] prewarm_boot` | 默认启用。重启后按历史记录排队预热。关闭时按当前使用的着色器调度 |

未显式配置时优先 3840×2160 输出，内部使用游戏动态分辨率，真实帧目标 60。支持 59.94 或 119.88 Hz 时调度目标为 59.94。底座模式推荐在菜单选择 1440p 并重启，或在 `[xc2]` 中设置 `native_res=2`、`res_class=2`、`native_w=2560`、`native_h=1440`，保留时域合成。旧版两个固定档位的模式 1 在运行时迁移到模式 2。2160p 档位使用 `res_class=1` 和 3840×2160 尺寸，尚未通过完整场景验证。自动选项清除强制档位。手持模式不使用底座档位。

首次验证建议关闭插帧，比较同场景固定和转动视角的真实帧与 P99，再分别测试两种算法。帧率栏里 Real、Gen、Rep 为成功提交的基础、生成和重复帧，Out 为三者之和。电视实际扫描帧率仍需独立测量。

插帧要求 SDR、相应交换链格式、双向传输、额外图像及最多三个飞行槽。优先从 HUD 绘制前捕获场景，按差异合成界面。取不到同一命令缓冲区的匹配场景时改用整帧，文字可能拖影。设备能力或文件不满足时保留基础帧。4K 16:9 下插帧工作尺寸固定为 1440p，独立于输出和游戏渲染尺寸。

管线缓存及预热记录使用 `.xc2-v1` 后缀，保留旧文件。校验设备、驱动、UUID、长度和 CRC，超过 512 MiB 或不兼容时从空缓存启动。菜单显示载入结果。驱动接受缓存仍可能需要编译新管线。启动时长以真机冷、热启动对照为准。

## 渲染器接口契约

详见 [generator.hpp](include/xc/generator.hpp) 和 [pacing.hpp](include/xc/pacing.hpp)。当前实现面向一个设备、一个串行送显线程。下列资源由调用方所有。

1. 传入固定的两张输入图和一张输出图，格式为 RGBA8 UNORM，尺寸等于 `Settings.workspace`。每帧把场景缩放到交替输入。MihawkGen 的输入为 `SHADER_READ_ONLY_OPTIMAL`，LSFG 输入及两者的输出为 `GENERAL`。调用方负责布局转换、跨队列同步及读写屏障。
2. `configure` 接收设备、设置、模型或缓存路径。MihawkGen 读取 `network.fgw`，LSFG 只读已验证格式的 v3 Performance 缓存。配置失败时继续显示真实帧。在没有未结算帧时切换。图像句柄与工作尺寸不变时可复用相同后端，实际场景尺寸在 `Sample.source` 单独上报。
3. 每次 `record` 传入单调纳秒时间、0–2 的空闲槽号和 0/1 交替的输入索引。剪辑跳变标记 `cut`，重复帧标记 `repeated`。相机切换、长停顿或来源尺寸改变会重置相邻帧历史。固定双倍模式的基础限速由宿主执行，自适应模式不强制降到 30。
4. `record` 返回 true 表示录制了生成图。false 仍可能录制历史更新，命令缓冲区应正常提交。调用方先显示插值图再显示真实帧，按实际接受结果调用一次 `finish`。输入帧因 GPU 提交失败而无效时报告失败。使用 `gpu_time` 前先确认对应槽位栅栏已完成。设备释放前调用 `shutdown`。
5. 队列忙时优先真实帧。`Counts.out()` 合计真实、生成和重复提交。模型、RGB 输入和 UI 叠加不由调度器管理。即使补帧请求充分，也不能保证实际显示 60 FPS。

## 文件和触觉接口

[运行时接口](include/xc/runtime.hpp) 中的缓存头只用于可信本地数据，CRC 仅检测意外损坏。调用方生成兼容性标识，缓存未命中时自行重建。`WriteResult::replaced` 代表已替换但目录同步未确认，检查状态后再决定后续处理。普通文件替换遇到 `.writing` 会拒绝覆盖。缓存快照使用独立临时名，调用方需串行保存。触觉接口输出 48 kHz 双声道 PCM，实际设备端口由上层管理。

## 维护

`main` 留作验证节点，`dev` 用于后续开发。提交时显式选文件。只读参考与本仓库分离，外置依赖不纳入 Git。公开发布前需复核许可证、贡献者信息和提交历史。本项目新增代码按 GPL-3.0-or-later 提供。

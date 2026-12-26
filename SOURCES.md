# 来源与边界

2026-12-23 核验。四份独立浅克隆位于同级 xc2-ps5-references。第二阶段起直接编译 XC2 增强版运行时和 XC3 PS5 平台源码。按固定提交导出到构建目录，不改动原克隆。普通版 XC2 与 FEFW PS5 只做对照。

| 项目 | 固定版本 | 对照点 |
| --- | --- | --- |
| [XC2 增强版](https://github.com/weile10000/xc2-ns2-recomp/tree/1e1c3e2264b5ec66dbea72978fe20acb41ade0e0) | 1e1c3e2 | v0.5.1。nvn_present.cpp 有 HUD 前取样入口，需核对实际是否捕获成功 |
| [XC2 普通版 PS5](https://github.com/Nikoru14/xc2-recomp-ps5/tree/57b7f1608bddef7634b0af38c0ccba8c757acfd0) | 57b7f16 | 13.59 的性能报告，不能推断 11.60 或增强版表现 |
| [XC3 增强版 PS5](https://github.com/Cloudiny/xc3n2-ps5-recomp/tree/3ae0941783fcdae24b4ab4eeb5479ac116e10729) | 3ae0941 | ps5/xc3n2_stubs_ps5.cpp 中 framegen_running 返回 false |
| [FEFW PS5](https://github.com/Cloudiny/fefw-ps5-recomp/tree/b4ce2e5b9f3c572e38461162615d3009fad47d26) | b4ce2e5 | ps5/fefw_stubs_ps5.cpp 同样关闭帧生成 |

## 组件来源

引擎源清单由 [stage.py](engine/stage.py) 固定。XC2 的 nxrt、dav1d 及专用模块来自 XC2 增强版。XC3 提供 PS5 平台、Volk、ImGui、zstd 等依赖，保留其上游许可文件。桌面平台差异由 [adapt.py](engine/adapt.py) 和 [图形适配](engine/render.py) 生成。上游 XC3 的帧生成占位接口由新增的 Vulkan 送显逻辑补充。

音频依赖为 [Ogg 1.3.5](https://github.com/xiph/ogg/tree/e1774cd77f471443541596e09078e78fdc342e4f) 与 [Vorbis 1.3.7](https://github.com/xiph/vorbis/tree/0657aee69dec8508a0011f47f3b69d7538e9d262)，各自的 COPYING 随外部克隆保留。严格共享链接另使用本机的 LLVM 18 内建库、PS5 平台库、RADV 和系统导入声明。共享链接产物用于本地诊断。公开分发前仍需审查各依赖的分发许可、对应源码和声明。

本仓库新增组件按 GPL-3.0-or-later 提供，保留各文件原声明。参见 [GPL 全文](LICENSE) 和 [Savage Wind MIT 声明](licenses/SavageWind-MIT.txt)。

- 本地 Savage Wind `v0.2.1-r29`，提交 `c7e000d8fb4ee676fd55175f4af4b6fd23926e42`，源自 [PS5 移植](https://github.com/bizkut/SavageWindRecomp/tree/ps5-v0.2.1)。只移植其通用调度、Vulkan 帧生成、合成图测试及触觉算法。原始模块路径在覆盖表列出。变更包括去除游戏路径及日志依赖、分离工作尺寸和画面尺寸、增加独立接口。
- LSFG 计算链沿用本地分支对 [Eden](https://github.com/eden-emulator/mirror/tree/67bada77f8a43a90da2e94e89b8e7da73c256989/src/video_core/renderer_vulkan/present) 和 lsfg-vk 的 GPL-3.0-or-later 移植。保留文件版权头。商业 DLL 与其缓存不分发。
- [PS5_MihawkGen](https://github.com/mihawk-99/PS5_MihawkGen/tree/c57232a9f16bcb6df5fe07c9bb631518f2b1cc0e) 的 framegen 由本地构建从外部引入，GPL-3.0-or-later，Copyright (C) 2026 Mihawk。模型不入库。
- 菜单字体来自 [Google Fonts Noto Sans SC](https://github.com/google/fonts/tree/main/ofl/notosanssc)，保留 [SIL OFL 1.1](licenses/NotoSansSC-OFL.txt)。原文件 NotoSansSC[wght].ttf 的摘要固定在 [subset.py](engine/subset.py)。更改中文文案后，使用安装 fonttools 的 Python 运行 `python engine/subset.py build/NotoSansSC.ttf` 生成 450 字重子集并核对字符覆盖。
- [bc7enc_rdo](https://github.com/richgel999/bc7enc_rdo/tree/b9438627eef73a1157e84201b6fa6eb2ffd6d9f0) 与 Savage Wind 使用同一提交，选用 MIT 许可。只链接 bc7enc.cpp，解码器仅用于本地回归。构建校验头文件、源文件和许可摘要，链接输出附带 BC7ENC-LICENSE.txt。打包时将该文件与程序放在一起。
- 时域重建使用 `SW_SOURCE` 指向的本地 Savage Wind 提交 `4a603a27c3273d9bceb1935ea3252429c230509d`，取其 Vulkan 适配层、`tools/ffx_shaders.py` 和 `third_party/FidelityFX` 内 AMD FSR 3.1.4。构建依赖 glslangValidator 和 spirv-val，重新编译线性色彩、反向深度变体。外部源码不修改。链接输出附 AMD 的 MIT 声明 FidelityFX-LICENSE.txt，打包时一同保留。
- 不包含任天堂游戏、商标素材、游戏着色器、私有 SDK 或用户文件。公开前须复核提交者信息、依赖声明、源文件及构建产物清单。

## 独立版主机堆（2026-12-26 核对）

- 本次 SDK 平台库 `libps5platform.a` 的 SHA256 为 `a9da87dec0fde1ebc1f55d969c4fd3f36ed6befa7ee8dc3f8646b05e3a09dfca`。本地 PS5_PayloadSDK 源码对照提交 `fdb2763789a50a4fcc9a98dcae13f5e336c6a1ee`，`platform/include/ps5platform/heap.h` 与构建所用头文件逐字节一致。常驻堆和默认阈值分别见 `platform/src/heap.c` 与 `platform/src/dlmalloc/mspace.c`。
- 该目录的 `SOURCE` 标明使用 [Doug Lea 的 dlmalloc 2.8.6](https://gee.cs.oswego.edu/pub/misc/malloc.c)。本次核验 `malloc.c` 的 SHA256 为 `be7be56b40b4b31417e74e77687f9b96127ea6cae534cf236aee40a4c739508d`。更换 SDK 时需要重新核对分配器参数、堆生命周期和线程安全。

## 首启依赖（第 178～182 批）

- [XC2 增强版的提取器](https://github.com/weile10000/xc2-ns2-recomp/blob/1e1c3e2264b5ec66dbea72978fe20acb41ade0e0/tools/shader/cache/extract_embedded.py)提供归档、NDSR 与主程序的候选识别和配对规则。C++ 实现复用运行时的着色器标识与 LZ4 解码、同一份 miniz 和现有 Tegra 排列转换、BC7 编码器。
- [Savage Wind 主机编译器](https://github.com/bizkut/SavageWindRecomp/blob/ps5-v0.2.1/runtime/gamecode_compile.cpp)的输入为三个模块，生成代码使用其自己的调用约定。本项目以 XC2 自身的 ABI 登记七个模块，着色器绑定规则参照 [XC2 增强版的转换器](https://github.com/weile10000/xc2-ns2-recomp/tree/1e1c3e2264b5ec66dbea72978fe20acb41ade0e0/third_party/fefw-recomp/tools/shaders/harness)。独立入口使用 [Savage Wind 的固定提交](https://github.com/bizkut/SavageWindRecomp/tree/9abe0fb672ad3394cef85037640ef05edefb1183) 中的通用生成器和图形转换代码。运行时链接器的三个文件由 `adapt_link.py` 逐一核对源码摘要。
- 指针认证采用 [QEMU v9.2.0 的实现](https://github.com/qemu/qemu/blob/v9.2.0/target/arm/tcg/pauth_helper.c)。`tools/prepare-pauth.sh` 验证源文件并在构建目录中保留作者和 LGPL-2.1-or-later 声明。发布前应一并核对所链接组件的许可证、源码提供方式和版本。编译工具还使用 LLVM/Clang 18.1.8、Capstone 5.0.9、shaderc 与 zstd 1.5.7。
- 新安装桌面登记调用方式参考[应用登记示例](https://github.com/itsPLK/ps5-payload-manager/blob/main/src/app_installer.c)。本项目只针对自身标题目录，未引入外部安装器、系统数据库写入或提权流程。

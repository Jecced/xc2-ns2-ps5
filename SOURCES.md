# 来源与边界

2026-12-23 核验。下面四份均为独立的单层浅克隆，位于同级 xc2-ps5-references，工作区干净。只读比较架构，不链接或复制这四份仓库的实现。

| 项目 | 固定版本 | 对照点 |
| --- | --- | --- |
| [XC2 增强版](https://github.com/weile10000/xc2-ns2-recomp/tree/1e1c3e2264b5ec66dbea72978fe20acb41ade0e0) | 1e1c3e2 | v0.5.1。nvn_present.cpp 有 HUD 前取样入口，需核对实际是否捕获成功 |
| [XC2 普通版 PS5](https://github.com/Nikoru14/xc2-recomp-ps5/tree/57b7f1608bddef7634b0af38c0ccba8c757acfd0) | 57b7f16 | 13.59 的性能报告，不能推断 11.60 或增强版表现 |
| [XC3 增强版 PS5](https://github.com/Cloudiny/xc3n2-ps5-recomp/tree/3ae0941783fcdae24b4ab4eeb5479ac116e10729) | 3ae0941 | ps5/xc3n2_stubs_ps5.cpp 中 framegen_running 返回 false |
| [FEFW PS5](https://github.com/Cloudiny/fefw-ps5-recomp/tree/b4ce2e5b9f3c572e38461162615d3009fad47d26) | b4ce2e5 | ps5/fefw_stubs_ps5.cpp 同样关闭帧生成 |

## 组件来源

本仓库新增组件按 GPL-3.0-or-later 提供，保留各文件原声明。参见 [GPL 全文](LICENSE) 和 [Savage Wind MIT 声明](licenses/SavageWind-MIT.txt)。

- 本地 Savage Wind `v0.2.1-r29`，提交 `c7e000d8fb4ee676fd55175f4af4b6fd23926e42`，源自 [PS5 移植](https://github.com/bizkut/SavageWindRecomp/tree/ps5-v0.2.1)。只移植其通用调度、Vulkan 帧生成、合成图测试及触觉算法。原始模块路径在覆盖表列出。变更包括去除游戏路径及日志依赖、分离工作尺寸和画面尺寸、增加独立接口。
- LSFG 计算链沿用本地分支对 [Eden](https://github.com/eden-emulator/mirror/tree/67bada77f8a43a90da2e94e89b8e7da73c256989/src/video_core/renderer_vulkan/present) 和 lsfg-vk 的 GPL-3.0-or-later 移植。保留文件版权头。商业 DLL 与其缓存不分发。
- [PS5_MihawkGen](https://github.com/mihawk-99/PS5_MihawkGen/tree/c57232a9f16bcb6df5fe07c9bb631518f2b1cc0e) 的 framegen 由本地构建从外部引入，GPL-3.0-or-later，Copyright (C) 2026 Mihawk。模型不入库。
- 不包含任天堂游戏、商标素材、游戏着色器、私有 SDK 或用户文件。公开前须复核提交者信息、依赖声明、源文件及构建产物清单。

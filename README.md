# xc2-ns2-ps5

面向 PS5 的独立 C++20 运行时组件。当前交付为静态库、测试和接口说明。没有游戏程序、安装包、资源、密钥或设备操作脚本。此仓库不包含游戏逻辑，不会启动《异度之刃 2》。与任天堂、MONOLITHSOFT 和索尼无隶属关系。

[开发计划与版本识别](PLAN.md) · [第 1–29 批迁移对照](PORTS.md) · [来源与依赖](SOURCES.md) · [测试报告](VALIDATION.md)

## 组件

| 目标 | 作用 |
| --- | --- |
| `xc_pacing` | 真实帧优先的自适应调度、固定双倍请求、队列背压和统计 |
| `libxc_framegen.a` | 从两张无 UI 画面生成中间图。支持 MihawkGen 与 LSFG Performance，默认关闭 |
| `libxc_runtime.a` | 双频触觉 PCM、帧时间窗口、按输入和 ABI 区分的缓存及安全文件替换 |

## 构建验证

使用 Linux 或 WSL2、支持 C++20 的编译器、CMake 3.20+、Ninja 和 Bash。命令从仓库根执行。首次只测核心逻辑，无需游戏、Vulkan 或 PS5。

```bash
bash tools/verify.sh core
```

完整验证另需与[来源清单](SOURCES.md)一致的外部依赖。环境变量放在本地终端。`MIHAWK_ROOT` 指向固定提交的原始检出根目录（含 `framegen/include`、`framegen/src` 和 `framegen/models`）。`VK_INCLUDE` 指向含 `vulkan/vulkan.h` 的目录。本机回读测试需 Vulkan 加载器和具备计算队列、FP16、扩展存储图像格式、无格式写与空描述符支持的驱动。可用 Mesa lavapipe。只在有自己的合规缓存时设置 `LSFG_CACHE` 为其绝对路径。

```bash
bash tools/verify.sh host
```

PS5 构建另需外部 `PS5_PAYLOAD_SDK` 目录下的 prospero-clang++、LLVM 工具及固定的 RADV 头文件。`tools/verify.sh` 校验依赖、构建两个目标库、合并可重定位对象并检查内部符号。默认输出到 `build/ps5`。也可在任一模式后指定新的独立构建目录。切换工具链或平台时请用新目录。

```bash
bash tools/verify.sh ps5
```

## 渲染器接口契约

详见 [generator.hpp](include/xc/generator.hpp) 和 [pacing.hpp](include/xc/pacing.hpp)。当前实现面向一个设备、一个串行送显线程。下列资源由调用方所有。

1. 传入固定的两张输入图和一张输出图，格式为 RGBA8 UNORM，尺寸等于 `Settings.workspace`。每帧把不含 HUD 的场景缩放到交替输入，UI 单独合成。MihawkGen 的输入为 `SHADER_READ_ONLY_OPTIMAL`，LSFG 输入及两者的输出为 `GENERAL`。调用方负责布局转换、跨队列同步及读写屏障。
2. `configure` 接收设备、设置、模型或缓存路径。MihawkGen 读取 `network.fgw`，LSFG 只读已验证格式的 v3 Performance 缓存。配置失败时继续显示真实帧。在没有未结算帧时切换。图像句柄与工作尺寸不变时可复用相同后端，实际场景尺寸在 `Sample.source` 单独上报。
3. 每次 `record` 传入单调纳秒时间、0–2 的空闲槽号和 0/1 交替的输入索引。剪辑跳变标记 `cut`，重复帧标记 `repeated`。相机切换、长停顿或来源尺寸改变会重置相邻帧历史。固定双倍模式的基础限速由宿主执行，自适应模式不强制降到 30。
4. `record` 返回 true 表示录制了生成图。false 仍可能录制历史更新，命令缓冲区应正常提交。调用方先显示插值图再显示真实帧，按实际接受结果调用一次 `finish`。输入帧因 GPU 提交失败而无效时报告失败。使用 `gpu_time` 前先确认对应槽位栅栏已完成。设备释放前调用 `shutdown`。
5. 队列忙时优先真实帧。`Counts.out()` 合计真实、生成和重复提交。模型、RGB 输入和 UI 叠加不由调度器管理。即使补帧请求充分，也不能保证实际显示 60 FPS。

## 文件和触觉接口

[运行时接口](include/xc/runtime.hpp) 中的缓存头只用于可信本地数据，CRC 仅检测意外损坏。调用方生成兼容性标识，缓存未命中时自行重建。`WriteResult::replaced` 代表已替换但目录同步未确认，检查状态后再决定后续处理。并发或上次失败留下的 `.writing` 文件会阻止覆盖。触觉接口输出 48 kHz 双声道 PCM，实际设备端口由上层管理。

## 维护

`main` 留作验证节点，`dev` 用于后续开发。提交时显式选文件。只读参考与本仓库分离，外置依赖不纳入 Git。公开发布前需复核许可证、贡献者信息和提交历史。本项目新增代码按 GPL-3.0-or-later 提供。

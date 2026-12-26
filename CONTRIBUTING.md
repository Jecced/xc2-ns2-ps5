# 参与项目 / Contributing

[中文说明](README.md) · [English guide](README.en.md) · [构建 / Build](BUILDING.md)

## 反馈问题

先搜索已有问题，确认使用的源码标签或提交。每个问题只跟踪一个可复现现象，附上以下信息。

- 主机系统版本、增强版游戏版本和程序版本。无需提供账号、设备序列号或主机地址。
- 触发场景、按键步骤和预期结果。请区分首次准备、重复启动、读档和游玩中。
- 内部渲染尺寸、输出尺寸、抗锯齿和超分方式、帧生成是否开启。性能问题附实帧、生成和输出三项。
- 如需日志，请截取现象前后几行并去除个人路径、存档标识、网络信息等。不接收游戏包、存档、游戏截图素材、商业程序、密钥或玩家缓存。

## 提交修改

1. 保持每次修改聚焦一项可验证的行为。界面文案同步中英文，设置变更同步更新模板、说明和回归测试。
2. 在仓库外构建。运行 [本地测试](BUILDING.md) 和 `python3 -B tools/check_release.py --history`。改动启动或缓存时，请区分无缓存和复用两种结果。
3. 注明实测环境、没有覆盖的场景和复现步骤。涉及第三方代码时保留署名和许可，附固定来源与变更说明。请勿提交个人生成物或日志。

## Reporting an issue

Include the project tag or commit, console software and game version, scene, actions, expected result and actual result. Distinguish cold startup, cache reuse, loading a save and gameplay. For performance problems, report internal and output resolutions, upscaling, frame generation and the separate rendered, generated and output FPS values.

Share only short, redacted log excerpts. Keep your console and account identifiers, addresses, saves, game assets, caches, keys and commercial components private.

## Submitting changes

Keep each change focused. Update both interface languages, the default template and tests where appropriate. Build outside the repository. Follow the [test guide](BUILDING.md) and run `python3 -B tools/check_release.py --history`. Document what you tested and what remains unverified. Preserve upstream notices and include pinned source references for third-party code.

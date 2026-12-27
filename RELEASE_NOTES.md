# xc2-ns2-ps5 · v0.1.0-beta.1

[项目源码 / Source](https://github.com/Jecced/xc2-ns2-ps5) · [中文使用说明](https://github.com/Jecced/xc2-ns2-ps5/blob/v0.1.0-beta.1/README.md) · [English guide](https://github.com/Jecced/xc2-ns2-ps5/blob/v0.1.0-beta.1/README.en.md)

## 简体中文

本次发布为源码测试版。自备《异度之刃 2 增强版》3.0.1 单文件 NUP，放到 `/data/homebrew/PPSA89202/`，保留原名。升级时合并更新包，保留旧目录供首次启动自动迁移。卸载前请另存 `user/`、自定义存档和原包。

- 默认 1440p 内部渲染、4K 输出，目标 60 FPS。支持 TAAU、FSR 3.1、可选自适应帧生成和性能显示。
- 长按触摸板打开设置并暂停，L1 / R1 切页。按任一肩键配合触摸板可以开关任务导航。中文和英文设置页按系统语言选择。
- 「系统」页可一次恢复默认设置。确认后关闭帧生成和内置金手指，保留存档与所有缓存。游戏默认 ○ 确认，设置面板固定 × 确认。
- 支持手柄振动、按键布局、游戏辅助和视频演出字幕。需要外部文件的帧生成功能默认关闭。商业 DLL、帧生成缓存与模型均不包含在内。
- 修复了着色器转换时丢失条件判断的问题。它会使船体、甲板和人物变成黑色剪影。早期测试版升级时会自动重新编译着色器，无需删除玩家数据。
- 初次启动先从原包读取图标并合成带英文标志的 4K 背景。背景生成后，云海画面立即过渡到新封面，后续加载继续复用。标题避开桌面游戏栏，读条结束时画面平滑淡到黑色，进入游戏时不再出现署名浮字。若桌面仍是 X2 占位图，退出后可重新登记原安装目录。更新保留已有桌面图片。

**测试范围**　PS5 系统软件 11.60。首次准备比复用耗时长。复杂场景、切换画质或首次编译管线时可能掉帧。未覆盖全部剧情、硬件版本及长时间游玩。更新前务必保存，备份配置和存档。更新包按文件合并，保留安装目录其他文件。

## English

This is a source beta. Supply your own complete Xenoblade Chronicles 2 Switch 2 Edition 3.0.1 NUP in `/data/homebrew/PPSA89202/`. You can keep its original filename. Merge updates into the installation and leave the old data directory in place for automatic migration. Back up `user/`, any custom saves and the NUP before uninstalling.

- Defaults to 1440p rendering with 4K output and a 60 FPS target. TAAU, FSR 3.1, optional adaptive frame generation and a performance overlay are available.
- Hold the touchpad to pause and open settings. Use L1 / R1 to change pages. Combine either shoulder button with the touchpad to toggle quest guidance. Settings follow the system language and support Chinese and English.
- System → Restore defaults asks for confirmation, then turns off frame generation and built-in cheats while preserving saves and caches. Confirm with ○ in gameplay by default and × in settings.
- Includes vibration, layout options, gameplay assists and cutscene subtitles. Frame generation starts off. No proprietary DLL, frame generation cache or model is bundled.
- Fixed a missing shader predicate that could turn the ship, deck and characters into black silhouettes. The runtime rebuilds outdated shaders from earlier test builds automatically.
- First launch starts by reading the icon and creating a 4K background with the English logo. The cloudscape gives way to this cover as soon as it is ready. Later loading screens reuse it. The logo sits below the system game row. The loading screen fades to black and the game opens without a credit popup. If the X2 placeholder persists, exit and register the same folder again. Updates preserve existing home artwork.

**Scope**　Tested on PS5 system software 11.60. First launch takes substantially longer than a warm start. Demanding scenes, graphics changes and first-use pipeline compilation can cause hitches. Full story coverage, long sessions and other hardware revisions remain unverified. Back up saves and settings before merging an update. Preserve other files in the application folder.

## 源码与许可 / Source and licenses

[本项目对应源码](https://github.com/Jecced/xc2-ns2-ps5/tree/v0.1.0-beta.1) · [开源依赖和构建步骤 / External sources and build steps](https://github.com/Jecced/xc2-ns2-ps5/blob/v0.1.0-beta.1/BUILDING.md) · [上游清单 / Provenance](https://github.com/Jecced/xc2-ns2-ps5/blob/v0.1.0-beta.1/SOURCES.md) · [GPL](https://github.com/Jecced/xc2-ns2-ps5/blob/v0.1.0-beta.1/LICENSE) · [NOTICE](https://github.com/Jecced/xc2-ns2-ps5/blob/v0.1.0-beta.1/NOTICE)

The source archive contains this project's tracked files. External toolchains and upstream Git sources are required for a build. The settings and startup log credit [Cloudiny](https://github.com/Cloudiny) for the PS5 port. The project does not distribute game data, saves, precompiled game modules or extracted artwork.

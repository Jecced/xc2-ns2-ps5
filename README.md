# 异度之刃 2 增强版 · PS5

[English](README.en.md) · [v0.1.0-beta.1](RELEASE_NOTES.md) · [构建指南](BUILDING.md) · [实测记录](VALIDATION.md)

PS5 直接读取**增强版 3.0.1 原包**，首次启动自动编译，无需拆包。实测系统为 PS5 11.60，需支持目录应用。

默认 2560×1440 渲染、3840×2160 输出，目标 60 FPS，帧生成关闭。支持原生 4K、TAAU、FSR 3.1.4 和 DualSense 振动。

## NUP 原包校验

请自备 **Xenoblade Chronicles 2 – Nintendo Switch 2 Edition**。以下校验值对应实测的完整 `.nup` 文件。

| 项目 | 实测值 |
| --- | --- |
| 版本 | 3.0.1（`1114112`） · NUP v1 |
| Program 1 ID | `0400E95004038001` |
| 文件大小 | `30320803377` 字节（30.32 GB） |
| CRC32 | `DA5FAEE3` |

**SHA-256**

```text
708afa022b3a7bd71bfa9f4a274984d1bab8f989e9c5d37d76b58a14a5a6ed8f
```

<details>
<summary>自动校验命令（Windows / Linux / macOS）</summary>

在原包目录打开终端，将 `input.nup` 换成实际文件名。

**Windows PowerShell** · 返回 `True` 表示匹配。

```powershell
$file = Get-Item -LiteralPath './input.nup' -ErrorAction Stop
$expected = '708afa022b3a7bd71bfa9f4a274984d1bab8f989e9c5d37d76b58a14a5a6ed8f'
$sha = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256 -ErrorAction Stop).Hash
($file.Length -eq 30320803377) -and ($sha -eq $expected)
```

**Linux / macOS** · 显示 `OK` 表示匹配。

```bash
file='./input.nup'
expected='708afa022b3a7bd71bfa9f4a274984d1bab8f989e9c5d37d76b58a14a5a6ed8f'
if command -v sha256sum >/dev/null 2>&1; then
    printf '%s  %s\n' "$expected" "$file" | sha256sum -c -
else
    printf '%s  %s\n' "$expected" "$file" | shasum -a 256 -c -
fi
```

同版本重新打包也可能改变 SHA-256。若结果不同，请先核对版本和文件完整性。

</details>

## 安装与更新

1. 解压 `*-install.zip`，将 `PPSA89202` 整个文件夹复制到 `/data/homebrew/`，用目录应用管理器登记。
2. 把 `.nup` 直接放入 `/data/xc2-ns2-ps5/`，无需改名或新建子目录。
3. 从主画面启动游戏。保留原包索引和资源缓存时，重新编译到首个 3D 画面约 **15 分 20 秒**，再次启动约 **11 秒**。全新安装可能更久。

**更新已有版本**　保存并退出，备份程序、配置和存档。将 `*-update.zip` 里的 `PPSA89202` **合并到原目录**，不要整目录替换。

<details>
<summary>安装包说明与首次编译详情</summary>

- **更新前**　确认原目录包含 `sce_module/libc.prx` 和 `sce_sys/param.json`。更新包不含这两个文件。
- **源码**　`*-source.zip` 和 GitHub 的 Download ZIP 用于自行构建。发布压缩包请对照 `SHA256SUMS` 校验。
- **加载**　首次启动先准备图标和背景，封面就绪后直接淡入，以后启动直接复用封面。
- **编译**　实测转换 12,137 个着色器，处理 9,924 条预测管线和 1,010 条实测管线记录。新场景仍可能按需创建管线。

</details>

## 操作与设置

**长按触摸板 0.65 秒** 暂停并打开设置。L1 / R1 切页，× 确认，○ 返回。

| 功能 | 操作 |
| --- | --- |
| 地图 / 游戏菜单 | 短按触摸板 / Options |
| 任务导航 | R1 + 触摸板或 L1 + 触摸板。标记和引导线在「快捷设置」切换 |
| 画面 | 「画面」可选原生 4K 或「动态 60 帧」（720p～1440p）。动态档需设为 60 FPS 并重启 |
| 帧率与帧生成 | 「快捷设置」可查看实帧、生成帧和输出帧率，开启自适应补帧或低延迟模式 |
| 按键布局 | 游戏内默认 ○ 确认、× 返回，可在「手柄」改为 × 确认 |
| 游戏辅助 | 己方战斗无敌。经验、金钱、信赖度、武技点和部分普通掉落最高 16 倍。重启后关闭 |
| 存档管理 | 从「快捷设置」按 L1 可手动备份。确认恢复后，下次启动时先备份当前进度再恢复 |
| 系统 | 游戏语言、日志、恢复默认值 |

帧生成需自备 MihawkGen 的 `network.fgw` 或小黄鸭 LSFG 的 `lsfg_spirv.cache`，与原包放在同一目录。

存档默认在 `/data/xc2-ns2-ps5/save/`，配置文件为 `/data/xc2-ns2-ps5/xc2ns2.ini`。

## 致谢与许可

基于 [XC2 增强版](https://github.com/weile10000/xc2-ns2-recomp)、[Cloudiny 的 PS5 移植](https://github.com/Cloudiny/xc3n2-ps5-recomp) 和 [Savage Wind](https://github.com/bizkut/SavageWindRecomp)。任务导航来自 XC2 增强版。

独立社区项目，不分发游戏、原版美术、商业 DLL 或预编译游戏资源。请仅使用有权使用的副本。

[GPL-3.0-or-later](LICENSE) · [来源与授权](SOURCES.md) · [NOTICE](NOTICE) · [第三方许可](licenses/ThirdParty.txt)

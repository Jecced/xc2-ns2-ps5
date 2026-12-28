# xc2-ns2-ps5

[简体中文](README.md) · [Release notes](RELEASE_NOTES.md) · [Build guide](BUILDING.md) · [Test record](VALIDATION.md) · [Sources](SOURCES.md)

A standalone PS5 runtime for Xenoblade Chronicles 2, Switch 2 Edition. **Bring your own complete version 3.0.1 NUP.** The console prepares the seven program modules, shaders and caches on first launch. No PC-side game conversion is required. The current source beta is `v0.1.0-beta.1`. Testing has been on PS5 system software 11.60.

## Pick an archive

This repository provides source code. The build scripts generate the installation and update archives. GitHub's **Download ZIP** contains source code only.

| Situation | Filename ending | Action |
| --- | --- | --- |
| New installation | `install.zip` | Copy the entire `PPSA89202` directory into `/data/homebrew/`. Register the folder once using your existing application manager. |
| Update an existing standalone installation | `update.zip` | Save and close the game. Back up the application, settings and saves. Merge the files into the existing application directory, keeping other files in place. |
| Read or build the project | `source.zip` | Follow the [build guide](BUILDING.md) to prepare the pinned open-source toolchain. |

Use an environment that already supports folder applications. Check your archive against `SHA256SUMS`. Stop if another application uses this title ID. Before updating, confirm that your current installation has `sce_module/libc.prx` and `sce_sys/param.json`. The update omits both and the placeholder icon. **Never replace the whole installation with the update directory.**

## First launch

1. Place one complete 3.0.1 enhanced-edition NUP next to `eboot.bin` in `/data/homebrew/PPSA89202/`. Keep its original name. If upgrading, leave `/data/xc2-ns2-ps5/` in place. The first launch moves the NUP and caches, then uses verified copies of your saves, backups and settings. The originals of your saves and settings stay in the old directory.
2. Keep the console running while the two preparation bars advance. Allow several minutes and leave free storage for local caches. Later starts reuse verified results, even if you rename the same file. When upgrading from an earlier test build, the runtime automatically replaces outdated shaders that could turn surfaces black. Leave the cache in place.
3. **The icon and background are the first step on initial launch.** A cloudscape appears while the console reads the square icon from your NUP and combines the title artwork and English logo into a 4K cover. The cover fades in as soon as it is ready. Progress stays in the lower right while the console prepares game code, shaders and caches. Later launches reuse the cover. If the images are damaged, the runtime tries to rebuild them and keeps the cloudscape if that fails. The screen fades to black over about 0.32 seconds before the game starts.
4. New installations start with an original X2 placeholder. The runtime requests a home screen refresh when the artwork is ready. If the placeholder persists after exiting, register the same directory again with your application manager. Updates preserve existing home artwork and custom icons. The loading screen works independently of the system refresh.
5. Defaults are 2560×1440 rendering, 3840×2160 output, TAAU with medium ghosting reduction and a 60 FPS target. Frame generation, the performance overlay, navigation and built-in assists start off. Standard performance logs are on and detailed logs are off. Setup and settings use Simplified Chinese for Chinese system languages and English otherwise.

Default saves live in `/data/homebrew/PPSA89202/user/save/`. Personal settings live in `user/xc2ns2.ini`. The top-level INI is an installation template. **Back up the entire `user/` directory and the NUP before uninstalling.** Custom save locations stay in use and need a separate backup.

## Controls

| Task | Control |
| --- | --- |
| Open settings and pause | **Click and hold the touchpad for about 0.65 seconds.** A short click opens the map. Options opens the game's own menu. |
| Navigate settings | L1 / R1 switch tabs at the top. For two or three choices, move left or right and press × to confirm. For longer lists, change values with left or right or press × to open the list. Press ○ to go back. Gameplay defaults to ○ confirm and × back. |
| Toggle quest guidance | R1 + touchpad or L1 + touchpad. Quick Settings → Quest guidance also offers the marker and route modes. |
| Check frame rate | Quick Settings → Performance overlay separates rendered, generated and output FPS. In Graphics, switch between 30 FPS, 60 FPS and Default or change one-frame submission. Close the panel to apply. |
| Change graphics | Choose TAAU, FSR 3.1 or Off. Auto uses the game's own resolution policy. Dynamic 60 FPS scales from 720p to 1440p using rendered FPS, excluding generated frames. Close the panel to apply. Output stays at 4K. |
| Adjust rewards | Assists offers separate multipliers up to 16× for EXP, money, Blade Trust, Weapon Points and common item pickups. Restarting resets them to 1×. Earned rewards stay in your save. |
| Language and diagnostics | Logging changes immediately. Navigation and new game language queries use the selected language. Text already loaded may need a scene reload. |
| Manage saves | Press L1 once from Quick Settings to back up your progress or restore a backup. Restores run on next launch after backing up any existing save. Cancel the request or save again to keep current progress. **Deleting a backup is immediate and permanent. Your current save is unaffected.** Backups default to `user/save.xc2-history/`. |
| Restore defaults | Under System, choose Restore defaults. Cancel has focus first. Move right to Restore and press ×. Frame generation and built-in cheats turn off. Saves, caches, external mods and earned rewards stay intact. |

Wait for the pause indicator when opening settings. The guidance shortcuts leave the game running. Frame generation is optional. MihawkGen requires a matching `network.fgw` and LSFG requires your own authorized `lsfg_spirv.cache` in the same directory as the NUP. Neither is distributed here or generated from your game. No Windows DLL is required.

## Troubleshooting

- **Game missing** — Check the edition, version, download completion, folder depth and extension. The standard edition, extracted directories and unfinished downloads are unsupported.
- **Repeated slow startup** — Check free space and write permissions. Keep `cache/nup-runtime-v1/` and `cache/input.nup.*` even if your NUP has a different name.
- **Low frame rate** — Compare rendered FPS with final output. Dense scenes, first-use pipeline creation and higher resolutions add work. If models flicker, turn off one-frame submission and close the settings panel. Changing graphics or frame generation may briefly interrupt rendering.
- **Issue reports** — Include the runtime version, system software, graphics settings, scene and steps. Share only short redacted excerpts from `logs/`. Keep your game, saves, commercial components, caches and device identifiers private. Back up saves before using assists. Awarded items and currency can persist.

## Acknowledgments

Based on [XC2 enhanced edition](https://github.com/weile10000/xc2-ns2-recomp), [Cloudiny's PS5 port](https://github.com/Cloudiny/xc3n2-ps5-recomp), [Savage Wind](https://github.com/bizkut/SavageWindRecomp) and other open-source projects. Quest guidance comes from the XC2 project. The game opens without a port credit popup. Credits remain in Settings and the startup log. See [source details](SOURCES.md) for the attribution arrangement.

The project is licensed under [GPL-3.0-or-later](LICENSE). See [NOTICE](NOTICE), [source details](SOURCES.md) and [third-party licenses](licenses/ThirdParty.txt). This independent project is unaffiliated with Nintendo, MONOLITHSOFT or Sony. Use only a copy you are authorized to use. No game, original artwork, commercial DLL, precompiled game modules or game shader packs are distributed.

[Contributing](CONTRIBUTING.md) · [Engineering notes](DEVELOPMENT.md) · [Scope](ACCEPTANCE.md) · [Release checklist](RELEASE.md)

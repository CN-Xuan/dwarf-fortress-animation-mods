# Dwarf Fortress Animation Mods

Maintained by 夜葵. This repository contains two independently installable Dwarf Fortress mods and their shared renderer.

| Mod | What it adds |
| --- | --- |
| [Dwarf Actions](https://steamcommunity.com/sharedfiles/filedetails/?id=3842882430) | Combat animations and fortress simulation speed controls |
| [Dwarf Walking](https://steamcommunity.com/sharedfiles/filedetails/?id=3826773394) | Short walking motions for dwarves, other humanoids and some pets, including steps on ramps and stairs |

## Dwarf Actions 0.6.6

Dwarf Actions animates axe, sword and spear attacks by dwarf citizens in Fortress mode. Dwarves face their opponents before attacking. Axes and swords use a brief slash, while spears use a bright point with a short amber trail that fades as the attacker recovers. The original creature sprite and its equipment turn together. A recognized miss gives the defender a small shift inside the tile. Actual dodges use the game's movement. The effects are visual and leave vanilla combat rules in charge.

- **Simulation speed**. The bottom toolbar offers **0.3×**, **0.5×**, **1×** and **2×**. The presets set the simulation cap to 30, 50, 100 or 200 ticks per second. Actual speed depends on fortress performance. The graphics FPS cap and pause are controlled separately.
- **Movement**. On its own, Actions uses the game's movement and includes the full combat effect set. If the compatible [Dwarf Walking](https://steamcommunity.com/sharedfiles/filedetails/?id=3826773394) mod is enabled, **DF** and **WALK** on the toolbar switch between vanilla movement and Walking. The two mods share one renderer in WALK mode. The Workshop build of Dwarf Walking 0.2.10 supports switching and basic combat poses. Choose **DF** for the full target-facing, slash, thrust and defender effects with that build.
- **Install or update**. Subscribe on Steam, let the download finish and fully restart the game with DFHack. Load an existing or new fortress. This release supports Windows x64, Steam Dwarf Fortress 53.17, DFHack 53.17-r1 and graphical SDL 2D. DFHack provides the underlying smooth-movement plugin.
- **Console commands**. `dwarf-actions on` enables combat animation. `dwarf-actions off` disables it. `dwarf-actions status` lists the version and selected renderer.

## 简体中文

Dwarf Actions 为要塞模式的矮人市民添加斧、剑和长矛近战动作。角色使用原贴图朝向目标，身体与武器一起倾身。斧和剑带短斩击线，长矛带沿目标方向刺出的亮色尖锋与快速淡出的琥珀色尾迹。识别到挥空时，目标在原格内微移，原版闪避由游戏播放。战斗结算沿用原版。

- 底部工具栏有 **0.3×、0.5×、1×、2×** 四档，实际游戏速度取决于要塞负载。
- 单装 Action 时使用原版移动和完整战斗特效。搭配兼容的 Dwarf Walking 时，用 **DF / WALK** 在两种移动模式间切换。创意工坊的 Walking 0.2.10 支持切换和基础战斗姿态，使用该版本搭配时，选 **DF** 可看到完整战斗特效。
- 支持 Windows x64、Steam 版《矮人要塞》53.17、DFHack 53.17-r1 和 SDL 2D 图形模式。订阅或更新后请完整重启游戏，现有要塞存档可直接使用。

## Build and test

The supported runtime is Windows x64 with Steam Dwarf Fortress 53.17, DFHack 53.17-r1, and the SDL 2D graphics renderer. Install [PowerShell 7](https://github.com/PowerShell/PowerShell) and [Zig 0.13.0](https://ziglang.org/download/) to build. Put `zig` on your PATH or pass `-Zig` with the full path to `zig.exe`.

```powershell
./Build.ps1
# Or build either mod into a separate output directory
./Build.ps1 -Mod Actions -OutputDirectory build/actions
./Build.ps1 -Mod Walking -OutputDirectory build/walking
```

The builder runs the native self-tests and writes the mod folders under `build/mods/` by default. For in-game testing, copy the desired folder into the local Dwarf Fortress data directory's `mods/` folder, fully restart DF with DFHack, and load a test fortress. Keep one installed copy of each mod ID in the test environment so DFHack loads the intended scripts. Run `dwarf-actions status` or `dwarf-walking status` in the DFHack console to check which build and renderer loaded.

## Contribute

- Share animation ideas, clips or feedback in [Discussions](https://github.com/CN-Xuan/dwarf-fortress-animation-mods/discussions).
- Report reproducible issues and find work to help with in [Issues](https://github.com/CN-Xuan/dwarf-fortress-animation-mods/issues).
- See [CONTRIBUTING.md](CONTRIBUTING.md) before submitting a pull request.

Native Linux support is open for investigation. Windows is the supported platform for the builds above.

The original mod code is available under the [MIT License](LICENSE). The bundled MinHook and Hacker Disassembler Engine code retain their own notices in the two `native/vendor/minhook` directories.

# Dwarf Fortress Animation Mods

Maintained by 夜葵. This repository contains two independently installable Dwarf Fortress mods and their shared renderer.

| Mod | What it adds |
| --- | --- |
| [Dwarf Actions](https://steamcommunity.com/sharedfiles/filedetails/?id=3842882430) | Work and combat animations and fortress simulation speed controls |
| [Dwarf Walking](https://steamcommunity.com/sharedfiles/filedetails/?id=3826773394) | Short walking motions for dwarves, other humanoids and some pets, including steps on ramps and stairs |

## Dwarf Actions 0.6.8 and Dwarf Walking 0.2.11

Watch miners lean into a wall, woodcutters sweep toward a tree and builders strike with a broad mallet. A small hammer marks workshop and furnace production. Demolition scatters a short burst of fragments. These animations play when visible citizens are working at the job site. Fetching materials and walking between jobs do not trigger a strike. The mod reads the game's effect sheets at runtime and leaves unit sprites and job progress unchanged.

Dwarf Actions adds armed melee animations for visible fortress combatants, including invaders. The selected weapon move determines the effect: an amber thrust trail, a pale cutting crescent, a compact impact burst, or a curved whip trail. A sword can slash, thrust, or strike with its pommel. Attacks turn and tilt the original sprite toward the target. Confirmed misses and hits can move the defender slightly within its tile, while the game handles dodges and combat outcomes.

- **Simulation speed**. The bottom toolbar offers **0.3×**, **0.5×**, **1×** and **2×**. The presets set the simulation cap to 30, 50, 100 or 200 ticks per second. Actual speed depends on fortress performance. The graphics FPS cap and pause are controlled separately.
- **Movement**. Each mod works independently. With both versions installed, choose **DF** for vanilla movement or **WALK** for Walking's steps. Both modes include work and combat effects. In WALK mode the two mods share one renderer. If you still have Walking 0.2.10, use DF until Steam finishes updating both mods.
- **Install or update**. Subscribe on Steam, let the download finish and fully restart the game with DFHack. Load an existing or new fortress. This release supports Windows x64, Steam Dwarf Fortress 53.17, DFHack 53.17-r1 and graphical SDL 2D. DFHack provides the underlying smooth-movement plugin.
- **Console commands**. `dwarf-actions on` and `dwarf-actions off` control work and combat animations. Check the loaded versions with `dwarf-actions status` and `dwarf-walking status`.

## 简体中文

矿工朝矿壁挥镐，伐木工朝树干挥砍。建造时显示宽头木槌和木屑，工坊与熔炉生产时显示小锤和火星，拆除时碎片向外散开。动画在可见的居民到达现场并开始工作时触发。搬运材料和赶路时不会挥动工具。角色沿用原贴图，工作进度由游戏决定。

Dwarf Actions 为要塞模式中可见的持械近战单位添加动作，入侵者也会触发。特效由武器实际使用的招式决定：刺击带琥珀色尾迹，挥砍带浅色弯月，钝击带短促散开的冲击火花，鞭击带细长弯折的轨迹。同一把剑的斩、刺和剑柄击打会显示不同特效。角色沿用原贴图朝向目标，原版闪避和战斗结算由游戏处理。

- 底部工具栏有 **0.3×、0.5×、1×、2×** 四档，实际游戏速度取决于要塞负载。
- 两个模组都可单独使用。同时安装 Actions 0.6.8 和 Walking 0.2.11 后，点击 **DF / WALK** 可在原版移动和 Walking 步态之间切换。两种模式均支持工作和战斗动画。如果 Walking 仍是 0.2.10，请先选 **DF**，等两个模组更新完再重启游戏。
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

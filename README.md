# Dwarf Fortress Animation Mods

由月之神社同人社区开发维护。 [社团官网](https://byayoi.org/)

Created by 夜葵. The [Actions 0.8.3](dwarf-actions/README.md) and [Walking 0.2.16](dwarf-step/README.md) clients are Lua packages for DFHack. Neither package contains a renderer DLL. Full animation requires a matching renderer supplied and verified by [AnvilWeave](https://github.com/byayoi-org/AnvilWeave) (AW).

| Client | Available without a native renderer | Native animation requirements |
| --- | --- | --- |
| [Dwarf Actions](https://steamcommunity.com/sharedfiles/filedetails/?id=3842882430) | Four simulation speeds and **RST** to restore the previous cap, even without AW | AW reports Actions ABI `0.8.2` for walking, work and combat animations |
| [Dwarf Walking](https://steamcommunity.com/sharedfiles/filedetails/?id=3826773394) | Smooth movement, facing and lower-floor animation with AW and a supported smooth-movement plugin | AW reports Walking ABI `0.2.15` for animated steps and pet hops |

Both native modes need Windows x64, SDL 2D, the smooth-movement plugin, and AW approval of the current host and component files. A missing or different ABI keeps the native renderer off. Install **both clients** if you want basic smooth movement alongside the speed buttons on hosts that only support the plugin. Restart DFHack after updating and check `dwarf-actions status` and `dwarf-walking status`.

## Install or upgrade

1. Close the game. Install [DFHack](https://github.com/DFHack/dfhack/releases) for your game build. For full animation, install [AnvilWeave](https://steamcommunity.com/sharedfiles/filedetails/?id=3855339161) with its verified renderers. For manual installation use **anvilweave-1.54.3-windows-x64.zip** from [AW 1.54.3](https://github.com/byayoi-org/AnvilWeave/releases/tag/v1.54.3). The standard Lua archive supports basic features.
2. Choose [Dwarf Actions 0.8.3](https://github.com/byayoi-org/dwarf-fortress-animation-mods/releases/tag/dwarf-actions-v0.8.3), [Dwarf Walking 0.2.16](https://github.com/byayoi-org/dwarf-fortress-animation-mods/releases/tag/dwarf-walking-v0.2.16), or both. Extract the client ZIPs into the game's `mods/` directory. Move previous manual installs out first. Keep a single copy of each mod, including AW.
3. Load a fortress and run `anvilweave ui compat` in DFHack. When both clients have native rendering, Actions owns movement and Walking waits. The clients keep their existing configuration files under `dfhack-config/`.

The same clients were tested on Windows with DF 53.17 and DFHack 53.17-r1 or r2, and with DF 53.18 and DFHack 53.18-r1. AW checks the host and renderer contracts on startup. Future game updates may require a new AW component package.

## Dwarf Actions 0.8.3

With a verified native renderer, Actions includes its own WALK mode. Left-click **DF / WALK** to switch movement. Right-click it to toggle walking, work and combat independently. Changes persist across sessions. Disabling combat also disables hit reactions.

Actions reads existing gait preferences from `dfhack-config/dwarf-step.json`. Its five switches share `dfhack-config/dwarf-actions.json`. When native mode is available, use `anvilweave ui features dwarf_actions_playtest` to manage Actions in a fortress. With DwarfTalk 0.70 or later, `dwarf-actions talk on` enables a brief lean for visible, stationary speakers. This option defaults to off.

Watch miners lean into a wall, woodcutters sweep toward a tree and builders strike with a broad mallet. A small hammer marks workshop and furnace production. Demolition scatters a short burst of fragments. These animations play when visible citizens are working at the job site. Fetching materials and walking between jobs do not trigger a strike. The mod reads the game's effect sheets at runtime and leaves unit sprites and job progress unchanged.

Dwarf Actions adds armed melee animations for visible fortress combatants, including invaders. The selected weapon move determines the effect: an amber thrust trail, a pale cutting crescent, a compact impact burst, or a curved whip trail. A sword can slash, thrust, or strike with its pommel. Attacks turn and tilt the original sprite toward the target. Confirmed misses and hits can move the defender slightly within its tile, while the game handles dodges and combat outcomes.

- **Simulation speed**. The bottom toolbar offers **0.3×**, **0.5×**, **1×** and **2×**. The presets set the simulation cap to 30, 50, 100 or 200 ticks per second. Actual speed depends on fortress performance. The graphics FPS cap and pause are controlled separately.
- **Speed commands**. Use `dwarf-actions speed 0.3x`, `0.5x`, `1x` or `2x`. Use `dwarf-actions speed reset` to restore the previous cap.
- **Movement**. With the native component loaded, DF mode uses the base smooth-movement timing. Both DF and WALK support work and combat.

- **Console commands**. Use `dwarf-actions on`, `dwarf-actions off` or `dwarf-actions status`. Set each category with `dwarf-actions walk on`, `dwarf-actions work off` or `dwarf-actions combat off`. Each accepts on or off. The master switch keeps the category choices.
- **Gait options**. Use `dwarf-actions walk angle 10` (0–14 degrees), `dwarf-actions walk duration 200` (100–300 ms), or `dwarf-actions walk facing on`, `dwarf-actions walk creatures on`, `dwarf-actions walk lower on`. Each toggle accepts off as well.

## 简体中文

手动安装完整动画时，关闭游戏，在 [AW 1.54.3 下载页](https://github.com/byayoi-org/AnvilWeave/releases/tag/v1.54.3)选择 **anvilweave-1.54.3-windows-x64.zip**。将组件包与所需客户端解压到游戏的 `mods/` 目录。提前移走手动安装的旧目录，每个模组只保留一份。进入要塞后用 `anvilweave ui compat` 检查兼容性。

同一套客户端已在 Windows 的 DF 53.17 配合 DFHack 53.17-r1、r2 以及 DF 53.18 配合 DFHack 53.18-r1 上通过联调。新宿主的支持范围由 AW 和对应组件决定。

两个客户端均不附带 DLL。**Actions 0.8.3** 在只有 DFHack 的环境仍可调速，点击 **RST** 恢复原上限。**Walking 0.2.16** 需要 AW 验证当前宿主与 smooth-movement 插件才能启用基础平滑移动。只通过插件验证的环境可同时安装两者，分别使用调速和平滑移动。

完整动画需要 Windows x64、SDL 2D 和 AW 验证过的原生组件。Actions 要求渲染器接口 `0.8.2`，Walking 要求 `0.2.15`。接口版本缺失或不符时不会加载 DLL。更新后完整重启游戏，使用 `dwarf-actions status` 和 `dwarf-walking status` 确认模式。

原生模式下，Actions 自带 WALK 步态。左键点击 **DF / WALK** 切换步态，右键打开动作设置，可分别开关行走、工作和战斗。战斗开关也控制受击反馈。设置会自动保存。详见[联动说明与 Lua 示例](dwarf-actions/README.md)。

矿工朝矿壁挥镐，伐木工朝树干挥砍。建造时显示宽头木槌和木屑，工坊与熔炉生产时显示小锤和火星，拆除时碎片向外散开。动画在可见的居民到达现场并开始工作时触发。搬运材料和赶路时不会挥动工具。角色沿用原贴图，工作进度由游戏决定。

Dwarf Actions 为要塞模式中可见的持械近战单位添加动作，入侵者也会触发。特效由武器实际使用的招式决定：刺击带琥珀色尾迹，挥砍带浅色弯月，钝击带短促散开的冲击火花，鞭击带细长弯折的轨迹。同一把剑的斩、刺和剑柄击打会显示不同特效。角色沿用原贴图朝向目标，原版闪避和战斗结算由游戏处理。

- 底部工具栏有 **0.3×、0.5×、1×、2×** 四档，实际游戏速度取决于要塞负载。
- 同时安装两个客户端且均能使用原生动画时，关闭 Actions 总开关即可把绘制权交给已启用的 Walking。

## Renderer handoff

In native mode, both clients request `dwarf.pose` and `dwarf.smooth_movement` together. Actions has priority 20, Walking has priority 10. In basic mode, Walking requests only `dwarf.smooth_movement`. Speed-only Actions requests neither resource.

See the [current renderer contract](RENDERERS.md) and the [earlier AW 1.2 integration notes](ANVILWEAVE-1.2.md).

在 `dwarf-actions status` 或 `dwarf-walking status` 中查看 `anvilweave.behavior`。当前持有绘制权的一方显示 `active`，待命的一方显示 `idle`。采样通知与画面可能相差几刻，步态仍逐帧核对位置，吃喝也会检查当前任务和计时。详见 [Actions 使用说明](dwarf-actions/README.md) 和 [Walking 使用说明](dwarf-step/README.md)。

## Build and test

Use [PowerShell 7.3 or later](https://github.com/PowerShell/PowerShell). The default build produces Actions under `build/clients`. Choose a new or empty output directory for each run.

```powershell
./Build.ps1
./Build.ps1 -Mod Walking -OutputDirectory build/walking-client
./Build.ps1 -Mod Both -OutputDirectory build/both-clients
```

The selected directory contains installable folders under `mods/` and separate ZIPs with SHA-256 checksums under `dist/`. Copy the desired folders into an isolated test installation, keeping one copy of each mod ID. For native development use the separate [renderer build instructions](RENDERERS.md). Only that build needs Zig.

## Contribute

- Share animation ideas, clips or feedback in [Discussions](https://github.com/byayoi-org/dwarf-fortress-animation-mods/discussions).
- Report reproducible issues and find work to help with in [Issues](https://github.com/byayoi-org/dwarf-fortress-animation-mods/issues).
- See [CONTRIBUTING.md](CONTRIBUTING.md) before submitting a pull request.

Native Linux support is open for investigation. Windows is the supported platform for the builds above.

The original mod code is available under the [MIT License](LICENSE). MinHook and Hacker Disassembler Engine retain their notices under `dwarf-render-core/native/vendor/minhook`.

# Dwarf Fortress Animation Mods

由月之神社同人社区开发维护。 [社团官网](https://byayoi.org/)

Created by 夜葵. Current releases are [Dwarf Actions 0.8.0](dwarf-actions/README.md) and [Dwarf Walking 0.2.13](dwarf-step/README.md). Actions includes Walking.

| Mod | What it adds |
| --- | --- |
| [Dwarf Actions](https://steamcommunity.com/sharedfiles/filedetails/?id=3842882430) | Walking, work, combat and hit reactions, plus four simulation speeds |
| [Dwarf Walking](https://steamcommunity.com/sharedfiles/filedetails/?id=3826773394) | Legacy standalone walking mod. New features are developed in Actions. |

## Dwarf Actions 0.8.0

**WALK** is the default. Dwarves take alternating steps, including on ramps, stairs and visible lower floors. Other upright humanoids also step and cats and dogs hop. Left-click **DF / WALK** to switch movement. Right-click it to toggle walking, work and combat independently. Changes persist across sessions. Disabling combat also disables hit reactions.

Actions works on its own. It reads the existing step angle, duration, facing, creature and lower-floor preferences from `dfhack-config/dwarf-step.json`. Its five switches share `dfhack-config/dwarf-actions.json`. Optional [AnvilWeave](https://github.com/byayoi-org/AnvilWeave) 1.1.1 coordinates renderer handoff with Walking 0.2.13. Use `anvilweave ui features dwarf_actions_playtest` to manage Actions in a fortress. With DwarfTalk 0.70 or later, `dwarf-actions talk on` enables a brief lean for visible, stationary speakers. This option defaults to off.

Watch miners lean into a wall, woodcutters sweep toward a tree and builders strike with a broad mallet. A small hammer marks workshop and furnace production. Demolition scatters a short burst of fragments. These animations play when visible citizens are working at the job site. Fetching materials and walking between jobs do not trigger a strike. The mod reads the game's effect sheets at runtime and leaves unit sprites and job progress unchanged.

Dwarf Actions adds armed melee animations for visible fortress combatants, including invaders. The selected weapon move determines the effect: an amber thrust trail, a pale cutting crescent, a compact impact burst, or a curved whip trail. A sword can slash, thrust, or strike with its pommel. Attacks turn and tilt the original sprite toward the target. Confirmed misses and hits can move the defender slightly within its tile, while the game handles dodges and combat outcomes.

- **Simulation speed**. The bottom toolbar offers **0.3×**, **0.5×**, **1×** and **2×**. The presets set the simulation cap to 30, 50, 100 or 200 ticks per second. Actual speed depends on fortress performance. The graphics FPS cap and pause are controlled separately.
- **Movement**. DF uses the base smooth-movement timing with no gait. Both modes support work and combat.
- **Requirements**. Windows x64, Steam Dwarf Fortress 53.17, DFHack 53.17-r1 and graphical SDL 2D. Fully restart through DFHack after an update. Existing fortresses are supported.
- **Console commands**. Use `dwarf-actions on`, `dwarf-actions off` or `dwarf-actions status`. Set each category with `dwarf-actions walk on`, `dwarf-actions work off` or `dwarf-actions combat off`. Each accepts on or off. The master switch keeps the category choices.
- **Gait options**. Use `dwarf-actions walk angle 10` (0–14 degrees), `dwarf-actions walk duration 200` (100–300 ms), or `dwarf-actions walk facing on`, `dwarf-actions walk creatures on`, `dwarf-actions walk lower on`. Each toggle accepts off as well.

## 简体中文

Actions 0.8.0 已内置 Walking。默认开启 WALK，保留坡道、楼梯、可见下层、其他人形单位和猫狗的移动动画。左键点击 **DF / WALK** 切换步态，右键打开动作设置，可分别开关行走、工作和战斗。战斗开关也控制受击反馈。设置会自动保存。安装 AnvilWeave 1.1.1 后可以在管理中心统一调整五个开关。详见[联动说明与 Lua 示例](dwarf-actions/README.md)。

矿工朝矿壁挥镐，伐木工朝树干挥砍。建造时显示宽头木槌和木屑，工坊与熔炉生产时显示小锤和火星，拆除时碎片向外散开。动画在可见的居民到达现场并开始工作时触发。搬运材料和赶路时不会挥动工具。角色沿用原贴图，工作进度由游戏决定。

Dwarf Actions 为要塞模式中可见的持械近战单位添加动作，入侵者也会触发。特效由武器实际使用的招式决定：刺击带琥珀色尾迹，挥砍带浅色弯月，钝击带短促散开的冲击火花，鞭击带细长弯折的轨迹。同一把剑的斩、刺和剑柄击打会显示不同特效。角色沿用原贴图朝向目标，原版闪避和战斗结算由游戏处理。

- 底部工具栏有 **0.3×、0.5×、1×、2×** 四档，实际游戏速度取决于要塞负载。
- 只需安装 Actions。与独立 Walking 0.2.13 和 AnvilWeave 1.1.1 同装时，关闭 Actions 总开关即可把绘制权交给已启用的 Walking。
- 支持 Windows x64、Steam 版《矮人要塞》53.17、DFHack 53.17-r1 和 SDL 2D 图形模式。订阅或更新后请完整重启游戏，现有要塞存档可直接使用。

## AnvilWeave 1.2

[Integration tests and compatibility notes / 实机联测与兼容记录](ANVILWEAVE-1.2.md)

Actions and Walking each request `dwarf.pose` and `dwarf.smooth_movement` as a group. Priority 20 takes precedence over 10. A blocked mod leaves both resources free for other owners. Only the active renderer follows movement events. Actions can also use work and daily activity events. Visible citizens gently lean when eating or drinking with work animations enabled.

在 `dwarf-actions status` 或 `dwarf-walking status` 中查看 `anvilweave.behavior`。当前持有绘制权的一方显示 `active`，待命的一方显示 `idle`。采样通知与画面可能相差几刻，步态仍逐帧核对位置，吃喝也会检查当前任务和计时。详见 [Actions 使用说明](dwarf-actions/README.md) 和 [Walking 使用说明](dwarf-step/README.md)。

## Build and test

The supported runtime is Windows x64 with Steam Dwarf Fortress 53.17, DFHack 53.17-r1, and the SDL 2D graphics renderer. Install [PowerShell 7](https://github.com/PowerShell/PowerShell) and [Zig 0.13.0](https://ziglang.org/download/) to build. Put `zig` on your PATH or pass `-Zig` with the full path to `zig.exe`.

```powershell
./Build.ps1
# Actions is the default. Build the legacy package separately if needed.
./Build.ps1 -Mod Actions -OutputDirectory build/actions
./Build.ps1 -Mod Walking -OutputDirectory build/walking
./Build.ps1 -Mod Both -OutputDirectory build/both
```

The builder runs the native self-tests and writes the mod folders under `build/mods/` by default. For in-game testing, copy the desired folder into the local Dwarf Fortress data directory's `mods/` folder, fully restart DF with DFHack, and load a test fortress. Keep one installed copy of each mod ID in the test environment so DFHack loads the intended scripts. Run `dwarf-actions status` or `dwarf-walking status` in the DFHack console to check which build and renderer loaded.

### Collecting renderer status for a bug report

These steps target the supported Windows and DFHack 53.17-r1 setup. Include the status for the mod involved in the problem; if Actions and Walking interact, include both.

1. Launch Dwarf Fortress with DFHack and load the affected fortress. Wait until the map is loaded.
2. Find the DFHack console window that opens alongside the game; check the taskbar or use Alt+Tab if it is behind the game window.
3. Run the matching command and press Enter:
   - `dwarf-actions status` for mining, woodcutting, work poses, or other Actions animations.
   - `dwarf-walking status` for walking animations.
4. For missing mining or woodcutting animations, move the camera so the affected worker is visible on the current floor and collect the status while that worker is performing the job. This lets the status include the active actors and renderer state.
5. Copy the complete command and JSON output, including any `error` or `native` fields. Use the console window's normal selection and copy commands (for example, drag to select in Windows Terminal and press Ctrl+Shift+C, or use **Edit → Mark** and **Edit → Copy** in the classic Windows console).
6. Paste the output into the GitHub issue under a **Renderer status** heading. Also include the mod version, DF and DFHack versions, operating system, graphics renderer, other graphics mods, and the steps to reproduce the problem.

Do not trim the JSON to only the fields that look relevant. If the command prints an error instead of JSON, copy that error as well.

## Contribute

- Share animation ideas, clips or feedback in [Discussions](https://github.com/byayoi-org/dwarf-fortress-animation-mods/discussions).
- Report reproducible issues and find work to help with in [Issues](https://github.com/byayoi-org/dwarf-fortress-animation-mods/issues).
- See [CONTRIBUTING.md](CONTRIBUTING.md) before submitting a pull request.

Native Linux support is open for investigation. Windows is the supported platform for the builds above.

The original mod code is available under the [MIT License](LICENSE). The bundled MinHook and Hacker Disassembler Engine code retain their own notices in the two `native/vendor/minhook` directories.

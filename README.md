# Dwarf Fortress Animation Mods

Maintained by 夜葵. This repository contains two independently installable Dwarf Fortress mods and their shared renderer.

| Mod | What it adds |
| --- | --- |
| [Dwarf Actions](https://steamcommunity.com/sharedfiles/filedetails/?id=3842882430) | Layered walking, mining and woodcutting swings, work poses, idle breathing and simulation speed controls |
| [Dwarf Walking](https://steamcommunity.com/sharedfiles/filedetails/?id=3826773394) | Short walking motions for dwarves, other humanoids and some pets, including steps on ramps and stairs |

Actions can switch between the two walking styles when a compatible Walking build is installed. Each mod can also run on its own.

## Build and test

The supported runtime is Windows x64 with Steam Dwarf Fortress 53.17, DFHack 53.17-r1, and the SDL 2D graphics renderer. Install [PowerShell 7](https://github.com/PowerShell/PowerShell) and [Zig 0.13.0](https://ziglang.org/download/) to build. Put `zig` on your PATH or pass `-Zig` with the full path to `zig.exe`.

```powershell
./Build.ps1
# Or build either mod into a separate output directory
./Build.ps1 -Mod Actions -OutputDirectory build/actions
./Build.ps1 -Mod Walking -OutputDirectory build/walking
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

- Share animation ideas, clips or feedback in [Discussions](https://github.com/CN-Xuan/dwarf-fortress-animation-mods/discussions).
- Report reproducible issues and find work to help with in [Issues](https://github.com/CN-Xuan/dwarf-fortress-animation-mods/issues).
- See [CONTRIBUTING.md](CONTRIBUTING.md) before submitting a pull request.

Native Linux support is open for investigation. Windows is the supported platform for the builds above.

The original mod code is available under the [MIT License](LICENSE). The bundled MinHook and Hacker Disassembler Engine code retain their own notices in the two `native/vendor/minhook` directories.

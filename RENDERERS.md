# Native rendering through AnvilWeave

Dwarf Actions 0.8.3 and Dwarf Walking 0.2.16 ship as Lua clients. AnvilWeave (AW) supplies the only eligible native renderer files. A DLL left over from an older client is never a fallback.

| Client | Key in the verified component's `abi` table | Required ABI | AW file | Lua entry point |
| --- | --- | --- | --- | --- |
| Actions 0.8.3 | `actions` | `0.8.2` | `dwarf-actions-renderer.dll` | `luaopen_dwarf_actions_renderer` |
| Walking 0.2.16 | `walking` | `0.2.15` | `dwarf-step-native.dll` | `luaopen_dwarf_step_native` |

## Client checks

1. AW must approve the host for both `smooth-movement` and `unit-renderer-v1`. The smooth-movement plugin must be loaded. Native modes require Windows x64 and SDL 2D.
2. Before loading, check `aw.components()['unit-renderer-v1']`. The component must report `state == 'verified'` and the exact ABI for the client. A verified package for Actions 0.8.1 and Walking 0.2.14 does not qualify.
3. Use only the fixed file under AW's `scripts_modinstalled/internal/anvilweave/unit-renderer-v1/`. The returned module must pass the client's version and feature checks. The native install path also validates the smooth-movement binary.

If native verification fails, Actions keeps the speed controls and leaves animation resources free. Walking can still use basic smooth movement when AW approves the plugin. Without AW, Walking stays inactive. Fully restart DFHack after changing native packages.

## Build renderer candidates

The ordinary `Build.ps1` command packages Lua clients. For native development, install [Zig 0.13.0](https://ziglang.org/download/) and PowerShell 7.3 or later. Put Zig on PATH or pass `-Zig` with the path to the executable. Build both renderers into a fresh directory.

```powershell
./Build.ps1 -Mod Both -RenderersOnly -OutputDirectory build/renderer-candidates
```

This runs the shared render core's native self-tests. The `native/` directory contains the compiler outputs and build records. The `components/` directory contains the two staging trees with DLLs and license notices. Keep those trees out of the game's `mods/` directory.

## Validate in a private AW build

Use a fresh development copy of AW that has its host policy file and no existing `unit-renderer-v1/` directory. From this repository run the staging command.

```powershell
./Stage-Renderers.ps1 -Mods ./build/renderer-candidates/components -AnvilWeave ./staging/anvilweave
```

Staging copies files and prints hashes. AW maintainers must separately review each binary, its actual ABI and the supported plugin layout. Update the component digest list, ABI metadata, package marker, manifest and host policy in the private build. Keep the verified component report tied to the reviewed hashes.

Check the actual module paths, both movement modes, work snapshots, resource handoff, shutdown and rollback on each proposed host. Repeat with missing components, wrong ABI, an unavailable plugin and AW absent. A successful build or self-test alone cannot establish in-game compatibility.

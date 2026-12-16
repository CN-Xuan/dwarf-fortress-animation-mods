# Optional native rendering through AnvilWeave

Dwarf Actions 0.8.2 and Dwarf Walking 0.2.15 include native support for Windows x64, Steam DF 53.17, DFHack 53.17-r1 and 53.17-r2, SDL 2D. Existing AW 1.29 installations keep using the bundled renderers. Updating AW alone cannot retrofit older animation clients.

## Contract for AW maintainers

The clients recognize a future AW host profile named `unit-renderer-v1`. The contract was exercised in a private 1.30 development build. The public AW 1.29 package does not ship these binaries.

1. Maintain the platform and game version checks in each client. AW must explicitly approve the exact host for both `unit-renderer-v1` and `smooth-movement`. Approval of `fortress-lua` does not apply.
2. Build both DLLs from the shared render core, preserving the client's version, Lua exports and feature checks. Update the smooth-movement hash, layout and validation tests together for each supported plugin build.
3. Stage only trusted binaries and notices in the AW package. Use a fresh development copy of AW. From this repository, run the following after building both mods.

```powershell
./Stage-Renderers.ps1 -Mods ./build/mods -AnvilWeave ./staging/anvilweave
```

The script copies the two binaries and license notices into `scripts_modinstalled/internal/anvilweave/unit-renderer-v1/`. Use the actual directory containing both mod folders for `-Mods`. It leaves the AW policy unchanged. Include the files in AW's packaging checks and manifest before distribution.

| File | Lua entry point | Client version |
| --- | --- | --- |
| `dwarf-actions-renderer.dll` | `luaopen_dwarf_actions_renderer` | 0.8.2 |
| `dwarf-step-native.dll` | `luaopen_dwarf_step_native` | 0.2.15 |

Test each proposed host in a private copy. For example, the following entry in AW's `host-policies.lua` was tested alongside the existing smooth-movement profile.

```lua
['unit-renderer-v1'] = {
    {platform='windows', df='53.17', releases={'53.17-r2'}},
},
```

Verify the loaded module paths in the game process, both movement modes, pose handoff, teardown and rollback. Repeat with AW absent. A missing AW renderer permits the bundled renderer only on its known hosts. On a later host with only command approval, standalone Walking can use basic smooth movement. Actions requires native rendering. A mismatched native module fails its startup checks. Fully restart DFHack after changing native packages.

A compatible native update can then ship in AW alone for players using AW. Changes to the game's Lua structures, graphics API, client ABI or the clients' own checks can still require client updates. Players running standalone need an updated mod for a new host.

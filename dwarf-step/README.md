# Dwarf Walking 0.2.12

Windows x64，DF 53.17，DFHack 53.17-r1，SDL 2D。关闭游戏，将 ZIP 解压到游戏的 mods 目录，确认存在 `mods/dwarf-walking/info.txt`。重启后进入要塞，用 `dwarf-walking status` 查看状态。

独立版可单独运行。可选安装 AnvilWeave 1.1.1，用 `anvilweave ui features dwarf_step` 控制步态、朝向、其他生物和可见下层。设置沿用 `dfhack-config/dwarf-step.json`。清理客户端后可运行 `dwarf-walking anvilweave` 重新连接。

Actions 0.7 内置行走，接管时请使用它自己的控制项。独立版在已接入前置且偏好开启时等待接手。其他绘制者可通过 `dwarf.pose` 协调，Walking 优先级 10。同步释放失败时请检查申请的第三个返回值，不要强行启动绘制。

```lua
local m = reqscript('anvilweave').mod('my_overlay',1)
m:listen('dwarf_step','movement','watch',function(data) print(data.count) end)
```

movement 按采样汇总变化，count 是本次变化数，total 是本轮累计，generation 标识启动轮次。`m:call('dwarf_step','status')` 返回运行状态，`m:call('dwarf_step','gait',{id=unit_id})` 查询当前层快照中的步态。成功但无匹配时返回 true 和 nil。步态方向表示最近一步，不代表单位仍在移动。

Standalone Walking works without AnvilWeave. Install AnvilWeave 1.1.1 for coordinated handoff and shared controls. Restart after installing or updating. Actions 0.7 has its own walking renderer and takes precedence.

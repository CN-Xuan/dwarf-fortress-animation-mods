# Dwarf Walking 0.2.13

由月之神社同人社区开发维护。 [社团官网](https://byayoi.org/)

<img src="preview.png" alt="Dwarf Walking" width="320">

Windows x64，DF 53.17，DFHack 53.17-r1，SDL 2D。关闭游戏，将 ZIP 解压到游戏的 mods 目录，确认存在 `mods/dwarf-walking/info.txt`。重启后进入要塞，用 `dwarf-walking status` 查看状态。

独立版可单独运行。可选安装 AnvilWeave 1.1.1，用 `anvilweave ui features dwarf_step` 控制步态、朝向、其他生物和可见下层。设置沿用 `dfhack-config/dwarf-step.json`。清理客户端后可运行 `dwarf-walking anvilweave` 重新连接。

Actions 0.8 内置行走，接管时请使用它自己的控制项。独立版在已接入前置且偏好开启时等待接手。其他绘制者可通过 `dwarf.pose` 协调，Walking 优先级 10。同步释放失败时请检查申请的第三个返回值，不要强行启动绘制。

使用 AnvilWeave 1.2 时，独立版一起申请 `dwarf.pose` 和 `dwarf.smooth_movement`。只有获准绘制的一方订阅移动开始、停止、步进、转向和跨层事件。视野切换时，连续的同层移动可以沿用原来的左右脚顺序。原生逐帧采集仍核对位置、坡道、楼梯、宠物和其他居民。延迟的事件不会重复迈步。

`dwarf-walking status` 中的 `anvilweave.behavior` 在监听时显示 `active`，待命时为 `idle`，旧库为 `standalone`。监听失效后显示 `unavailable`，继续逐帧采集。运行 `dwarf-walking anvilweave` 重试。`steps` 仅累计与实测起终点吻合的步进通知，`resumed` 统计重新进入采集范围后沿用步序的次数。

```lua
local m = reqscript('anvilweave').mod('my_overlay',1)
m:listen('dwarf_step','movement','watch',function(data) print(data.count) end)
```

movement 按采样汇总变化，count 是本次变化数，total 是本轮累计，generation 标识启动轮次。`m:call('dwarf_step','status')` 返回运行状态，`m:call('dwarf_step','gait',{id=unit_id})` 查询当前层快照中的步态。成功但无匹配时返回 true 和 nil。步态方向表示最近一步，不代表单位仍在移动。

With AnvilWeave 1.2 the visible `gait` snapshot can include `moving`, `direction`, `move_tick` and `turn_tick` from a matching observation. Missing fields mean unknown. These samples can lag the current frame.

Standalone Walking works without AnvilWeave. Version 1.1.1 enables shared controls and pose handoff. Version 1.2 adds movement observations and claims both pose and smooth movement together. Restart after installing or updating. Actions includes its own walking renderer and takes precedence.

# Dwarf Actions 0.8.2

由月之神社同人社区开发维护。 [社团官网](https://byayoi.org/)

<img src="preview.png" alt="Dwarf Actions" width="320">

内置的 Walking 已同步改进生物在拖屏、可见下层和楼梯坡道上的移动。选择 WALK 即可使用，无需额外订阅。

Windows x64，Steam 版 DF 53.17、DFHack 53.17-r1 或 53.17-r2，SDL 2D 图形模式。关闭游戏，把 ZIP 解压到游戏的 `mods` 目录，确认 `mods/dwarf-actions/info.txt` 存在。完整重启后进入要塞，执行 `dwarf-actions status` 检查状态。内置 Walking，独立运行不需要额外 Mod。

当前 AW 1.29 可协调绘制权。未来的 AW 若为当前环境提供已验证的同接口渲染器，Actions 会优先使用它。原生组件仍会校验 smooth-movement 文件。

安装 AnvilWeave 1.1.1 或更高的 1.x 版本后，可在 `anvilweave ui features dwarf_actions_playtest` 管理总开关、内置步态、工作动画、战斗动画和说话动作。执行 `dwarf-actions anvilweave` 可重连。工具栏右键菜单和管理中心共用 `dfhack-config/dwarf-actions.json`。

说话动作默认关闭。需要 DwarfTalk 0.70 的实时对白通知，使用 `dwarf-actions talk on` 开启。只对当前视野内站定的居民尝试播放一次轻微侧身。自言自语、重放旧记录、正在移动或已有优先动作时跳过。`dwarf-actions talk off` 随时关闭。

## 与 Walking 同装

使用 AnvilWeave 1.1.1 时，Actions 以优先级 20 申请 `dwarf.pose`，独立 Walking 的优先级为 10。使用 AnvilWeave 1.2 时，Actions 和 Walking 0.2.15 一起申请 `dwarf.pose` 和 `dwarf.smooth_movement`，等待时不占其中任何一项。`dwarf-actions walk off` 切换到原版移动，Actions 仍负责其他动画。`dwarf-actions off` 停止整个渲染器，已启用的独立 Walking 才会接手。交接时保留 `dfhack-config/dwarf-step.json` 中的步幅、时长和朝向等偏好。

## 可选的 AnvilWeave 1.2 行为事件

内置 WALK 使用移动、转向和跨层通知辅助步态。工作开始可校准首次挥动的时间，仍然核对具体任务、地点和动作槽。工作开关同时控制轻微的进食和饮酒动作。只有到达现场、任务计时已开始、没有移动且可见的站立公民才会播放。吃喝、睡眠和休息期间暂停说话侧身。不会改变任务进度或人物状态。

`dwarf-actions status` 的 `anvilweave.behavior` 在监听时显示 `active`，待命时为 `idle`，旧库为 `standalone`。`move_events`、`work_events`、`life_events` 统计通知，`steps` 统计和实测位置吻合的步进，`work_matches` 和 `life_matches` 统计通过核对的采集次数。切换订阅时计数重新开始。监听失效时显示 `unavailable`，继续用原采集器。运行 `dwarf-actions anvilweave` 重试。无前置时保留原有的移动和工作动画。

## Lua 接口

在已加载的要塞中，用自己模组的 ID 替换 `my_overlay`。切换存档后重新获取客户端。

```lua
local m = reqscript('anvilweave').mod('my_overlay', 1)
local ok, state = m:call('dwarf_actions_playtest', 'status')
if ok then print(state.mode, state.owner, state.talk) end
```

- `status` 返回开关、当前模式 `walking / vanilla / off`、绘制权状态 `state`、持有者 `owner` 和累计说话动作数 `gestures`。
- `m:call('dwarf_actions_playtest', 'gait', {id=unit_id})` 在有可用步态时返回 `true` 和含 `id, style, step, side, generation` 的快照。没有匹配的步态时返回 `true, nil`。服务不可用时第一个返回值为 `false`。
- `m:listen('dwarf_actions_playtest', 'movement', 'steps', function(e) print(e.count) end)` 只接收内置步态的移动汇总。`count` 是本次变化数，`total` 是这一代 `generation` 的累计值。
- `animation.changed` 仅在开关变化后发送 `key` 和 `enabled`。说话动作仅使用首位说话者的编号和对白类型，不记录内容。

Actions works on its own. Optional AnvilWeave 1.1.1 adds shared switches and cooperative control of `dwarf.pose`. Version 1.2 adds grouped ownership with `dwarf.smooth_movement`, movement and work timing, and subtle eating and drinking poses under the work switch. A matching `gait` observation can include `moving`, `direction`, `move_tick` and `turn_tick`. Missing fields mean unknown. The optional speaking gesture requires DwarfTalk 0.70 or later and is off by default. Use `dwarf-actions talk on` in a fortress to try it.

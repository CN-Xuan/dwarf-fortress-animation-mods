# Dwarf Walking 0.2.15

由月之神社同人社区开发维护。 [社团官网](https://byayoi.org/)

<img src="preview.png" alt="Dwarf Walking" width="320">

按住鼠标中键拖动画面时，普通动物会继续平滑移动，猫狗会小跳，双足类人生物会交替迈步。可见下层、坡道和相连楼梯也支持这些动作。多个生物挤在同一格、画面被遮挡或切换观察楼层时，无法确认路径的动作会跳过。

`dwarf-walking creatures off` 关闭其他类人生物的迈步和猫狗的小跳，保留基础平滑移动。`dwarf-walking lower off` 关闭可见下层动画。

适用于 Windows x64、Steam DF 53.17 和 SDL 2D。关闭游戏，将 ZIP 解压到游戏的 mods 目录，确认存在 `mods/dwarf-walking/info.txt`。已通过创意工坊订阅的玩家请等待 Steam 下载完成，避免同时安装两份。完整重启 DFHack，进入要塞后用 `dwarf-walking status` 检查 `renderer_mode`。

| 环境 | 模式 | 功能 |
| --- | --- | --- |
| DFHack 53.17-r1、53.17-r2 | `native_gait` | 自带完整步态、朝向、角度、时长、其他生物和可见下层动画。AW 可选。 |
| 未来由 AW 验证的相同游戏版本 | `native_gait` | 需要 AW 同时提供匹配的原生渲染器和对应的兼容性声明。 |
| 未来仅通过 AW 平滑移动验证的版本 | `smooth_movement` | 仅保留平滑移动、朝向和下层动画，暂停自定义步态、宠物跳跃和步态快照。 |

AW 1.29 没有内置原生渲染器。支持主机清单的 AW 可单独验证 `smooth-movement` 命令。基础模式只申请 `dwarf.smooth_movement`，停止或让出时恢复原设置。未知环境不会载入旧 DLL。

两个模式都沿用 `dfhack-config/dwarf-step.json`。清理 AW 客户端后可运行 `dwarf-walking anvilweave` 重新连接。

## 原生步态与动作协调

独立版可单独运行。安装 AnvilWeave 1.1.1 或更高的 1.x 版本后，可用 `anvilweave ui features dwarf_step` 控制步态、朝向、其他生物和可见下层。

Actions 0.8 内置行走，接管时请使用它自己的控制项。独立版在已接入前置且偏好开启时等待接手。其他绘制者可通过 `dwarf.pose` 协调，Walking 优先级 10。同步释放失败时请检查申请的第三个返回值，不要强行启动绘制。

使用 AnvilWeave 1.2 时，独立版一起申请 `dwarf.pose` 和 `dwarf.smooth_movement`。只有获准绘制的一方订阅移动开始、停止、步进、转向和跨层事件。视野切换时，连续的同层移动可以沿用原来的左右脚顺序。原生逐帧采集仍核对位置、坡道、楼梯、宠物和其他居民。延迟的事件不会重复迈步。

`dwarf-walking status` 中的 `anvilweave.behavior` 在监听时显示 `active`，待命时为 `idle`，旧库为 `standalone`。监听失效后显示 `unavailable`，继续逐帧采集。运行 `dwarf-walking anvilweave` 重试。`steps` 仅累计与实测起终点吻合的步进通知，`resumed` 统计重新进入采集范围后沿用步序的次数。

```lua
local m = reqscript('anvilweave').mod('my_overlay',1)
m:listen('dwarf_step','movement','watch',function(data) print(data.count) end)
```

movement 按采样汇总变化，count 是本次变化数，total 是本轮累计，generation 标识启动轮次。`m:call('dwarf_step','status')` 返回运行状态，`m:call('dwarf_step','gait',{id=unit_id})` 查询当前层快照中的步态。成功但无匹配时返回 true 和 nil。步态方向表示最近一步，不代表单位仍在移动。

With AnvilWeave 1.2 the visible `gait` snapshot can include `moving`, `direction`, `move_tick` and `turn_tick` from a matching observation. Missing fields mean unknown. These samples can lag the current frame.

## Compatibility summary

Full native gait runs on DFHack 53.17-r1 and 53.17-r2 with or without AW. Later AW builds can supply a matching renderer for an approved host. Command-only support enables basic movement without custom gait. Restart the game after updating. Actions includes Walking and takes priority.

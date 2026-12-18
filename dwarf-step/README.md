# Dwarf Walking 0.2.16

由月之神社同人社区开发维护。 [社团官网](https://byayoi.org/)

<img src="preview.png" alt="Dwarf Walking" width="320">

Dwarf Walking 让单位在格子间平滑移动。可用 `dwarf-walking facing off` 关闭方向翻转，`dwarf-walking lower off` 关闭下层动画。

**本版需要 AnvilWeave 1.30 或更高的 1.x 版本，以及已加载的 DFHack smooth-movement 插件。** 请使用通过 AW 验证的游戏和 DFHack 组合，更新后完整重启。将 ZIP 解压到游戏的 mods 目录，确认存在 `mods/dwarf-walking/info.txt`，避免同时安装两份。

进入要塞后用 `dwarf-walking status` 检查 `renderer_mode`。兼容性由 AW 主机清单决定，本包不含 DLL，也不会使用旧目录中残留的渲染器。

| 环境 | 模式 | 功能 |
| --- | --- | --- |
| AW 通过平滑移动验证 | `smooth_movement` | 平滑移动、朝向、下层动画。仅占用 `dwarf.smooth_movement`，让出时恢复原设置。 |
| AW 同时验证并提供匹配的原生组件，使用 SDL 2D | `native_gait` | 增加交替迈步、步态角度、时长、宠物跳跃和步态快照。 |
| 缺少前置、插件或验证 | `unsupported` | 停止启动，可用 `anvilweave doctor` 排查。 |

Walking 0.2.16 使用 0.2.15 版渲染器接口。AW 未报告组件接口版本、版本不符或仅支持平滑移动时，保留基础模式。原生模式下，可使用 `dwarf-walking creatures off` 关闭其他类人生物的迈步和猫狗的小跳。可见下层、坡道和相连楼梯也支持这些动作。多个生物挤在同一格或视野被遮挡时，无法确认路径的动作会跳过。

两个模式都沿用 `dfhack-config/dwarf-step.json`。清理 AW 客户端后可运行 `dwarf-walking anvilweave` 重新连接。

## 原生步态与动作协调

可用 `anvilweave ui features dwarf_step` 控制当前模式提供的选项。

Actions 0.8 内置行走，接管时请使用它自己的控制项。独立版在已接入前置且偏好开启时等待接手。其他绘制者可通过 `dwarf.pose` 协调，Walking 优先级 10。同步释放失败时请检查申请的第三个返回值，不要强行启动绘制。

原生模式一起申请 `dwarf.pose` 和 `dwarf.smooth_movement`。只有获准绘制的一方订阅移动开始、停止、步进、转向和跨层事件。视野切换时，连续的同层移动可以沿用原来的左右脚顺序。原生逐帧采集仍核对位置、坡道、楼梯、宠物和其他居民。延迟的事件不会重复迈步。

`dwarf-walking status` 中的 `anvilweave.behavior` 在监听时显示 `active`，待命时为 `idle`，旧库为 `standalone`。监听失效后显示 `unavailable`，继续逐帧采集。运行 `dwarf-walking anvilweave` 重试。`steps` 仅累计与实测起终点吻合的步进通知，`resumed` 统计重新进入采集范围后沿用步序的次数。

```lua
local m = reqscript('anvilweave').mod('my_overlay',1)
m:listen('dwarf_step','movement','watch',function(data) print(data.count) end)
```

movement 按采样汇总变化，count 是本次变化数，total 是本轮累计，generation 标识启动轮次。`m:call('dwarf_step','status')` 返回运行状态，`m:call('dwarf_step','gait',{id=unit_id})` 查询当前层快照中的步态。成功但无匹配时返回 true 和 nil。步态方向表示最近一步，不代表单位仍在移动。

With AnvilWeave 1.2 the visible `gait` snapshot can include `moving`, `direction`, `move_tick` and `turn_tick` from a matching observation. Missing fields mean unknown. These samples can lag the current frame.

## Compatibility summary

Requires AnvilWeave 1.30+ (API 1) and a loaded smooth-movement plugin on an approved host. Run `dwarf-walking status` in a fortress. Basic mode enables smooth movement, facing and lower-floor animation. Native gait additionally requires SDL 2D and a verified AW unit renderer reporting Walking ABI 0.2.15. Missing or older ABI information keeps Walking in basic mode. Walking ships no DLL. Restart the game after updating. Actions takes priority when its renderer is active.

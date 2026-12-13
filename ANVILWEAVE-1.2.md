# AnvilWeave 1.2 动画联测

2026-12-14 在 Windows x64 的可丢弃便携副本中运行 DF 53.17、DFHack 53.17-r1、Dwarf Actions 0.8.0（4055）、Dwarf Walking 0.2.13（2063）和 DwarfTalk 0.71.0-alpha.1（9080，文字气泡，离线模式）。保持正式存档与配置不变。

## 玩家试用

Actions 已内置步态。通常只需把 Actions 和 AnvilWeave 核心包解压到独立测试环境的 `mods/`，完整重启。独立 Walking 用于只需要步态或希望关闭 Actions 后仍可行走的情况。DwarfTalk 为可选联动。`dwarf-actions work on` 包含工作、进食和饮酒，`dwarf-actions talk on` 开启说话者侧身。

| 运行配置 | Actions 和 Walking 的协调方式 | 检查结果 |
| --- | --- | --- |
| 没有前置 | 使用原生采集器 | 分别启用后均记录到原生旋转，Actions 重新启用后独占渲染 |
| AnvilWeave 1.1.1 | 各自申请 `dwarf.pose` | 统一设置、抢占、清理和重连通过，两个渲染器均验证了步数和通知总数 |
| AnvilWeave 1.2.0（9016） | 同时申请 `dwarf.pose` 和 `dwarf.smooth_movement` | 仅占用后者也能暂停整个渲染器，等待时第三方可取得前者。释放后恢复优先级顺序 |

Actions 优先级 20，Walking 为 10。`dwarf-actions walk off` 切换到原版步态，仍由 Actions 负责平滑移动。`dwarf-actions off` 才会交还两个资源。监听失效时回到本地逐帧采集，已获得的渲染权不变。重新执行 `dwarf-actions anvilweave` 或 `dwarf-walking anvilweave` 可恢复订阅。

## 9016 观察记录

- 内置步态运行 1,297 个游戏刻。前置共采样 432 次，Actions 收到 8,896 个移动事件、185 个工作及任务事件和 34 个生活事件。1,491 个步进与逐帧位置记录吻合。总计 1,839 次步态变化合并为 953 条通知，总数一致。测试中还收到两条自然对话，未触发可见的说话者侧身。另用测试通知验证了 4.5 度侧身和关闭时取消。
- 独立 Walking 接手后运行 490 个游戏刻。3,739 个移动事件中，2,307 个步进与逐帧位置记录吻合。2,606 次步态变化合并为 489 条通知。两次测试在 120 帧窗口内均采集 119 次，符合定时器边界允许的一帧差异。
- 事件以公民为对象，逐帧检测还会处理其他居民、宠物、视野边缘和楼层切换，两者计数范围不同。事件晚于实际步进时只确认一次，不重放该步。切换视野后观察到沿用步序。
- 另外把视野转到餐厅和工坊，用 `work_status()` 的旋转增量、最近单位编号和非零角度，对照当时的进食、饮酒和工坊记录。三类均实际绘制。睡眠和休息只阻止说话侧身，未增加卧姿。相关状态判断由离线测试覆盖。
- 手动移除事件监听后两边都可退回本地采集，重新连接后恢复订阅。重复 ID 会阻止启动，去掉冲突声明后正常恢复。返回标题时两边均已释放绘制权，重新读档后 Actions 恢复整组持有，前置采样数与移动事件数均从零开始。此次为短程验证，未测长期稳定性、全局帧率变化或所有种族。

## 复查

1. 在组合仓库中运行 `./Build.ps1 -Mod Both -OutputDirectory build/check-animations`，选择空的新输出目录。两个渲染器均通过原生自测。Actions 共 10 个 `*_test.lua` 脚本，含 `activity_test.lua`。Walking 通过 39 个场景、4,593 项检查。AnvilWeave 另有 22 组离线测试通过。
2. 仅在已暂停且可丢弃的便携 `QA_` 存档内，使用默认开关和上述四个模组。用 DFHack 的 `lua -f` 执行 `dwarf-actions/tests/fortress_activity.lua`，依次传入 `test-copy block`、`test-copy release`、`test-copy loss`、`test-copy walking`、`test-copy return`、`test-copy active` 和 `test-copy check`，每步之间等待数个渲染帧。
3. 继续按 `dwarf-actions/tests/fortress.lua` 和 `dwarf-step/tests/lua/fortress.lua` 的说明复查设置、绘制权切换和步态通知。独立 Walking 测试前先关闭 Actions 总开关。测试会调整副本中的偏好和运行状态，结束后放弃存档更改。

# 0.1.1.0 飞行实验

首次使用先看[连接方法和停止命令](USER_GUIDE.md#连接-ksp-和回退重试)。两个脚本都附带 EXE 和 C++ 源码。用独立的 KSP 1 存档，保持 1×，关闭 SAS 和其他自动驾驶，允许 kRPC 的第二个连接 **KSP Script**。以下高度均用米。默认参数来自离线试验，需按载具调整。

**保留节流阀并接管用 `release`，切推力用 `cut`。** 正常停止或脚本报错时，宿主会尝试将已接管的节流阀归零。断线时节流阀可能保持原值。分级、松夹和固体发动机点火不能撤销。

## 1　定高悬停

先用 `demo` 测试。已在演示中可跳过第一行。加载后等 **Loaded** 再设参数。

```text
demo
load hover.exe
param set hover.target_height 100
plot target_height height_above_pad
plot vertical_speed target_speed
plot cmd.throttle hover_bias
plot stable_s
run
```

目标相对**本段启动时的海拔**。默认进入 ±2 m 后连续保持 30 秒即达标，越界重新计时。结果看 `qualified`、最长连续时间 `best_hold_s`、带内均方根误差 `in_band_rmse_m` 和最大超调 `overshoot_m`。中途改目标会重置达标判定，全轮统计仍包含旧目标。

**在 KSP 中**先退出演示并 `connect`。选竖直、静止、有姿态控制能力的载具，手动激活可调的液体发动机，节流阀为零，推重比大于 1。可保留发射夹。执行 `run hover.exe` 会保持竖直、升节流阀，实测推力大于重力后松夹，不触发分级。它只控高度，不能消除水平漂移。**演示达标后结束，游戏达标后继续悬停**，可输入 `param set hover.target_height 65` 改目标或 `release` 接管。游戏中不要在它后面排队等待自动结束。

| 现象 | 先试哪个参数 |
|---|---|
| 接近目标时冲过头 | 调低高度外环 `height_kp` 或上升限速 `max_up`。下降限速是 `max_down` |
| 垂直速度跟不上或振荡 | 用 `plot pid.p pid.i pid.d` 看速度内环。先调 `kp`，持续偏差再加 `ki`，用 `kd` 抑制快速变化 |
| 想改验收条件 | `band` 是单侧误差，需小于目标高度。`hold_s` 是连续保持秒数 |

## 2　KSC 自动发射和入轨

仅用于 Kerbin 近赤道发射台，向东飞行，末级需可节流并能再次提供推力。**和悬停的准备不同，请保持全箭未点火、未分级**，竖直，节流阀为零，解除分级锁。连接游戏后输入以下命令。先等 **Loaded** 再执行后两行。第一轮只读，不操纵载具。

```text
load orbit.exe
param list
run
```

### 读懂分级报告

日志按 KSP 级号倒数。每个发动机的 `drop S4` 表示它将在 S4 被抛离。`never` 表示留在船上。检查报告末尾实际计划，尤其是最低级号。例如下表中的载具应把 `stage_floor` 设为 2。

| KSP 级 | 这个例子的动作 |
|---|---|
| S5 | 芯级和两枚捆绑助推器一起点火并松夹。也可先点火，在紧邻下一级松夹 |
| S4 | 两枚助推器均耗尽才分离，芯级继续工作 |
| S3 | 芯级耗尽后分离，也支持把上面级点火合到同一级 |
| S2 | 上面级点火 |
| S1、S0 | 载荷、降落伞等，留给玩家 |

脚本读取 kRPC 的 [Stage](https://krpc.github.io/krpc/0.8.0/cpp/api/space-center/stage.html) 和各发动机的点火级、分离级，按组检查实际推力和耗尽状态。只用 [Control](https://krpc.github.io/krpc/0.8.0/cpp/api/space-center/control.html) 激活紧邻的下一级，每次等待级号确认。不跳级，不自动重发。空级、无法匹配的分离器、整流罩或其他混合动作可能阻止发射。请调整游戏分级或限制自动范围。

**脚本无法从发动机判断载荷用途**。带动力的载荷也可能被当成上面级。把 `stage_floor` 设为允许自动触发的最小整数级号，默认 0。修改后先保持 `inspect_only 1` 重跑检查。以下的 2 只适用于表中示例。

```text
param set orbit.stage_floor 2
retry
```

确认计划只包含所需动作、日志出现 **Read-only scan complete** 后再执行下面的命令。**最后一行会重新扫描并实际发射。** 请勿在扫描或飞行时手动分级、切船或重排分级。

```text
plot apoapsis periapsis target_orbit
plot orbit_phase ksp_stage
plot pitch orbit_pitch
plot cmd.throttle
param set orbit.inspect_only 0
retry
```

`retry` **保留发射开关**。更换载具或重排分级后，先设 `param set orbit.inspect_only 1` 再检查。直接 `run orbit.exe` 会重新加载只读默认值，包括 `stage_floor 0`。用 `param export` 存预设前也建议恢复只读。

### 看结果和调参

`orbit_phase` 依次为 0 点火准备、1 直升、2 转弯、3 滑行、4 圆化、5 达标。默认目标为海拔 80,000 m，远点和近点都在 ±2,000 m 内才记 `in_orbit=1` 并停机。摘要含 `ap_m`、`pe_m`、`elapsed_s`、`stages_fired`。若轨迹明显不对，及时接管。

| 现象 | 可调参数 |
|---|---|
| 转弯太早、爬不起来 | 增大相对发射台的 `turn_height`、`turn_end` 或 `turn_power`，让前段更陡 |
| 远点超出目标 | 调大 `trim_band` 提前收节流阀，或适当降低 `max_throttle`，确保仍能起飞 |
| 圆化太晚、已在下降 | 调大 `burn_lead`。默认在距远点约半个预估燃烧时间开始，参考 `time_to_ap` 与 `circularize_dv` |
| 想调整目标或时间 | `target_alt`、`tolerance` 均为海拔相关的米数，下界必须高于大气层。`timeout` 限制飞行秒数 |
| 换级时机不合适 | `dry_confirm` 为全组耗尽的持续秒数，`stage_gap` 为上一级确认后最短间隔。未观察到点火的发动机不能按耗尽处理 |

用 `param list` 看范围与单位。`stage_floor` 和 `inspect_only` 在启动时读取，修改留到下一轮。其他参数可热调，已完成的飞行阶段不会倒退。建议每次回退只改一个参数，`retry` 后用 `compare 18 19 apoapsis` 对照两轮，把编号换成实际值。

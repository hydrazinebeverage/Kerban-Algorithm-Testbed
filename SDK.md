# Kerban-Algorithm-Testbed · C++20 脚本接口（SDK 1.1）

从 [使用手册的完整示例](USER_GUIDE.md#写第一个脚本) 开始。脚本继承 `ksp::Script`，末尾用 `KSP_SCRIPT(类名)` 提供程序入口。每段脚本运行在独立进程中，具有当前用户权限。加载时就可能执行原生代码，请只使用可信文件。

## 调用顺序

| 时机 | 函数 | 应该做什么 |
|---|---|---|
| 加载和启动 | `void declare_parameters() override` | 只声明参数。加载时有独立探测进程，启动时会在新进程重做声明。保持名称、顺序和范围稳定，不连接游戏、不执行动作 |
| 每段开始 | `void setup() override` | 读首帧和已选参数，初始化本段状态。直连对象在此获取，每次重试都会新建 |
| 每个有效物理步 | `void update(double dt) override` | 必须实现。读 `state()`，计算、记录并按需发控制请求。用 `finish()` 标记本段完成 |
| 正常停止 | `void on_stop() override` | 可选。释放直连资源、记录最终指标。断线、异常或进程被终止时可能不调用 |

采样目标 20 Hz，可能跳帧。用实际 `dt` 积分，不要在更新中等待下一帧。暂停期间不推进脚本。参数探测、初始化、更新和收尾的响应时限分别是 2 s、5 s、500 ms 和 150 ms。直连调用也计时。

## 常用接口

| 在脚本内调用 | 含义 |
|---|---|
| `param("height", 50, 10, 10000, "m")` | 参数名、默认值、下限、上限、单位。数值为 double，边界包含在内，单位可省略 |
| `double h = param("height")` | 读取当前值。运行中修改在下一次有效更新可读。想持续热调就每帧取值 |
| `consumed("height")` | 一次性动作发生后标记，提示后续改动留待重试。它只负责提示，脚本应自行保存已用值或切换状态 |
| `is_demo()` | 演示模式返回 true。可在 `setup` 或 `update` 中跳过直连调用，或给出需要游戏环境的提示 |
| `const auto& s = state()` | 本次调用的只读快照。需跨帧保存时复制具体数值 |
| `record("error", e)` | 仅在 update 中使用。生成当前帧的自定义曲线，用 `plot error` 查看 |
| `metric("peak", x, ksp::Stat::Max)` | 保存本段结果，按脚本别名区分。省略模式取最近值。即使丢弃曲线也保留结果 |
| `log("Ready")` | 在终端和本轮事件日志中记录文本，每次回复最多 1023 字节 |
| `throttle(t)` | 请求油门，0 到 1 |
| `pitch(p)`、`yaw(y)`、`roll(r)` | 请求姿态输入，−1 到 1。与姿态角单位不同 |
| `finish()` | 本帧指令处理完后结束本段。有下一段就保持油门、释放接管的姿态轴，否则按 stop 收尾 |

控制请求仅在 `update` 中执行，超范围会停止脚本。每次回复最多 32 个参数或曲线字段，另有 32 个指标和 32 个已使用标记。同类名称每次回复只用一次，限 1–47 个 ASCII 字母、数字、下划线或点。单位最多 23 个 UTF-8 字节。曲线不要与内置字段、`ut`、`version` 或 `cmd.` 前缀冲突。

指标模式有 `Last`、`Min`、`Max`、`Mean`、`RMS`，同一指标保持同一模式。例如 `metric("speed_rmse", target - state().vertical_speed, ksp::Stat::RMS)`。平均值和均方根按调用次数等权计算，未调用的帧不参与。每段、每次重试重新统计。

## state() 字段与图表名

| C++ 成员 | 图表和单位 |
|---|---|
| `ut`、`elapsed`、`dt` | 游戏通用时间、本段经过时间、相邻有效帧的时间差，秒。实时横轴从连接开始，回放从本轮开始。CSV 另有 ut 和 version |
| `altitude`、`surface_altitude` | `altitude` 海拔、`agl` 离地高度，m |
| `latitude`、`longitude` | 同名，° |
| `position[i]`、`displacement[i]` | 天体固连系位置、相对本次连接首帧的位移，m。索引 0/1/2 对应 .x/.y/.z。`displacement` 是位移的模 |
| `velocity[i]`、`speed`、`vertical_speed`、`horizontal_speed` | 天体固连系速度分量和速率，m/s |
| `pitch`、`heading`、`roll` | 当地地表系 Flight 姿态角，°。近竖直时航向和滚转可能不稳定 |
| `rotation[i]` | 同一 Flight 的四元数，图表名 qx、qy、qz、qw |
| `input.pitch`、`input.yaw`、`input.roll`、`input.throttle` | 游戏在本次写入前反馈的输入。油门图名为 `throttle`，其余同名。脚本当帧请求对应 `cmd.pitch` 等，没写入时该字段缺失 |
| `mass`、`available_thrust`、`gravity` | 质量 kg、可用推力 N、天体表面重力 m/s² |

## 示例与直连

- `observe.exe` 只读。演示中的 `queue ascent.exe hold_speed.exe` 先在 10 秒内抬高目标速度，再保持 30 秒。用 `plot speed_error` 或 `plot pid.p pid.i pid.d` 查看。演示是简化的竖直运动模型，姿态为模拟数据。
- `throttle.exe`、`ascent.exe`、`hold_speed.exe` 会改油门。实机游戏需自行保持姿态，激活可调推力的发动机，保持 1×。示例没有自动着陆功能。
- `sounding.exe` 仅用于 KSP 飞行场景。按[手册](USER_GUIDE.md)准备，升油门并在推力足够时释放发射夹，向东转向后尝试地表顺向 SAS。未能切入顺向也会保持全油门。用 `plot height_above_pad` 看相对高度，`turn_at_m` 记录实际开始转向的高度。需要手动接管时用 `release`，要切断油门用 `cut`。
- 在源文件包含头文件前写 `#define KSP_DIRECT`，再调用 `context().space_center().active_vessel()`。返回的可选对象先判断是否有值。参考 [direct_read.cpp](scripts/direct_read.cpp) 和 [kRPC C++ 接口](https://krpc.github.io/krpc/latest/cpp.html)。直连会打开额外连接，在演示中不可用。直接修改的 SAS、自动驾驶等状态不受宿主的控制量回收机制管理。

- [悬停与入轨](FLIGHT.md) 分别使用 [hover.hpp](sdk/ksp/hover.hpp) 的高度控制器、[staging.hpp](sdk/ksp/staging.hpp) 的分级计划和 [orbit.hpp](sdk/ksp/orbit.hpp) 的轨道控制器。这三个头文件只计算结果，向游戏写入由对应脚本负责。
- 新版 SDK 编译的直连脚本在游戏中遇到 `setup` 或 `update` 抛出的异常时会尝试调用一次 `on_stop`。先检查初始化状态，只释放自己接管的控制。超时、断线或强制结束仍可能跳过收尾。

## 参数和存档

`param export best.toml` 保存当前值，目录默认为 `presets`，同名文件会被覆盖。用 `load ascent.exe hold_speed.exe` 后可导入下例。部分导入只改列出的项，有错则整份拒绝。别名要与加载时一致。

```toml
[ascent]
kp = 0.08

[hold_speed]
kp = 0.05
```

参数版本针对整条已加载的队列。记录从本轮第一次有效帧开始。回滚只改变参数，不重置积分器、脚本阶段或游戏。旧版 SDK 脚本在首次 setup 后才能显示参数，旧脚本在 setup 内已读过的值无法提前覆盖。要在启动前调参，请将声明移入 `declare_parameters()`，用新版 SDK 重新编译。

退出程序后再备份整个 `experiments`，包括 `lab.sqlite3` 和 `pending.sqlite3`。升级时可将已关闭的 1.0 实验目录复制到全新 1.1 目录供查询，不要混合两个实验库。旧轮次按原编号独立显示，旧版本缺少脚本前缀时仅适用于相符的单脚本。源码与导出的预设另行备份。

## 编译环境

预编译 EXE 无需编译器。工作区内便携目录自动查找同级 `p2-vcpkg`。仅复制程序到其他位置时，若仍在这台电脑，可将工程 `build/release/toolchain.txt` 复制到新 EXE 旁。换电脑请创建自己的 UTF-8 无 BOM 的 `toolchain.txt`，每行一个绝对路径，不加引号。

```text
D:/Tools/cmake/bin/cmake.exe
D:/msys64/ucrt64/bin/g++.exe
D:/msys64/ucrt64/bin/ninja.exe
D:/Tools/p2-vcpkg
```

前三行依次是 CMake、UCRT64 G++ 和 Ninja。直连还需要第四行指向装好 kRPC 0.8.0 x64-mingw-static 的 vcpkg 根目录。建议与发布版使用相同的 GCC 16.1 UCRT64。编译缓存位于 `cache`。修改源码后重新 `load 文件.cpp`，`retry` 沿用已加载的程序。

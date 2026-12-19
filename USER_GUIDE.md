# Kerban-Algorithm-Testbed 0.1.1.0 使用手册

Windows 10/11 x64。将整个压缩包解压到可写目录，双击 **KSPController.exe**。在底部 **Enter command** 逐行输入，每行按回车。Tab 补全，↑ ↓ 翻历史，`help` 看命令。

## 基本操作流程

![热调参测试流程图](flowchart.png)

![数据管理页面](data_management.png)

## Demo操作示例

可跳到[连接 KSP 和回退重试](#连接-ksp-和回退重试)，或直接看[定高悬停与自动入轨](FLIGHT.md)。

输入以下三行，日志出现 **Loaded** 时，程序加载完成。

```text
demo
exp new first
load observe.exe
```

`first` 是实验组名。一个组放多轮试验，每轮有自己的编号，如 `#1`。先在运行前把观测时间改成 3 秒。

```text
param list
param set duration 3
plot height_km
run
```

看到 **REC** 和曲线后，待日志出现 **completed**，输入下面两行，等待第二轮结束。

```text
param set duration 5
retry
```

输入 `exp end`，在 **Review trials** 勾选要保留曲线的轮次。点击 **Save selection**，实验数据存入 `experiments` 文件夹下的 SQLite 数据库。取消勾选的曲线会在再次确认后删除。若稍后再决定，点击 **Later**，用 `exp review` 或重启程序重新打开。**每轮的参数版本、结束原因和指标都会自动保留**。输入 `runs` 核对结果。

## 连接 KSP 和回退重试

先用 `disconnect` 退出演示。在 KSP 飞行场景启动 kRPC 0.8.0 TCP Server，地址 `127.0.0.1`，端口 `50000`。输入 `connect`，在游戏里允许连接，用 `status` 核对飞行器。可先用 `run observe.exe` 只读观测，结束后用 `exp end` 收组。
用独立存档测试。下面只加载脚本和调参，**不会发射**。

```text
exp new turn
load sounding.exe
```

看到 **Loaded** 后输入 `param set sounding.turn_height 2000`。高度相对发射台，默认 50 m，允许 10–10,000 m。启动前确认液体发动机已激活、油门为零、发射夹仍连接，关闭已有自动驾驶，保持 1×。**执行 `run` 会升油门并释放发射夹，转向后持续全油门**。脚本需要可用的顺向 SAS，详见 [示例说明](SDK.md#示例与直连)。

**在游戏里回退或读档后**，检测到 UT 倒退、切船或离开飞行时，当前轮停止，保留脚本和参数。等游戏恢复飞行，先改参数，再输入 `retry` 或点 **Reconnect + Retry**。它会重连并启动同组新一轮。若已手动断开，先 `connect`。重试不会替你读档或复原模拟器。

收到返回航天中心的场景通知会自动收组。完全断线时收不到通知，可用 `exp end`。收组后脚本和当前值仍可用于新组。

**断线不会发出油门归零命令，原油门可能继续生效，请在游戏里接管。**

| 命令 | 对当前轮的影响 |
|---|---|
| `stop` 或 **STOP** | 取消后续脚本，清零本轮通过 SDK 接管的油门和姿态轴。正常完成、脚本故障或正常关窗时也会尝试这样收尾 |
| `release` | 停止脚本，保留油门，归零接管的姿态轴 |
| `cut` | 停止脚本，有连接就将油门归零，即便之前只做观测 |
| `disconnect` | 中止并断开，不写回控制量。直接调用 kRPC 改过的状态由脚本或玩家处理 |

## 0.1.1.0 飞行脚本

- **悬停**　先在 `demo` 下输入 `run hover.exe`，用 `plot target_height height_above_pad` 对比目标和实际高度。游戏里会升节流阀、释放发射夹并持续悬停，达标后用 `release` 手动接管。
- **入轨**　在 KSC 新上发射台、尚未分级时输入 `run orbit.exe`，默认只读取分级表。核对分级和载荷保护后再启用发射。见[操作步骤与调参](FLIGHT.md)。

## 命令速查

表中脚本名、数值和记录编号均可替换。编号输入数字，不带 `#`。路径默认从程序旁的 `scripts` 查找，含空格的路径用双引号包住。

| 想做什么 | 输入示例 |
|---|---|
| 准备脚本 | `build my_test.cpp` 检查编译。用 `load my_test.cpp` 加载，等 **Loaded** 后调参，再 `run` |
| 直接启动 | `run observe.exe` 或 `queue ascent.exe hold_speed.exe`。自动建组，串联只记一轮。带文件名会重新加载默认值，沿用修改请用 `retry` |
| 分开调参 | `load ascent.exe hold_speed.exe` → `param set ascent.kp 0.08`。多脚本必须写前缀。单脚本可省略 |
| 同名脚本 | `load hold_speed.exe as low hold_speed.exe as high` → `param set high.target_speed 30` |
| 查看和修改 | `param list` 看范围和单位。也可改右栏数字后回车。运行中可直接改，无需 `--debug`。标有 **next trial** 的动作已执行 |
| 回看版本 | `param history`、`param diff v1 v2`、`param rollback v1`。回滚创建新版本，保留旧版本。重载脚本会刷新当前版本列表 |
| 复用过去的参数 | `param history 18` 查第 18 轮，`param rollback v2 18` 取这一轮的 v2。需先加载匹配的脚本和别名 |
| 交换参数 | `param export best.toml` 写入 `presets`，可编辑或复制到另一台电脑。在相同队列下 `param import best.toml`。不改源码 |
| 查记录 | `runs` 列出最近 100 轮，`events 18` 看日志。pending 待选，saved 已保存，summary 只留摘要 |
| 复盘曲线 | `replay 18`、`compare 18 19 vertical_speed`、`live` 回实时。用 `export 18 csv` 写到 `experiments/run-18.csv`。仅限有曲线的轮次 |
| 查看界面 | `navball` 切换导航球，`clear` 清空终端显示，`channels` 列出曲线名 |

## 图表怎么读

- `plot altitude agl` 将海拔和离地高度叠在同一图。试试 `plot velocity`、`plot displacement`、`plot attitude`（pitch、heading、roll）和 `plot input`（pitch、yaw、roll、油门）。`unplot agl` 移除一条，`unplot all` 清空图表。
- 四图自动排成 2×2。用 `columns 2` 指定 1–4 列，`columns auto` 恢复自动。拖动图标题调序。每列底部显示时间。用 `layout save` 保存布局，下次自动加载，`layout load` 手动恢复。
- 在图内或时间轴滚轮缩放、左拖平移，所有图共用时间。对左侧纵轴做同样操作只改这张图的量程。任一操作冻结全组显示，后台继续运行。**Follow** 恢复实时跟随，双击纵轴或点 **Y** 恢复自动量程。
- **看全程**。在时间下拉框选 **All** 或输入 `time all`，从本次连接的第 0 秒看到最新一帧。用 `time 30` 跟随最近 30 秒，也可选 10、120、300 秒。断开后仍能查看，重新连接后用 `replay 轮次编号` 查看已记录的旧曲线。
- **弹出单图**。点 **Pop** 或输入 `pop 1`。主窗口自动补位，图号保留。弹窗可移到副屏或勾选 **Always on top**。关闭弹窗、点 **Dock** 或再次输入相同指令，图就回到原位。

## 写第一个脚本

只加载可信的源码或 SDK 程序。编译需要[配置工具链](SDK.md#编译环境)。把下面代码保存为 UTF-8 的 `scripts/my_test.cpp`。

```cpp
#include <ksp/script.hpp>
class MyTest : public ksp::Script {
    void declare_parameters() override {
        param("offset", 0, -10, 10, "m/s");
    }
    void update(double dt) override {
        double v = state().vertical_speed + param("offset");
        record("adjusted_speed", v);
        metric("peak_speed", v, ksp::Stat::Max);
        if (state().elapsed >= 5) finish();
    }
};
KSP_SCRIPT(MyTest)
```

在演示模式中 `load my_test.cpp`，等 **Loaded**，输入 `param set offset 1.5`、`plot vertical_speed adjusted_speed`、`run`。每帧从 `state()` 读数据，`record` 画曲线，`metric` 留摘要，`finish` 结束本段。更多用法见 [SDK 接口、单位与示例](SDK.md)。

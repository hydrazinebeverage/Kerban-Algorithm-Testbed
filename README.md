# Kerban-Algorithm-Testbed

**0.1.1.0** · Windows x64 · C++20 · Kerbal Space Program 1 · kRPC 0.8.0

对KRPC脚本做参数化测试和分析。支持串联运行脚本、实时绘制/录制遥测曲线、热调参、实验数据保存/管理/回溯。

[使用手册](USER_GUIDE.md) · [定高悬停与自动入轨](FLIGHT.md) · [脚本接口](SDK.md) · [示例脚本](scripts/)

![离线演示中的速度、节流阀、高度和 PID 曲线](preview-v1.1.png)

## 0.1.1.0 飞行实验

[下载 Windows x64 便携包和校验文件](https://github.com/hydrazinebeverage/Kerban-Algorithm-Testbed/releases/tag/v0.1.1.0)

`hover.exe` 控制相对起点高度，默认目标 100 m，连续 30 秒保持在 ±2 m 内算达标。`orbit.exe` 读取原载具的 KSP 分级表，按发动机组处理助推器和芯级，尝试向东进入 Kerbin 80 km 圆轨道。首次运行只检查分级。两项均可热调参，默认值经过离线仿真，实际表现取决于载具。详见[飞行实验](FLIGHT.md)。

## 演示运行

启动 `KSPController.exe`，在底部命令栏逐行输入以下命令。离线演示无需启动游戏。

```text
demo
queue ascent.exe hold_speed.exe
plot speed_error
plot pid.p pid.i pid.d
```

第一个脚本逐步提高目标速度，第二个脚本维持速度。用 `param set hold_speed.kp 0.08` 调整第二段的比例增益，`time all` 查看全程。结束后输入 `exp end` 选择保留的曲线，参数和结果摘要会自动保存。

连接游戏前请阅读[控制权和停止方式](USER_GUIDE.md)。断线时节流阀可能保持原值。脚本是本机原生程序，只加载可信文件。

## 从源码构建

在 Windows 上准备 Git、MSYS2 UCRT64 的 GCC、Ninja、SQLite 开发库和 CMake 3.25 以上版本。以下 PowerShell 命令从本仓库根目录运行，假设 MSYS2 安装在 `D:\msys64`。预设使用仓库同级目录存放依赖，首次安装请使用空的父目录工作区。

```powershell
$env:Path="D:\msys64\ucrt64\bin;$env:Path"
git clone https://github.com/microsoft/vcpkg.git ../p2-vcpkg
$baseline = (Get-Content -Raw vcpkg.json | ConvertFrom-Json).'builtin-baseline'
git -C ../p2-vcpkg checkout $baseline
& ../p2-vcpkg/bootstrap-vcpkg.bat -disableMetrics
Push-Location ../p2-vcpkg
& ./vcpkg.exe install krpc:x64-mingw-static --host-triplet=x64-mingw-static
Pop-Location
./app-deps.ps1
cmake --preset release
cmake --build --preset release -j 4
ctest --preset release --output-on-failure
./build/release/KSPController.exe --demo
```

如果工具安装位置不同，请调整 [CMake 预设](CMakePresets.json)、[依赖安装脚本](app-deps.ps1) 和 [打包脚本](package.ps1) 中的路径。运行 `./package.ps1` 在上级目录生成便携目录、ZIP 和 SHA256 文件。预编译脚本无需本机编译器，运行自编脚本请参阅[编译环境](SDK.md#编译环境)。

目前整个项目还处于一个wip的状态，环境搭建仍然比较麻烦，在这里深表歉意。后续版本应该会在博主放寒假期间逐步进行优化，感谢大家支持！

## 项目结构

| 目录 | 用途 |
|---|---|
| [src](src/) | Win32 和 DirectX 11 桌面界面、遥测、任务队列、参数预设和 SQLite 实验库 |
| [sdk](sdk/) | C++ 脚本接口和进程通信协议 |
| [scripts](scripts/) | 观测、垂直速度闭环、悬停、分级入轨和直连示例 |
| [tests](tests/) | 离线仿真、故障处理、实验存档、指标和曲线回归测试 |

为兼容已有脚本，程序文件仍叫 `KSPController.exe`，SDK 沿用 1.1 接口版本。应用版本以 [vcpkg.json](vcpkg.json) 为准。

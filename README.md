# TTSG (Time To Say Goodbye)

显示下班倒计时的 Windows 桌面小工具，带可选的 EVA 风格倒计时面板。

![EVA 倒计时面板](images/eva-big.png)

## 原理

从 Windows 事件日志中读取特定时间段内（默认 8:30 ~ 10:30）的最早电脑开机时间作为倒计时的起始时间。如果未找到，则以程序在该时间段内的第一次启动时间为起始时间。倒计时长默认 8 小时，可在设置中修改。

## 功能

### 桌面倒计时小组件

![桌面倒计时组件](images/countdown-widget.png)

- 固定在桌面右下角显示（不遮挡其他窗口、不受 Win+D 影响、桌面刷新后自动重建，与屏幕右缘/任务栏保留 10 像素间隙）
  - 剩余 1 小时以上显示 `时:分`（白色），不足 1 小时切换为 `分:秒`（黄色）
  - 倒计时结束后改为显示负的加班时间（红色）：加班 1 小时内显示 `-分:秒`，超过 1 小时显示 `-时:分`
  - 可选圆角背景色：默认关闭（保持透明样式）；启用后填充背景色，颜色可用系统颜色选择器自定义，浅色背景下文字颜色自动适配
  - 右键倒计时窗口可隐藏，通过托盘菜单重新显示

### EVA 倒计时面板

在设置中开启「启用 EVA 倒计时」后，倒计时结束前 N 分钟（默认 5 分钟，可自定义）会弹出 EVA 风格倒计时面板：

| 弹出初期：正视图 | 约 2 秒后：右上角倾斜透明小窗 |
|---|---|
| ![EVA 正视图](images/eva-big.png) | ![EVA 倾斜小窗](images/eva-mini.png) |

- 刚弹出时为屏幕中央置顶的正视图大面板（约占屏幕 50% 大小，保持长宽比），复刻 EVA 风格的渐变框、大号数码管倒计时 `分:秒:厘秒`、`活動限界まで あと`、`内部/主電源供給システム`、`STOP / SLOW / NORMAL / RACING` 等元素
- 约 2 秒后面板一边缩小一边转为 3D 透视倾斜视角，停靠到桌面右上角并持续置顶；只有倾斜面板矩形以外的区域透明，面板本体保持不透明
- 倒计时剩余 60 秒内切换为红色 `DANGER / EMERGENCY` 闪烁紧急态（同时显示 `内部` 与 `外部` 电源框），到点后自动收起并弹出下班提醒
- 右键点击面板可提前关闭（本次倒计时周期内不再弹出）
- 数字使用内嵌的 `assets/digital.ttf` 数码管字体

| 正视图（紧急态） | 右上角小窗（紧急态） |
|---|---|
| ![EVA 正视图紧急态](images/eva-big-emergency.png) | ![EVA 小窗紧急态](images/eva-mini-emergency.png) |

### 下班提醒与设置

| 下班提醒 | 设置窗口 |
|---|---|
| ![下班提醒](images/alert.png) | ![设置窗口](images/settings.png) |

- 倒计时结束后弹出全屏提醒（提醒文案可在设置中自定义）
- 托盘图标：打开设置、显示/隐藏倒计时、退出
- 设置窗口：考勤时间段、倒计时时长、提醒文案、开机自启、倒计时组件背景色开关与颜色选择、EVA 倒计时开关与提前分钟数，并显示开机时间与实时倒计时；左下角「重置」按钮可一键清除所有注册表设置（`HKCU\Software\TTSG` 及开机自动启动项）并恢复默认值
- 设置保存在注册表 `HKCU\Software\TTSG`

## 构建

要求：CMake ≥ 3.20，Visual Studio 2022（或更新版本）或 mingw-winlibs（GCC）。编译产物输出到 `out/`。

MinGW（PATH 中若存在其他编译器，需显式指定 mingw-winlibs 的 g++/windres）：

```bat
cmake -S . -B build\mingw -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++ -DCMAKE_RC_COMPILER=windres
cmake --build build\mingw
```

Visual Studio：

```bat
cmake -S . -B build\msvc -G "Visual Studio 17 2022" -A x64
cmake --build build\msvc --config Release
```

## 命令行参数

`ttsg.exe <开始分钟> <结束分钟> <时长分钟>`（均为当天分钟数，兼容旧版自启格式，便于测试）。
例如 `ttsg.exe 0 1440 0` 会立即弹出下班提醒。

`ttsg.exe --preview`：一键预览 EVA 倒计时完整流程（无需修改设置）。启动后以 75 秒假倒计时运行并强制启用 EVA 面板：正视图大面板弹出 → 2 秒后缩至右上角倾斜透明小窗 → 前 15 秒橙色正常态、后 60 秒红色紧急态 → 到点弹出下班提醒，关闭提醒后程序自动退出。

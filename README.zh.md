# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** 是一款基于 **C++20** 与 **Qt 6**（`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`）采用洁净室（clean-room）方式实现的跨平台鼠标与键盘自动化脚本编辑器及无头命令行运行器。

支持界面语言：**中文**（`zh`）、**English**（`en`）、**Русский**（`ru`）、**Deutsch**（`de`）、**Français**（`fr`）、**Español**（`es`）、**Italiano**（`it`）、**हिन्दी**（`hi`）、**日本語**（`ja`）。默认情况下，OpenAMK 在 Windows、Linux 和 macOS 上自动跟随系统语言，您也可以随时在 **语言 (Language)** 菜单中切换，或通过 `--lang=system|zh|en|ru|de|fr|es|it|hi|ja` 指定。

---

## 下载

从最新的 GitHub Release 获取预编译安装包（[所有版本](https://github.com/warfik/Open_AMK/releases) · [SHA-256 校验和](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)）：

| 平台 | 安装包 |
|---|---|
| **Windows 10 / 11 (x64)** | [便携单文件 EXE](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [ZIP 压缩包](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [DEB 安装包](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [TAR.GZ 压缩包](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [DMG 安装镜像](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [DMG 安装镜像](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [洁净室规范](docs/clean-room-spec.md) · [兼容性对照 (RU)](docs/parity-ru.md) · [智能点击指南 (RU)](docs/smart-click-ru.md) · [MIT 许可证](LICENSE)

---

## 核心功能

### 鼠标、键盘与操作录制
- **鼠标操作：** 左/右/中键单击、双击、按下/松开、滚轮滚动、绝对/相对/随机/平滑移动、拖放及获取光标坐标。
- **键盘操作：** 支持 `Ctrl`/`Alt`/`Shift`/`Win` 组合键、独立按下/松开、Windows 扫描码输入、文本键入与剪贴板粘贴。
- **录制与轨迹编辑：** 录制鼠标与键盘序列（`Alt+F1` / 悬浮停止按钮），支持固定或相对坐标及 `10–1000%` 变速回放、轨迹优化、彩色事件表编辑、UTF-16 LE `.txt` 导入导出，以及**将录制展开为步骤**。

### 智能点击、计算机视觉与图像处理
- **模板匹配：** 单击截取 `32 × 32` 像素或拖动框选任意区域（按住 `Ctrl` 开启放大镜），最多 9 个备用模板、透明色键、圆形遮罩、HiDPI 多缩放匹配、搜索区域 (ROI) 及 AMK 兼容逐像素容差匹配。
- **高级目标识别：** **360° 全角度旋转匹配**（步长 1°）、指定半径内的必选/排除**邻近标记**、**仅限移动目标**过滤、点击前实时**跟踪 (`trackMs`)**，以及像素颜色查找（`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`）。
- **内存图像与剪贴板：** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow`, `SaveScreenshot`。

### 流程控制、数学计算与脚本
- **流程控制：** `If` / `Else` / `EndIf`（变量、文本/正则、文件、窗口、图像、像素颜色）、`For`（次数或时长）与 `While` 循环、`Switch` / `Case` / `Default`、`ExitLoop`、`ContinueLoop`、`Label` / `Goto`、`CallScript`、`PlayRandomScript`、`StopScript`、`ExitScript`。
- **表达式与数学：** 内联公式 `${= ... }`、`EvalExpression`（`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`）、代数方程求解器（`CreateSolver` / `Solve`）以及运行时变量（`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`）。
- **字符串、日期与哈希：** 正则提取（`StringRegexMatch`）、`StringFormat`、修剪/替换/反转、`MD5` 以及日期时间工具（`DateTime*`, `Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`）。

### 数据、网络、界面与系统自动化
- **结构化数据：** 数组（`Array_*`）、字典（`NamedData_*`）、原生 **JSON**（`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`）、**CSV**（`CsvReadCell`/`WriteCell`）、**Excel `.xlsx`**（`XLS_*`）及 **SQLite / ODBC** 数据库（`Database_*`）。
- **网络与系统：** `HttpGet`（带超时和 8 MiB 安全上限的 HTTP/HTTPS）、`RunCommand`、`PlaySound` (WAV)、`TaskKill`、`GetCPUID`、`BinData_*`（及**剪贴板转二进制…**）、剪贴板文本/HTML + `WaitClipboardText`、文件操作与时间戳（`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`）、跨平台进程内存读写（Windows/Linux/macOS 支持 `OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*`），以及 Windows **COM / OLE 自动化**（`CreateObject`, `OleInvoke`, `OleGet/SetProperty`）。
- **交互对话框与自定义窗体：** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara`，以及模态 GUI 窗体构建器（`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`）。
- **窗口控制：** 激活、等待出现/消失、关闭、最小化/最大化、移动与调整大小、居中与对齐（`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`）、`WindowFromPoint`、`SendMessage`（Win32 / X11-EWMH / macOS CoreGraphics-AX）及后台输入（`PostMessage`）。

### 内置工具、兼容性与安全
- **模拟运行（Dry Run）：** 安全的内存模拟环境，不向系统发送真实输入。命令行运行外部脚本时默认启用模拟，并支持多次传入 `--frame file.png` 进行离线视觉测试。
- **内置工具：** 全局热键管理、定时任务、鼠标连点器、按键连发器、重命名变量、批量编辑延迟、断点单步调试器（`Ctrl+F5` / `F9` / `F10`）以及一键编译为独立 EXE / `.app`。
- **AMK 109 互通：** 在编辑器或通过 `OpenAMKRunner --convert out.oamk input.amk` 打开、运行、转换和导出受支持的 `.amk` 脚本。
- **自动更新：** 内置 GitHub Releases 更新检查（**帮助 → 检查更新…**），Windows 便携版 EXE 支持带 **SHA-256 校验**的一键自更新。

---

## 快速上手

1. 打开 [examples/demo_variables_and_loops.oamk](examples/demo_variables_and_loops.oamk)。
2. 点击 **运行** 前先在工具栏勾选 **模拟**，安全预览执行过程。
3. 仅在实机模式下运行您信任的脚本。
4. 点击 **步骤** 列中的 **−** / **+**（或左右方向键）折叠/展开嵌套代码块（`6.1`, `6.2`, ...）。

---

## 从源码编译

### Windows 10 / 11 (x64)
环境要求：**Visual Studio 2022**（C++ 桌面开发）、**CMake 3.20+**、**Ninja**、**Qt 6.8.3**（`msvc2022_64`）。
```powershell
.\scripts\build_windows.ps1 -Package
.\build\win-release\OpenAMK.exe --lang=zh
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 / aarch64)
```bash
sudo apt update && sudo apt install -y build-essential cmake ninja-build \
  qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=zh
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Wayland 说明：** 全局输入注入依赖 X11/XTest/XCB。在 Wayland 下请对 XWayland 窗口使用 `QT_QPA_PLATFORM=xcb`。

### macOS 12+ (arm64 / x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=zh
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **macOS 权限：** 请在 **系统设置 → 隐私与安全性** 中授予 **辅助功能** 和 **录屏** 权限。


---

## 支持本项目（请作者喝杯咖啡）

OpenAMK 基于 **MIT 许可证** 完全免费开源。如果它为您节省了时间，欢迎自愿支持项目开发：

- **USDT (Tron / TRC20):** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **网络提示：** 请**仅向此地址发送 Tron (TRC20)** 网络资产，通过其他网络转入的资产将无法找回。

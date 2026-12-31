# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** is a clean-room, cross-platform mouse & keyboard automation editor and headless script runner written in **C++20** and **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`).

Interface languages: **English** (`en`), **Русский** (`ru`), **Deutsch** (`de`), **Français** (`fr`), **Español** (`es`), **Italiano** (`it`), **हिन्दी** (`hi`), **日本語** (`ja`), **中文** (`zh`). By default OpenAMK automatically follows your operating system language on Windows, Linux, and macOS, and can be switched live at any time in the **Language** menu or via `--lang=system|en|ru|de|fr|es|it|hi|ja|zh`.

---

## Downloads

Pre-built packages from the latest GitHub Release ([all releases](https://github.com/warfik/Open_AMK/releases) · [SHA-256 checksums](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)):

| Platform | Package |
|---|---|
| **Windows 10 / 11 (x64)** | [Portable EXE (single file)](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [ZIP archive](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [DEB package](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [TAR.GZ archive](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [DMG installer](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [DMG installer](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [Clean-Room Specification](docs/clean-room-spec.md) · [Compatibility Matrix (RU)](docs/parity-ru.md) · [Smart Click Guide (RU)](docs/smart-click-ru.md) · [MIT License](LICENSE)

---

## What's new in 1.6.0

* **Security & Dry-Run Isolation:** Dry-run never reads real OS secrets (`<dry-secret:...>`) or host disk images and suppresses live OS notifications; automatic secret redaction (raw & URL-encoded) with `SecureZeroMemory` cleanup across logs, errors, HTTP, and expressions; consolidated case-sensitive DPAPI vault on Windows and strict `0600` Unix secret storage; fail-closed SHA-256 verification, GitHub host allowlist, UAC-safe de-elevated relaunch, and ZIP traversal hardening in the self-updater.
* **Engine, Debugger & Editor Stability:** Structural control-flow retry guards, mid-body HTTP disconnect detection, `Goto` try-stack cleanup, full `CallScript` step-into debugging (`setPaused`, `setVariable`, breakpoints, `delayMs`), folding-aware copy/paste/move/drag-drop, `${=...}` numeric validators, multi-tab dirty checks on self-update, and modal/tray/recording restore safety.
* **Threading, OCR, UIA & HiDPI Vision:** Persistent Windows MTA UIA worker and non-blocking cancellable WinRT/macOS/Linux OCR with 4K (`>2600 px`) downscaling & exact coordinate remapping; macOS per-app AX budgets, native-DPR single-display capture, and CJK OCR word splitting; multi-variant `TargetFinder` NMS merging, improved 360° anti-aliased/`legacyPixelMatch` rotation, Linux `XInitThreads()` + AltGr Level-3 typing, and unified `Num+` hotkey parsing across all OSes.
* **Background Services, CLI & Data:** Unified cross-OS `systemIdleMs()` (Windows / macOS / raw XCB `MIT-SCREEN-SAVER` on Linux & FreeBSD), launch-confirmed `SchedulerService` (5-minute catch-up) and `TriggerService` (dynamic window title & new directory watching), CLI runner embedded `baseDir` + headless diagnostics + interactive/default form handlers, namespace-aware `.xlsx` reader, parameterized SQL `binds`, and `.amk` export fixes.
* **Dark Theme & 100% 9-Language i18n:** Semantic WCAG AA `ThemePalette`, live OS `System` dark/light switching, dynamic `DebugOverlay` badge placement, live-rebuilt tray menus, and verified 100% 9-language UI translation coverage (`en`, `ru`, `de`, `fr`, `es`, `it`, `hi`, `ja`, `zh`).

---

## Batch processing in 1.5.1

* **Wait for file** (`WaitForFile`) waits for a file to appear or disappear. The default timeout is 10 seconds. Zero checks once. For downloads, set the time in milliseconds that size and modification time must remain unchanged. This check cannot guarantee that writing is complete.
* **Get file property** (`GetFileInfo`) stores a file’s name, stem, extension without the dot, folder or byte size in a variable.
* **Read CSV column** (`CsvReadColumn`) reads a zero-based column from UTF-8 CSV into an array, with its count in `arrayName_len`. You can skip the header and empty values. If a row lacks the column, the action reports the row index and preserves the previous array.
* **For each item** (`ForEach` … `EndFor`) loops over a snapshot of an array from `FindFiles`, `CsvReadColumn` or `ArraySplit`. The current value defaults to `%item%` and its zero-based index to `%index%`. Use distinct variable names for nested loops. Empty arrays skip the loop body.

The [CSV example](examples/demo_batch_files.oamk) displays names from the second column. Dry runs use only in-memory files and check waits immediately. In live mode without an argument, the demo creates one `OpenAMK-sample-*.csv` in the working directory. Pass `--live --argument "C:\data\people.csv"` to read your own comma-separated file with a header.

## Capabilities

### Mouse, Keyboard & Recording
- **Mouse actions:** left/right/middle click, double-click, press/release, scroll, absolute/relative/random/smooth movement, drag, cursor position readout.
- **Keyboard actions:** key presses with `Ctrl`/`Alt`/`Shift`/`Win` modifiers, key down/up, scan-code input on Windows, text typing and clipboard paste.
- **Recording & Trajectory Editor:** record mouse and keyboard sequences (`Alt+F1` / floating Stop indicator), play back in fixed or relative mode at `10–1000%` speed, optimize paths, edit events in a color-coded table, import/export UTF-16 LE `.txt`, and **Expand Record to steps** directly into the script table.

### Smart Click, Computer Vision & Images
- **Template matching:** click a 32×32 patch or drag a custom region (hold `Ctrl` for magnifier), up to 9 alternative template variants, transparent color-key, circular mask, HiDPI multi-scale search, ROI, and AMK-compatible pixel-tolerance matching.
- **Advanced targeting:** **360° rotation** (1° step), required or excluded **neighbor markers** within a radius, **moving-target filter** and live cursor **tracking (`trackMs`)** before clicking, plus pixel color search (`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`).
- **In-memory images & clipboard:** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow`, and `SaveScreenshot`.

### Control Flow, Math & Scripting
- **Control flow:** `If` / `Else` / `EndIf` (variables, strings/regex, files, windows, images, pixel colors), `For` (by count or duration), `While`, `Switch` / `Case` / `Default`, `ExitLoop`, `ContinueLoop`, `Label` / `Goto`, `CallScript`, `PlayRandomScript`, `StopScript`, `ExitScript`.
- **Expressions & math:** inline `${= ... }` formulas, `EvalExpression` (`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`), algebraic equation solver (`CreateSolver` / `Solve`), and runtime tokens (`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`).
- **Strings, dates & hashing:** regex capture (`StringRegexMatch`), `StringFormat`, trim/reverse/slice/replace/compare, `MD5`, `DateTime` helpers (`Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`).

### Data, Networking, UI & Automation
- **Structured data:** `Array_*` (push/pop/sort/slice/print), `NamedData_*` dictionaries, native **JSON** (`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`), **CSV** (`CsvReadCell`/`WriteCell`), **Excel `.xlsx`** (`XLS_*`), and **SQLite / ODBC** databases (`Database_*`).
- **Networking & system:** `HttpGet` (HTTP/HTTPS with timeout and 8 MiB safety cap), `RunCommand`, `PlaySound` (WAV), `TaskKill`, `GetCPUID`, `BinData_*` (+ **Clipboard to Bin…**), clipboard text/HTML + `WaitClipboardText`, file operations & timestamps (`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`), cross-platform process memory (`OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*` on Windows/Linux/macOS), and Windows **COM / OLE Automation** (`CreateObject`, `OleInvoke`, `OleGet/SetProperty`).
- **Interactive dialogs & custom forms:** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara`, plus a modal GUI form builder (`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`, command/message handlers).
- **Window control:** activate, wait for appear/disappear, close, minimize, maximize, move/resize, center & align (`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`), `WindowFromPoint`, `SendMessage` (Win32 / X11-EWMH / macOS CoreGraphics-AX), list windows, and background input (`PostMessage`).

### Built-in Tools, Compatibility & Safety
- **Simulation (Dry Run):** safe in-memory mock backend for input, screen, windows, files, clipboard, and HTTP. CLI supports `--dry-run` (default for external scripts) and repeatable `--frame file.png` for offline vision testing.
- **Built-in utilities:** Auto Hotkey launcher, Scheduled Tasks, Mouse Clicker, Key Presser, Rename Variable, Batch Edit Delays, Step Debugger with breakpoints (`Ctrl+F5` / `F9` / `F10`), and standalone **Compile to EXE / `.app`**.
- **AMK 109 interoperability:** open, run, convert, and export supported `.amk` scripts via the editor or `OpenAMKRunner --convert out.oamk input.amk`.
- **Updates:** built-in GitHub Releases update checker (**Help → Check for updates…**) and one-click **SHA-256 verified self-update** for the Windows portable EXE.

---

## First Steps

1. Open [examples/demo_variables_and_loops.oamk](examples/demo_variables_and_loops.oamk).
2. Enable **Simulate** on the toolbar before clicking **Play** to test safely with mock devices.
3. Only run trusted scripts in live mode — live scripts can control windows, modify files, send HTTP requests, and call local COM objects.
4. Click **−** / **+** in the **Step** column (or Left/Right arrows) to fold nested blocks (`6.1`, `6.2`, ...). Folding affects display only.

---

## Build from Source

### Windows 10 / 11 (x64)
Prerequisites: **Visual Studio 2022** (Desktop development with C++), **CMake 3.20+**, **Ninja**, **Qt 6.8.3** (`msvc2022_64`, including `CorePrivate` headers for XLSX, SQLite and ODBC plugins). Set `CMAKE_PREFIX_PATH` or pass `-QtPrefix`.

```powershell
.\scripts\build_windows.ps1 -Package
```
```powershell
.\build\win-release\OpenAMK.exe --lang=en
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 / aarch64)
- **Ubuntu / Debian:**
  ```bash
  sudo apt update && sudo apt install -y build-essential cmake ninja-build \
    qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
  ```
- **Fedora:**
  ```bash
  sudo dnf install -y gcc-c++ cmake ninja-build qt6-qtbase-devel \
    libX11-devel libXtst-devel libxcb-devel
  ```
- **Arch Linux:**
  ```bash
  sudo pacman -S --needed base-devel cmake ninja qt6-base libx11 libxtst libxcb
  ```

Build, test, and package `.deb` & `.tar.gz`:
```bash
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=en
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Wayland note:** Global input injection and hotkeys use X11/XTest/XCB. Under Wayland, use `QT_QPA_PLATFORM=xcb` for XWayland windows; native Wayland windows may remain restricted.

### macOS 12+ (arm64 / x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=en
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **macOS permissions:** Grant **Accessibility** (input/window control) and **Screen Recording** (Smart Click) in **System Settings → Privacy & Security**. Compiled standalone scripts are packaged as native `.app` bundles.


---

## Support the Project (Buy Me a Coffee)

OpenAMK is free and open-source under the **MIT License**. If it saves you time and you would like to support development, optional donations are welcome:

- **USDT (Tron / TRC20):** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **Network notice:** Send **only Tron (TRC20)** assets to this address. Assets sent via other networks cannot be recovered.

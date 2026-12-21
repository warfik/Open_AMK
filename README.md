# OpenAMK

[English](README.md) · [Deutsch](README.de.md) · [Русский](README.ru.md)

Clean-room cross-platform mouse & keyboard automation suite built with **C++20** and **Qt 6** (`Core`, `Gui`, `Widgets`, `Sql`, `Xml`).

- **Supported Operating Systems**
  - **Windows 10 / 11 (`x64`)** — Win32 `SendInput`, GDI `BitBlt`, `EnumWindows`, `WH_MOUSE_LL` + `WH_KEYBOARD_LL`, `RegisterHotKey`, `PostMessage` background input, self-extracting `.exe` compiler.
  - **Linux (`x86_64` / `aarch64`)** — X11 / XTest + XKB layout-aware typing, XCB EWMH window control & global key grabs, `XGetImage` capture (with bit-mask channel shifting & Qt fallback), pointer + `XQueryKeymap` recorder, Wayland session detection, self-extracting ELF executable compiler, `.deb` / `.tar.gz` packages.
  - **macOS 12+ (`arm64` Apple Silicon & `x86_64` Intel)** — CoreGraphics (`CGEventPost`), Retina-aware multi-display screen capture, Accessibility (`AXUIElement`) window control, Carbon `RegisterEventHotKey`, pointer + `CGEventSourceKeyState` recorder, permission prompt helper, signature-safe `.app` bundle script compiler, `.dmg` installer.
  - **Simulation / Dry Run (all OSes)** — In-memory input, screen, window, clipboard, file and CSV backend. The editor starts in live mode. Select **Simulate** before running to use mock devices. The CLI defaults to simulation for external scripts. Pass one `--frame file.png` per capture to test motion offline.
- **Interface Languages** English (`en`), Русский (`ru`), Deutsch (`de`) — live UI switching or `--lang=en|ru|de`.
- **Specification** [docs/clean-room-spec.md](docs/clean-room-spec.md).

## Downloads

The [release workflow](.github/workflows/build.yml) publishes these assets for platforms that pass the build and tests. Direct links work after the first stable release with these filenames.

[Windows x64 ZIP](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) · [Windows x64 EXE](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [Linux x86_64 DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [Linux x86_64 TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) · [macOS arm64 DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) · [macOS Intel DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) · [SHA-256](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)

[GitHub Releases](https://github.com/warfik/Open_AMK/releases) · [GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [MIT](LICENSE)

## First steps

Open [the loop example](examples/demo_variables_and_loops.oamk) and enable **Simulate** before pressing Play. The rail opens menus to the right. Numbers such as `6.1` identify child steps. Click **−** or **+** in the Step column or use the left and right arrow keys. Folding only changes the view.

Smart Click takes a frozen screenshot. Click for a 32 × 32 sample or drag a rectangle. Hold Ctrl for magnification. The green pointer and border stay outside the saved pixels. Rotation, motion and nearby markers are available in `.oamk`. See [Smart Click](docs/smart-click-ru.md) and [compatibility notes](docs/parity-ru.md) in Russian.

Only run trusted scripts in live mode. Scripts can interact with other windows, files and local COM objects. Convert supported AMK 109 commands without playback with `OpenAMKRunner.exe --convert copy.oamk input.amk`. Reverse the extensions to export. The output must be a new file.

---

## 1. Windows — Build, Test & Run

### Prerequisites
- Visual Studio 2022 (Desktop development with C++)
- CMake >= 3.20, Ninja, Qt 6.8.3 (`msvc2022_64`, including CorePrivate headers for XLSX, SQLite and ODBC plugins)

Set CMAKE_PREFIX_PATH to the Qt installation prefix or pass -QtPrefix to the script.

### One-Command Build & Test
```powershell
.\scripts\build_windows.ps1 -Package
```
Run the editor or headless runner:
```powershell
.\build\win-release\OpenAMK.exe --lang=ru
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

---

## 2. Linux — Build, Test & Run

### Prerequisites
- **Ubuntu / Debian**:
  ```bash
  sudo apt update && sudo apt install -y build-essential cmake ninja-build \
    qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
  ```
- **Fedora**:
  ```bash
  sudo dnf install -y gcc-c++ cmake ninja-build qt6-qtbase-devel \
    libX11-devel libXtst-devel libxcb-devel
  ```
- **Arch Linux**:
  ```bash
  sudo pacman -S --needed base-devel cmake ninja qt6-base libx11 libxtst libxcb
  ```

### One-Command Build, Test & `.deb` / `.tar.gz` Package
```bash
bash scripts/build_linux.sh --package
```
Run:
```bash
./build/linux-release/open_amk --lang=ru
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Wayland note** Global input injection and global hotkeys on Linux use X11/XTest/XCB. Under a Wayland compositor, run within an X11 session or with XWayland enabled (`QT_QPA_PLATFORM=xcb ./build/linux-release/open_amk`) for X11 applications. Native Wayland windows may remain inaccessible. Simulation works without X11 input.

---

## 3. macOS — Build, Test & Run

### Prerequisites
```bash
brew install cmake ninja qt
```

### One-Command Build, Test & `.dmg` Package
```bash
bash scripts/build_macos.sh --package
```
Run:
```bash
open build/macos-release/OpenAMK.app --args --lang=ru
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **macOS Permissions** When disabling **Simulate** (`Dry Run`) for live automation, macOS prompts for **Accessibility** (mouse/keyboard control) and **Screen Recording** (Smart Click / template matching) under **System Settings → Privacy & Security**. Standalone scripts compiled on macOS produce a native `.app` bundle (`MyScript.app`) that leaves the Mach-O binary unmodified so Apple Silicon code signatures stay valid.

# Clean-Room Functional Specification — OpenAMK

## Methodology & Boundaries
This specification is derived strictly via **clean-room functional analysis** from:
1. Public documentation (`robot-soft.com/help-automatic-mouse-keyboard.html`).
2. User-recorded screen videos in `video/`:
   - `Запись 2026-12-19 053517.mp4` (01:35) — Main window menus, left action rail, `Play Options`, empty-script check, `Insert` / `Edit` / `Tools` menus.
   - `Запись 2026-12-19 054556.mp4` (02:16) — `Options` (General / Hotkeys / Record), `Mouse Clicker`, `Key Presser`, `Play Record` dialog, `File` menu & `Recent Files`.
   - `Запись 2026-12-19 144700.mp4` (01:25) — Recording workflow (~15s / 600 mouse events), floating `Stop` pill, `Edit Record` color-coded table, and `Edit Record in Notepad` (`UTF-16 LE`, CRLF text interchange format).
   - `Запись 2026-12-20 114802.mp4` (01:00) — example for testing a moving target and a nearby marker. A local sample project created from this recording is kept outside the distribution.
3. Visible interface of the running reference application, including menus, snipping and search settings. No macros were played during observation.
4. Top-level modular directory layout of the reference installation (companion executables: main editor, AutoHotkey launcher, Mouse Clicker, Key Presser, Scheduled Tasks; cross-platform runner stubs for Windows/Linux/macOS packaging).

No proprietary binaries, `.dat` archives, original AMaK scripts, or AMaK image assets were decompiled, disassembled, or copied. All OpenAMK source code and vector icons are original clean-room implementations.

---

## 1. Modular Architecture (Parity Overview)

| Reference Module | OpenAMK Implementation | Notes |
|---|---|---|
| Main Editor (`AutoMouseKey`) | `OpenAMK` (`src/gui/MainWindow.*`, `Playback.cpp`) | Qt 6 Widgets, single-window editor with Undo/Redo, Live/Dry-Run toggle |
| Standalone Runner Stubs (Win/Linux/macOS) | `OpenAMKRunner` (`src/runner/runner_main.cpp`) + `Packager` | Self-extracting zlib-compressed payload (`OAMKPK01` trailer) |
| Mouse Clicker utility | `Tools → Mouse Clicker...` (`src/gui/ToolsDialogs.cpp`, `MouseClickerWorker`) | Background thread with countdown, count/time limits, fixed-point capture |
| Key Presser utility | `Tools → Key Presser...` (`src/gui/ToolsDialogs.cpp`, `KeyPresserWorker`) | Hold continuously or fixed interval, Alt/Ctrl/Shift modifiers |
| Auto Hotkey launcher | `Tools → Auto Hotkey...` (`HotkeyBinding` store) | Binds global shortcuts to external `.oamk` scripts |
| Scheduled Tasks | `Tools → Scheduled Tasks...` (`SchedulerService`) | Daily/weekday schedule + optional repeat interval |
| Icons & Theme | `src/gui/Icons.cpp` | Original procedural vector icons, no proprietary assets |

---

## 2. Main Window & Menus (Observed in Videos 1 & 2)

- **Top Menu Bar**:
  - `File`: New (`Ctrl+N`), Open (`Ctrl+O`), Recent Files, Save (`Ctrl+S`), Save As, Import steps, Export selected steps, Import recording (`.txt`), Export recording (`.txt`), Compile to EXE..., Exit.
  - `Edit`: Undo (`Ctrl+Z`), Redo (`Ctrl+Y`), Cut (`Ctrl+X`), Copy (`Ctrl+C`), Paste (`Ctrl+V`), Edit Action (`Enter`), Delete (`Del`), Move Up (`Alt+Up`), Move Down (`Alt+Down`), Enable/Disable (`Ctrl+E`), Toggle Breakpoint (`F9`), Select All (`Ctrl+A`), Find (`Ctrl+F`), Find Next (`F3`), Batch Edit Delays...
  - `Insert`: Record Actions (`F8`), Smart Click, plus 10 categorized action submenus.
  - `Tools`: Play (`F5`), Pause (`F6`), Stop (`Esc`), Step (`F10`), Auto Hotkey, Scheduled Tasks, Mouse Clicker, Key Presser, Rename Variable, Debug Run (`Ctrl+F5`), Options (`Ctrl+,`).
  - `Language`: English (`en`), Русский (`ru`), Deutsch (`de`) — live switch & installer `--lang=` override.
  - `Help`: Example script, About OpenAMK.
- **Toolbar**: Open, Save, `RECORD`, `SMART CLICK`, `PLAY`, Pause, Stop, Step, Edit, Down, Up, Delete, plus a **Simulation (Dry Run)** safety toggle on the right.
- **Left Action Rail (10 Categories)**:
  1. Mouse (`Left/Right/Middle Click`, `Double-Click`, `Down`, `Up`, `Move`, `Relative Move`, `Random Position`, `Drag`, `Scroll`)
  2. Keyboard (`Key Press`, `Type Text`, `Paste Text`, `Key Down`, `Key Up`)
  3. Image (`Search Picture / Smart Click`, `If Picture Exists`)
  4. Windows (`Switch To`, `Wait For`, `Close`, `Minimize`, `Maximize`, `Move/Resize`, `If Window Exists`)
  5. Files (`Open File/Program`, `Open Website`, `Copy`, `Delete/Trash`, `Write`, `Read to Var`, `If File Exists`)
  6. Conditions (`If Variable == / != / > / <`, `If File/Window/Picture Exists`, `Else`, `End If`)
  7. Variables (`Set`, `Add`, `Sub`, `Mul`, `Div`, `Random Number`, `Remove`)
  8. Loops (`For Loop`, `End For`, `Exit Loop`, `Continue Loop`, `Label`, `Goto`)
  9. Functions (`Uppercase`, `Lowercase`, `Random String`, `Replace`, `Substring`, `Length`)
  10. Script (`Delay`, `Comment`, `Message Box`, `Beep`, `Set/Get Clipboard`, `Run Command`, `Stop Script`, `Play Record`)
- **Action List Table**: 3 columns (`Step`, `Action Description`, `Delay`), visual block indentation for `IF`/`FOR`, breakpoint marker, dimmed disabled steps, active-step highlight during playback/debug.
- **Collapsible Play Options Footer**: `Once` / `Repeat N times (0 = ∞)` / `Run for N min`, `Speed (%)`, `Stop on error`, `Restore editor after playback`, `Background mode` (Windows), `Execution Log` & `Variables` tabs.
- **Empty Script Guard**: Matches Video 1/2 behavior — attempting to play or compile an empty script displays a warning dialog instead of silently running.

---

## 3. Recording & Interchange Format (Observed in Video 3)

In Video 3 (`14:47:00`), recording and editing a mouse/keyboard sequence exposes:
- **Floating Stop Indicator**: Small always-on-top pill showing recording status & `Stop` button (a compact version is available in `Options → Record`).
- **Play Record Properties**: Event summary (duration, mouse/keyboard count), `Fixed` vs `Relative` coordinate mode, `Play Speed (%)`, `Edit Record`, and post-step delay.
- **Edit Record Window**:
  - Toolbar: Edit, Add, Move Down, Move Up, Delete, Optimize trajectory.
  - 3-column table (`Index`, `Event`, `Input`) with semantic color coding:
    - `Mouse Position` — green (`X:798 Y:407`)
    - `Delay` — gray (`6 ms`)
    - `Mouse Event` — red (`Left Down` / `Left Up`)
    - `Keyboard Event` — blue (`Space Down` / `Space Up`)
- **Text Interchange Format (`Edit Record in Notepad`)**:
  - Encoding: **UTF-16 LE with BOM**, **CRLF (`\r\n`)** line endings (reads UTF-8 and UTF-16 BOM transparently).
  - Canonical grammar (implemented in `src/core/RecordText.cpp`):
    ```text
    Mouse Position : X:798 Y:407
    Delay : 6 ms
    Mouse Event : Left Down
    Delay : 216 ms
    Mouse Event : Left Up
    Mouse Wheel : -120
    Keyboard Event : Space Down
    ```

---

## 4. Clean-Room Vision & Safety Design

- **Template Matching (`src/core/Vision.cpp`)**:
  - Pure Qt/C++20 RMSE matcher with alpha mask support, transparent color-key + tolerance, ROI restriction, early-reject pruning, 2× coarse pyramid acceleration with fine local scan, and optional HiDPI multi-scale search (`0.75×`, `1.0×`, `1.25×`, `1.5×`, `2.0×`).
  - Full-circle search at 1° increments, optional circular masks and tracked primary targets filtered by a second required or excluded image. See [settings and tests](smart-click-ru.md).
  - Optional move-cursor-to-`(0,0)` before capture to prevent hover highlight or pointer occlusion.
- **Cross-Platform PAL**:
  - Windows (`PlatformWin.cpp`): Win32 `SendInput`, `BitBlt`, `EnumWindows`, `WH_MOUSE_LL` / `WH_KEYBOARD_LL`, `RegisterHotKey`, `PostMessage` background input.
  - Linux (`PlatformLinux.cpp`): X11 / XTest with Wayland detection warning.
  - macOS (`PlatformMac.cpp`): CoreGraphics / Carbon backend.
  - Dry Run (`PlatformDryRun.hpp`): Full isolated mock input, screen, window, file, and clipboard backend.

---

## 5. Extended Core Engine Capabilities & Remaining Roadmap

Implemented in the expanded core engine:
- **Math & Expression Evaluator (`src/core/Expression.*`)**: `+`, `-`, `*`, `/`, `%`, parentheses, `abs`, `min`, `max`, `round`, `floor`, `ceil`, `clamp`, `pow`, `sqrt`, `EvalExpression` action, inline `${= ... }` substitution, and runtime tokens (`${CURSOR_X}`, `${CURSOR_Y}`, `${SCREEN_W}`, `${SCREEN_H}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`).
- **`WhileLoop` / `EndWhile` & Rich Conditions**: full `==`, `!=`, `<`, `<=`, `>`, `>=`, `contains`, `not_contains`, `regex` support with `maxIterations` runaway guard, `IfStringContains` (substring/regex), and `IfPixelColor`.
- **Arrays, JSON & CSV/Table Data**: `ArraySplit`, `ArrayJoin`, `ArrayGet`, `ArraySet`, `JsonGet`, `JsonSet` (nested `a.b[0]` paths), and `CsvReadCell` / `CsvWriteCell` (RFC-4180 CSV/TSV with full Dry-Run memory isolation).
- **Vision Multi-Match & Pixel Search**: Non-Maximum Suppression `findAllTemplates` (`matchIndex` N-th occurrence & `varCount` in `SearchPicture`), `GetPixelColor`, `SearchPixelColor`, `MouseMoveSmooth` (cubic ease-in-out), `GetCursorPos`, and recursion-guarded `CallScript` (`.oamk` sub-scripts).

Future roadmap candidates:
- Native SQLite / `.xlsx` binary workbook drivers (currently covered portably via CSV/TSV & JSON)
- Linux Wayland native portal / `uinput` backend (`xdg-desktop-portal` ScreenCast + RemoteDesktop)

## Classic — наблюдения по открытому интерфейсу

В оригинале просмотрены список шагов и меню функций, окно поиска и вложенные действия на пользовательском примере. При совпадении щелчок может выполняться до тела условия. Альтернативные изображения имеют собственные пороги сходства. Левая колонка совмещает номер и имя шага. Вложенные номера составляются через точку.

Обмен AMK 109 реализован по пользовательским файлам данных. Две записи прошли побайтовое сравнение после чтения и записи. Сценарии пользователя не исполнялись. Это не проверка исполнения всех типов шагов в оригинале. Границы поддержки перечислены в parity-ru.md.

Для проверки мыши создан отдельный сценарий в установленном AMaK. Сохранены левый, правый и двойной щелчки, прокрутка вниз на 100, нажатие левой кнопки, позиция (749, 516) и смещение (37, −31). Запуск шагов не выполнялся. После чтения и записи AMK 109 все 708 байт совпали. Остальные комбинации кнопок проверены только внутренним тестом кодека. Для форм и дополнительных команд реализован собственный формат .oamk.

## Дополнительные наблюдения по интерфейсу AMaK

В редакторе вызовов видны CreateObject(ProgID) и OleInvoke(OleObject, Method, Flag, Parameters). Команды формы разделены на обработчик команды и обработчик сообщения. У ожидания окна доступны шаблон заголовка, появление или исчезновение, ограничение времени и условный переход. В планировщике можно выбрать дату начала, вид повтора, простой и число запусков. В редакторе задержки раздельно задаются длительность, случайный режим и пауза после шага.

Для проверки формата штатным редактором сохранены отдельные сценарии мыши, текстовых функций, управления выполнением с CreateObject и ожидания окон. Сравнение проводилось на файлах данных без выполнения этих сценариев. Реализация использует Qt, системный SendInput и IDispatch. Интерфейс отдельного драйвера по этим наблюдениям не установлен.

### AMK 109 interoperability

The original editor opened a three-step DateTime, DateTimeGetYear and MessageBoxEx example. A 25-step fixture exposed an original spelling discrepancy. Selecting the width function in the original value editor and saving the file produced GetLastBmpRegionWdith. Using this spelling on export removed the unknown plug-in warning. The fixture was inspected without playback. Recognition in the editor does not establish runtime parity.

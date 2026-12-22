# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** es un editor y ejecutor multiplataforma de automatización de ratón y teclado desarrollado con metodología *clean-room* en **C++20** y **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`).

Idiomas de la interfaz: **Español** (`es`), **English** (`en`), **Русский** (`ru`), **Deutsch** (`de`), **Français** (`fr`), **Italiano** (`it`), **हिन्दी** (`hi`), **日本語** (`ja`), **中文** (`zh`). De forma predeterminada, OpenAMK adopta automáticamente el idioma del sistema en Windows, Linux y macOS, y puedes cambiarlo en cualquier momento desde el menú **Idioma** o con `--lang=system|es|en|ru|de|fr|it|hi|ja|zh`.

---

## Descargas

Paquetes compilados del último lanzamiento en GitHub ([todas las versiones](https://github.com/warfik/Open_AMK/releases) · [sumas SHA-256](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)):

| Plataforma | Paquete |
|---|---|
| **Windows 10 / 11 (x64)** | [EXE portátil (archivo único)](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [Archivo ZIP](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [Paquete DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [Archivo TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [Instalador DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [Instalador DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [Especificación Clean-Room](docs/clean-room-spec.md) · [Matriz de compatibilidad (RU)](docs/parity-ru.md) · [Guía de Clic inteligente (RU)](docs/smart-click-ru.md) · [Licencia MIT](LICENSE)

---

## Capacidades

### Ratón, teclado y grabación
- **Acciones de ratón:** clic izquierdo/derecho/central, doble clic, pulsar/soltar, rueda, movimiento absoluto/relativo/aleatorio/suave, arrastrar y soltar, lectura de coordenadas.
- **Acciones de teclado:** pulsaciones con modificadores `Ctrl`/`Alt`/`Shift`/`Win`, pulsar/soltar por separado, códigos de escaneo en Windows, escritura y pegado desde el portapapeles.
- **Grabación y editor de trayectorias:** graba ratón y teclado (`Alt+F1` / botón flotante Parar), reproduce en modo fijo o relativo al `10–1000 %`, optimiza rutas, edita eventos en tabla, importa/exporta `.txt` UTF-16 LE y **Expande la grabación en pasos**.

### Clic inteligente, visión artificial e imágenes
- **Búsqueda de plantillas:** clic de `32 × 32` px o recorte libre (`Ctrl` para lupa), hasta 9 variantes alternativas, color transparente, máscara circular, búsqueda multiescala HiDPI, región de interés (ROI) y comparación por píxel compatible con AMK.
- **Detección avanzada:** **rotación de 360°** (paso de 1°), **marcador vecino** requerido o excluido dentro de un radio, filtro de **objetivos en movimiento** y **seguimiento (`trackMs`)** antes del clic, además de búsqueda por color de píxel (`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`).
- **Imágenes en memoria y portapapeles:** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow` y `SaveScreenshot`.

### Control de flujo, matemáticas y scripting
- **Flujo de control:** `If` / `Else` / `EndIf` (variables, texto/regex, archivos, ventanas, imágenes, píxeles), bucles `For` (por conteo o duración) y `While`, `Switch` / `Case` / `Default`, `ExitLoop`, `ContinueLoop`, `Label` / `Goto`, `CallScript`, `PlayRandomScript`, `StopScript`, `ExitScript`.
- **Expresiones y matemáticas:** fórmulas `${= ... }`, `EvalExpression` (`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`), solucionador algebraico (`CreateSolver` / `Solve`) y tokens en tiempo real (`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`).
- **Cadenas, fechas y hash:** expresiones regulares (`StringRegexMatch`), `StringFormat`, recorte/reemplazo/inversión, `MD5` y fechas (`DateTime*`, `Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`).

### Datos, red, diálogos y automatización
- **Datos estructurados:** arreglos (`Array_*`), diccionarios (`NamedData_*`), **JSON** nativo (`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`), **CSV** (`CsvReadCell`/`WriteCell`), **Excel `.xlsx`** (`XLS_*`) y bases de datos **SQLite / ODBC** (`Database_*`).
- **Red y sistema:** `HttpGet` (HTTP/HTTPS con límite de 8 MiB), `RunCommand`, `PlaySound` (WAV), `TaskKill`, `GetCPUID`, `BinData_*` (+ **Portapapeles a binario…**), portapapeles texto/HTML + `WaitClipboardText`, archivos y marcas de tiempo (`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`), memoria de procesos multiplataforma (`OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*` en Windows/Linux/macOS) y **COM / OLE Automation** en Windows (`CreateObject`, `OleInvoke`, `OleGet/SetProperty`).
- **Diálogos y formularios:** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara` y constructor de formularios modales (`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`).
- **Control de ventanas:** activar, esperar aparición/desaparición, cerrar, minimizar, maximizar, mover/redimensionar, centrar y alinear (`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`), `WindowFromPoint`, `SendMessage` (Win32 / X11-EWMH / macOS CoreGraphics-AX) y entrada en segundo plano (`PostMessage`).

### Herramientas integradas, compatibilidad y seguridad
- **Simulación (Dry Run):** ejecución segura en memoria sin enviar entrada al sistema. La CLI simula scripts externos por defecto y admite `--frame archivo.png` para pruebas de visión sin conexión.
- **Utilidades integradas:** atajos globales (`Auto Hotkey`), tareas programadas, autoclic, pulsador de teclas, renombrar variable, edición de retrasos en lote, depurador paso a paso (`Ctrl+F5` / `F9` / `F10`) y compilación a ejecutable independiente EXE / `.app`.
- **Compatibilidad AMK 109:** abre, ejecuta, convierte y exporta scripts `.amk` compatibles desde el editor o con `OpenAMKRunner --convert salida.oamk entrada.amk`.
- **Actualizaciones:** comprobación integrada de GitHub Releases (**Ayuda → Buscar actualizaciones…**) y **autoactualización verificada con SHA-256** para el EXE portátil de Windows.

---

## Primeros pasos

1. Abre [examples/demo_variables_and_loops.oamk](examples/demo_variables_and_loops.oamk).
2. Activa **Simular** en la barra de herramientas antes de pulsar **Iniciar**.
3. Ejecuta en modo real solo scripts de confianza.
4. Haz clic en **−** / **+** en la columna **Paso** (o flechas Izquierda/Derecha) para plegar bloques anidados (`6.1`, `6.2`, ...).

---

## Compilar desde el código fuente

### Windows 10 / 11 (x64)
Requisitos: **Visual Studio 2022** (C++), **CMake 3.20+**, **Ninja**, **Qt 6.8.3** (`msvc2022_64`).
```powershell
.\scripts\build_windows.ps1 -Package
.\build\win-release\OpenAMK.exe --lang=es
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 / aarch64)
```bash
sudo apt update && sudo apt install -y build-essential cmake ninja-build \
  qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=es
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Nota Wayland:** la inyección global utiliza X11/XTest/XCB. En Wayland usa `QT_QPA_PLATFORM=xcb` para ventanas XWayland.

### macOS 12+ (arm64 / x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=es
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Permisos de macOS:** concede **Accesibilidad** y **Grabación de pantalla** en **Ajustes del Sistema → Privacidad y seguridad**.


---

## Apoyar el proyecto (Invítame a un café)

OpenAMK es gratuito y de código abierto bajo la **licencia MIT**. Si te ayuda a ahorrar tiempo, puedes apoyar el desarrollo de forma opcional:

- **USDT (Tron / TRC20):** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **Aviso de red:** envía **solo activos Tron (TRC20)** a esta dirección. Los activos enviados por otras redes se perderán permanentemente.

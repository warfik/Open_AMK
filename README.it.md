# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** è un editor e runner multipiattaforma *clean-room* per l'automazione di mouse e tastiera scritto in **C++20** e **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`).

Lingue dell'interfaccia: **Italiano** (`it`), **English** (`en`), **Русский** (`ru`), **Deutsch** (`de`), **Français** (`fr`), **Español** (`es`), **हिन्दी** (`hi`), **日本語** (`ja`), **中文** (`zh`). Per impostazione predefinita OpenAMK usa automaticamente la lingua di sistema su Windows, Linux e macOS, e può essere cambiata in qualsiasi momento dal menu **Lingua** o tramite `--lang=system|it|en|ru|de|fr|es|hi|ja|zh`.

---

## Download

Pacchetti precompilati dall'ultima release su GitHub ([tutte le release](https://github.com/warfik/Open_AMK/releases) · [checksum SHA-256](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)):

| Piattaforma | Pacchetto |
|---|---|
| **Windows 10 / 11 (x64)** | [EXE portatile (file singolo)](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [Archivio ZIP](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [Pacchetto DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [Archivio TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [Immagine DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [Immagine DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [Specifica Clean-Room](docs/clean-room-spec.md) · [Matrice di compatibilità (RU)](docs/parity-ru.md) · [Guida Smart Click (RU)](docs/smart-click-ru.md) · [Licenza MIT](LICENSE)

---

## Funzionalità

### Mouse, tastiera e registrazione
- **Azioni mouse:** clic sinistro/destro/centrale, doppio clic, pressione/rilascio, rotella, movimento assoluto/relativo/casuale/fluido, trascinamento, lettura coordinate del cursore.
- **Azioni tastiera:** pressione tasti con modificatori `Ctrl`/`Alt`/`Shift`/`Win`, pressione/rilascio separati, scan code Windows, digitazione testo e incolla dagli appunti.
- **Registrazione ed editor traiettoria:** registra mouse e tastiera (`Alt+F1` / pulsante mobile Ferma), riproduci in modalità fissa o relativa al `10–1000 %`, ottimizza traiettorie, modifica gli eventi in tabella, importa/esporta `.txt` UTF-16 LE ed **Espandi registrazione in passi**.

### Smart Click, visione artificiale e immagini
- **Ricerca modelli:** clic da `32 × 32` px o selezione libera (`Ctrl` per lente), fino a 9 varianti alternative, colore trasparente, maschera circolare, ricerca multiscala HiDPI, regione di ricerca (ROI) e confronto pixel compatibile AMK.
- **Rilevamento avanzato:** **rotazione a 360°** (passo 1°), **marcatore vicino** richiesto o escluso entro un raggio, filtro **bersagli in movimento** e **inseguimento (`trackMs`)** prima del clic, più ricerca colore pixel (`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`).
- **Immagini in memoria e appunti:** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow` e `SaveScreenshot`.

### Flusso di controllo, matematica e scripting
- **Controllo di flusso:** `If` / `Else` / `EndIf` (variabili, testo/regex, file, finestre, immagini, pixel), cicli `For` (contatore o durata) e `While`, `Switch` / `Case` / `Default`, `ExitLoop`, `ContinueLoop`, `Label` / `Goto`, `CallScript`, `PlayRandomScript`, `StopScript`, `ExitScript`.
- **Espressioni e matematica:** formule `${= ... }`, `EvalExpression` (`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`), risolutore algebrico (`CreateSolver` / `Solve`) e token dinamici (`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`).
- **Stringhe, date e hash:** espressioni regolari (`StringRegexMatch`), `StringFormat`, taglio/sostituzione/inversione, `MD5` e date (`DateTime*`, `Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`).

### Dati, rete, finestre di dialogo e automazione
- **Dati strutturati:** array (`Array_*`), dizionari (`NamedData_*`), **JSON** nativo (`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`), **CSV** (`CsvReadCell`/`WriteCell`), **Excel `.xlsx`** (`XLS_*`) e database **SQLite / ODBC** (`Database_*`).
- **Rete e sistema:** `HttpGet` (HTTP/HTTPS con timeout e limite 8 MiB), `RunCommand`, `PlaySound` (WAV), `TaskKill`, `GetCPUID`, `BinData_*` (+ **Appunti in binario…**), appunti testo/HTML + `WaitClipboardText`, file e timestamp (`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`), memoria di processo multipiattaforma (`OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*` su Windows/Linux/macOS) e **COM / OLE Automation** su Windows (`CreateObject`, `OleInvoke`, `OleGet/SetProperty`).
- **Finestre di dialogo e form:** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara`, più generatore di finestre modali (`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`).
- **Controllo finestre:** attiva, attendi comparsa/scomparsa, chiudi, riduci a icona, ingrandisci, sposta/ridimensiona, centra e allinea (`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`), `WindowFromPoint`, `SendMessage` (Win32 / X11-EWMH / macOS CoreGraphics-AX) e input in background (`PostMessage`).

### Strumenti integrati, compatibilità e sicurezza
- **Simulazione (Dry Run):** esecuzione sicura in memoria senza inviare input reali. La CLI simula di default gli script esterni e supporta `--frame file.png` per test offline.
- **Utilità integrate:** scorciatoie globali (`Auto Hotkey`), attività pianificate, autoclick mouse, pressione tasti automatica, rinomina variabile, modifica ritardi in blocco, debugger passo-passo (`Ctrl+F5` / `F9` / `F10`) e compilazione in eseguibile autonomo EXE / `.app`.
- **Compatibilità AMK 109:** apri, esegui, converti ed esporta script `.amk` supportati dall'editor o con `OpenAMKRunner --convert output.oamk input.amk`.
- **Aggiornamenti:** controllo integrato su GitHub Releases (**Aiuto → Controlla aggiornamenti…**) e **auto-aggiornamento verificato con SHA-256** per l'EXE portatile Windows.

---

## Primi passi

1. Apri [examples/demo_variables_and_loops.oamk](examples/demo_variables_and_loops.oamk).
2. Attiva **Simula** nella barra degli strumenti prima di premere **Avvia**.
3. Esegui in modalità reale solo script attendibili.
4. Fai clic su **−** / **+** nella colonna **Passo** (o frecce Sinistra/Destra) per comprimere i blocchi nidificati (`6.1`, `6.2`, ...).

---

## Compilazione dai sorgenti

### Windows 10 / 11 (x64)
Prerequisiti: **Visual Studio 2022** (C++), **CMake 3.20+**, **Ninja**, **Qt 6.8.3** (`msvc2022_64`).
```powershell
.\scripts\build_windows.ps1 -Package
.\build\win-release\OpenAMK.exe --lang=it
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 / aarch64)
```bash
sudo apt update && sudo apt install -y build-essential cmake ninja-build \
  qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=it
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Nota Wayland:** l'iniezione globale usa X11/XTest/XCB. Su Wayland utilizza `QT_QPA_PLATFORM=xcb` per le finestre XWayland.

### macOS 12+ (arm64 / x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=it
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Permessi macOS:** concedi **Accessibilità** e **Registrazione schermo** in **Impostazioni di Sistema → Privacy e sicurezza**.


---

## Supporta il progetto (Offrimi un caffè)

OpenAMK è gratuito e open-source con **licenza MIT**. Se ti fa risparmiare tempo, puoi sostenere lo sviluppo con una donazione facoltativa:

- **USDT (Tron / TRC20):** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **Avviso di rete:** invia **solo asset Tron (TRC20)** a questo indirizzo. I fondi inviati su altre reti andranno persi in modo irreversibile.

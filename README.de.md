# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** ist ein unabhängig entwickelter (Clean-Room), plattformübergreifender Editor und Kommandozeilen-Runner für Maus- und Tastaturautomatisierung in **C++20** und **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`).

Sprachen der Oberfläche: **Deutsch** (`de`), **English** (`en`), **Русский** (`ru`), **Français** (`fr`), **Español** (`es`), **Italiano** (`it`), **हिन्दी** (`hi`), **日本語** (`ja`), **中文** (`zh`). Standardmäßig verwendet OpenAMK automatisch die Systemsprache unter Windows, Linux und macOS und lässt sich jederzeit im Menü „Sprache“ oder per `--lang=system|de|en|ru|fr|es|it|hi|ja|zh` umschalten.

---

## Downloads

Fertige Pakete aus dem neuesten GitHub-Release ([alle Releases](https://github.com/warfik/Open_AMK/releases) · [SHA-256-Prüfsummen](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)):

| Plattform | Paket |
|---|---|
| **Windows 10 / 11 (x64)** | [Portable EXE (Einzeldatei)](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [ZIP-Archiv](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [DEB-Paket](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [TAR.GZ-Archiv](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [DMG-Image](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [DMG-Image](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [Clean-Room-Spezifikation](docs/clean-room-spec.md) · [Kompatibilitätsmatrix (RU)](docs/parity-ru.md) · [Smart-Klick-Anleitung (RU)](docs/smart-click-ru.md) · [MIT-Lizenz](LICENSE)

---

## Funktionsumfang

### Maus, Tastatur & Aufzeichnung
- **Mausaktionen:** Links-/Rechts-/Mittelklick, Doppelklick, Taste drücken/loslassen, Scrollrad, absolute, relative, zufällige und weiche Bewegung, Drag & Drop, Cursorposition auslesen.
- **Tastaturaktionen:** Tastendrücke mit `Strg`/`Alt`/`Umschalt`/`Win`, separates Drücken/Loslassen, Windows-Scancodes, Texteingabe und Einfügen über die Zwischenablage.
- **Aufzeichnung & Ereigniseditor:** Maus- und Tastaturabläufe aufzeichnen (`Alt+F1`, schwebende Stopp-Schaltfläche), mit `10–1000 %` Geschwindigkeit im festen oder relativen Modus abspielen, Pfade optimieren, Ereignisse farbcodiert bearbeiten, UTF-16-LE-`.txt` importieren/exportieren und per **„Aufnahme in Schritte umwandeln“** direkt in Einzelschritte auflösen.

### Smart-Klick, Bildsuche & Grafik
- **Vorlagensuche:** Klick schneidet `32 × 32` px aus, Ziehen wählt einen beliebigen Bereich (`Strg` für Lupe); bis zu 9 Ersatzvorlagen, Farbschlüssel-Transparenz, Kreismaske, HiDPI-Skalierung, Suchbereich (ROI) und AMK-kompatible Pixel-Toleranzprüfung.
- **Erweiterte Zielerkennung:** **360°-Drehung** (1°-Schritte), erforderliche oder ausgeschlossene **Nachbarmarkierungen** im Radius, **Filter für bewegte Ziele** und **Zielverfolgung (`trackMs`)** vor dem Klick sowie Pixelfarbsuche (`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`).
- **Bilder im Speicher & Zwischenablage:** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow` und `SaveScreenshot`.

### Kontrollfluss, Mathematik & Skripting
- **Ablaufsteuerung:** `If` / `Else` / `EndIf` (Variablen, Text/RegExp, Dateien, Fenster, Bilder, Pixelfarben), `For` (Anzahl oder Zeitdauer), `While`, `Switch` / `Case` / `Default`, `ExitLoop`, `ContinueLoop`, `Label` / `Goto`, `CallScript`, `PlayRandomScript`, `StopScript`, `ExitScript`.
- **Formeln & Mathematik:** Inline-Ausdrücke `${= ... }`, `EvalExpression` (`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`), Gleichungslöser (`CreateSolver` / `Solve`) sowie Laufzeit-Tokens (`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`).
- **Texte, Datum & Hashes:** reguläre Ausdrücke (`StringRegexMatch`), `StringFormat`, Trimmen/Umkehren/Zuschneiden/Ersetzen, `MD5`, Datumsfunktionen (`DateTime*`, `Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`).

### Daten, Netzwerk, Dialoge & Automatisierung
- **Strukturierte Daten:** Arrays (`Array_*`), Wörterbücher (`NamedData_*`), natives **JSON** (`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`), **CSV** (`CsvReadCell`/`WriteCell`), **Excel `.xlsx`** (`XLS_*`) sowie **SQLite- und ODBC**-Datenbanken (`Database_*`).
- **Netzwerk & System:** `HttpGet` (HTTP/HTTPS mit Timeout und 8-MiB-Limit), `RunCommand`, `PlaySound` (WAV), `TaskKill`, `GetCPUID`, `BinData_*` (+ **Zwischenablage in Binär…**), Zwischenablage (Text/HTML + `WaitClipboardText`), Dateioperationen & Zeitstempel (`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`), plattformübergreifender Prozessspeicher (`OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*` auf Windows/Linux/macOS) sowie Windows **COM / OLE Automation** (`CreateObject`, `OleInvoke`, `OleGet/SetProperty`).
- **Dialoge & Formular-Builder:** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara` sowie modale Fenster (`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`, Befehls-/Nachrichten-Handler).
- **Fenstersteuerung:** Aktivieren, auf Erscheinen/Verschwinden warten, Schließen, Minimieren/Maximieren, Position/Größe ändern, Ausrichten (`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`), `WindowFromPoint`, `SendMessage` (Win32 / X11-EWMH / macOS CoreGraphics-AX), Fensterliste und Hintergrundsteuerung (`PostMessage`).

### Werkzeuge, Kompatibilität & Sicherheit
- **Simulation (Dry Run):** isoliertes In-Memory-Backend für Eingaben, Bildschirm, Fenster, Dateien, Zwischenablage und HTTP. Die CLI simuliert externe Skripte standardmäßig und unterstützt wiederholbares `--frame file.png` für Offline-Tests.
- **Integrierte Tools:** Auto Hotkey, Aufgabenplaner (`Scheduled Tasks`), Mouse Clicker, Key Presser, Variable umbenennen, Verzögerungen stapelweise ändern, Schritt-Debugger mit Haltepunkten (`Strg+F5` / `F9` / `F10`) und Kompilierung zu eigenständigen EXE- / `.app`-Paketen.
- **AMK-109-Interoperabilität:** unterstützte `.amk`-Skripte direkt öffnen, ausführen, konvertieren oder exportieren (`OpenAMKRunner.exe --convert copy.oamk input.amk`).
- **Updates:** integrierte Update-Prüfung über GitHub Releases (**Hilfe → Nach Updates suchen…**) und **SHA-256-geprüftes Selbst-Update** für die portable Windows-EXE.

---

## Erste Schritte

1. Öffnen Sie das [Schleifenbeispiel](examples/demo_variables_and_loops.oamk).
2. Aktivieren Sie vor dem Testen **Simulation** in der Werkzeugleiste.
3. Führen Sie im Live-Modus nur vertrauenswürdige Skripte aus — diese können Fenster steuern, Dateien ändern, HTTP-Anfragen senden und unter Windows COM-Objekte aufrufen.
4. Klappen Sie verschachtelte Blöcke (`6.1`, `6.2`, …) über **−** / **+** in der ersten Spalte (oder Pfeil links/rechts) ein und aus.

---

## Selbst kompilieren

### Windows 10 und 11 (x64)
Voraussetzungen: **Visual Studio 2022** (C++-Desktopentwicklung), **CMake 3.20+**, **Ninja**, **Qt 6.8.3** (`msvc2022_64`, inkl. `CorePrivate`-Header für XLSX sowie SQLite- und ODBC-Plug-ins). Qt-Pfad über `CMAKE_PREFIX_PATH` oder `-QtPrefix` angeben.

```powershell
.\scripts\build_windows.ps1 -Package
```
```powershell
.\build\win-release\OpenAMK.exe --lang=de
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 und aarch64)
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

Bauen, testen und als `.deb` / `.tar.gz` verpacken:
```bash
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=de
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Wayland-Hinweis:** Eingaben und globale Tastenkürzel nutzen X11/XTest/XCB. Unter Wayland kann `QT_QPA_PLATFORM=xcb` für XWayland-Fenster verwendet werden; native Wayland-Fenster bleiben ggf. eingeschränkt.

### macOS 12+ (arm64 und x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=de
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **macOS-Berechtigungen:** Erlauben Sie in **Systemeinstellungen → Datenschutz & Sicherheit** sowohl **Bedienungshilfen** (Eingabe/Fenstersteuerung) als auch **Bildschirmaufnahme** (Bildsuche). Eigenständige Skripte werden als native `.app`-Bundles erzeugt.


---

## Projekt unterstützen (Auf einen Kaffee einladen)

OpenAMK ist kostenlos und steht unter der **MIT-Lizenz**. Wenn dir das Programm Zeit spart, kannst du die Entwicklung freiwillig unterstützen:

- **USDT (Tron / TRC20):** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **Hinweis:** Sende **nur Tron (TRC20)**-Assets an diese Adresse. Über andere Netzwerke gesendete Beträge gehen unwiderruflich verloren.

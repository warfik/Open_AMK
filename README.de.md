# OpenAMK

[English](README.md) · [Deutsch](README.de.md) · [Русский](README.ru.md)

OpenAMK ist ein unabhängig entwickelter Editor für Maus- und Tastaturautomatisierung mit C++20 und Qt 6. Die Oberfläche lässt sich im Menü „Sprache“ oder mit `--lang=de|en|ru` umstellen.

## Downloads

Der [Release-Workflow](.github/workflows/build.yml) veröffentlicht die Pakete für Plattformen mit erfolgreichem Build und bestandenen Tests. Die Direktlinks funktionieren ab der ersten stabilen Veröffentlichung mit diesen Dateien.

[Windows x64 ZIP](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) · [Windows x64 EXE](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [Linux x86_64 DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [Linux x86_64 TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) · [macOS arm64 DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) · [macOS Intel DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) · [SHA-256](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)

[GitHub Releases](https://github.com/warfik/Open_AMK/releases) · [GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [MIT](LICENSE)


## Erste Schritte

Öffnen Sie das [Schleifenbeispiel](examples/demo_variables_and_loops.oamk). Der Editor startet im Live-Modus. Aktivieren Sie vor dem Test **Simulation**. Führen Sie nur vertrauenswürdige Skripte live aus. Sie können Dateien ändern, Fenster steuern und unter Windows COM-Objekte aufrufen.

Die Menüs öffnen sich rechts neben der Werkzeugleiste. Die Nummer `6.1` bezeichnet den ersten Schritt innerhalb von Schritt 6. Mit Minus und Plus in der ersten Spalte oder den Pfeiltasten links und rechts können Sie Blöcke ein- und ausklappen. Die Ausführung bleibt unverändert.

Smart-Klick erfasst per Klick ein Quadrat mit 32 × 32 Pixeln. Ziehen Sie für eine freie Auswahl oder halten Sie Strg für die Lupe. Der grüne Zeiger und der Rahmen erscheinen nur in der Vorschau. Speichern Sie Drehung, Bewegung und benachbarte Markierungen in `.oamk`. [Anleitung auf Russisch](docs/smart-click-ru.md) · [Kompatibilität](docs/parity-ru.md) · [Spezifikation](docs/clean-room-spec.md).

Die Kommandozeile simuliert externe Skripte standardmäßig. Für Bildfolgen wiederholen Sie `--frame file.png`. Mit `OpenAMKRunner.exe --convert copy.oamk input.amk` konvertieren Sie unterstützte AMK-109-Schritte ohne Ausführung. Tauschen Sie zum Export die Dateiendungen. Die Zieldatei darf noch nicht existieren.

## Windows 10 und 11 x64

SendInput, BitBlt, Maus- und Tastaturaufzeichnung, globale Tastenkürzel und Hintergrundsteuerung über PostMessage. Installieren Sie Visual Studio 2022 mit C++-Desktopentwicklung, CMake 3.20+, Ninja und Qt 6.8.3 msvc2022_64. Geben Sie den Qt-Pfad über CMAKE_PREFIX_PATH oder -QtPrefix an. XLSX benötigt CorePrivate-Header, Datenbanken die SQLite- und ODBC-Plug-ins.

```powershell
.\scripts\build_windows.ps1 -Package
```
```powershell
.\build\win-release\OpenAMK.exe --lang=de
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```
## Linux x86_64 und aarch64

Eingaben und Aufzeichnung verwenden X11, XTest, XKB und XCB. Unter Wayland kann `QT_QPA_PLATFORM=xcb` mit XWayland auf X11-Fenster zugreifen. Native Wayland-Fenster können unerreichbar bleiben.

- **Ubuntu / Debian**
  ```bash
  sudo apt update && sudo apt install -y build-essential cmake ninja-build \
    qt6-base-dev libx11-dev libxtst-dev libxcb1-dev libqt6sql6-sqlite qt6-qpa-plugins
  ```
- **Fedora**
  ```bash
  sudo dnf install -y gcc-c++ cmake ninja-build qt6-qtbase-devel \
    libX11-devel libXtst-devel libxcb-devel
  ```
- **Arch Linux**
  ```bash
  sudo pacman -S --needed base-devel cmake ninja qt6-base libx11 libxtst libxcb
  ```


Bauen, testen und als DEB und TAR.GZ verpacken

```bash
bash scripts/build_linux.sh --package
```
```bash
./build/linux-release/open_amk --lang=de
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```

## macOS 12+ arm64 und x86_64

Installieren Sie die Werkzeuge mit `brew install cmake ninja qt`. Erlauben Sie in den Datenschutzeinstellungen Bedienungshilfen für die Fenstersteuerung und Bildschirmaufnahme für die Bildsuche. Die Anwendung verwendet CoreGraphics, AXUIElement und Carbon. Skripte werden als .app verpackt, die Anwendung als DMG.

```bash
bash scripts/build_macos.sh --package
```
```bash
open build/macos-release/OpenAMK.app --args --lang=de
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```

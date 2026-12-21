# OpenAMK

[English](README.md) · [Deutsch](README.de.md) · [Русский](README.ru.md)

OpenAMK — независимый редактор и исполнитель сценариев автоматизации мыши и клавиатуры на C++20 и Qt 6. Интерфейс переключается между русским, английским и немецким через меню «Язык» или параметр `--lang=ru|en|de`.

## Скачать

[Сборка релиза](.github/workflows/build.yml) прикрепляет пакеты для тех платформ, где сборка и тесты прошли успешно. Прямые ссылки заработают после первого стабильного релиза с этими файлами.

[Windows x64 ZIP](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) · [Windows x64 EXE](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [Linux x86_64 DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [Linux x86_64 TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) · [macOS arm64 DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) · [macOS Intel DMG](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) · [SHA-256](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)

[GitHub Releases](https://github.com/warfik/Open_AMK/releases) · [GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [MIT](LICENSE)


## Первые шаги

Откройте [пример с циклом](examples/demo_variables_and_loops.oamk). Редактор запускается в обычном режиме. Включите **Симуляцию** перед запуском. В обычном режиме используйте только доверенные сценарии. Они могут менять файлы, управлять окнами и вызывать COM в Windows.

Меню открываются справа от кнопок. Номер `6.1` обозначает первый шаг внутри шестого. В столбце «Шаг» нажмите минус для сворачивания, плюс для раскрытия или используйте стрелки влево и вправо. Сворачивание не отключает команды.

В «Умном клике» щелчок вырезает квадрат 32 × 32, протягивание мыши задаёт произвольную область. Удерживайте Ctrl для лупы. Зелёный указатель и рамка остаются за пределами образца. Вращение, движение и соседнюю метку сохраняйте в `.oamk`. [Руководство](docs/smart-click-ru.md) · [Совместимость](docs/parity-ru.md) · [Спецификация](docs/clean-room-spec.md).

Для внешних сценариев консольная программа по умолчанию использует симуляцию. Ключ `--frame file.png` можно повторять для последовательных кадров. Команда `OpenAMKRunner.exe --convert copy.oamk input.amk` преобразует поддержанные шаги AMK 109 без запуска. Для экспорта поменяйте расширения местами. Укажите новый выходной файл.

## Windows 10 и 11 x64

Штатный ввод SendInput, снимки BitBlt, запись мыши и клавиатуры, горячие клавиши и фоновый ввод PostMessage. Для сборки нужны Visual Studio 2022 с компонентами C++, CMake 3.20+, Ninja и Qt 6.8.3 msvc2022_64. Укажите путь к Qt через CMAKE_PREFIX_PATH или -QtPrefix. Для XLSX нужны заголовки CorePrivate, для баз данных — плагины SQLite и ODBC.

```powershell
.\scripts\build_windows.ps1 -Package
```
```powershell
.\build\win-release\OpenAMK.exe --lang=ru
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```
## Linux x86_64 и aarch64

Для ввода и записи используются X11, XTest, XKB и XCB. На Wayland с XWayland параметр `QT_QPA_PLATFORM=xcb` позволяет работать с окнами X11. Доступ ко всем нативным окнам Wayland не гарантирован.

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


Сборка, тесты и создание DEB и TAR.GZ

```bash
bash scripts/build_linux.sh --package
```
```bash
./build/linux-release/open_amk --lang=ru
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```

## macOS 12+ arm64 и x86_64

Установите инструменты командой `brew install cmake ninja qt`. Для управления окнами и ввода разрешите универсальный доступ, для поиска изображений — запись экрана в системных настройках конфиденциальности. Программа использует CoreGraphics, AXUIElement и Carbon. Сценарии упаковываются в .app, программа распространяется в DMG.

```bash
bash scripts/build_macos.sh --package
```
```bash
open build/macos-release/OpenAMK.app --args --lang=ru
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```

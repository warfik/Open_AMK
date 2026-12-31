# OpenAMK

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [हिन्दी](README.hi.md) · [日本語](README.ja.md) · [中文](README.zh.md)

**OpenAMK** — независимый (clean-room) кроссплатформенный редактор и исполнитель сценариев автоматизации мыши и клавиатуры на **C++20** и **Qt 6** (`Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Xml`).

Языки интерфейса: **Русский** (`ru`), **English** (`en`), **Deutsch** (`de`), **Français** (`fr`), **Español** (`es`), **Italiano** (`it`), **हिन्दी** (`hi`), **日本語** (`ja`), **中文** (`zh`). По умолчанию OpenAMK автоматически подстраивается под системный язык на Windows, Linux и macOS, но вы в любой момент можете выбрать другой язык в меню «Язык» или через `--lang=system|ru|en|de|fr|es|it|hi|ja|zh`.

---

## Скачать

Готовые сборки из последнего стабильного релиза на GitHub ([все релизы](https://github.com/warfik/Open_AMK/releases) · [контрольные суммы SHA-256](https://github.com/warfik/Open_AMK/releases/latest/download/SHA256SUMS.txt)):

| Платформа | Файлы для скачивания |
|---|---|
| **Windows 10 / 11 (x64)** | [Портативный EXE (один файл)](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.exe) · [ZIP-архив](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Windows-x64.zip) |
| **Linux (x86_64)** | [DEB-пакет](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.deb) · [TAR.GZ-архив](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-x86_64.tar.gz) |
| **macOS Apple Silicon (arm64)** | [DMG-образ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-arm64.dmg) |
| **macOS Intel (x86_64)** | [DMG-образ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-macOS-x86_64.dmg) |
| **Linux ARM64 (Raspberry Pi 4/5, Ubuntu)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-arm64.tar.gz) |
| **Linux Elbrus (e2k)** | [DEB](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.deb) · [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-Linux-e2k.tar.gz) |
| **FreeBSD (x86_64)** | [TAR.GZ](https://github.com/warfik/Open_AMK/releases/latest/download/OpenAMK-FreeBSD-x86_64.tar.gz) |

[GitHub Actions](https://github.com/warfik/Open_AMK/actions) · [Спецификация (clean-room)](docs/clean-room-spec.md) · [Совместимость с AMaK](docs/parity-ru.md) · [Руководство по умному клику](docs/smart-click-ru.md) · [Лицензия MIT](LICENSE)

---

## Что нового в 1.6.0

* **Безопасность и изоляция пробного режима:** в симуляции (Dry Run) больше не читаются реальные системные секреты (`<dry-secret:...>`) и файлы изображений с диска, а также подавляются системные уведомления; добавлена автоматическая очистка секретов (в исходном и URL-кодированном виде) с `SecureZeroMemory` в логах, ошибках, HTTP и выражениях; регистрозависимое DPAPI-хранилище в Windows и строгие права `0600` в Unix; обязательная проверка `SHA-256`, белый список хостов GitHub, безопасный перезапуск без повышения прав (UAC) и защита от обхода каталогов в ZIP при самообновлении.
* **Надёжность движка, отладчика и редактора:** защита управляющих конструкций от повторных попыток, обнаружение обрыва TCP-соединения HTTP после `200 OK`, корректная очистка стека `Try` при `Goto`, полноценная пошаговая отладка `CallScript` (`setPaused`, `setVariable`, точки останова, `delayMs`), операции копирования/перемещения/перетаскивания с учётом свёрнутых блоков, поддержка `${=...}` в числовых полях, проверка несохранённых вкладок перед автообновлением и безопасное закрытие при активных модальных окнах и записи.
* **Потоки, OCR, UI Automation и HiDPI-зрение:** выделенный MTA-поток UIA в Windows и неблокирующий отменяемый OCR (WinRT/macOS/Linux) с масштабированием 4K-изображений (`>2600 px`) и точным пересчётом координат слов; постраничные лимиты AX, захват нативного DPR и разбиение CJK-слов в macOS; объединение всех вариантов шаблона с NMS в `TargetFinder`, улучшенный поиск с поворотом на 360° (включая сглаживание и `legacyPixelMatch`), `XInitThreads()` и ввод AltGr Level-3 в Linux, а также единый разбор `Num+` на всех ОС.
* **Фоновые службы, CLI и данные:** единая кроссплатформенная функция простоя `systemIdleMs()` (Windows / macOS / XCB `MIT-SCREEN-SAVER` в Linux и FreeBSD), подтверждение запуска в планировщике (с 5-минутным окном догона) и триггерах (отслеживание смены заголовка окна и новых папок), улучшенный CLI-раннер (относительные пути от каталога EXE, диагностика без дисплея, обработчики форм), поддержка XML-пространств имён в `.xlsx`, параметризованные SQL-запросы (`binds`) и исправления экспорта `.amk`.
* **Тёмная тема и 100% локализация на 9 языков:** семантическая палитра `ThemePalette` с контрастом WCAG AA, живое переключение системной тёмной/светлой темы, динамическая ширина и позиционирование `DebugOverlay`, обновление меню трея при смене языка и подтверждённое 100% покрытие перевода всех строк интерфейса на 9 языков (`en`, `ru`, `de`, `fr`, `es`, `it`, `hi`, `ja`, `zh`).

---

## Пакетная обработка в 1.5.1

* **Ожидать файл** (`WaitForFile`) ждёт появления или удаления файла. Таймаут по умолчанию составляет 10 секунд, при нуле условие проверяется один раз. Для загрузок можно указать, сколько миллисекунд размер и время изменения должны оставаться постоянными. Такая проверка не гарантирует завершения записи.
* **Получить свойство файла** (`GetFileInfo`) сохраняет в переменную имя файла, имя без последнего расширения, расширение без точки, папку или размер в байтах.
* **Прочитать столбец CSV** (`CsvReadColumn`) читает UTF-8 в массив и записывает число элементов в `имяМассива_len`. Столбцы нумеруются с нуля. Заголовок и пустые значения можно пропустить. Если в строке нет указанного столбца, действие сообщит номер строки и сохранит прежний массив.
* **Цикл по элементам массива** (`ForEach` … `EndFor`) перебирает снимок списка из `FindFiles`, `CsvReadColumn` или `ArraySplit`. По умолчанию путь или значение доступно как `%item%`, индекс с нуля — как `%index%`. Для вложенных циклов задайте разные имена переменных. Пустой массив пропускается.

[Пример обработки CSV](examples/demo_batch_files.oamk) выводит имена из второго столбца. В пробном режиме файлы существуют только в памяти и ожидание проверяется сразу. При реальном запуске без аргумента пример создаёт в рабочей папке один файл `OpenAMK-sample-*.csv`. Чтобы прочитать свой CSV с заголовком и разделителем-запятой, передайте путь через `--live --argument "C:\data\people.csv"`.

## Возможности

### Мышь, клавиатура и запись действий
- **Мышь:** левый/правый/средний и двойной клик, нажатие и отпускание кнопок, прокрутка колеса, абсолютное, относительное, случайное и плавное перемещение, перетаскивание, чтение координат курсора.
- **Клавиатура:** одиночные клавиши и сочетания (`Ctrl`/`Alt`/`Shift`/`Win`), раздельные нажатие/отпускание, скан-коды Windows, набор текста и вставка через буфер обмена.
- **Запись и редактор траектории:** запись мыши и клавиатуры (`Alt+F1`, плавающая кнопка «Стоп»), воспроизведение в фиксированных и относительных координатах со скоростью `10–1000%`, оптимизация траектории, цветной табличный редактор событий, импорт/экспорт `.txt` (UTF-16 LE) и команда **«Развернуть запись в шаги»** для превращения `PlayRecord` в обычные шаги сценария.

### Умный клик, компьютерное зрение и изображения
- **Поиск по шаблону:** щелчок вырезает квадрат `32 × 32`, протягивание мыши — произвольную область (удерживайте `Ctrl` для лупы); до 9 дополнительных образцов со своими порогами, прозрачный цветовой ключ, круглая маска, HiDPI-масштабирование, область поиска (ROI) и AMK-совместимое попиксельное сопоставление.
- **Расширенный поиск целей:** поиск с **поворотом на 360°** (шаг 1°), обязательная или запрещённая **соседняя метка** в заданном радиусе, отбор **только движущихся целей** и **сопровождение цели (`trackMs`)** перед кликом, а также поиск по цвету пикселя (`GetPixelColor`, `SearchPixelColor`, `IfPixelColor`).
- **Графика в памяти и буфер обмена:** `LoadImage`, `CreateImage`, `CopyImage`, `GetSubImage`, `SaveImage`, `GetImageWidth`/`Height`, `GetClipboardImage`/`SetClipboardImage`, `CaptureWindow` и `SaveScreenshot`.

### Логика, математика и сценарии
- **Управление потоком:** `If` / `Else` / `EndIf` (переменные, строки/RegExp, файлы, окна, картинки, пиксели), циклы `For` (по количеству или длительности) и `While`, `Switch` / `Case` / `Default`, выход и продолжение цикла, метки и переходы (`Label`/`Goto`), подпрограммы (`CallScript`), случайный выбор сценария (`PlayRandomScript`), `StopScript`, `ExitScript`.
- **Формулы и математика:** встроенные выражения `${= ... }`, `EvalExpression` (`abs`, `round`, `floor`, `ceil`, `sqrt`, `min`, `max`, `pow`, `clamp`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `log`, `log10`, `mod`), алгебраический решатель уравнений (`CreateSolver` / `Solve`) и системные токены (`${CURSOR_X}`, `${SCREEN_W}`, `${ITERATION}`, `${ACTIVE_WINDOW}`, `${TIMESTAMP_MS}`).
- **Строки, даты и хеши:** регулярные выражения (`StringRegexMatch`), форматирование (`StringFormat`), обрезка/замена/поиск/разворот, `MD5`, операции с датами (`DateTime*`, `Tomorrow`, `Yesterday`, `DayOfWeek`, `TimeSpan*`).

### Данные, сеть, диалоги и автоматизация
- **Структуры и таблицы:** массивы (`Array_*`), словари (`NamedData_*`), нативный **JSON** (`JsonGet`, `JsonSet`, `NamedData_ToJSON`/`FromJSON`), **CSV** (`CsvReadCell`/`WriteCell`), **Excel `.xlsx`** (`XLS_*`) и базы данных **SQLite / ODBC** (`Database_*`).
- **Сеть и система:** `HttpGet` (HTTP/HTTPS с тайм-аутом и лимитом 8 МиБ), `RunCommand`, `PlaySound` (WAV), `TaskKill`, `GetCPUID`, бинарные буферы `BinData_*` (и инструмент **Буфер в бинарный вид…**), буфер обмена (текст/HTML + `WaitClipboardText`), файловые команды и метки времени (`FindFiles`, `SetFileCreationTime`, `SetFileLastModifyTime`), кроссплатформенная память процессов (`OpenProcess`, `GetModuleBaseAddress`, `ReadProcessMemory*`, `WriteProcessMemory*` на Windows/Linux/macOS) и **COM / OLE Automation** в Windows (`CreateObject`, `OleInvoke`, `OleGet/SetProperty`).
- **Диалоги и конструктор форм:** `MessageBox`, `MessageBoxEx`, `ConfirmBox`, `InputBox`, `InputBoxMultiLine`, `InputNumber`, `SelectList`, `InputPara`, а также конструктор модальных окон (`CreateDialog`, `CreateEdit`, `CreateButton`, `CreateStatic`, `CreatePictureBox`, обработчики событий).
- **Управление окнами:** активация, ожидание появления/исчезновения, закрытие, сворачивание/разворачивание, перемещение и выравнивание (`MoveWindowToCenter`, `AlignLeft`/`Right`/`Top`/`Bottom`/`HMid`/`VMid`), `WindowFromPoint`, прямые сообщения окнам `SendMessage` (Win32 / X11-EWMH / macOS CoreGraphics-AX), список окон и фоновый ввод (`PostMessage`).

### Встроенные инструменты, совместимость и безопасность
- **Симуляция (Dry Run):** безопасный режим с виртуальным вводом, экраном, окнами, файлами, буфером и HTTP. В консоли внешние сценарии по умолчанию запускаются в симуляции; ключ `--frame file.png` можно повторять для офлайн-проверки по кадрам.
- **Инструменты:** глобальные горячие клавиши (`Auto Hotkey`), планировщик задач (`Scheduled Tasks`), кликер (`Mouse Clicker`), автонажатие клавиш (`Key Presser`), переименование переменных, групповая правка задержек, пошаговый отладчик с точками останова (`Ctrl+F5` / `F9` / `F10`) и сборка автономных EXE / `.app`.
- **Совместимость с AMK 109:** открытие, запуск, конвертация и экспорт поддержанных сценариев `.amk` в редакторе или командой `OpenAMKRunner.exe --convert copy.oamk input.amk`.
- **Обновления:** встроенная проверка новых релизов на GitHub (**Справка → Проверить обновления…**) и **самообновление портативного EXE в Windows** с проверкой `SHA-256`.

---

## Первые шаги

1. Откройте [пример с циклом](examples/demo_variables_and_loops.oamk).
2. Перед тестовым запуском включите флажок **Симуляция** на панели инструментов.
3. В обычном режиме запускайте только доверенные сценарии — они могут управлять окнами, менять файлы, отправлять HTTP-запросы и вызывать COM-объекты в Windows.
4. В столбце «Шаг» используйте **−** / **+** (или стрелки влево/вправо), чтобы сворачивать вложенные блоки (`6.1`, `6.2`, …). Сворачивание не отключает команды.

---

## Сборка из исходников

### Windows 10 и 11 (x64)
Нужны **Visual Studio 2022** (разработка на C++), **CMake 3.20+**, **Ninja** и **Qt 6.8.3** (`msvc2022_64`, включая заголовки `CorePrivate` для XLSX, плагины SQLite и ODBC). Укажите путь к Qt через `CMAKE_PREFIX_PATH` или `-QtPrefix`.

```powershell
.\scripts\build_windows.ps1 -Package
```
```powershell
.\build\win-release\OpenAMK.exe --lang=ru
.\build\win-release\OpenAMKRunner.exe --dry-run --verbose examples\demo_variables_and_loops.oamk
```

### Linux (x86_64 и aarch64)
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

Сборка, тесты и упаковка `.deb` и `.tar.gz`:
```bash
bash scripts/build_linux.sh --package
./build/linux-release/open_amk --lang=ru
./build/linux-release/open_amk_runner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Wayland:** для ввода и глобальных горячих клавиш используются X11/XTest/XCB. Под Wayland с XWayland запускайте с `QT_QPA_PLATFORM=xcb`; доступ к нативным окнам Wayland может быть ограничен.

### macOS 12+ (arm64 и x86_64)
```bash
brew install cmake ninja qt
bash scripts/build_macos.sh --package
open build/macos-release/OpenAMK.app --args --lang=ru
./build/macos-release/OpenAMKRunner --dry-run --verbose examples/demo_variables_and_loops.oamk
```
> **Разрешения macOS:** выдайте права «Универсальный доступ» (управление вводом и окнами) и «Запись экрана» (поиск изображений) в «Системные настройки → Конфиденциальность и безопасность». Автономные сценарии собираются в нативные пакеты `.app`.


---

## Поддержать проект («на кофе»)

OpenAMK полностью бесплатен и распространяется по лицензии **MIT**. Если программа помогает вам экономить время, вы можете добровольно поддержать автора:

- **USDT (Tron / TRC20):** `TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET`

> **Важно:** отправляйте на этот адрес **только активы сети Tron (TRC20)**. Переводы в других сетях будут безвозвратно утеряны.

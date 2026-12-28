#include "core/Localization.hpp"

#include <QByteArrayView>
#include <QHash>
#include <QLocale>
#include <QSettings>

namespace openamk {

namespace {

struct Entry {
    const char* key;
    const char* en;
    const char* ru;
    const char* de;
};

constexpr Entry kTable[] = {
    // App
    {"app.title", "OpenAMK — Cross-Platform Automation", "OpenAMK — Кроссплатформенная автоматизация", "OpenAMK — Plattformübergreifende Automatisierung"},
    {"app.ready", "Ready", "Готово", "Bereit"},
    {"app.untitled", "Untitled", "Без имени", "Unbenannt"},
    {"app.lang_prompt_title", "Choose Language", "Выбор языка", "Sprache wählen"},
    {"app.lang_prompt_text", "Select the interface language for OpenAMK:", "Выберите язык интерфейса OpenAMK:", "Wählen Sie die Sprache für OpenAMK:"},

    // Menus
    {"menu.file", "&File", "&Файл", "&Datei"},
    {"menu.edit", "&Edit", "&Правка", "&Bearbeiten"},
    {"menu.insert", "&Insert", "&Вставка", "&Einfügen"},
    {"menu.tools", "&Tools", "&Инструменты", "&Werkzeuge"},
    {"menu.language", "&Language", "&Язык", "&Sprache"},
    {"lang.system_default", "System Default (%1)", "Язык системы (%1)", "Systemsprache (%1)"},
    {"menu.help", "&Help", "&Справка", "&Hilfe"},

    // File menu
    {"file.new", "&New", "&Создать", "&Neu"},
    {"file.open", "&Open...", "&Открыть...", "&Öffnen..."},
    {"file.save", "&Save", "&Сохранить", "&Speichern"},
    {"file.save_as", "Save &As...", "Сохранить &как...", "Speichern &unter..."},
    {"file.recent", "Recent Files", "Недавние файлы", "Zuletzt verwendet"},
    {"file.recent_empty", "(Empty)", "(Пусто)", "(Leer)"},
    {"file.compile_exe", "Compile to EXE...", "Скомпилировать в EXE...", "In EXE kompilieren..."},
    {"file.exit", "E&xit", "&Выход", "&Beenden"},

    // Edit menu
    {"edit.undo", "&Undo", "&Отменить", "&Rückgängig"},
    {"edit.redo", "&Redo", "&Повторить", "&Wiederholen"},
    {"edit.cut", "Cu&t", "&Вырезать", "&Ausschneiden"},
    {"edit.copy", "&Copy", "&Копировать", "&Kopieren"},
    {"edit.paste", "&Paste", "&Вставить", "&Einfügen"},
    {"edit.delete", "&Delete", "&Удалить", "&Löschen"},
    {"edit.select_all", "Select &All", "Выделить &всё", "&Alles auswählen"},
    {"edit.find", "&Find...", "&Найти...", "&Suchen..."},
    {"edit.move_up", "Move Up", "Вверх", "Nach oben"},
    {"edit.move_down", "Move Down", "Вниз", "Nach unten"},
    {"edit.toggle_breakpoint", "Toggle Breakpoint", "Точка останова", "Haltepunkt umschalten"},
    {"edit.toggle_enable", "Enable / Disable", "Вкл / Выкл шаг", "Aktivieren / Deaktivieren"},
    {"edit.batch_delays", "Batch Edit Delays...", "Пакетное изменение задержек...", "Verzögerungen stapelweise ändern..."},

    // Tools menu
    {"tools.run", "Play Script", "Запустить сценарий", "Skript abspielen"},
    {"tools.run_dry", "Dry Run (Simulate)", "Тестовый прогон (Dry Run)", "Trockenlauf (Simulation)"},
    {"tools.debug_run", "Debug Run", "Пошаговая отладка", "Debug-Ausführung"},
    {"tools.step", "Step Next", "Следующий шаг", "Nächster Schritt"},
    {"tools.pause", "Pause / Resume", "Пауза / Продолжить", "Pause / Fortsetzen"},
    {"tools.stop", "Stop", "Стоп", "Stopp"},
    {"tools.record", "Record Actions", "Записать действия", "Aktionen aufzeichnen"},
    {"tools.mouse_clicker", "Mouse Clicker...", "Автокликер мыши...", "Maus-Klicker..."},
    {"tools.key_presser", "Key Presser...", "Автонажатие клавиш...", "Tasten-Presser..."},
    {"tools.auto_hotkey", "Auto Hotkey...", "Глобальные горячие клавиши...", "Auto-Hotkey..."},
    {"tools.scheduler", "Scheduled Tasks...", "Планировщик задач...", "Geplante Aufgaben..."},
    {"tools.rename_var", "Rename Variable...", "Переименовать переменную...", "Variable umbenennen..."},
    {"tools.options", "Options...", "Настройки...", "Einstellungen..."},

    // Help menu
    {"help.about", "About OpenAMK...", "О программе OpenAMK...", "Über OpenAMK..."},
    {"help.about_body",
     "OpenAMK " OPENAMK_VERSION "\n\nClean-room cross-platform mouse & keyboard automation suite (C++20 / Qt 6).\n\nSupports Windows (Win32), Linux (X11/XTest), and macOS (CoreGraphics).\nFormats: .oamk JSON scripts with embedded Base64 PNG templates.\n\nAuthor: Juri Warfolomejew (GitHub: @warfik)\nRepository: https://github.com/warfik/Open_AMK\nLicense: MIT License",
     "OpenAMK " OPENAMK_VERSION "\n\nКроссплатформенный RPA-инструмент автоматизации мыши и клавиатуры (C++20 / Qt 6, clean-room).\n\nПоддерживает Windows (Win32), Linux (X11/XTest) и macOS (CoreGraphics).\nФормат: сценарии .oamk (JSON со встроенными PNG-шаблонами в Base64).\n\nАвтор: Juri Warfolomejew (GitHub: @warfik)\nРепозиторий: https://github.com/warfik/Open_AMK\nЛицензия: MIT License",
     "OpenAMK " OPENAMK_VERSION "\n\nPlattformübergreifende Maus- & Tastatur-Automatisierung (C++20 / Qt 6, Clean-Room).\n\nUnterstützt Windows (Win32), Linux (X11/XTest) und macOS (CoreGraphics).\nFormat: .oamk JSON-Skripte mit eingebetteten Base64-PNG-Vorlagen.\n\nAutor: Juri Warfolomejew (GitHub: @warfik)\nRepository: https://github.com/warfik/Open_AMK\nLizenz: MIT-Lizenz"},
    {"help.donate", "Buy me a coffee...", "На кофе…", "Auf einen Kaffee einladen..."},
    {"help.donate_title", "Buy me a coffee", "Поддержать проект («на кофе»)", "Auf einen Kaffee einladen"},
    {"help.donate_body",
     "If you find OpenAMK useful, you can optionally support development:\n\nUSDT (Tron / TRC20):\nTChzU6f9FNkpDJgtRAqEZcy39YeUADvPET\n\nSend only via the Tron (TRC20) network.",
     "Если OpenAMK оказался полезен, вы можете добровольно поддержать разработку:\n\nUSDT (Tron / TRC20):\nTChzU6f9FNkpDJgtRAqEZcy39YeUADvPET\n\nОтправляйте только в сети Tron (TRC20).",
     "Wenn dir OpenAMK gefällt, kannst du die Entwicklung freiwillig unterstützen:\n\nUSDT (Tron / TRC20):\nTChzU6f9FNkpDJgtRAqEZcy39YeUADvPET\n\nNur über das Netzwerk Tron (TRC20) senden."},
    {"help.donate_copy", "Copy address", "Скопировать адрес", "Adresse kopieren"},
    {"help.donate_copied", "Copied!", "Скопировано!", "Kopiert!"},
    {"example.summary",
     "OpenAMK showcase completed!\n\nTime: ${now}\nScreen: ${screenSize}\nCursor: (${mouseX}, ${mouseY})\nLoop sum (1..5): ${total}\nMath formula: ${score}\nCondition status: ${statusUpper}\nSorted array: ${sorted}\nEquation (2x + 6 = 14): x = ${xVal}\nJSON: ${json}\nMD5: ${digest}",
     "Демо-сценарий OpenAMK выполнен!\n\nВремя: ${now}\nЭкран: ${screenSize}\nКурсор: (${mouseX}, ${mouseY})\nСумма цикла (1..5): ${total}\nФормула: ${score}\nПроверка условия: ${statusUpper}\nОтсортированный массив: ${sorted}\nУравнение (2x + 6 = 14): x = ${xVal}\nJSON: ${json}\nMD5: ${digest}",
     "OpenAMK-Demo abgeschlossen!\n\nZeit: ${now}\nBildschirm: ${screenSize}\nZeiger: (${mouseX}, ${mouseY})\nSchleifensumme (1..5): ${total}\nFormel: ${score}\nBedingung: ${statusUpper}\nSortiertes Array: ${sorted}\nGleichung (2x + 6 = 14): x = ${xVal}\nJSON: ${json}\nMD5: ${digest}"},
    {"help.smart_click_body",
     "## Choose a target\n\nCapture the first image closely and select an area with room for movement. Check the position without moving the pointer. To follow the object without clicking, choose **Move cursor without clicking**.\n\n## Rotation\n\nUse the 360° option for objects that turn. A circular mask removes the corners of the template. The search tests 1° steps. Symmetric shapes may match more than one angle. The pointer offset stays in screen coordinates.\n\n## Marker and motion\n\nChoose whether a second image must be present or absent within the radius, measured between centres. Both images must fit in the search area. Only moving targets compares two frames at acquisition. Follow updates the pointer until the duration expires. A pending click is cancelled if the target or its required condition is lost.",
     "## Выбор цели\n\nВырежьте первую картинку плотно по контуру и задайте область поиска с запасом под движение. Проверьте позицию без движения курсора. Для сопровождения без щелчка выберите **Навести курсор без клика**.\n\n## Вращение\n\nДля поворачивающихся объектов включите поиск на 360°. Круглая маска скрывает углы образца. Поиск идёт с шагом 1°. Симметричные фигуры могут совпадать под несколькими углами. Смещение курсора задаётся в экранных координатах.\n\n## Метка и движение\n\nУкажите, должна ли вторая картинка присутствовать или отсутствовать в радиусе между центрами. Обе картинки должны помещаться в область поиска. **Только движущиеся цели** сравнивает два кадра при захвате. **Следовать за целью** обновляет позицию курсора до конца времени. Щелчок отменяется при потере цели или нарушении условия.",
     "## Ziel wählen\n\nDas erste Bild eng zuschneiden und einen Suchbereich mit genügend Platz für Bewegung wählen. Die Positionsprüfung bewegt den Zeiger nicht. Zum Verfolgen ohne Klick **Zeiger ohne Klick bewegen** wählen.\n\n## Drehung\n\nFür rotierende Objekte die 360°-Suche einschalten. Eine Kreismaske blendet die Bildecken aus. Der Suchschritt beträgt 1°. Symmetrische Formen können unter mehreren Winkeln übereinstimmen. Der Zeigerversatz bleibt in Bildschirmkoordinaten.\n\n## Marke und Bewegung\n\nDas zweite Bild muss je nach Filter innerhalb des Radius vorhanden sein oder fehlen. Der Radius bezieht sich auf die Bildmitten. Beide Bilder müssen in den Suchbereich passen. Die Bewegung wird zu Beginn anhand zweier Aufnahmen geprüft. Bei Zielverlust oder ungültiger Bedingung entfällt der abschließende Klick."},

    // Toolbar
    {"tb.record", "RECORD", "ЗАПИСЬ", "AUFNAHME"},
    {"tb.smart_click", "SMART CLICK", "УМНЫЙ КЛИК", "SMART-KLICK"},
    {"tb.play", "PLAY", "СТАРТ", "START"},
    {"tb.pause", "PAUSE", "ПАУЗА", "PAUSE"},
    {"tb.stop", "STOP", "СТОП", "STOPP"},
    {"tb.debug", "DEBUG", "ОТЛАДКА", "DEBUG"},
    {"tb.step", "STEP", "ШАГ", "SCHRITT"},
    {"tb.delete", "DELETE", "УДАЛИТЬ", "LÖSCHEN"},
    {"tb.up", "UP", "ВВЕРХ", "HOCH"},
    {"tb.down", "DOWN", "ВНИЗ", "RUNTER"},

    // Left panel categories (10)
    {"cat.mouse", "Mouse", "Мышь", "Maus"},
    {"cat.keyboard", "Keyboard", "Клавиатура", "Tastatur"},
    {"cat.picture", "Picture / Smart Click", "Картинка / Умный клик", "Bild / Smart-Klick"},
    {"cat.text", "Text / String", "Текст / Строки", "Text / Zeichenketten"},
    {"cat.control", "Control Flow (If / Loop)", "Условия / Циклы", "Steuerfluss (If / Schleife)"},
    {"cat.variables", "Variables / Math", "Переменные / Математика", "Variablen / Mathe"},
    {"cat.window", "Window", "Окна", "Fenster"},
    {"cat.file", "File / Web", "Файлы / Интернет", "Datei / Web"},
    {"cat.system", "System / Misc", "Система / Разное", "System / Sonstiges"},
    {"cat.record", "Play Record", "Воспроизвести запись", "Aufnahme abspielen"},

    // Table headers
    {"tbl.step", "Step", "Шаг", "Schritt"},
    {"tbl.description", "Action Description", "Описание действия", "Aktionsbeschreibung"},
    {"tbl.delay", "Delay (ms)", "Задержка (мс)", "Verzögerung (ms)"},
    {"tbl.log", "Execution Log", "Журнал выполнения", "Ausführungsprotokoll"},
    {"tbl.vars", "Variables", "Переменные", "Variablen"},

    // Play options panel
    {"playopt.title", "Play Options", "Параметры воспроизведения", "Wiedergabeoptionen"},
    {"playopt.repeat_count", "Repeat count (0=inf):", "Повторов (0=беск.):", "Wiederholungen (0=unendl.):"},
    {"playopt.repeat_min", "Max minutes (0=no limit):", "Макс. минут (0=нет):", "Max. Minuten (0=ohne):"},
    {"playopt.speed", "Speed (%):", "Скорость (%):", "Geschwindigkeit (%):"},
    {"playopt.background", "Background mode", "Фоновый режим", "Hintergrundmodus"},
    {"playopt.stop_error", "Stop on error", "Стоп при ошибке", "Bei Fehler stoppen"},
    {"playopt.cursor_zero", "Move cursor to (0,0) on search", "Уводить курсор в (0,0) при поиске", "Maus bei Suche auf (0,0)"},
    {"playopt.dry_run", "Dry Run (no OS input)", "Dry Run (без реального ввода)", "Trockenlauf (keine Eingabe)"},

    // Search Picture dialog
    {"dlg.search_pic.title", "Search Picture / Smart Click", "Поиск картинки / Умный клик", "Bild suchen / Smart-Klick"},
    {"dlg.search_pic.cut", "Cut BMP From Screen", "Вырезать с экрана", "Aus Bildschirm ausschneiden"},
    {"dlg.search_pic.load", "Load Image...", "Загрузить картинку...", "Bild laden..."},
    {"dlg.search_pic.view_pos", "View BMP Position", "Проверить позицию", "Position prüfen"},
    {"dlg.search_pic.similarity", "Similarity (%):", "Точность (%):", "Ähnlichkeit (%):"},
    {"dlg.search_pic.transparent", "Use transparent color", "Прозрачный цвет", "Transparente Farbe verwenden"},
    {"dlg.search_pic.pick_color", "Pick Color", "Выбрать цвет", "Farbe wählen"},
    {"dlg.search_pic.tolerance", "Color tolerance:", "Допуск цвета:", "Farbtoleranz:"},
    {"dlg.search_pic.alpha", "Use alpha mask", "Использовать альфа-маску", "Alphakanal-Maske verwenden"},
    {"dlg.search_pic.hidpi", "HiDPI multi-scale search", "HiDPI поиск в разных масштабах", "HiDPI-Mehrfachskalierung"},
    {"dlg.search_pic.timeout", "Timeout (ms):", "Таймаут (мс):", "Zeitlimit (ms):"},
    {"dlg.search_pic.cursor_zero", "Move cursor to (0,0) before search", "Уводить курсор в (0,0) перед поиском", "Maus vor Suche auf (0,0)"},
    {"dlg.search_pic.click_found", "Click when found", "Кликнуть при нахождении", "Bei Treffer klicken"},
    {"dlg.search_pic.button", "Mouse button:", "Кнопка мыши:", "Maustaste:"},
    {"dlg.search_pic.offset_x", "Offset X:", "Смещение X:", "Versatz X:"},
    {"dlg.search_pic.offset_y", "Offset Y:", "Смещение Y:", "Versatz Y:"},
    {"dlg.search_pic.roi", "Search Region (0=full):", "Область поиска (0=весь экран):", "Suchbereich (0=Vollbild):"},
    {"dlg.search_pic.save_vars", "Save found X/Y to vars:", "Сохранить X/Y в переменные:", "X/Y in Variablen speichern:"},
    {"dlg.search_pic.on_not_found", "If not found:", "Если не найдено:", "Falls nicht gefunden:"},
    {"dlg.search_pic.found_msg", "Image found at (%1, %2), similarity %3%", "Картинка найдена в (%1, %2), совпадение %3%", "Bild gefunden bei (%1, %2), Ähnlichkeit %3%"},
    {"dlg.search_pic.not_found_msg", "Image was NOT found on screen.", "Картинка НЕ найдена на экране.", "Bild wurde auf dem Bildschirm NICHT gefunden."},
    {"dlg.search_pic.no_image", "Please capture or load a template image first.", "Сначала вырежьте или загрузите изображение-шаблон.", "Bitte zuerst ein Vorlagenbild aufnehmen oder laden."},

    // Batch Edit Delays
    {"dlg.batch.title", "Batch Edit Delays", "Пакетное изменение задержек", "Verzögerungen stapelweise ändern"},
    {"dlg.batch.mode", "Operation:", "Операция:", "Vorgang:"},
    {"dlg.batch.value", "Value:", "Значение:", "Wert:"},
    {"dlg.batch.selected_only", "Selected steps only", "Только выделенные шаги", "Nur markierte Schritte"},

    // Options Dialog
    {"dlg.options.title", "Options", "Настройки", "Einstellungen"},
    {"dlg.options.tab_general", "General", "Общие", "Allgemein"},
    {"dlg.options.tab_hotkeys", "Hotkeys", "Горячие клавиши", "Tastenkürzel"},
    {"dlg.options.tab_record", "Record", "Запись", "Aufnahme"},
    {"dlg.options.show_status", "Show status window while playing", "Показывать окно статуса при воспроизведении", "Statusfenster beim Abspielen anzeigen"},
    {"dlg.options.enable_log", "Enable execution log", "Включить журнал выполнения", "Ausführungsprotokoll aktivieren"},
    {"dlg.options.default_delay", "Default delay (ms):", "Задержка по умолчанию (мс):", "Standardverzögerung (ms):"},
    {"dlg.options.autoload", "Auto-load last script on startup", "Автозагрузка последнего сценария", "Letztes Skript beim Start laden"},
    {"dlg.options.spy_mode", "Compact recording panel", "Компактная панель записи", "Kompakte Aufnahmeleiste"},
    {"dlg.options.rec_move", "Record mouse movements", "Записывать движения мыши", "Mausbewegungen aufzeichnen"},
    {"dlg.options.rec_click", "Record mouse clicks", "Записывать клики мыши", "Mausklicks aufzeichnen"},
    {"dlg.options.rec_key", "Record keyboard events", "Записывать нажатия клавиш", "Tastatureingaben aufzeichnen"},
    {"dlg.options.start_delay", "Delay before start (sec):", "Задержка перед стартом (сек):", "Startverzögerung (Sek.):"},
    {"dlg.options.opt_dist", "Optimize min distance (px):", "Оптимизация: мин. дистанция (пкс):", "Optimierung: min. Abstand (px):"},
    {"dlg.options.opt_delay", "Optimize min delay (ms):", "Оптимизация: мин. задержка (мс):", "Optimierung: min. Verzögerung (ms):"},

    // Compile to EXE
    {"dlg.compile.title", "Compile Script to Standalone Executable", "Компиляция сценария в исполняемый файл", "Skript in ausführbare Datei kompilieren"},
    {"dlg.compile.empty", "Cannot compile an empty script. Add at least one step first.", "Нельзя скомпилировать пустой сценарий. Добавьте хотя бы один шаг.", "Leeres Skript kann nicht kompiliert werden. Fügen Sie mindestens einen Schritt hinzu."},
    {"dlg.compile.output", "Output executable:", "Выходной файл:", "Ausgabedatei:"},
    {"dlg.compile.runner", "Runner stub:", "Базовый раннер:", "Runner-Stub:"},
    {"dlg.compile.browse", "Browse...", "Обзор...", "Durchsuchen..."},
    {"dlg.compile.ok", "Compile", "Скомпилировать", "Kompilieren"},
    {"dlg.compile.success", "Compiled standalone executable successfully:\n%1", "Автономный исполняемый файл успешно создан:\n%1", "Eigenständige Datei erfolgreich erstellt:\n%1"},

    // Play Record dialog
    {"dlg.record.title", "Play Record", "Воспроизвести запись", "Aufnahme abspielen"},
    {"dlg.record.mode", "Coordinate mode:", "Режим координат:", "Koordinatenmodus:"},
    {"dlg.record.fixed", "Fixed", "Фиксированный", "Fixiert"},
    {"dlg.record.relative", "Relative", "Относительный", "Relativ"},
    {"dlg.record.speed", "Playback speed (%):", "Скорость (%):", "Wiedergabegeschwindigkeit (%):"},
    {"dlg.record.events", "Recorded events: %1", "Записано событий: %1", "Aufgezeichnete Ereignisse: %1"},
    {"dlg.record.optimize", "Optimize Trajectory", "Оптимизировать траекторию", "Bahn optimieren"},

    // Mouse Clicker / Key Presser / Auto Hotkey / Scheduler / Rename Variable
    {"dlg.clicker.title", "Mouse Clicker", "Автокликер мыши", "Maus-Klicker"},
    {"dlg.clicker.start", "Start", "Старт", "Start"},
    {"dlg.clicker.stop", "Stop", "Стоп", "Stopp"},
    {"dlg.clicker.capture_pos", "Capture Pos (3s)", "Захват точки (3с)", "Position erfassen (3s)"},
    {"dlg.presser.title", "Key Presser", "Автонажатие клавиш", "Tasten-Presser"},
    {"dlg.presser.hold", "Hold key down", "Удерживать клавишу", "Taste gedrückt halten"},
    {"dlg.hotkey.title", "Auto Hotkey Manager", "Менеджер горячих клавиш", "Auto-Hotkey-Verwaltung"},
    {"dlg.sched.title", "Scheduled Tasks", "Планировщик задач", "Geplante Aufgaben"},
    {"dlg.rename.title", "Rename Variable", "Переименовать переменную", "Variable umbenennen"},
    {"dlg.rename.old", "Old variable name:", "Старое имя переменной:", "Alter Variablenname:"},
    {"dlg.rename.new", "New variable name:", "Новое имя переменной:", "Neuer Variablenname:"},
    {"dlg.rename.done", "Updated %1 references.", "Обновлено ссылок: %1.", "%1 Referenzen aktualisiert."},
    {"dlg.action.title", "Edit Action", "Редактирование действия", "Aktion bearbeiten"},
    {"dlg.common.add", "Add", "Добавить", "Hinzufügen"},
    {"dlg.common.remove", "Remove", "Удалить", "Entfernen"},
    {"dlg.common.close", "Close", "Закрыть", "Schließen"},
    {"dlg.common.ok", "OK", "ОК", "OK"},
    {"dlg.common.cancel", "Cancel", "Отмена", "Abbrechen"},
    {"dlg.find.title", "Find Step", "Поиск шага", "Schritt suchen"},
    {"dlg.find.prompt", "Search text:", "Текст поиска:", "Suchtext:"},
    {"dlg.snip.hint", "Drag to select region · Enter/Release to capture · Esc to cancel", "Выделите область мышью · Esc для отмены", "Bereich ziehen zum Ausschneiden · Esc zum Abbrechen"},

    // Warnings / Messages
    {"msg.save_changes", "Save changes to the current script?", "Сохранить изменения в текущем сценарии?", "Änderungen im aktuellen Skript speichern?"},
    {"msg.file_error", "File error: %1", "Ошибка файла: %1", "Dateifehler: %1"},
    {"msg.recording_active", "Recording active... Click STOP or press %1 to finish.", "Идёт запись... Нажмите СТОП или %1 для завершения.", "Aufnahme läuft... STOPP oder %1 drücken."},
    {"msg.playing", "Playing...", "Выполняется...", "Wiedergabe..."},
    {"msg.paused", "Paused", "Пауза", "Pausiert"},
    {"msg.left_runs", "Left: %1 of %2", "Осталось: %1 из %2", "Verbl.: %1 von %2"},
    {"msg.left_inf", "Pass %1 (∞)", "Проход %1 (∞)", "Durchlauf %1 (∞)"},
    {"msg.left_time", "Left: %1", "Осталось: %1", "Verbl.: %1"},
    {"msg.stopped", "Stopped", "Остановлено", "Gestoppt"},
    {"msg.finished", "Finished", "Завершено", "Abgeschlossen"},
    {"msg.wayland_warn", "Running under Wayland: X11/XTest capture or global hooks may be restricted. Use X11 or Dry Run.", "Запуск под Wayland: захват/хуки X11 могут быть ограничены. Используйте X11 или Dry Run.", "Wayland erkannt: X11/XTest-Erfassung oder Hooks können eingeschränkt sein."},
};

const QHash<QByteArrayView, const Entry*>& tableMap() {
    static const QHash<QByteArrayView, const Entry*> map = [] {
        QHash<QByteArrayView, const Entry*> m;
        for (const auto& e : kTable) {
            m.insert(QByteArrayView(e.key), &e);
        }
        return m;
    }();
    return map;
}

} // namespace

Localization& Localization::instance() {
    static Localization inst;
    return inst;
}

Localization::Localization(QObject* parent) : QObject(parent) {
    loadFromSettings();
}

Language Localization::resolveSystemLanguage(const QStringList& uiLanguages, const QString& localeName) {
    // Check the OS primary UI language first; if it is not in the supported list, default to English.
    for (const QString& entry : uiLanguages) {
        const QString primary = entry.trimmed();
        if (primary.isEmpty()) continue;
        return tryLanguageFromCode(primary).value_or(Language::En);
    }
    const QString name = localeName.trimmed();
    if (!name.isEmpty()) {
        return tryLanguageFromCode(name).value_or(Language::En);
    }
    return Language::En;
}

Language Localization::detectSystemLanguage() {
    const QLocale sys = QLocale::system();
    const QStringList uiLangs = sys.uiLanguages();
    if (!uiLangs.isEmpty() || !sys.name().trimmed().isEmpty()) {
        return resolveSystemLanguage(uiLangs, sys.name());
    }
    switch (sys.language()) {
        case QLocale::Russian:  return Language::Ru;
        case QLocale::German:   return Language::De;
        case QLocale::French:   return Language::Fr;
        case QLocale::Spanish:  return Language::Es;
        case QLocale::Italian:  return Language::It;
        case QLocale::Hindi:    return Language::Hi;
        case QLocale::Japanese: return Language::Ja;
        case QLocale::Chinese:  return Language::Zh;
        default:                return Language::En;
    }
}

bool Localization::hasPersistedLanguage() const {
    QSettings settings(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    const QString v = settings.value(QStringLiteral("general/language")).toString().trimmed().toLower();
    return !v.isEmpty() && v != QStringLiteral("system") && v != QStringLiteral("auto");
}

void Localization::loadFromSettings() {
    QSettings settings(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    const QString saved = settings.value(QStringLiteral("general/language")).toString().trimmed().toLower();
    if (saved.isEmpty() || saved == QStringLiteral("system") || saved == QStringLiteral("auto")) {
        m_followSystem = true;
        m_lang = detectSystemLanguage();
    } else {
        m_followSystem = false;
        m_lang = languageFromCode(saved);
    }
}

void Localization::setLanguage(Language lang, bool persist) {
    const bool changed = (m_lang != lang) || m_followSystem;
    m_followSystem = false;
    m_lang = lang;
    if (persist) {
        QSettings settings(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
        settings.setValue(QStringLiteral("general/language"), languageCode(lang));
        settings.sync();
    }
    if (changed) {
        emit languageChanged(lang);
    }
}

void Localization::setFollowSystemLanguage(bool persist) {
    const Language sysLang = detectSystemLanguage();
    const bool changed = !m_followSystem || (m_lang != sysLang);
    m_followSystem = true;
    m_lang = sysLang;
    if (persist) {
        QSettings settings(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
        settings.setValue(QStringLiteral("general/language"), QStringLiteral("system"));
        settings.sync();
    }
    if (changed) {
        emit languageChanged(m_lang);
    }
}

void Localization::applyCliOverride(const QString& langCode) {
    const QString trimmed = langCode.trimmed().toLower();
    if (trimmed.isEmpty()) return;
    if (trimmed == QStringLiteral("system") || trimmed == QStringLiteral("auto")) {
        setFollowSystemLanguage(false);
    } else {
        setLanguage(languageFromCode(trimmed), false);
    }
}

QString Localization::trKey(const char* key) const {
    const auto it = tableMap().constFind(QByteArrayView(key));
    if (it == tableMap().constEnd()) {
        return QString::fromUtf8(key);
    }
    const Entry* e = it.value();
    switch (m_lang) {
        case Language::Ru: return QString::fromUtf8(e->ru);
        case Language::De: return QString::fromUtf8(e->de);
        case Language::En: return QString::fromUtf8(e->en);
        default: {
            if (const char* translated = detail::lookupExtraKey(key, m_lang)) {
                return QString::fromUtf8(translated);
            }
            return QString::fromUtf8(e->en);
        }
    }
}

QString Localization::trInline(const char* en, const char* ru, const char* de) const {
    switch (m_lang) {
        case Language::Ru: return QString::fromUtf8(ru);
        case Language::De: return QString::fromUtf8(de);
        case Language::En: return QString::fromUtf8(en);
        default: {
            if (const char* translated = detail::lookupExtraInline(en, m_lang)) {
                return QString::fromUtf8(translated);
            }
            return QString::fromUtf8(en);
        }
    }
}

} // namespace openamk

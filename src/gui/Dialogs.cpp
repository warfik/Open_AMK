#include "gui/Dialogs.hpp"
#include "gui/Icons.hpp"
#include "gui/Picture.hpp"
#include "core/Localization.hpp"
#include "core/ScriptIO.hpp"
#include "core/Tools.hpp"
#include "core/UiAutomation.hpp"
#include "gui/RecordEditor.hpp"
#include <QCursor>

#include <QColorDialog>
#include <QGroupBox>
#include <QPointer>
#include <QRadioButton>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QRegion>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <utility>

namespace openamk {

QString filePropertyLabel(const QString& property) {
    if (property == "name") return T("File name", "Имя файла", "Dateiname");
    if (property == "stem") return T("Name without extension", "Имя без расширения", "Name ohne Erweiterung");
    if (property == "extension") return T("Extension", "Расширение", "Erweiterung");
    if (property == "folder") return T("Folder", "Папка", "Ordner");
    if (property == "size") return T("Size in bytes", "Размер в байтах", "Größe in Bytes");
    return property;
}

QString actionLabel(ActionType type) {
    using A = ActionType;
    switch (type) {
#define AMK_ACTION(id,schema) case A::id:return QStringLiteral(#id);
#include "core/DataActions.inc"
#undef AMK_ACTION
    case A::MouseMove: return T("Move mouse", "Переместить курсор", "Maus bewegen");
    case A::MouseMoveRelative: return T("Move by offset", "Сместить курсор", "Maus relativ bewegen");
    case A::MouseMoveRandom: return T("Random position", "Случайная позиция", "Zufällige Position");
    case A::MouseClick: return T("Click", "Щелчок мыши", "Mausklick");
    case A::MouseDoubleClick: return T("Double-click", "Двойной щелчок", "Doppelklick");
    case A::MouseDown: return T("Hold mouse button", "Зажать кнопку мыши", "Maustaste drücken");
    case A::MouseUp: return T("Release mouse button", "Отпустить кнопку мыши", "Maustaste loslassen");
    case A::MouseScroll: return T("Scroll wheel", "Прокрутить колесо", "Mausrad drehen");
    case A::MouseDrag: return T("Drag and drop", "Перетащить мышью", "Ziehen und ablegen");
    case A::KeyPress: return T("Press key", "Нажать клавишу", "Tastendruck");
    case A::KeyDown: return T("Hold key", "Зажать клавишу", "Taste gedrückt halten");
    case A::KeyUp: return T("Release key", "Отпустить клавишу", "Taste loslassen");
    case A::TypeText: return T("Type text", "Набрать текст", "Text eingeben");
    case A::PasteText: return T("Paste text", "Вставить текст", "Text einfügen");
    case A::SearchPicture: return L("dlg.search_pic.title");
    case A::StringUppercase: return T("Uppercase", "В верхний регистр", "Großbuchstaben");
    case A::StringLowercase: return T("Lowercase", "В нижний регистр", "Kleinbuchstaben");
    case A::StringRandom: return T("Random string", "Случайная строка", "Zufällige Zeichenfolge");
    case A::StringReplace: return T("Replace text", "Заменить текст", "Text ersetzen");
    case A::StringSubstring: return T("Substring", "Извлечь подстроку", "Teilzeichenfolge");
    case A::StringLength: return T("String length", "Длина строки", "Textlänge");
    case A::StringRegexMatch: return T("Extract regex match", "Извлечь по регулярному выражению", "Regex-Treffer extrahieren");
    case A::IfVariableEquals: return T("If equal", "Если равно", "Wenn gleich");
    case A::IfVariableNotEquals: return T("If not equal", "Если не равно", "Wenn ungleich");
    case A::IfVariableGreater: return T("If greater than", "Если больше", "Wenn größer als");
    case A::IfVariableLess: return T("If less than", "Если меньше", "Wenn kleiner als");
    case A::IfFileExists: return T("If file exists", "Если файл существует", "Wenn Datei vorhanden");
    case A::IfWindowExists: return T("If window exists", "Если окно существует", "Wenn Fenster vorhanden");
    case A::IfPictureExists: return T("If picture exists", "Если картинка найдена", "Wenn Bild gefunden");
    case A::Else: return T("Else", "Иначе", "Sonst");
    case A::EndIf: return T("End if", "Конец условия", "Ende der Bedingung");
    case A::Switch: return T("Switch expression", "Выбор значения (Switch)", "Ausdruck auswählen (Switch)");
    case A::Case: return T("Case value", "Вариант (Case)", "Fall (Case)");
    case A::Default: return T("Default branch", "По умолчанию (Default)", "Standardfall (Default)");
    case A::EndSwitch: return T("End switch", "Конец выбора (EndSwitch)", "Ende der Auswahl (EndSwitch)");
    case A::ForEach: return T("For each item", "Цикл по элементам массива", "Für jedes Element");
    case A::WaitForFile: return T("Wait for file", "Ожидать файл", "Auf Datei warten");
    case A::GetFileInfo: return T("Get file property", "Получить свойство файла", "Dateieigenschaft abrufen");
    case A::CsvReadColumn: return T("Read CSV column", "Прочитать столбец CSV", "CSV-Spalte lesen");
    case A::ForLoop: return T("For loop (range or time)", "Цикл по счётчику или времени", "For-Schleife (Bereich oder Zeit)");
    case A::EndFor: return T("End loop", "Конец цикла", "Schleifenende");
    case A::ExitLoop: return T("Exit loop", "Выйти из цикла", "Schleife verlassen");
    case A::ContinueLoop: return T("Next iteration", "Следующая итерация", "Nächster Durchlauf");
    case A::Label: return T("Label", "Метка", "Marke");
    case A::Goto: return T("Go to label", "Перейти к метке", "Gehe zu Marke");
    case A::Comment: return T("Comment", "Комментарий", "Kommentar");
    case A::SetVariable: return T("Set variable", "Присвоить значение", "Variable setzen");
    case A::AddVariable: return T("Add to variable", "Прибавить", "Addieren");
    case A::SubVariable: return T("Subtract", "Вычесть", "Subtrahieren");
    case A::MulVariable: return T("Multiply", "Умножить", "Multiplizieren");
    case A::DivVariable: return T("Divide", "Разделить", "Dividieren");
    case A::RandomNumber: return T("Random number", "Случайное число", "Zufallszahl");
    case A::RemoveVariable: return T("Remove variable", "Удалить переменную", "Variable entfernen");
    case A::SwitchToWindow: return T("Switch to window", "Переключиться на окно", "Fenster aktivieren");
    case A::WaitForWindow: return T("Wait for window", "Ожидать окно", "Auf Fenster warten");
    case A::CloseWindow: return T("Close window", "Закрыть окно", "Fenster schließen");
    case A::MinimizeWindow: return T("Minimize window", "Свернуть окно", "Fenster minimieren");
    case A::MaximizeWindow: return T("Maximize window", "Развернуть окно", "Fenster maximieren");
    case A::MoveResizeWindow: return T("Move and resize window", "Положение и размер окна", "Fensterposition und Größe");
    case A::OpenFileOrProgram: return T("Open file or program", "Открыть файл или программу", "Datei oder Programm öffnen");
    case A::OpenWebsite: return T("Open website", "Открыть сайт", "Webseite öffnen");
    case A::CopyFile: return T("Copy file", "Копировать файл", "Datei kopieren");
    case A::DeleteFile: return T("Move file to trash", "Переместить файл в корзину", "Datei in den Papierkorb");
    case A::WriteFile: return T("Write text to file", "Записать текст в файл", "Text in Datei schreiben");
    case A::ReadFileToVar: return T("Read file into variable", "Прочитать файл в переменную", "Datei in Variable lesen");
    case A::FindFiles: return T("Find files by mask", "Найти файлы по маске", "Dateien nach Muster suchen");
    case A::Delay: return T("Wait", "Пауза", "Warten");
    case A::MessageBox: return T("Show message", "Показать сообщение", "Nachricht anzeigen");
    case A::Beep: return T("Beep", "Звуковой сигнал", "Signalton");
    case A::RunCommand: return T("Run program", "Запустить программу", "Programm starten");
    case A::SetClipboard: return T("Set clipboard text", "Записать в буфер обмена", "In Zwischenablage schreiben");
    case A::GetClipboard: return T("Read clipboard", "Прочитать буфер обмена", "Zwischenablage lesen");
    case A::StopScript: return T("Stop script", "Остановить сценарий", "Skript anhalten");
    case A::MouseMoveSmooth: return T("Smooth mouse move", "Плавное движение мыши", "Maus sanft bewegen");
    case A::GetCursorPos: return T("Get cursor position", "Получить координаты мыши", "Mausposition lesen");
    case A::GetPixelColor: return T("Get pixel color", "Цвет пикселя на экране", "Pixelfarbe lesen");
    case A::SaveScreenshot: return T("Save screenshot", "Сохранить снимок экрана", "Bildschirmfoto speichern");
    case A::SearchPixelColor: return T("Find pixel color", "Найти пиксель по цвету", "Pixelfarbe suchen");
    case A::IfStringContains: return T("If text contains", "Если строка содержит", "Wenn Text enthält");
    case A::IfPixelColor: return T("If pixel color matches", "Если цвет пикселя равен", "Wenn Pixelfarbe passt");
    case A::WhileLoop: return T("While loop", "Цикл по условию (While)", "While-Schleife");
    case A::EndWhile: return T("End while", "Конец цикла While", "Ende While");
    case A::EvalExpression: return T("Calculate expression", "Вычислить выражение", "Ausdruck berechnen");
    case A::ArraySplit: return T("Split text to array", "Разбить текст в массив", "Text in Array teilen");
    case A::ArrayJoin: return T("Join array to text", "Склеить массив в строку", "Array zu Text verbinden");
    case A::ArrayGet: return T("Get array element", "Получить элемент массива", "Array-Element lesen");
    case A::ArraySet: return T("Set / append array element", "Записать элемент массива", "Array-Element setzen");
    case A::JsonGet: return T("Read JSON value", "Прочитать поле JSON", "JSON-Feld lesen");
    case A::JsonSet: return T("Update JSON value", "Записать поле JSON", "JSON-Feld setzen");
    case A::CsvReadCell: return T("Read CSV/table cell", "Прочитать ячейку CSV", "CSV-Zelle lesen");
    case A::CsvWriteCell: return T("Write CSV/table cell", "Записать ячейку CSV", "CSV-Zelle schreiben");
    case A::CallScript: return T("Call sub-script", "Вызвать подпрограмму (.oamk)", "Unterskript aufrufen");
    case A::Try: return T("Try (error block)", "Try (перехват ошибок)", "Try (Fehlerblock)");
    case A::Catch: return T("Catch error", "Catch (обработка ошибки)", "Catch (Fehlerbehandlung)");
    case A::EndTry: return T("End try", "Конец блока Try", "Ende Try");
    case A::ReadScreenText: return T("Read screen text (OCR)", "Прочитать текст с экрана (OCR)", "Bildschirmtext lesen (OCR)");
    case A::IfTextOnScreen: return T("If text on screen (OCR)", "Если текст на экране (OCR)", "Wenn Text auf Bildschirm (OCR)");
    case A::ClickText: return T("Click text on screen (OCR)", "Кликнуть по тексту (OCR)", "Text auf Bildschirm klicken (OCR)");
    case A::ClickUiElement: return T("Click UI element", "Кликнуть по элементу UI", "UI-Element klicken");
    case A::GetUiElementText: return T("Get UI element text", "Получить текст элемента UI", "UI-Element-Text lesen");
    case A::WaitUiElement: return T("Wait for UI element", "Ожидать элемент UI", "Auf UI-Element warten");
    case A::HttpRequest: return T("HTTP request", "HTTP-запрос", "HTTP-Anfrage");
    case A::SendNotification: return T("Send notification", "Отправить уведомление", "Benachrichtigung senden");
    case A::PlayRecord: return L("dlg.record.title");
    }
    return actionTypeToString(type);
}

namespace {

QString buttonName(MouseButton btn) {
    if (btn == MouseButton::Right) return T("Right", "Правая", "Rechts");
    if (btn == MouseButton::Middle) return T("Middle", "Средняя", "Mitte");
    return T("Left", "Левая", "Links");
}

QPushButton* push(const QString& text) {
    auto* button = new QPushButton(text);
    button->setAutoDefault(false);
    return button;
}

QSpinBox* spin(int value, int lo, int hi) {
    auto* box = new QSpinBox;
    box->setRange(lo, hi);
    box->setValue(value);
    return box;
}

enum class Input { Text, Required, Variable, Integer, Number };

struct HiddenWindowState {
    QPointer<QWidget> win;
    qreal opacity = 1.0;
    QRegion prevMask;
    bool prevMouseTransparent = false;
};

struct WindowFadeGuard {
    QList<HiddenWindowState> states;
    void restore() {
        for (const auto& s : states) {
            if (!s.win) continue;
            if (s.prevMask.isEmpty()) s.win->clearMask();
            else s.win->setMask(s.prevMask);
            s.win->setAttribute(Qt::WA_TransparentForMouseEvents, s.prevMouseTransparent);
            s.win->setWindowOpacity(s.opacity > 0.05 ? s.opacity : 1.0);
        }
        states.clear();
    }
    ~WindowFadeGuard() { restore(); }
};

struct InlineHotkeyGuard {
    IGlobalHotkeyService* svc = nullptr;
    int id = 0;
    bool registered = false;
    void release() {
        if (svc) {
            if (registered) svc->unregisterHotkey(id);
            svc->setCallback({});
            svc = nullptr;
            registered = false;
        }
    }
    ~InlineHotkeyGuard() { release(); }
};

class ActionEditor final : public QDialog {
    Action draft;
    Script& script;
    PlatformBackend& platform;
    QFormLayout* form;
    PictureEditor* picture = nullptr;
    QVector<QLineEdit*> required;
    bool supportsExpressions = false;

    QLineEdit* field(const QString& key, const QString& fallback = {}, Input mode = Input::Text) {
        auto* line = new QLineEdit(draft.params.value(key, fallback).toString());
        line->setObjectName(key);
        if (mode != Input::Text) required << line;
        if (mode == Input::Variable) {
            line->setPlaceholderText(T("Variable name", "Имя переменной", "Variablenname"));
            line->setToolTip("A–Z, a–z, 0–9, _");
            line->setValidator(new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9_]+"), line));
        } else {
            supportsExpressions = true;
            if (mode == Input::Integer || mode == Input::Number) {
                const QString pattern = mode == Input::Number
                    ? QStringLiteral(R"(^(?:[+-]?[0-9]+(?:[.,][0-9]+)?|\$\{[^}]+\}|%[A-Za-z0-9_]+%)$)")
                    : QStringLiteral(R"(^(?:[+-]?[0-9]+|\$\{[^}]+\}|%[A-Za-z0-9_]+%)$)");
                line->setValidator(new QRegularExpressionValidator(QRegularExpression(pattern), line));
            }
        }
        draft.params[key] = line->text();
        connect(line, &QLineEdit::textChanged, this, [this, key](const QString& s) { draft.params[key] = s; });
        return line;
    }

    void variable(const QString& fallback = {}) {
        form->addRow(T("Variable", "Переменная", "Variable"), field("var", fallback, Input::Variable));
    }

    void check(const QString& key, const QString& caption, QHBoxLayout* group = nullptr) {
        auto* box = new QCheckBox(caption);
        box->setChecked(draft.params.value(key).toBool());
        if (group) group->addWidget(box);
        else form->addRow(box);
        connect(box, &QCheckBox::toggled, this, [this, key](bool on) { draft.params[key] = on; });
    }

    void choices(const QString& label, const QString& key, const QStringList& values,
                 const QString& fallback = {}, bool optional = false) {
        auto* combo = new QComboBox;
        combo->setEditable(true);
        combo->addItems(values);
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(12);
        auto* line = field(key, fallback, optional ? Input::Text : Input::Required);
        const QString saved = line->text();
        combo->setLineEdit(line);
        combo->setCurrentText(saved);
        form->addRow(label, combo);
    }

    void windowField(bool background = false, bool includeChildPath = true) {
        QStringList titles;
        if (platform.windows) {
            for (const auto& win : platform.windows->listWindows()) {
                if (win.visible && !win.title.trimmed().isEmpty()) titles << win.title;
            }
        }
        titles.removeDuplicates();
        auto* combo=new QComboBox;
        combo->setEditable(true);
        combo->setMinimumContentsLength(18);
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->addItems(titles);
        auto* line=field(background?"windowTitle":"title",{},background?Input::Text:Input::Required);
        const auto saved=line->text();
        combo->setLineEdit(line);
        combo->setCurrentText(saved);
        auto* refresh=push(T("Refresh","Обновить","Aktualisieren"));
        connect(refresh,&QPushButton::clicked,this,[this,combo]{
            auto current=combo->currentText();
            combo->clear();
            if(platform.windows)for(const auto& w:platform.windows->listWindows())
                if(w.visible && !w.title.isEmpty() && combo->findText(w.title)<0)combo->addItem(w.title);
            combo->setCurrentText(current);
        });
        auto* target=new QHBoxLayout;
        target->addWidget(combo,1);
        target->addWidget(refresh);
        const QString rowLabel = background
            ? (includeChildPath
                ? T("Background window","Фоновое окно","Hintergrundfenster")
                : T("Target window (optional)","Целевое окно (опционально)","Zielfenster (optional)"))
            : T("Window title","Заголовок окна","Fenstertitel");
        form->addRow(rowLabel,target);
        if(!background){
            check("exactTitle",T("Exact title (wildcards * and ? are allowed)","Точный заголовок (можно использовать * и ?)","Genauer Titel (Platzhalter * und ?)"));
        }
#ifdef Q_OS_WIN
        if(background && includeChildPath){
            auto* child=field("childPath");
            child->setPlaceholderText(T("Optional, e.g. #101/Edit","Необязательно, например #101/Edit","Optional, z. B. #101/Edit"));
            form->addRow(T("Child class or #ID","Дочерний класс или #ID","Kindklasse oder #ID"),child);
        }
#endif
    }

    void mouseButton() {
        auto* combo = new QComboBox;
        for (auto b : {MouseButton::Left, MouseButton::Right, MouseButton::Middle}) {
            combo->addItem(buttonName(b), mouseButtonToString(b));
        }
        combo->setCurrentIndex(int(mouseButtonFromString(draft.params.value("button").toString())));
        draft.params["button"] = combo->currentData();
        connect(combo, &QComboBox::currentIndexChanged, this, [this, combo] {
            draft.params["button"] = combo->currentData();
        });
        form->addRow(L("dlg.search_pic.button"), combo);
    }

    void point(const QString& label, const QString& kx, const QString& ky,
               bool capture = true, int dx = 0, int dy = 0, bool optional = false) {
        const bool hasCoordinates = !draft.params.value(kx).toString().isEmpty() && !draft.params.value(ky).toString().isEmpty();
        auto* x = field(kx, QString::number(dx), Input::Integer);
        auto* y = field(ky, QString::number(dy), Input::Integer);
        auto* group = new QWidget;
        auto* controls = new QHBoxLayout(group);
        controls->setContentsMargins(0, 0, 0, 0);
        controls->addWidget(x);
        controls->addWidget(y);
        if (capture) {
            auto* pick = push(L("dlg.clicker.capture_pos"));
            controls->addWidget(pick);
            pick->setEnabled(bool(platform.input));
            connect(pick, &QPushButton::clicked, this, [this, pick, x, y] {
                pick->setEnabled(false);
                pick->setText(T("Move cursor…", "Наведите курсор…", "Maus bewegen…"));
                QTimer::singleShot(3000, pick, [this, pick, x, y] {
                    const QPoint cursor = platform.input->cursorPos();
                    x->setText(QString::number(cursor.x()));
                    y->setText(QString::number(cursor.y()));
                    pick->setText(L("dlg.clicker.capture_pos"));
                    pick->setEnabled(true);
                });
            });
        }
        if (optional) {
            atCursor = new QCheckBox(T("At the current cursor position", "В текущей позиции курсора", "An der aktuellen Mausposition"));
            form->addRow(atCursor);
            connect(atCursor, &QCheckBox::toggled, group, &QWidget::setDisabled);
            atCursor->setChecked(!hasCoordinates);
        }
        form->addRow(label, group);
    }

    void file(const QString& key, const QString& title, bool output = false) {
        auto* line = field(key, {}, Input::Required);
        auto* pick = push(L("dlg.compile.browse"));
        auto* row = new QHBoxLayout;
        row->addWidget(line);
        row->addWidget(pick);
        form->addRow(title, row);
        connect(pick, &QPushButton::clicked, this, [this, line, title, output, key] {
            QString path = output ? QFileDialog::getSaveFileName(this, title, line->text(), {}, nullptr, QFileDialog::DontConfirmOverwrite)
                                  : QFileDialog::getOpenFileName(this, title, line->text());
            if (path.isEmpty()) return;
            if (key == "command" && path.contains(' ')) path = '"' + path + '"';
            line->setText(path);
        });
    }

    void recording();
    void parameters();
    void accept() override;
    QCheckBox* atCursor = nullptr;

public:
    ActionEditor(QWidget* parent, const Action& act, Script& owner, PlatformBackend& backend);
    Action resultAction() const { return draft; }
    void snip() { if (picture) picture->startSnip(); }
};

void ActionEditor::recording() {
    auto* propsBox = new QGroupBox(T("Record Properties", "Свойства записи", "Aufnahmeeigenschaften"));
    auto* propsRow = new QHBoxLayout(propsBox);
    propsRow->setContentsMargins(8, 6, 8, 6);
    auto* statsCol = new QVBoxLayout;
    statsCol->setSpacing(3);
    auto* duration = new QLabel;
    auto* mouseCount = new QLabel;
    auto* keyCount = new QLabel;
    statsCol->addWidget(duration);
    statsCol->addWidget(mouseCount);
    statsCol->addWidget(keyCount);
    statsCol->addStretch();

    auto* btnCol = new QVBoxLayout;
    btnCol->setSpacing(4);
    auto* recBtn = push(T("Record", "Записать", "Aufnehmen"));
    recBtn->setIcon(iconFor(Icon::Record));
    auto* edit = push(T("Edit Record", "Изменить запись", "Aufnahme bearbeiten"));
    edit->setIcon(iconFor(Icon::Edit));
    btnCol->addWidget(recBtn);
    btnCol->addWidget(edit);

    propsRow->addLayout(statsCol, 1);
    propsRow->addLayout(btnCol);
    form->addRow(propsBox);
    if (platform.isWayland) {
        auto* wlNote = new QLabel(L("msg.wayland_warn"));
        wlNote->setWordWrap(true);
        wlNote->setObjectName("caption");
        form->addRow(wlNote);
    }

    const auto refresh = [this, duration, mouseCount, keyCount, edit] {
        qint64 ms = 0;
        int keys = 0;
        for (const auto& event : std::as_const(draft.recordedEvents)) {
            ms += event.delayMs;
            if (event.type == RecordedEventType::KeyDown || event.type == RecordedEventType::KeyUp) ++keys;
        }
        const int mice = int(draft.recordedEvents.size()) - keys;
        duration->setText(T("Length: %1 s (%2 ms)", "Длительность: %1 с (%2 мс)", "Dauer: %1 s (%2 ms)")
                              .arg(ms / 1000).arg(ms % 1000));
        mouseCount->setText(T("Mouse events: %1", "События мыши: %1", "Mausereignisse: %1").arg(mice));
        keyCount->setText(T("Keyboard events: %1", "События клавиатуры: %1", "Tastaturereignisse: %1").arg(keys));
        edit->setEnabled(!draft.recordedEvents.isEmpty());
    };
    refresh();

    connect(recBtn, &QPushButton::clicked, this, [this, refresh] {
        if (!platform.recorder || platform.recorder->isRecording()) return;
        auto cfg = AppSettingsStore::load();
        if (!cfg.record.recordMouseClick && !cfg.record.recordMouseMove && !cfg.record.recordKeyboard)
            cfg.record.recordMouseClick = true;
        auto recOpts = cfg.record;
        if (platform.isWayland) recOpts.recordKeyboard = false;

        WindowFadeGuard fadeGuard;
        for (QWidget* w = this; w; w = w->parentWidget()) {
            QWidget* win = w->window();
            fadeGuard.states.append({win, win->windowOpacity(), win->mask(),
                                     win->testAttribute(Qt::WA_TransparentForMouseEvents)});
            win->setAttribute(Qt::WA_TransparentForMouseEvents, true);
            win->setMask(QRegion(-1, -1, 1, 1));
            win->setWindowOpacity(0.0);
            w = win;
        }
        QDialog stopDlg(nullptr, Qt::Tool | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint);
        stopDlg.setAttribute(Qt::WA_ShowWithoutActivating);
        stopDlg.setObjectName(QStringLiteral("inlineStopPill"));
        const auto pal = themePalette();
        stopDlg.setStyleSheet(isDarkThemeActive()
            ? QStringLiteral(
                  "QDialog#inlineStopPill{background:%1;color:%2;border:1px solid %3;border-radius:4px;}"
                  "QLabel{background:transparent;color:%4;font-weight:700;padding:0 4px;}"
                  "QPushButton{background:%5;color:%2;border:1px solid %6;border-radius:3px;padding:2px 8px;font-weight:600;}"
                  "QPushButton:hover{background:#5c1d24;border-color:#ef4444;color:#fecaca;}"
                  "QPushButton:pressed{background:#7f1d1d;border-color:%4;color:#ffffff;}"
                  "QToolButton{background:%5;color:%2;border:1px solid %6;border-radius:3px;padding:2px 5px;font-weight:600;}"
                  "QToolButton:hover{background:#313e57;border-color:#60a5fa;color:#ffffff;}")
                  .arg(pal.pillBg.name(), pal.pillFg.name(), pal.pillBorder.name(),
                       pal.accentError.name(), pal.surfaceAlt.name(), pal.border.name())
            : QStringLiteral(
                  "QDialog#inlineStopPill{background:%1;color:%2;border:1px solid %3;border-radius:4px;}"
                  "QLabel{background:transparent;color:%4;font-weight:700;padding:0 4px;}"
                  "QPushButton{background:%5;color:%2;border:1px solid %6;border-radius:3px;padding:2px 8px;font-weight:600;}"
                  "QPushButton:hover{background:#fee2e2;border-color:#dc2626;color:#991b1b;}"
                  "QPushButton:pressed{background:#fecaca;border-color:%4;color:#7f1d1d;}"
                  "QPushButton:disabled{background:%7;color:%8;border-color:%6;}"
                  "QToolButton{background:transparent;color:%2;border:1px solid transparent;border-radius:3px;padding:2px 5px;font-weight:600;}"
                  "QToolButton:hover{background:#e5f0ff;border-color:%6;color:#0f2847;}"
                  "QToolButton:pressed{background:#cfe2ff;border-color:%3;color:#0d2340;}"
                  "QToolButton:disabled{background:%7;color:%8;}")
                  .arg(pal.pillBg.name(), pal.pillFg.name(), pal.pillBorder.name(),
                       pal.accentError.name(), pal.surfaceAlt.name(), pal.border.name(),
                       pal.disabledBg.name(), pal.textMuted.name()));
        auto* hl = new QHBoxLayout(&stopDlg);
        hl->setContentsMargins(6, 4, 6, 4);
        hl->setSpacing(4);
        int countdownLeft = std::max(0, cfg.record.startDelaySeconds);
        const QString initialLabel = countdownLeft > 0
            ? T("Rec in %1 s…", "Запись через %1 с…", "Aufn. in %1 s…").arg(countdownLeft)
            : QStringLiteral("● REC  0");
        auto* countLbl = new QLabel(initialLabel);
        auto* stopBtn = push(T("Stop (Esc)", "Стоп (Esc)", "Stopp (Esc)"));
        auto* swapBtn = new QToolButton;
        swapBtn->setText(QStringLiteral("⇄"));
        swapBtn->setToolTip(T("Move to opposite corner", "Переместить в другой угол", "In andere Ecke verschieben"));
        hl->addWidget(countLbl);
        if (platform.isWayland && cfg.record.recordKeyboard) {
            auto* wlPill = new QLabel(T("(Wayland: mouse only)", "(Wayland: только мышь)", "(Wayland: nur Maus)"));
            wlPill->setStyleSheet(
                QStringLiteral("QLabel{background:transparent;color:%1;font-weight:500;padding:0 3px;}")
                    .arg(pal.link.name()));
            hl->addWidget(wlPill);
        }
        hl->addWidget(stopBtn);
        hl->addWidget(swapBtn);
        bool atLeft = false;
        QRect pillRect;
        auto placePill = [&] {
            stopDlg.adjustSize();
            if (QScreen* scr = screen()) {
                const QRect av = scr->availableGeometry();
                const int px = atLeft ? (av.left() + 8) : (av.right() - stopDlg.width() - 8);
                stopDlg.move(px, av.bottom() - stopDlg.height() - 8);
            }
            pillRect = stopDlg.frameGeometry().adjusted(-4, -4, 4, 4);
        };
        placePill();
        auto* esc = new QShortcut(QKeySequence(Qt::Key_Escape), &stopDlg);
        connect(esc, &QShortcut::activated, &stopDlg, &QDialog::accept);
        connect(stopBtn, &QPushButton::clicked, &stopDlg, &QDialog::accept);
        connect(swapBtn, &QToolButton::clicked, &stopDlg, [&] {
            atLeft = !atLeft;
            placePill();
        });
        QVector<RecordedEvent> captured;
        QElapsedTimer recClock;
        qint64 prevEventMs = 0;
        bool recordingStarted = false;
        auto beginCapture = [&]() -> bool {
            if (!recOpts.recordMouseMove && !recOpts.recordMouseClick && !recOpts.recordKeyboard) {
                recordingStarted = true;
                recClock.start();
                countLbl->setText(QStringLiteral("● REC  0"));
                placePill();
                return true;
            }
            recClock.start();
            prevEventMs = 0;
            if (!platform.recorder->start(recOpts, [&](const RecordedEvent& ev) {
                    const bool isMouse = (ev.type == RecordedEventType::MouseMove ||
                                          ev.type == RecordedEventType::MouseDown ||
                                          ev.type == RecordedEventType::MouseUp ||
                                          ev.type == RecordedEventType::MouseWheel);
                    if (isMouse && pillRect.contains(QCursor::pos())) return;
                    if (captured.size() >= 500000) return;
                    RecordedEvent copy = ev;
                    const qint64 now = recClock.elapsed();
                    copy.delayMs = now - prevEventMs;
                    prevEventMs = now;
                    captured.append(std::move(copy));
                })) {
                return false;
            }
            recordingStarted = true;
            countLbl->setText(QStringLiteral("● REC  0"));
            placePill();
            return true;
        };
        if (countdownLeft == 0 && !beginCapture()) {
            fadeGuard.restore();
            return;
        }
        static constexpr int kInlineEscHotkeyId = 9001;
        InlineHotkeyGuard hotkeyGuard;
        if (platform.hotkeys) {
            hotkeyGuard.svc = platform.hotkeys.get();
            hotkeyGuard.id = kInlineEscHotkeyId;
            QPointer<QDialog> dlgPtr(&stopDlg);
            platform.hotkeys->setCallback([dlgPtr](int id) {
                if (id == kInlineEscHotkeyId && dlgPtr) dlgPtr->accept();
            });
            hotkeyGuard.registered = platform.hotkeys->registerHotkey(kInlineEscHotkeyId, QStringLiteral("Esc"));
        }
        QTimer countdownTimer(&stopDlg);
        if (countdownLeft > 0) {
            countdownTimer.setInterval(1000);
            connect(&countdownTimer, &QTimer::timeout, &stopDlg, [&] {
                --countdownLeft;
                if (countdownLeft <= 0) {
                    countdownTimer.stop();
                    if (!beginCapture()) stopDlg.reject();
                } else {
                    countLbl->setText(T("Rec in %1 s…", "Запись через %1 с…", "Aufn. in %1 s…").arg(countdownLeft));
                    placePill();
                }
            });
            countdownTimer.start();
        }
        QTimer ticker;
        ticker.setInterval(40);
        connect(&ticker, &QTimer::timeout, &stopDlg, [&] {
            if (platform.hotkeys) platform.hotkeys->poll();
            if (!recordingStarted) return;
            const QString txt = QStringLiteral("● REC  %1").arg(captured.size());
            if (countLbl->text() != txt) {
                countLbl->setText(txt);
                if (countLbl->sizeHint().width() > countLbl->width()) placePill();
            }
            if (captured.size() >= 500000) stopDlg.accept();
        });
        ticker.start();
        stopDlg.exec();
        countdownTimer.stop();
        ticker.stop();
        if (recordingStarted && platform.recorder->isRecording()) platform.recorder->stop();
        hotkeyGuard.release();
        fadeGuard.restore();
        activateWindow();
        if (!captured.isEmpty()) {
            draft.recordedEvents = std::move(captured);
            refresh();
        }
    });

    connect(edit, &QPushButton::clicked, this, [this, refresh] {
        if (editEvents(this, draft.recordedEvents)) refresh();
    });

    auto* rowBoxes = new QHBoxLayout;
    auto* modeBox = new QGroupBox(L("dlg.record.mode"));
    auto* modeCol = new QVBoxLayout(modeBox);
    modeCol->setSpacing(3);
    auto* fixed = new QRadioButton(L("dlg.record.fixed"));
    auto* relative = new QRadioButton(L("dlg.record.relative"));
    const bool rel = draft.params.value("mode").toString() == "relative";
    (rel ? relative : fixed)->setChecked(true);
    modeCol->addWidget(fixed);
    modeCol->addWidget(relative);
    draft.params["mode"] = rel ? "relative" : "fixed";
    connect(relative, &QRadioButton::toggled, this, [this](bool on) { draft.params["mode"] = on ? "relative" : "fixed"; });

    auto* speedBox = new QGroupBox(L("dlg.record.speed"));
    auto* speedCol = new QVBoxLayout(speedBox);
    auto* speed = spin(draft.params.value("speedPercent", 100).toInt(), 10, 1000);
    speed->setSuffix("%");
    speed->setSingleStep(10);
    speedCol->addWidget(speed);
    draft.params["speedPercent"] = speed->value();
    connect(speed, &QSpinBox::valueChanged, this, [this](int n) { draft.params["speedPercent"] = n; });

    rowBoxes->addWidget(modeBox, 1);
    rowBoxes->addWidget(speedBox);
    form->addRow(rowBoxes);
}

void ActionEditor::parameters() {
    using A = ActionType;
    const auto type = draft.type;
    const auto coord = T("Position (X, Y)", "Позиция (X, Y)", "Position (X, Y)");
    const auto value = T("Value", "Значение", "Wert");
    const auto length = T("Length", "Длина", "Länge");
    const auto path = T("File", "Файл", "Datei");
    const auto label = T("Label name", "Имя метки", "Markenname");
    auto dataFields=[&](QString schema) {
        const bool parentForm=type==A::CreateWindow || type==A::CreateDialog;
        const QMap<QString,QString> initial={{"form","dialog"},{"id",type>=A::SetWindowCommandHandler?"ok":actionTypeToString(type)},
            {"style","0x40040"},{"wParam",type==A::InvokeDefaultHandler?"%WParam%":"0"},{"lParam",type==A::InvokeDefaultHandler?"%LParam%":"0"},
            {"month","1"},{"day","1"},{"hour","0"},{"minute","0"},{"second","0"},
            {"progId","Scripting.Dictionary"},{"object","dictionary"},{"member","Count"},{"params",type==A::OleSetProperty?"[0]":"[]"},
            {"foreground","#17283d"},{"background","#ffffff"},{"title","OpenAMK"},
            {"x","12"},{"y","12"},{"width",parentForm?"400":(type==A::CreateImage||type==A::GetSubImage?"100":"140")},
            {"height",parentForm?"240":(type==A::CreateImage||type==A::GetSubImage?"100":"28")},
            {"src","img1"},{"dest","img2"},{"proc","proc"},{"module",""},{"address","0x00400000"},
            {"equation","2*x - 10 = 0"},{"reference",""},
            {"char","A"},{"fallback","0"},{"timeoutSec","30"},{"arrayX","foundX"},{"arrayY","foundY"},
            {"similarity","90"},{"threshold","1.0"},{"speedPercent","100"},{"stopOnError","1"},{"moveCursorTopLeft","1"},
            {"format",type==A::StringFormat?"Hello {0}!":"yyyy-MM-dd HH:mm:ss"},{"name",type==A::TaskKill?"notepad.exe":"items"},{"db","db"},{"column","0"},{"sheet","Sheet1"},
            {"book","book"},{"index","0"},{"row","1"},{"col","1"},{"array","keys"},{"timeoutMs",type==A::HttpGet?"15000":"5000"},
            {"length","1"},{"sql","SELECT 1"},{"prompt","Input"},{"key","key"},
            {"url","https://example.com"},{"items","Option 1;Option 2;Option 3"},{"paths","script1.oamk;script2.oamk"}};
        const QMap<QString,QString> captions={
            {"year",T("Year (blank for now)","Год (пусто — сейчас)","Jahr (leer für jetzt)")},
            {"month",T("Month","Месяц","Monat")},{"day",T("Day","День","Tag")},
            {"hour",T("Hour","Час","Stunde")},{"minute",T("Minute","Минута","Minute")},
            {"second",T("Second","Секунда","Sekunde")},{"progId","ProgID"},{"object",T("Object name","Имя объекта","Objektname")},
            {"member",T("Method or property","Метод или свойство","Methode oder Eigenschaft")},
            {"params",T("Arguments (JSON array)","Параметры (массив JSON)","Argumente (JSON-Array)")},
            {"foreground",T("Text color","Цвет текста","Textfarbe")},{"background",T("Background","Фон","Hintergrund")},
            {"form",T("Window name","Имя окна","Fenstername")},{"id","ID"},{"title",T("Title","Заголовок","Titel")},
            {"format",T("Format","Формат","Format")},{"width",T("Width","Ширина","Breite")},{"height",T("Height","Высота","Höhe")},
            {"name",T("Name","Имя","Name")},{"value",T("Value","Значение","Wert")},
            {"index",T("Index (0-based)","Индекс (с 0)","Index (ab 0)")},{"column",T("Field name or index","Поле или индекс с 0","Feld oder Index")},
            {"row",T("Row (1-based)","Строка (с 1)","Zeile (ab 1)")},{"col",T("Column (1-based)","Столбец (с 1)","Spalte (ab 1)")},
            {"db",T("Connection","Соединение","Verbindung")},{"dsn","ODBC DSN"},{"sql","SQL"},
            {"sheet",T("Sheet","Лист","Blatt")},{"book",T("Workbook","Книга","Arbeitsmappe")},
            {"array",T("Array","Массив","Array")},{"key",T("Key","Ключ","Schlüssel")},
            {"prompt",T("Prompt","Вопрос","Frage")},{"length",length},{"search",T("Find","Найти","Suchen")},
            {"url","URL"},{"items",T("Items (A;B;C or JSON)","Элементы (A;B;C или JSON)","Einträge (A;B;C oder JSON)")},
            {"paths",T("Script paths (a.oamk;b.oamk)","Пути к сценариям (a.oamk;b.oamk)","Skriptpfade (a.oamk;b.oamk)")},
            {"src",T("Source image","Исходное изображение","Quellbild")},
            {"dest",T("Destination image","Целевое изображение","Zielbild")},
            {"proc",T("Process handle name","Имя процесса (переменная)","Prozesshandle-Name")},
            {"module",T("Module name (blank = main)","Имя модуля (пусто — главный)","Modulname (leer = Hauptmodul)")},
            {"address",T("Memory address (hex/dec)","Адрес памяти (hex/dec)","Speicheradresse (Hex/Dez)")},
            {"equation",T("Equation in x","Уравнение относительно x","Gleichung in x")},
            {"reference",T("Reference window (blank = screen)","Опорное окно (пусто — экран)","Referenzfenster (leer = Bildschirm)")},
            {"argument",T("Argument","Аргумент","Argument")},
            {"char",T("Character","Символ","Zeichen")},
            {"fallback",T("Default value","Значение по умолчанию","Standardwert")},
            {"timeoutSec",T("Timeout (sec)","Таймаут (сек)","Timeout (Sek.)")},
            {"arrayX",T("X coordinates array","Массив координат X","Array X-Koordinaten")},
            {"arrayY",T("Y coordinates array","Массив координат Y","Array Y-Koordinaten")},
            {"similarity",L("dlg.search_pic.similarity")},
            {"threshold",T("Change threshold (%)","Порог изменений (%)","Änderungsschwelle (%)")},
            {"speedPercent",L("playopt.speed")},
            {"stopOnError",L("playopt.stop_error")},
            {"moveCursorTopLeft",L("playopt.cursor_zero")},
            {"timeoutMs",L("dlg.search_pic.timeout")}};
        for(auto k:schema.split(' ')) {
            if(k=="var")variable(type==A::CreateEdit?"input":"result");
            else if(k=="style"){
                auto* row=new QHBoxLayout;
                auto* line=field(k,"0x40040",Input::Required);
                row->addWidget(line);
                auto* button=push(T("Style…","Стиль…","Stil…"));
                row->addWidget(button);
                form->addRow(T("Type","Тип","Typ"),row);
                QObject::connect(button,&QPushButton::clicked,line,[line]{
                    QDialog box(line);
                    box.setWindowTitle(T("Set style","Выбор стиля","Stil wählen"));
                    auto* rows=new QFormLayout(&box);
                    const int value=line->text().toInt(nullptr,0);
                    auto* buttons=new QComboBox;
                    buttons->addItems({"MB_OK","MB_OKCANCEL","MB_ABORTRETRYIGNORE","MB_YESNOCANCEL","MB_YESNO","MB_RETRYCANCEL","MB_CANCELTRYCONTINUE"});
                    buttons->setCurrentIndex(qBound(0,value&15,6));
                    rows->addRow(T("Buttons","Кнопки","Tasten"),buttons);
                    auto* icon=new QComboBox;
                    icon->addItems({"—","MB_ICONERROR","MB_ICONQUESTION","MB_ICONWARNING","MB_ICONINFORMATION"});
                    icon->setCurrentIndex(qBound(0,(value>>4)&15,4));
                    rows->addRow(T("Icon","Значок","Symbol"),icon);
                    auto* top=new QCheckBox("MB_TOPMOST");
                    top->setChecked(value&0x40000);
                    rows->addRow(top);
                    auto* ok=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
                    rows->addRow(ok);
                    QObject::connect(ok,&QDialogButtonBox::accepted,&box,&QDialog::accept);
                    QObject::connect(ok,&QDialogButtonBox::rejected,&box,&QDialog::reject);
                    if(box.exec()==QDialog::Accepted)
                        line->setText("0x"+QString::number(buttons->currentIndex()+(icon->currentIndex()<<4)+(top->isChecked()?0x40000:0)+(value&0x80000),16));
                });
            }
            else if(k=="message" && type==A::InvokeDefaultHandler)form->addRow("WindowMessage",field(k,"%WindowMessage%"));
            else if(k=="flag")choices(T("Operation","Операция","Operation"),k,{"method","get","put","putref","auto"},"get");
            else if(k=="message")choices(T("Message","Сообщение","Nachricht"),k,
                {"WM_CLOSE","WM_COMMAND","WM_DESTROY","WM_CHAR","WM_KEYDOWN","WM_KEYUP","WM_LBUTTONDOWN","WM_LBUTTONUP",
                 "WM_LBUTTONDBLCLK","WM_RBUTTONDOWN","WM_RBUTTONUP","WM_RBUTTONDBLCLK","WM_MBUTTONDOWN","WM_MBUTTONUP",
                 "WM_MBUTTONDBLCLK","WM_MOUSEWHEEL","WM_HSCROLL","WM_VSCROLL"},"WM_CLOSE");
            else if(k=="visible")choices(type==A::EnableControl?T("Enabled","Доступен","Aktiv"):T("Visible","Видимость","Sichtbar"),k,{"1","0"},"1");
            else if(k=="path" && (type==A::SetWindowCommandHandler || type==A::SetWindowMessageHandler))
                file("path",T("Handler script","Сценарий обработчика","Handlerskript"));
            else if(k=="path")file("path",path,type==A::XLS_Save || type==A::Database_ConnectSQLite || type==A::SaveImage || type==A::CreateLog);
            else if(k=="immediate")check(k,T("Immediate (no delay)","Немедленно (без задержки)","Sofort (ohne Verzögerung)"));
            else if(k=="descending")check(k,T("Descending","По убыванию","Absteigend"));
            else if(k=="numeric")check(k,T("Numeric","Как числа","Numerisch"));
            else if(k=="overwrite")check(k,T("Overwrite file","Заменить существующий файл","Datei überschreiben"));
            else form->addRow(captions.value(k,k),field(k,initial.value(k),k=="value" || k=="sheet" || k=="year" || k=="argument" || k=="module" || k=="reference" || k=="fallback" || k=="speedPercent" || k=="stopOnError" || k=="moveCursorTopLeft" || (k=="title" && (type==A::MessageBoxEx || type==A::ConfirmBox || type==A::InputBox || type==A::InputBoxMultiLine || type==A::InputNumber || type==A::SelectList))?Input::Text:Input::Required));
        }
        if(type==A::XLS_Save){
            auto* note=new QLabel(T("Values only. Save to a new .xlsx file.","Только значения. Сохраните в новый файл .xlsx.","Nur Werte. Neue .xlsx-Datei verwenden."));
            note->setWordWrap(true);
            note->setObjectName("caption");
            form->addRow(note);
        }
    };
    switch (type) {
#define AMK_ACTION(id,schema) case A::id: dataFields(QStringLiteral(schema));break;
#include "core/DataActions.inc"
#undef AMK_ACTION
    case A::MouseMove:
        point(coord, "x", "y");
        break;
    case A::MouseMoveRelative:
        point(T("Offset (X, Y)", "Смещение (X, Y)", "Versatz (X, Y)"), "dx", "dy", false);
        break;
    case A::MouseMoveRandom:
        point(T("From (X, Y)", "От (X, Y)", "Von (X, Y)"), "x1", "y1");
        point(T("To (X, Y)", "До (X, Y)", "Bis (X, Y)"), "x2", "y2", true, 100, 100);
        break;
    case A::MouseDrag: {
        mouseButton();
        if (draft.params.value("relative").toBool()) {
            if (draft.params.contains("dx")) {
                draft.params["x2"] = draft.params.take("dx");
            }
            if (draft.params.contains("dy")) {
                draft.params["y2"] = draft.params.take("dy");
            }
        }
        auto* rel = new QCheckBox(T("Relative drag from current cursor (offset X, Y)",
                                    "Относительно текущей позиции курсора (смещение X, Y)",
                                    "Relativ zur aktuellen Mausposition ziehen (Versatz X, Y)"));
        rel->setObjectName("relative");
        rel->setChecked(draft.params.value("relative").toBool());
        draft.params["relative"] = rel->isChecked();
        form->addRow(rel);
        const int fromRow = form->rowCount();
        point(T("From (X, Y)", "От (X, Y)", "Von (X, Y)"), "x1", "y1");
        auto* fromWidget = form->itemAt(fromRow, QFormLayout::FieldRole)
                               ? form->itemAt(fromRow, QFormLayout::FieldRole)->widget()
                               : nullptr;
        auto* x2 = field("x2", "100", Input::Integer);
        auto* y2 = field("y2", "100", Input::Integer);
        auto* toGroup = new QWidget;
        auto* toControls = new QHBoxLayout(toGroup);
        toControls->setContentsMargins(0, 0, 0, 0);
        toControls->addWidget(x2);
        toControls->addWidget(y2);
        auto* pickTo = push(L("dlg.clicker.capture_pos"));
        pickTo->setEnabled(bool(platform.input));
        toControls->addWidget(pickTo);
        connect(pickTo, &QPushButton::clicked, this, [this, pickTo, rel, x2, y2] {
            if (!platform.input) return;
            pickTo->setEnabled(false);
            if (!rel->isChecked()) {
                pickTo->setText(T("Move cursor…", "Наведите курсор…", "Maus bewegen…"));
                QTimer::singleShot(3000, pickTo, [this, pickTo, x2, y2] {
                    const QPoint cursor = platform.input->cursorPos();
                    x2->setText(QString::number(cursor.x()));
                    y2->setText(QString::number(cursor.y()));
                    pickTo->setText(L("dlg.clicker.capture_pos"));
                    pickTo->setEnabled(true);
                });
            } else {
                pickTo->setText(T("Move to start…", "Наведите на начало…", "Zum Start bewegen…"));
                QTimer::singleShot(1500, pickTo, [this, pickTo, x2, y2] {
                    const QPoint start = platform.input->cursorPos();
                    pickTo->setText(T("Move to end…", "Наведите на конец…", "Zum Ziel bewegen…"));
                    QTimer::singleShot(1500, pickTo, [this, pickTo, x2, y2, start] {
                        const QPoint end = platform.input->cursorPos();
                        x2->setText(QString::number(end.x() - start.x()));
                        y2->setText(QString::number(end.y() - start.y()));
                        pickTo->setText(L("dlg.clicker.capture_pos"));
                        pickTo->setEnabled(true);
                    });
                });
            }
        });
        form->addRow(T("To / Offset (X, Y)", "До / Смещение (X, Y)", "Bis / Versatz (X, Y)"), toGroup);
        auto syncRel = [this, fromWidget](bool isRel) {
            draft.params["relative"] = isRel;
            if (fromWidget) fromWidget->setDisabled(isRel);
        };
        connect(rel, &QCheckBox::toggled, this, syncRel);
        syncRel(rel->isChecked());
        break;
    }
    case A::MouseClick:
    case A::MouseDoubleClick:
        mouseButton();
        point(coord, "x", "y", true, 0, 0, true);
        windowField(true);
        break;
    case A::MouseDown:
    case A::MouseUp:
        mouseButton();
        break;
    case A::MouseScroll:
        form->addRow(T("Wheel delta (±120 per notch)", "Прокрутка (±120 за деление)", "Drehung (±120 pro Rastung)"),
                     field("delta", "-120", Input::Integer));
        break;
    case A::KeyDown:
    case A::KeyUp:
    case A::KeyPress: {
        QStringList keys = {"Enter", "Space", "Tab", "Esc", "Shift", "Ctrl", "Alt", "Backspace", "Delete",
                            "Insert", "Home", "End", "PageUp", "PageDown", "Up", "Down", "Left", "Right"};
        for (int i = 1; i <= 12; ++i) keys << "F" + QString::number(i);
        for (const QChar ch : QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")) keys << QString(ch);
        choices(T("Key", "Клавиша", "Taste"), "key", keys, type == A::KeyPress ? "Enter" : "Shift");
        if (type == A::KeyPress) {
            auto* mods = new QHBoxLayout;
            check("ctrl", "Ctrl", mods);
            check("alt", "Alt", mods);
            check("shift", "Shift", mods);
#ifdef Q_OS_WIN
            check("win","Win",mods);
#endif
            form->addRow(T("Modifiers", "Модификаторы", "Modifikatoren"), mods);
            windowField(true);
        }
#ifdef Q_OS_WIN
        check("scanCode",T("Windows scan codes","Скан-коды Windows","Windows-Scancodes"));
#endif
        break;
    }
    case A::WriteFile:
        file("path", path, true);
        check("append", T("Append to file", "Дописать в конец файла", "Am Dateiende anfügen"));
        [[fallthrough]];
    case A::TypeText:
    case A::PasteText:
    case A::MessageBox:
    case A::SetClipboard: {
        auto* text = new QPlainTextEdit(draft.params.value("text").toString());
        text->setObjectName("text");
        if(type!=A::WriteFile)check("literalText",T("Literal text (no substitutions)","Текст без подстановки переменных","Text ohne Ersetzungen"));
        if(type==A::TypeText || type==A::PasteText)windowField(true);
        if(type==A::MessageBox){
            auto* duration=spin(draft.params.value("timeoutMs",0).toInt(),0,86400000);
            duration->setSpecialValueText(T("Until closed","До закрытия","Bis zum Schließen"));
            duration->setSuffix(" ms");
            form->addRow(L("dlg.search_pic.timeout"),duration);
            connect(duration,&QSpinBox::valueChanged,this,[this](int v){draft.params["timeoutMs"]=v;});
        }
        text->setMinimumSize(280, 100);
        text->setMaximumHeight(160);
        form->addRow(T("Text", "Текст", "Text"), text);
        supportsExpressions = true;
        connect(text, &QPlainTextEdit::textChanged, this, [this, text] { draft.params["text"] = text->toPlainText(); });
        break;
    }
    case A::SearchPicture:
    case A::IfPictureExists:
        picture = new PictureEditor(this, draft, script, platform);
        form->addRow(picture);
        break;
    case A::StringRandom:
        variable();
        form->addRow(length, field("length", "8", Input::Integer));
        break;
    case A::StringUppercase:
    case A::StringLowercase:
    case A::StringLength:
    case A::StringSubstring:
    case A::StringReplace:
        variable();
        form->addRow(T("Input text", "Исходный текст", "Eingabetext"), field("value"));
        if (type == A::StringReplace) {
            form->addRow(T("Find", "Найти", "Suchen"), field("search", {}, Input::Required));
            form->addRow(T("Replace with", "Заменить на", "Ersetzen durch"), field("replace"));
        } else if (type == A::StringSubstring) {
            form->addRow(T("Start index (from 0)", "С позиции (от 0)", "Startindex (ab 0)"), field("start", "0", Input::Integer));
            form->addRow(length, field("length", "4", Input::Integer));
        }
        break;
    case A::StringRegexMatch:
        form->addRow(T("Input text", "Исходный текст", "Eingabetext"), field("value"));
        form->addRow(T("Regular expression", "Регулярное выражение", "Regulärer Ausdruck"),
                     field("pattern", R"(\d+)", Input::Required));
        form->addRow(T("Group (0 = whole match)", "Группа (0 = всё совпадение)", "Gruppe (0 = ganzer Treffer)"),
                     field("group", "0", Input::Integer));
        check("caseSensitive", T("Match case", "Учитывать регистр", "Groß-/Kleinschreibung beachten"));
        variable("match");
        {
            auto* note = new QLabel(T("No match clears the variable.", "Если совпадений нет, переменная очищается.",
                                      "Ohne Treffer wird die Variable geleert."));
            note->setWordWrap(true);
            note->setObjectName("caption");
            form->addRow(note);
        }
        break;
    case A::ForEach: {
        form->addRow(T("Array name", "Имя массива", "Array-Name"), field("name", "files", Input::Variable));
        form->addRow(T("Item variable", "Переменная элемента", "Elementvariable"), field("var", "item", Input::Variable));
        auto* index = field("varIndex", "index");
        index->setValidator(new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9_]*"), index));
        form->addRow(T("Index variable (from 0, optional)", "Переменная индекса (от 0, необязательно)",
                       "Indexvariable (ab 0, optional)"), index);
        break;
    }
    case A::ForLoop: {
        auto* mode = new QComboBox;
        mode->setObjectName("loopMode");
        mode->addItem(T("Counter range", "Диапазон счётчика", "Zählbereich"), "range");
        mode->addItem(T("Fixed duration", "Заданное время", "Feste Dauer"), "time");
        mode->setCurrentIndex(draft.params.value("loopMode").toString() == "time" ? 1 : 0);
        form->addRow(T("Repeat by", "Режим повтора", "Wiederholung"), mode);
        variable("i");
        form->addRow(T("From", "От", "Von"), field("start", "1", Input::Number));
        auto* end = field("end", "5", Input::Number);
        form->addRow(T("Through", "До включительно", "Bis einschließlich"), end);
        form->addRow(T("Increment", "Шаг счётчика", "Schrittweite"), field("step", "1", Input::Number));
        auto* duration = field("durationMs", "5000", Input::Integer);
        form->addRow(T("Duration (ms)", "Длительность (мс)", "Dauer (ms)"), duration);
        auto* hint = new QLabel(T("Pauses do not count. The current iteration finishes before the loop exits.",
            "Паузы не учитываются. По истечении времени текущий проход завершится целиком.",
            "Pausen zählen nicht. Der laufende Durchgang wird noch abgeschlossen."));
        hint->setWordWrap(true);
        hint->setObjectName("caption");
        form->addRow(hint);
        const auto updateMode = [this, mode, end, duration, hint] {
            const bool timed = mode->currentData() == "time";
            draft.params["loopMode"] = mode->currentData();
            end->setEnabled(!timed);
            duration->setEnabled(timed);
            form->setRowVisible(end, !timed);
            form->setRowVisible(duration, timed);
            form->setRowVisible(hint, timed);
        };
        connect(mode, &QComboBox::currentIndexChanged, this, updateMode);
        updateMode();
        break;
    }
    case A::Label:
        form->addRow(label, field("name", {}, Input::Required));
        break;
    case A::Goto: {
        QStringList names;
        for (const auto& action : std::as_const(script.actions)) {
            if (action.type == A::Label) names << action.params.value("name").toString();
        }
        choices(label, "name", names);
        break;
    }
    case A::IfVariableEquals:
    case A::IfVariableNotEquals:
    case A::SetVariable:
        variable();
        form->addRow(value, field("value"));
        if(type==A::SetVariable)check("literalText",T("Literal value","Значение без подстановки переменных","Wörtlicher Wert"));
        break;
    case A::IfVariableGreater:
    case A::IfVariableLess:
    case A::AddVariable:
    case A::SubVariable:
    case A::MulVariable:
    case A::DivVariable:
        variable();
        form->addRow(value, field("value", (type == A::MulVariable || type == A::DivVariable) ? "2" : "1", Input::Number));
        break;
    case A::RandomNumber:
        variable();
        form->addRow(T("Minimum", "Минимум", "Minimum"), field("min", "0", Input::Integer));
        form->addRow(T("Maximum", "Максимум", "Maximum"), field("max", "100", Input::Integer));
        break;
    case A::WaitForFile: {
        file("path", path, true);
        form->addRow(L("dlg.search_pic.timeout"), field("timeoutMs", "10000", Input::Integer));
        auto* gone = new QCheckBox(T("Wait for removal", "Ждать удаления файла", "Auf Löschung warten"));
        gone->setChecked(draft.params.value("disappear").toBool());
        form->addRow(gone);
        auto* stable = field("stableMs", "0", Input::Integer);
        form->addRow(T("Unchanged size and modification time (ms)", "Размер и время изменения постоянны (мс)",
                       "Größe und Änderungszeit unverändert (ms)"), stable);
        stable->setEnabled(!gone->isChecked());
        connect(gone, &QCheckBox::toggled, this, [this, stable](bool on) {
            draft.params["disappear"] = on;
            stable->setDisabled(on);
        });
        break;
    }
    case A::GetFileInfo: {
        file("path", path);
        auto* property = new QComboBox;
        property->setObjectName("property");
        for (const QString& key : QStringList{"name", "stem", "extension", "folder", "size"})
            property->addItem(filePropertyLabel(key), key);
        property->setCurrentIndex(qMax(0, property->findData(draft.params.value("property"))));
        draft.params["property"] = property->currentData();
        connect(property, &QComboBox::currentIndexChanged, this, [this, property] {
            draft.params["property"] = property->currentData();
        });
        form->addRow(T("Property", "Свойство", "Eigenschaft"), property);
        variable("fileName");
        break;
    }
    case A::FindFiles: {
        auto* folder = field("path", {}, Input::Required);
        auto* browse = push(L("dlg.compile.browse"));
        auto* row = new QHBoxLayout;
        row->addWidget(folder,1);
        row->addWidget(browse);
        form->addRow(T("Folder", "Папка", "Ordner"),row);
        connect(browse,&QPushButton::clicked,this,[this,folder] {
            const auto directory=QFileDialog::getExistingDirectory(this,windowTitle(),folder->text());
            if (!directory.isEmpty()) folder->setText(directory);
        });
        form->addRow(T("Filename mask", "Маска имени файла", "Dateimaske"),field("mask","*",Input::Required));
        check("caseSensitive", T("Match case", "Учитывать регистр", "Groß-/Kleinschreibung beachten"));
        check("recursive", T("Include subfolders", "Включая вложенные папки", "Unterordner einschließen"));
        form->addRow(T("Array of paths", "Массив путей", "Array der Pfade"),field("name","files",Input::Variable));
        auto* countName = field("varLen");
        countName->setPlaceholderText(T("Default: array_len", "По умолчанию имя_массива_len", "Standard: Arrayname_len"));
        countName->setValidator(new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9_]*"), countName));
        form->addRow(T("Count variable", "Переменная количества", "Variable für Anzahl"),countName);
        {
            auto* note = new QLabel(T("Use *.png for PNG files. Enable \"Include subfolders\" to search recursively.",
                "Пример маски — *.png. Включите «Включая вложенные папки» для рекурсивного поиска.",
                "Beispiel: *.png. Aktivieren Sie „Unterordner einschließen“ für eine rekursive Suche."));
            note->setWordWrap(true);
            note->setObjectName("caption");
            form->addRow(note);
        }
        break;
    }
    case A::ReadFileToVar:
        file("path", path);
        [[fallthrough]];
    case A::RemoveVariable:
    case A::GetClipboard:
        variable();
        break;
    case A::IfWindowExists:
    case A::SwitchToWindow:
    case A::WaitForWindow:
    case A::CloseWindow:
    case A::MinimizeWindow:
    case A::MaximizeWindow:
    case A::MoveResizeWindow:
        windowField();
        if(type==A::WaitForWindow || type==A::IfWindowExists){
            auto* direction=new QHBoxLayout;
            auto* appears=new QRadioButton(T("Window appears","Появление окна","Fenster erscheint"));
            auto* gone=new QRadioButton(T("Window disappears","Исчезновение окна","Fenster verschwindet"));
            direction->addWidget(appears);direction->addWidget(gone);
            form->addRow(direction);
            (draft.params.value("disappear").toBool()?gone:appears)->setChecked(true);
            auto* timeout=field("timeoutMs",type==A::IfWindowExists?"0":"5000",Input::Integer);
            auto* never=new QCheckBox(T("Never timeout","Без ограничения времени","Ohne Zeitlimit"));
            never->setChecked(draft.params.value("neverTimeout").toBool());
            timeout->setDisabled(never->isChecked());
            connect(never,&QCheckBox::toggled,this,[this,timeout](bool on){draft.params["neverTimeout"]=on;timeout->setDisabled(on);});
            form->addRow(L("dlg.search_pic.timeout"),timeout);form->addRow(never);
            auto* activate=new QCheckBox(T("Switch to window on appearance","Переключиться на появившееся окно","Fenster beim Erscheinen aktivieren"));
            activate->setChecked(draft.params.value("activate").toBool());
            activate->setDisabled(gone->isChecked());
            connect(gone,&QRadioButton::toggled,this,[this,activate](bool on){draft.params["disappear"]=on;activate->setDisabled(on);});
            connect(activate,&QCheckBox::toggled,this,[this](bool on){draft.params["activate"]=on;});
            form->addRow(activate);
        }
        if (type == A::MoveResizeWindow) {
            point(coord, "x", "y");
            point(T("Width, height", "Ширина, высота", "Breite, Höhe"), "w", "h", false, 800, 600);
        }
        break;
    case A::OpenFileOrProgram:
        file("path", path);
        check("waitUntilClose", T("Wait until program closes", "Ждать закрытия программы", "Warten bis Programm beendet ist"));
        break;
    case A::DeleteFile:
    case A::IfFileExists:
        file("path", path);
        break;
    case A::OpenWebsite:
        form->addRow("URL", field("url", "https://", Input::Required));
        break;
    case A::CopyFile:
        file("src", T("Source", "Исходный файл", "Quelle"));
        file("dst", T("New file", "Новый файл", "Neue Datei"), true);
        break;
    case A::RunCommand:
        file("command", T("Program and arguments", "Программа и аргументы", "Programm und Argumente"));
        form->addRow(T("Output variable (optional)", "Переменная вывода (необязательно)", "Ausgabevariable (optional)"),field("var"));
        form->addRow(T("Output timeout (ms)", "Ожидание вывода (мс)", "Ausgabelimit (ms)"),field("timeoutMs","30000",Input::Integer));
        break;
    case A::MouseMoveSmooth:
        point(coord, "x", "y");
        form->addRow(T("Duration (ms)", "Длительность (мс)", "Dauer (ms)"),
                     field("durationMs", "250", Input::Integer));
        break;
    case A::GetCursorPos:
        form->addRow("X ->", field("varX", "cx", Input::Variable));
        form->addRow("Y ->", field("varY", "cy", Input::Variable));
        break;
    case A::GetPixelColor:
        variable("pixelHex");
        point(coord, "x", "y");
        break;
    case A::SaveScreenshot: {
        auto* screenshotPath = field("path", "screenshot.png", Input::Required);
        auto* browse = push(L("dlg.compile.browse"));
        auto* row = new QHBoxLayout;
        row->addWidget(screenshotPath, 1);
        row->addWidget(browse);
        form->addRow(T("PNG file", "Файл PNG", "PNG-Datei"), row);
        connect(browse, &QPushButton::clicked, this, [this, screenshotPath] {
            QFileDialog picker(this, windowTitle(), {}, "PNG (*.png)");
            picker.setAcceptMode(QFileDialog::AcceptSave);
            picker.setDefaultSuffix("png");
            picker.selectFile(screenshotPath->text());
            if (picker.exec() && !picker.selectedFiles().isEmpty()) screenshotPath->setText(picker.selectedFiles().first());
        });
        check("overwrite", T("Replace an existing file", "Разрешить замену существующего файла",
                             "Vorhandene Datei ersetzen"));
        auto* region = new QGroupBox(T("Limit to a region", "Ограничить область", "Auf Bereich beschränken"));
        region->setCheckable(true);
        region->setObjectName("useRegion");
        region->setChecked(draft.params.value("useRegion").toBool());
        connect(region, &QGroupBox::toggled, this, [this](bool on) { draft.params["useRegion"] = on; });
        auto* grid = new QFormLayout(region);
        auto* origin = new QHBoxLayout;
        origin->addWidget(field("x", "0", Input::Integer));
        origin->addWidget(field("y", "0", Input::Integer));
        grid->addRow(T("Top left (X, Y)", "Левый верхний угол (X, Y)", "Oben links (X, Y)"), origin);
        auto* size = new QHBoxLayout;
        size->addWidget(field("w", "320", Input::Integer));
        size->addWidget(field("h", "200", Input::Integer));
        grid->addRow(T("Width, height", "Ширина, высота", "Breite, Höhe"), size);
        form->addRow(region);
        auto* hint = new QLabel(T("Leave the region unchecked to capture all displays.",
                                  "Без ограничения области в снимок попадут все мониторы.",
                                  "Ohne Bereich werden alle Bildschirme erfasst."));
        hint->setWordWrap(true);
        form->addRow(hint);
        break;
    }
    case A::IfPixelColor:
    case A::SearchPixelColor: {
        if (type == A::IfPixelColor) point(coord, "x", "y");
        auto* colField = field("color", "#FF0000", Input::Required);
        auto* pickBtn = push(L("dlg.search_pic.pick_color"));
        auto* colRow = new QHBoxLayout;
        colRow->addWidget(colField, 1);
        colRow->addWidget(pickBtn);
        form->addRow(T("Color (#RRGGBB)", "Цвет (#RRGGBB)", "Farbe (#RRGGBB)"), colRow);
        connect(pickBtn, &QPushButton::clicked, this, [this, colField] {
            const QColor c = QColorDialog::getColor(QColor(colField->text()), this);
            if (c.isValid()) colField->setText(c.name().toUpper());
        });
        auto* tol = spin(draft.params.value("colorTolerance", 10).toInt(), 0, 255);
        draft.params["colorTolerance"] = tol->value();
        connect(tol, &QSpinBox::valueChanged, this, [this](int v) { draft.params["colorTolerance"] = v; });
        form->addRow(L("dlg.search_pic.tolerance"), tol);

        if (type == A::SearchPixelColor) {
            auto* tout = spin(draft.params.value("timeoutMs", 0).toInt(), 0, 86400000);
            tout->setSuffix(" ms");
            draft.params["timeoutMs"] = tout->value();
            connect(tout, &QSpinBox::valueChanged, this, [this](int v) { draft.params["timeoutMs"] = v; });
            form->addRow(L("dlg.search_pic.timeout"), tout);
            check("clickOnFound", L("dlg.search_pic.click_found"));
            mouseButton();
            auto* vars = new QHBoxLayout;
            vars->addWidget(field("varX", {}));
            vars->addWidget(field("varY", {}));
            form->addRow(L("dlg.search_pic.save_vars"), vars);
        }
        break;
    }
    case A::IfStringContains:
        form->addRow(T("Text / variable", "Текст / переменная", "Text / Variable"), field("value", "${text}"));
        form->addRow(T("Substring / pattern", "Подстрока / шаблон", "Teiltext / Muster"), field("search", {}, Input::Required));
        check("useRegex", T("Regular expression (Regex)", "Регулярное выражение (Regex)", "Regulärer Ausdruck"));
        if (!draft.params.contains("caseSensitive")) draft.params["caseSensitive"] = true;
        check("caseSensitive", T("Case-sensitive", "Учитывать регистр", "Groß-/Kleinschreibung"));
        break;
    case A::Switch: {
        form->addRow(T("Text / expression", "Текст или выражение", "Text / Ausdruck"), field("value", "${value}"));
        auto* mode = new QComboBox;
        mode->setObjectName("comparison");
        mode->addItem(T("Text", "Текст", "Text"), "text");
        mode->addItem(T("Text, ignore case", "Текст без учёта регистра", "Text, ohne Groß-/Kleinschreibung"), "folded");
        mode->addItem(T("Integer", "Целое число", "Ganzzahl"), "integer");
        mode->setCurrentIndex(qMax(0, mode->findData(draft.params.value("comparison"))));
        draft.params["comparison"] = mode->currentData();
        connect(mode, &QComboBox::currentIndexChanged, this, [this, mode] {
            draft.params["comparison"] = mode->currentData();
        });
        form->addRow(T("Compare as", "Сравнивать как", "Vergleichen als"), mode);
        auto* note = new QLabel(T("Only the first matching case runs. Add a final Default for other values.",
                                  "Выполняется первый подходящий вариант. Для остальных значений добавьте в конце «По умолчанию».",
                                  "Nur der erste passende Fall wird ausgeführt. Als letzten Fall können Sie Default hinzufügen."));
        note->setWordWrap(true);
        form->addRow(note);
        break;
    }
    case A::Case:
        form->addRow(value, field("value", "1"));
        break;
    case A::WhileLoop: {
        if (draft.params.value("var").toString().trimmed().isEmpty() &&
            !draft.params.value("lhs").toString().trimmed().isEmpty()) {
            form->addRow(T("Left expression", "Выражение (слева)", "Ausdruck (links)"),
                         field("lhs", {}, Input::Required));
        } else {
            variable("i");
        }
        auto* opCombo = new QComboBox;
        for (const char* op : {"==", "!=", "<", "<=", ">", ">=", "contains", "not_contains", "regex"}) {
            opCombo->addItem(QString::fromLatin1(op), QString::fromLatin1(op));
        }
        const int cur = std::max(0, opCombo->findData(draft.params.value("op", "==").toString()));
        opCombo->setCurrentIndex(cur);
        draft.params["op"] = opCombo->currentData().toString();
        connect(opCombo, &QComboBox::currentIndexChanged, this, [this, opCombo] {
            draft.params["op"] = opCombo->currentData().toString();
        });
        form->addRow(T("Operator", "Оператор", "Operator"), opCombo);
        form->addRow(value, field("value", "10"));
        form->addRow(T("Max iterations", "Макс. итераций", "Max. Durchläufe"),
                     field("maxIterations", "100000", Input::Integer));
        break;
    }
    case A::EvalExpression:
        variable();
        form->addRow(T("Math expression", "Формула", "Formel"),
                     field("expr", "1 + 2", Input::Required));
        break;
    case A::ArraySplit:
        form->addRow(T("Array name", "Имя массива", "Array-Name"), field("name", {}, Input::Variable));
        form->addRow(T("Input text", "Исходный текст", "Eingabetext"), field("value", "a,b,c"));
        form->addRow(T("Delimiter (or \\n, \\t)", "Разделитель (или \\n, \\t)", "Trennzeichen"),
                     field("delimiter", ",", Input::Required));
        check("skipEmpty", T("Skip empty items", "Пропускать пустые", "Leere überspringen"));
        break;
    case A::ArrayJoin:
        form->addRow(T("Array name", "Имя массива", "Array-Name"), field("name", {}, Input::Variable));
        form->addRow(T("Delimiter", "Разделитель", "Trennzeichen"), field("delimiter", ","));
        variable();
        break;
    case A::ArrayGet:
        form->addRow(T("Array name", "Имя массива", "Array-Name"), field("name", {}, Input::Variable));
        form->addRow(T("Index (from 0)", "Индекс (от 0)", "Index (ab 0)"), field("index", "0", Input::Integer));
        variable();
        break;
    case A::ArraySet:
        form->addRow(T("Array name", "Имя массива", "Array-Name"), field("name", {}, Input::Variable));
        form->addRow(T("Index (-1 = append)", "Индекс (-1 = в конец)", "Index (-1 = anhängen)"), field("index", "-1"));
        form->addRow(value, field("value"));
        break;
    case A::JsonGet:
        variable();
        form->addRow("JSON", field("json", "{\"ok\":true}", Input::Required));
        form->addRow(T("JSON path (e.g. a.b[0])", "Путь JSON (напр. a.b[0])", "JSON-Pfad (z.B. a.b[0])"),
                     field("path", {}, Input::Required));
        break;
    case A::JsonSet:
        variable();
        form->addRow(T("JSON path (e.g. a.b[0])", "Путь JSON (напр. a.b[0])", "JSON-Pfad (z.B. a.b[0])"),
                     field("path", {}, Input::Required));
        form->addRow(value, field("value", "1"));
        break;
    case A::CsvReadColumn:
    case A::CsvReadCell:
        file("path", path);
        if (type == A::CsvReadCell)
            form->addRow(T("Row (from 0)", "Строка (от 0)", "Zeile (ab 0)"), field("row", "0", Input::Integer));
        form->addRow(T("Column (from 0)", "Столбец (от 0)", "Spalte (ab 0)"), field("col", "0", Input::Integer));
        form->addRow(T("Delimiter", "Разделитель", "Trennzeichen"), field("delimiter", ",", Input::Required));
        if (type == A::CsvReadColumn) {
            check("skipHeader", T("Skip header row", "Пропустить строку заголовков", "Kopfzeile überspringen"));
            check("skipEmpty", T("Skip empty items", "Пропускать пустые", "Leere überspringen"));
            form->addRow(T("Array name", "Имя массива", "Array-Name"), field("name", "items", Input::Variable));
        } else variable();
        break;
    case A::CsvWriteCell:
        file("path", path, true);
        form->addRow(T("Row (from 0)", "Строка (от 0)", "Zeile (ab 0)"), field("row", "0", Input::Integer));
        form->addRow(T("Column (from 0)", "Столбец (от 0)", "Spalte (ab 0)"), field("col", "0", Input::Integer));
        form->addRow(T("Delimiter", "Разделитель", "Trennzeichen"), field("delimiter", ",", Input::Required));
        form->addRow(value, field("value"));
        break;
    case A::CallScript:
        file("path", T("Sub-script (.oamk)", "Подпрограмма (.oamk)", "Unterskript (.oamk)"));
        form->addRow(T("Script argument","Аргумент сценария","Skriptargument"),field("argument"));
        form->addRow(T("Return variable (optional)","Результат (необязательно)","Rückgabevariable (optional)"),field("var"));
        break;
    case A::Catch:
        variable("lastError");
        break;
    case A::ReadScreenText:
    case A::IfTextOnScreen:
    case A::ClickText: {
        if (type == A::ReadScreenText) {
            variable("ocrText");
        } else {
            form->addRow(T("Text to find", "Искомый текст", "Gesuchter Text"), field("search", {}, Input::Required));
            if (type == A::IfTextOnScreen) {
                check("useRegex", T("Regular expression (Regex)", "Регулярное выражение (Regex)", "Regulärer Ausdruck"));
                form->addRow(T("Save full text to var (optional)", "Сохранить текст в переменную (опц.)", "Volltext in Variable (optional)"), field("var"));
            }
            check("caseSensitive", T("Case-sensitive", "Учитывать регистр", "Groß-/Kleinschreibung"));
        }
        auto* langEdit = field("language");
        langEdit->setPlaceholderText(T("Auto (e.g. en-US, ru-RU, eng)", "Авто (напр. en-US, ru-RU, eng)", "Auto (z. B. de-DE, en-US)"));
        form->addRow(T("OCR language", "Язык OCR", "OCR-Sprache"), langEdit);
        windowField(true, false);
        auto* roiBox = new QHBoxLayout;
        for (const char* k : {"roiX", "roiY", "roiW", "roiH"}) {
            auto* sp = spin(draft.params.value(QString::fromLatin1(k), 0).toInt(), 0, 100000);
            sp->setPrefix(QString::fromLatin1(k).mid(3) + QLatin1Char(':'));
            draft.params[QString::fromLatin1(k)] = sp->value();
            connect(sp, &QSpinBox::valueChanged, this, [this, k](int v) { draft.params[QString::fromLatin1(k)] = v; });
            roiBox->addWidget(sp);
        }
        form->addRow(T("Region (0 = full)", "Область (0 = вся)", "Bereich (0 = voll)"), roiBox);
        if (type == A::ClickText) {
            mouseButton();
            check("doubleClick", T("Double-click", "Двойной", "Doppelt"));
            auto* offRow = new QHBoxLayout;
            for (const char* k : {"offsetX", "offsetY"}) {
                auto* sp = spin(draft.params.value(QString::fromLatin1(k), 0).toInt(), -5000, 5000);
                sp->setPrefix(QString::fromLatin1(k).mid(6) + QLatin1Char(':'));
                draft.params[QString::fromLatin1(k)] = sp->value();
                connect(sp, &QSpinBox::valueChanged, this, [this, k](int v) { draft.params[QString::fromLatin1(k)] = v; });
                offRow->addWidget(sp);
            }
            form->addRow(T("Click offset:", "Смещение клика:", "Klickversatz:"), offRow);
            auto* tout = spin(draft.params.value("timeoutMs", 3000).toInt(), 0, 86400000);
            tout->setSuffix(" ms");
            draft.params["timeoutMs"] = tout->value();
            connect(tout, &QSpinBox::valueChanged, this, [this](int v) { draft.params["timeoutMs"] = v; });
            form->addRow(L("dlg.search_pic.timeout"), tout);
            check("neverTimeout", T("Never time out", "Ждать до совпадения", "Ohne Zeitlimit"));
            auto* miss = new QComboBox;
            miss->addItem(T("Report error / Stop", "Остановить с ошибкой", "Fehler melden"), "stop");
            miss->addItem(T("Continue", "Продолжить", "Fortsetzen"), "continue");
            miss->setCurrentIndex(draft.params.value("onNotFound", "stop").toString() == "continue" ? 1 : 0);
            draft.params["onNotFound"] = miss->currentData();
            connect(miss, &QComboBox::currentIndexChanged, this, [this, miss] { draft.params["onNotFound"] = miss->currentData(); });
            form->addRow(L("dlg.search_pic.on_not_found"), miss);
            auto* vars = new QHBoxLayout;
            vars->addWidget(field("varX"));
            vars->addWidget(field("varY"));
            form->addRow(L("dlg.search_pic.save_vars"), vars);
        }
        break;
    }
    case A::ClickUiElement:
    case A::GetUiElementText:
    case A::WaitUiElement: {
        windowField(true, false);
        auto* nameEdit = field("name", {});
        auto* idEdit = field("automationId", {});
        form->addRow(T("Element name", "Имя элемента", "Elementname"), nameEdit);
        form->addRow(T("Automation ID", "Automation ID", "Automation-ID"), idEdit);
        choices(T("Control type", "Тип элемента", "Steuerelementtyp"), "controlType",
                {QString(), "Button", "Edit", "Text", "CheckBox", "RadioButton", "ComboBox",
                 "ListItem", "MenuItem", "TabItem", "Hyperlink", "Window", "Document", "TreeItem"},
                QString(), true);
        auto* pickBtn = push(T("Pick UI Element (3s)…", "Выбрать элемент на экране (3с)…", "UI-Element erfassen (3s)…"));
        form->addRow(pickBtn);
        connect(pickBtn, &QPushButton::clicked, this, [this, pickBtn, nameEdit, idEdit] {
            pickBtn->setEnabled(false);
            pickBtn->setText(T("Hover target UI element…", "Наведите курсор на элемент UI…", "Maus auf UI-Element bewegen…"));
            QTimer::singleShot(3000, pickBtn, [this, pickBtn, nameEdit, idEdit] {
                QString err;
                const UiElementInfo info = UiAutomation::inspectAtCursor(&err);
                pickBtn->setText(T("Pick UI Element (3s)…", "Выбрать элемент на экране (3с)…", "UI-Element erfassen (3s)…"));
                pickBtn->setEnabled(true);
                if (!info.valid) {
                    if (!err.isEmpty()) QMessageBox::warning(this, windowTitle(), err);
                    return;
                }
                if (!info.windowTitle.isEmpty()) {
                    if (auto* wField = findChild<QLineEdit*>("windowTitle")) wField->setText(info.windowTitle);
                }
                nameEdit->setText(info.name);
                idEdit->setText(info.automationId);
                if (auto* ctField = findChild<QLineEdit*>("controlType")) ctField->setText(info.controlType);
            });
        });
        if (type == A::GetUiElementText) {
            variable("uiText");
        } else if (type == A::ClickUiElement) {
            check("useMouseClick", T("Click with mouse instead of UI Invoke", "Кликать мышью вместо UI Invoke", "Per Maus klicken statt UI Invoke"));
            mouseButton();
            check("doubleClick", T("Double-click", "Двойной", "Doppelt"));
        } else if (type == A::WaitUiElement) {
            check("disappear", T("Wait until element disappears", "Ждать исчезновения элемента", "Warten bis Element verschwindet"));
            check("neverTimeout", T("Never time out", "Ждать до совпадения", "Ohne Zeitlimit"));
        }
        auto* tout = spin(draft.params.value("timeoutMs", type == A::WaitUiElement ? 5000 : 3000).toInt(), 0, 86400000);
        tout->setSuffix(" ms");
        draft.params["timeoutMs"] = tout->value();
        connect(tout, &QSpinBox::valueChanged, this, [this](int v) { draft.params["timeoutMs"] = v; });
        form->addRow(L("dlg.search_pic.timeout"), tout);
        break;
    }
    case A::HttpRequest: {
        auto* methodBox = new QComboBox;
        methodBox->addItems({"GET", "POST", "PUT", "DELETE", "PATCH"});
        const QString curMethod = draft.params.value("method", "GET").toString().toUpper();
        const int mIdx = methodBox->findText(curMethod);
        methodBox->setCurrentIndex(mIdx >= 0 ? mIdx : 0);
        draft.params["method"] = methodBox->currentText();
        connect(methodBox, &QComboBox::currentTextChanged, this, [this](const QString& m) { draft.params["method"] = m; });
        form->addRow(T("Method", "Метод", "Methode"), methodBox);
        form->addRow("URL", field("url", "https://", Input::Required));
        auto* hdrs = new QPlainTextEdit(draft.params.value("headers").toString());
        hdrs->setPlaceholderText(QStringLiteral("Authorization: Bearer ${SECRET:api_token}\nAccept: application/json"));
        hdrs->setMaximumHeight(72);
        connect(hdrs, &QPlainTextEdit::textChanged, this, [this, hdrs] { draft.params["headers"] = hdrs->toPlainText(); });
        form->addRow(T("Headers (Key: Value or JSON)", "Заголовки (Ключ: Значение или JSON)", "Header (Schlüssel: Wert oder JSON)"), hdrs);
        auto* bodyEdit = new QPlainTextEdit(draft.params.value("body").toString());
        bodyEdit->setMaximumHeight(88);
        connect(bodyEdit, &QPlainTextEdit::textChanged, this, [this, bodyEdit] { draft.params["body"] = bodyEdit->toPlainText(); });
        form->addRow(T("Request body", "Тело запроса", "Anfragetext"), bodyEdit);
        form->addRow("Content-Type", field("contentType", {}));
        form->addRow(L("dlg.search_pic.timeout"), field("timeoutMs", "15000", Input::Integer));
        variable("httpBody");
        auto* statusField = field("statusVar", "httpStatus");
        statusField->setValidator(new QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9_]*"), statusField));
        form->addRow(T("Status code variable", "Переменная кода ответа", "Statuscode-Variable"), statusField);
        check("ignoreHttpStatus", T("Do not fail on HTTP 4xx/5xx", "Не останавливать при HTTP 4xx/5xx", "Bei HTTP 4xx/5xx nicht abbrechen"));
        break;
    }
    case A::SendNotification: {
        auto* chBox = new QComboBox;
        chBox->addItem(T("System tray toast", "Системное уведомление", "Systembenachrichtigung"), "system");
        chBox->addItem(QStringLiteral("Telegram Bot"), "telegram");
        chBox->addItem(T("Webhook (Discord / Slack / HTTP)", "Webhook (Discord / Slack / HTTP)", "Webhook (Discord / Slack / HTTP)"), "webhook");
        const int cIdx = chBox->findData(draft.params.value("channel", "system").toString());
        chBox->setCurrentIndex(cIdx >= 0 ? cIdx : 0);
        draft.params["channel"] = chBox->currentData();
        connect(chBox, &QComboBox::currentIndexChanged, this, [this, chBox] { draft.params["channel"] = chBox->currentData(); });
        form->addRow(T("Channel", "Канал", "Kanal"), chBox);
        form->addRow(T("Title", "Заголовок", "Titel"), field("title", "OpenAMK"));
        auto* msgEdit = new QPlainTextEdit(draft.params.value("text", "Notification").toString());
        msgEdit->setMaximumHeight(88);
        draft.params["text"] = msgEdit->toPlainText();
        connect(msgEdit, &QPlainTextEdit::textChanged, this, [this, msgEdit] { draft.params["text"] = msgEdit->toPlainText(); });
        form->addRow(T("Message", "Сообщение", "Nachricht"), msgEdit);
        auto* tgtEdit = field("target", {});
        tgtEdit->setPlaceholderText(T("Telegram Chat ID or Webhook URL", "Chat ID для Telegram или URL вебхука", "Telegram Chat-ID oder Webhook-URL"));
        form->addRow(T("Target (Chat ID / URL)", "Получатель (Chat ID / URL)", "Ziel (Chat-ID / URL)"), tgtEdit);
        auto* tokEdit = field("token", {});
        tokEdit->setPlaceholderText(QStringLiteral("${SECRET:tg_token}"));
        form->addRow(T("Token / Auth header", "Токен / Auth-заголовок", "Token / Auth-Header"), tokEdit);
        supportsExpressions = true;
        break;
    }
    case A::PlayRecord:
        recording();
        break;
    case A::Try:
    case A::EndTry:
    case A::Comment:
    case A::Delay:
    case A::Beep:
    case A::StopScript:
    case A::Else:
    case A::EndIf:
    case A::Default:
    case A::EndSwitch:
    case A::EndFor:
    case A::EndWhile:
    case A::ExitLoop:
    case A::ContinueLoop:
        break;
    }
}

ActionEditor::ActionEditor(QWidget* parent, const Action& act, Script& owner, PlatformBackend& backend)
    : QDialog(parent), draft(act), script(owner), platform(backend) {
    setWindowTitle(actionLabel(act.type));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 8, 8, 8);
    outer->setSpacing(6);
    auto* content = new QWidget;
    form = new QFormLayout(content);
    form->setContentsMargins(2, 2, 2, 2);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(5);
    parameters();
    if (supportsExpressions) {
        auto* hint = new QLabel(T("Use ${name} for variables, ${SECRET:key} for secrets, or ${= a + b} for math.",
                                  "Используйте ${name} для переменных, ${SECRET:key} для секретов или ${= a + b} для формул.",
                                  "Mit ${name} Variablen, ${SECRET:key} Geheimnisse oder ${= a + b} Formeln nutzen."));
        hint->setWordWrap(true);
        hint->setObjectName("caption");
        form->addRow(hint);
    }
    if (act.type != ActionType::Delay) {
        auto* comment = new QLineEdit(act.comment.isEmpty() && act.type == ActionType::Comment
                                          ? act.params.value("text").toString() : act.comment);
        comment->setObjectName("comment");
        if (act.type == ActionType::Comment) {
            draft.comment = comment->text();
            draft.params.remove("text");
            required << comment;
        }
        form->addRow(act.type==ActionType::Comment?actionLabel(ActionType::Comment):T("Step Name","Имя шага","Schrittname"),comment);
        connect(comment, &QLineEdit::textChanged, this, [this](const QString& name) { draft.comment = name; });
    }

    const bool wait = act.type == ActionType::Delay;
    auto* row = new QHBoxLayout;
    if (wait) {
        auto* delay = field("ms", QString::number(act.delayMs), Input::Integer);
        delay->setPlaceholderText("${ms}");
        row->addWidget(delay);
        auto* units=new QHBoxLayout;
        QList<QSpinBox*> parts;
        for(auto suffix:QStringList{" h"," min"," s"," ms"}){
            auto* part=spin(0,0,parts.isEmpty()?277:parts.size()==3?999:59);
            part->setSuffix(suffix);
            units->addWidget(part);
            parts<<part;
        }
        auto sync=[parts](QString text){
            bool ok=false;int n=text.toInt(&ok);
            int i=0;
            for(int divisor:{3600000,60000,1000,1}){
                auto* part=parts[i++];
                QSignalBlocker guard(part);
                part->setEnabled(ok && n>=0);
                if(ok && n>=0){part->setValue(n/divisor);n%=divisor;}
            }
        };
        connect(delay,&QLineEdit::textChanged,this,sync);
        for(auto* part:parts)connect(part,&QSpinBox::valueChanged,this,[parts,delay]{
            auto ms=((qint64(parts[0]->value())*60+parts[1]->value())*60+parts[2]->value())*1000+parts[3]->value();
            delay->setText(QString::number(qMin(ms,qint64(999999999))));
        });
        sync(delay->text());
        form->addRow(T("Which is","Длительность","Dauer"),units);
        check("randomDelay",T("Random delay from zero to the specified time","Случайная задержка от нуля до указанного времени","Zufällig bis zum angegebenen Wert"));
        auto* after=spin(draft.params.value("afterMs",0).toInt(),0,86400000);
        after->setSuffix(" ms");
        form->addRow(T("Delay after step","Задержка после шага","Wartezeit danach"),after);
        connect(after,&QSpinBox::valueChanged,this,[this](int v){draft.params["afterMs"]=v;});
    } else {
        auto* delay = spin(act.delayMs, 0, 86400000);
        delay->setObjectName("delayMs");
        row->addWidget(delay);
        connect(delay, &QSpinBox::valueChanged, this, [this](int n) { draft.delayMs = n; });
    }
    auto* enabled = new QCheckBox(T("Enabled", "Включено", "Aktiv"));
    enabled->setChecked(act.enabled);
    auto* breakpoint = new QCheckBox(T("Breakpoint", "Точка останова", "Haltepunkt"));
    breakpoint->setChecked(act.breakpoint);
    row->addStretch();
    row->addWidget(enabled);
    row->addWidget(breakpoint);
    form->addRow(wait ? L("tbl.delay") : T("Delay after step (ms)", "Задержка после шага (мс)", "Wartezeit danach (ms)"), row);
    connect(enabled, &QCheckBox::toggled, this, [this](bool on) { draft.enabled = on; });
    connect(breakpoint, &QCheckBox::toggled, this, [this](bool on) { draft.breakpoint = on; });

    const bool structural = (act.type == ActionType::Comment || act.type == ActionType::Label ||
                             act.type == ActionType::Else || act.type == ActionType::EndIf ||
                             act.type == ActionType::Try || act.type == ActionType::Catch || act.type == ActionType::EndTry ||
                             act.type == ActionType::EndFor || act.type == ActionType::EndWhile ||
                             act.type == ActionType::EndSwitch || act.type == ActionType::Default);
    if (!structural) {
        auto* retryRow = new QHBoxLayout;
        auto* retrySpin = spin(act.retryCount, 0, 20);
        retrySpin->setObjectName("retryCount");
        retrySpin->setSpecialValueText(T("Off", "Выкл.", "Aus"));
        retrySpin->setSuffix(T(" retries", " повт.", " Wdh."));
        auto* retryDelaySpin = spin(act.retryDelayMs, 0, 60000);
        retryDelaySpin->setObjectName("retryDelayMs");
        retryDelaySpin->setSuffix(" ms");
        retryDelaySpin->setEnabled(act.retryCount > 0);
        retryRow->addWidget(retrySpin);
        retryRow->addWidget(new QLabel(T("Pause:", "Пауза:", "Pause:")));
        retryRow->addWidget(retryDelaySpin);
        retryRow->addStretch();
        connect(retrySpin, &QSpinBox::valueChanged, this, [this, retryDelaySpin](int n) {
            draft.retryCount = n;
            retryDelaySpin->setEnabled(n > 0);
        });
        connect(retryDelaySpin, &QSpinBox::valueChanged, this, [this](int ms) {
            draft.retryDelayMs = ms;
        });
        form->addRow(T("Retry on error", "Повтор при ошибке", "Bei Fehler wiederholen"), retryRow);
    }

    auto* area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setWidget(content);
    outer->addWidget(area);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->setCenterButtons(true);
    buttons->button(QDialogButtonBox::Ok)->setMinimumWidth(86);
    buttons->button(QDialogButtonBox::Cancel)->setMinimumWidth(86);
    buttons->button(QDialogButtonBox::Ok)->setText(L("dlg.common.ok"));
    buttons->button(QDialogButtonBox::Cancel)->setText(L("dlg.common.cancel"));
    if (picture) {
        QPointer<QPushButton> okBtn = buttons->button(QDialogButtonBox::Ok);
        picture->onBusyChanged = [okBtn](bool busyNow) {
            if (okBtn) okBtn->setEnabled(!busyNow);
        };
    }
    connect(buttons, &QDialogButtonBox::accepted, this, &ActionEditor::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outer->addWidget(buttons);
    const auto hint = content->sizeHint().expandedTo(QSize(picture ? 720 : 395, 0));
    const auto maxSize = screen()->availableGeometry().size() - QSize(36, 76);
    resize((hint + QSize(28, buttons->sizeHint().height() + 30)).boundedTo(maxSize));
}

void ActionEditor::accept() {
    for (auto* line : std::as_const(required)) {
        if (!line->isEnabled()) continue;
        if (line->text().trimmed().isEmpty() || !line->hasAcceptableInput()) {
            QMessageBox::warning(this, windowTitle(), T("Check the highlighted field.", "Проверьте выделенное поле.", "Markiertes Feld prüfen."));
            line->setFocus();
            line->selectAll();
            return;
        }
    }
    if (draft.type == ActionType::StringRegexMatch) {
        const auto pattern = draft.params.value("pattern").toString();
        const bool dynamic = pattern.contains(QRegularExpression(R"(\$\{[^}]+\}|%[A-Za-z0-9_]+%)"));
        const QRegularExpression regex(pattern, QRegularExpression::UseUnicodePropertiesOption);
        if (!dynamic && !regex.isValid()) {
            QMessageBox::warning(this, windowTitle(), regex.errorString());
            return;
        }
        bool constant = false;
        const int group = draft.params.value("group").toInt(&constant);
        if (constant && (group < 0 || (!dynamic && group > regex.captureCount()))) {
            QMessageBox::warning(this, windowTitle(), T("Invalid capture group.", "Неверный номер группы.",
                                                        "Ungültige Gruppennummer."));
            return;
        }
    }
    if (draft.type == ActionType::FindFiles) {
        const auto mask = draft.params.value("mask").toString();
        if (mask.contains('/') || mask.contains('\\') || !QRegularExpression::fromWildcard(mask).isValid()) {
            QMessageBox::warning(this, windowTitle(), T("Use a filename mask without a folder.",
                "Укажите маску имени файла без пути к папке.", "Dateimaske ohne Ordner angeben."));
            return;
        }
    }
    if (draft.type == ActionType::SaveScreenshot) {
        const auto path = draft.params.value("path").toString();
        if (!path.endsWith(".png", Qt::CaseInsensitive) && !path.endsWith('}') && !path.endsWith('%')) {
            QMessageBox::warning(this, windowTitle(),
                T("Use a .png filename.", "Укажите имя файла с расширением .png.", "Dateiname mit .png erforderlich."));
            return;
        }
        if (draft.params.value("useRegion").toBool()) {
            for (auto key : {"w", "h"}) {
                bool constant = false;
                if (draft.params.value(key).toInt(&constant) <= 0 && constant) {
                    QMessageBox::warning(this, windowTitle(),
                        T("Width and height must be positive.", "Размеры области должны быть больше нуля.",
                          "Breite und Höhe müssen positiv sein."));
                    return;
                }
            }
        }
    }
    if (draft.type == ActionType::PlayRecord && draft.recordedEvents.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), T("The recording is empty.", "Запись пуста.", "Die Aufnahme ist leer."));
        return;
    }
    if (draft.type == ActionType::WaitForFile) {
        bool timeoutKnown = false, stableKnown = false;
        const int timeout = draft.params.value("timeoutMs").toInt(&timeoutKnown);
        const int stable = draft.params.value("stableMs").toInt(&stableKnown);
        if ((timeoutKnown && timeout < 0) || (!draft.params.value("disappear").toBool() &&
            stableKnown && (stable < 0 || (timeoutKnown && stable > timeout)))) {
            QMessageBox::warning(this, windowTitle(), T("Required: 0 ≤ stable interval ≤ timeout.",
                "Укажите интервал стабильности от нуля до таймаута включительно.",
                "Das Stabilitätsintervall muss zwischen null und dem Zeitlimit liegen."));
            return;
        }
    }
    if (draft.type == ActionType::ForEach && draft.params.value("var") == draft.params.value("varIndex")) {
        QMessageBox::warning(this, windowTitle(), T("Use different variables for the item and index.",
            "Укажите разные переменные для элемента и индекса.", "Element und Index brauchen verschiedene Variablen."));
        return;
    }
    if (draft.type == ActionType::ForLoop) {
        if (draft.params.value("loopMode") == "time") {
            bool constant = false;
            const int ms = draft.params.value("durationMs").toInt(&constant);
            if (constant && ms <= 0) {
                QMessageBox::warning(this, windowTitle(),
                    T("Enter a positive duration.", "Укажите длительность больше нуля.", "Die Dauer muss positiv sein."));
                return;
            }
        } else {
            draft.params.remove("loopMode");
            draft.params.remove("durationMs");
        }
    }
    if (draft.type == ActionType::Delay) {
        bool constant = false;
        const auto ms = draft.params.value("ms").toInt(&constant);
        if (constant && ms < 0) {
            QMessageBox::warning(this, windowTitle(),
                T("The delay cannot be negative.", "Задержка не может быть отрицательной.", "Die Wartezeit darf nicht negativ sein."));
            return;
        }
        if (constant) draft.params["ms"] = draft.delayMs = ms;
    }
    if (draft.type == ActionType::ClickUiElement || draft.type == ActionType::GetUiElementText ||
        draft.type == ActionType::WaitUiElement) {
        const QString elName = draft.params.value("name").toString().trimmed();
        const QString autoId = draft.params.value("automationId").toString().trimmed();
        const QString ctrlType = draft.params.value("controlType").toString().trimmed();
        if (elName.isEmpty() && autoId.isEmpty() && ctrlType.isEmpty()) {
            QMessageBox::warning(this, windowTitle(),
                T("Specify at least one UI element criterion (Name, Automation ID, or Control type).",
                  "Укажите хотя бы один критерий элемента UI (Имя, Automation ID или Тип элемента).",
                  "Geben Sie mindestens ein UI-Kriterium an (Name, Automation-ID oder Steuerelementtyp)."));
            return;
        }
    }
    if (draft.type == ActionType::SendNotification) {
        const QString channel = draft.params.value("channel", "system").toString().trimmed().toLower();
        const QString msgText = draft.params.value("text").toString().trimmed();
        const QString tgt = draft.params.value("target").toString().trimmed();
        const QString tok = draft.params.value("token").toString().trimmed();
        if (msgText.isEmpty()) {
            QMessageBox::warning(this, windowTitle(),
                T("Enter a notification message.", "Введите текст уведомления.", "Geben Sie eine Benachrichtigung ein."));
            return;
        }
        if (channel == QLatin1String("telegram")) {
            if (tgt.isEmpty() || tok.isEmpty()) {
                QMessageBox::warning(this, windowTitle(),
                    T("Telegram notifications require both a Chat ID (Target) and a Bot Token.",
                      "Для уведомления Telegram укажите Chat ID (Получатель) и токен бота.",
                      "Für Telegram-Benachrichtigungen sind Chat-ID (Ziel) und Bot-Token erforderlich."));
                return;
            }
        } else if (channel == QLatin1String("webhook")) {
            const bool isExpr = tgt.contains(QStringLiteral("${")) || tgt.contains(QLatin1Char('%'));
            const QUrl u(tgt);
            const bool validUrl = u.isValid() && !u.host().isEmpty() &&
                                  (u.scheme().compare(QStringLiteral("http"), Qt::CaseInsensitive) == 0 ||
                                   u.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0);
            if (tgt.isEmpty() || (!isExpr && !validUrl)) {
                QMessageBox::warning(this, windowTitle(),
                    T("Webhook notifications require a valid http:// or https:// URL in Target.",
                      "Для Webhook укажите корректный URL http:// или https:// в поле получателя.",
                      "Für Webhook-Benachrichtigungen ist eine gültige http://- oder https://-URL erforderlich."));
                return;
            }
        }
    }
    if (atCursor && atCursor->isChecked()) {
        draft.params.remove("x");
        draft.params.remove("y");
    }
    if (picture && (picture->isBusy() || !picture->commit(draft, script))) return;
    QDialog::accept();
}

} // namespace

bool editAction(QWidget* parent, Action& action, Script& script, PlatformBackend& platform, bool startSnip) {
    ActionEditor editor(parent, action, script, platform);
    if (startSnip) QTimer::singleShot(0, &editor, &ActionEditor::snip);
    if (editor.exec() != QDialog::Accepted) return false;
    action = editor.resultAction();
    return true;
}

} // namespace openamk

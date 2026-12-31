#include "gui/ToolsDialogs.hpp"
#include "gui/Icons.hpp"

#include "core/Localization.hpp"
#include "core/SecretsStore.hpp"
#include "core/Tools.hpp"
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCursor>
#include <QDialog>
#include <QDateEdit>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTimeEdit>
#include <QVBoxLayout>
#include <array>
#include <utility>

namespace openamk {
namespace {

QLabel* note(const QString& text) {
    auto* label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    return label;
}

QCheckBox* check(const QString& text, bool initial = false) {
    auto* box = new QCheckBox(text);
    box->setChecked(initial);
    return box;
}

QSpinBox* number(int value, int lo, int hi, const QString& suffix = {}) {
    auto* field = new QSpinBox;
    field->setRange(lo, hi);
    field->setSuffix(suffix);
    field->setValue(value);
    return field;
}

QKeySequenceEdit* shortcut(const QString& initial) {
    auto* field = new QKeySequenceEdit(QKeySequence::fromString(initial, QKeySequence::PortableText));
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    field->setMaximumSequenceLength(1);
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
    field->setClearButtonEnabled(true);
#endif
    return field;
}

QString portableKey(const QKeySequenceEdit* field) {
    return field->keySequence().toString(QKeySequence::PortableText);
}

QString duplicateKey(const QString& key) {
    return T("%1 is already assigned. Choose another shortcut.",
             "Сочетание %1 уже занято. Выберите другое.",
             "%1 ist bereits belegt. Wählen Sie ein anderes Tastenkürzel.").arg(key);
}

QString invalidKey() {
    return T("Press a single key or shortcut.", "Нажмите клавишу или одну комбинацию.",
             "Drücken Sie eine Taste oder eine einzelne Tastenkombination.");
}

using KeyMember = QString HotkeyOptions::*;
constexpr std::array<KeyMember, 6> keyFields = {
    &HotkeyOptions::startPlay, &HotkeyOptions::stopPlay, &HotkeyOptions::pausePlay,
    &HotkeyOptions::recordToggle, &HotkeyOptions::cutPicture, &HotkeyOptions::emergencyStop
};

QString ms() { return T(" ms", " мс", " ms"); }
QString sec() { return T(" s", " с", " s"); }
QString mins() { return T(" min", " мин", " Min."); }
QString scriptLabel() { return T("Script", "Сценарий", "Skript"); }
QString hotkeyLabel() { return T("Shortcut", "Сочетание", "Tastenkürzel"); }
QString enabledLabel() { return T("Enabled", "Включено", "Aktiv"); }
QString taskLabel() { return T("Task", "Задача", "Aufgabe"); }
QString timeLabel() { return T("Start time", "Время запуска", "Startzeit"); }
QString daysLabel() { return T("Days", "Дни недели", "Wochentage"); }
QString repeatLabel() { return T("Repeat every", "Повторять каждые", "Wiederholen alle"); }
QString once() { return T("Once per day", "Раз в день", "Einmal pro Tag"); }
QString descriptionLabel() { return T("Description", "Описание", "Beschreibung"); }

class SettingsDialog : public QDialog {
public:
    QVBoxLayout* layoutBox = new QVBoxLayout(this);

    SettingsDialog(QWidget* parent, const QString& title) : QDialog(parent) {
        setWindowTitle(title);
        setMinimumWidth(440);
        setWindowFlag(Qt::WindowContextHelpButtonHint, false);
        layoutBox->setSpacing(12);
    }

    template<class Validate>
    bool run(Validate validate) {
        auto* error = note({});
        error->setStyleSheet(QStringLiteral("color:%1;font-weight:600;").arg(themePalette().accentError.name()));
        error->hide();
        layoutBox->addWidget(error);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText(L("dlg.common.ok"));
        buttons->button(QDialogButtonBox::Cancel)->setText(L("dlg.common.cancel"));
        layoutBox->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, [this, error, validate] {
            const QString reason = validate();
            if (reason.isEmpty()) accept();
            else {
                error->setText(reason);
                error->show();
            }
        });
        return exec() == QDialog::Accepted;
    }
};

} // namespace

bool editOptions(QWidget* parent, AppOptions& options) {
    SettingsDialog dialog(parent, L("dlg.options.title"));
    auto* tabs = new QTabWidget;
    dialog.layoutBox->addWidget(tabs);
    auto page = [tabs](const char* title) {
        auto* content = new QWidget;
        auto* form = new QFormLayout(content);
        form->setContentsMargins(16, 16, 16, 16);
        form->setVerticalSpacing(10);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        tabs->addTab(content, L(title));
        return form;
    };

    auto* general = page("dlg.options.tab_general");
    auto* status = check(L("dlg.options.show_status"), options.showStatusWindow);
    auto* log = check(L("dlg.options.enable_log"), options.enableLog);
    auto* reopen = check(L("dlg.options.autoload"), options.autoLoadLastFile);
    auto* delay = number(options.defaultDelayMs, 0, 3600000);
    general->addRow(status);
    general->addRow(log);
    general->addRow(L("dlg.options.default_delay"), delay);
    general->addRow(reopen);
    auto* compact=check(T("Show the step index in short mode","Короткие номера вложенных шагов","Kurze Schrittnummern"),options.shortIndex);
    general->addRow(compact);
    auto* updates=check(T("Check for updates on startup","Проверять обновления при запуске","Beim Start nach Updates suchen"),options.checkUpdatesOnStartup);
    general->addRow(updates);
    auto* themeBox = new QComboBox;
    themeBox->addItem(T("Light", "Светлая", "Hell"), int(UiTheme::Light));
    themeBox->addItem(T("Dark", "Тёмная", "Dunkel"), int(UiTheme::Dark));
    themeBox->addItem(T("System", "Системная", "System"), int(UiTheme::System));
    themeBox->setCurrentIndex(qBound(0, int(options.theme), 2));
    general->addRow(T("Theme:", "Тема оформления:", "Design:"), themeBox);
    auto* minTray = check(T("Minimize to system tray", "Сворачивать в системный трей", "In den Systemtray minimieren"), options.minimizeToTray);
    general->addRow(minTray);
    auto* autoRun = check(T("Start automatically with OS (minimized)", "Автозапуск вместе с системой (свёрнутым)", "Automatisch mit dem System starten (minimiert)"), options.autoStart);
    general->addRow(autoRun);
    auto* visOverlay = check(T("Show visual debug overlay during playback", "Визуальная подсветка кликов и находок", "Visuelle Hervorhebung bei Wiedergabe"), options.showVisualOverlay);
    general->addRow(visOverlay);

    auto* hotkeys = page("dlg.options.tab_hotkeys");
    const QStringList labels { L("tools.run"), L("tools.stop"), L("tools.pause"), L("tools.record"),
        L("dlg.search_pic.cut"), T("Emergency stop", "Экстренная остановка", "Notstopp") };
    QVector<QKeySequenceEdit*> fields;
    for (auto key : keyFields) {
        auto* field = shortcut(options.hotkeys.*key);
        hotkeys->addRow(labels.at(fields.size()), field);
        fields.append(field);
    }
    auto* reset = new QPushButton(T("Restore defaults", "Вернуть стандартные сочетания", "Standard wiederherstellen"));
    reset->setAutoDefault(false);
    hotkeys->addRow(reset);
    auto* collisionWarn = note({});
    collisionWarn->setObjectName(QStringLiteral("hotkeyCollisionWarn"));
    collisionWarn->setStyleSheet(QStringLiteral("color:%1;font-weight:600;").arg(themePalette().accentError.name()));
    collisionWarn->hide();
    hotkeys->addRow(collisionWarn);
    const auto updateCollisionWarning = [fields, collisionWarn] {
        static const QSet<QString> kEditorShortcuts = {
            QStringLiteral("ctrl+c"), QStringLiteral("ctrl+v"), QStringLiteral("ctrl+x"),
            QStringLiteral("ctrl+s"), QStringLiteral("ctrl+z"), QStringLiteral("ctrl+y"),
            QStringLiteral("f5"), QStringLiteral("del"), QStringLiteral("delete")
        };
        QStringList conflicts;
        for (auto* field : fields) {
            const QString val = portableKey(field);
            if (!val.isEmpty() && kEditorShortcuts.contains(val.toCaseFolded()) && !conflicts.contains(val)) {
                conflicts << val;
            }
        }
        if (conflicts.isEmpty()) {
            collisionWarn->hide();
        } else {
            collisionWarn->setText(
                T("Warning: %1 conflicts with a built-in editor shortcut.",
                  "Предупреждение: %1 совпадает со встроенным сочетанием редактора.",
                  "Warnung: %1 überschneidet sich mit einer Editor-Tastenkombination.")
                    .arg(conflicts.join(QStringLiteral(", "))));
            collisionWarn->show();
        }
    };
    for (auto* field : fields) {
        QObject::connect(field, &QKeySequenceEdit::keySequenceChanged, &dialog, updateCollisionWarning);
    }
    QObject::connect(reset, &QPushButton::clicked, &dialog, [fields, updateCollisionWarning] {
        const HotkeyOptions defaults;
        int i = 0;
        for (auto key : keyFields) fields.at(i++)->setKeySequence(QKeySequence::fromString(defaults.*key, QKeySequence::PortableText));
        updateCollisionWarning();
    });
    updateCollisionWarning();

    auto* record = page("dlg.options.tab_record");
    const auto& r = options.record;
    auto* minimize = check(L("dlg.options.spy_mode"), r.spyMode);
    auto* spySave = check(T("Auto-save recording in compact mode", "Автосохранение записи в компактном режиме",
                            "Aufnahme im Kompaktmodus automatisch speichern"), r.spyAutoSave);
    auto* move = check(L("dlg.options.rec_move"), r.recordMouseMove);
    auto* click = check(L("dlg.options.rec_click"), r.recordMouseClick);
    auto* keyboard = check(L("dlg.options.rec_key"), r.recordKeyboard);
    auto* countdown = number(r.startDelaySeconds, 0, 600);
    auto* optimize = check(T("Merge consecutive mouse moves", "Объединять движения мыши",
                             "Aufeinanderfolgende Mausbewegungen zusammenfassen"), r.mergeConsecutiveMoves);
    auto* distance = number(r.optimizeDistancePx, 0, 10000);
    auto* duration = number(r.optimizeMinDelayMs, 0, 60000);
    record->addRow(minimize);
    record->addRow(spySave);
    record->addRow(move);
    record->addRow(click);
    record->addRow(keyboard);
    record->addRow(L("dlg.options.start_delay"), countdown);
    record->addRow(optimize);
    record->addRow(L("dlg.options.opt_dist"), distance);
    record->addRow(L("dlg.options.opt_delay"), duration);
    const auto refresh = [=] {
        optimize->setEnabled(move->isChecked());
        distance->setEnabled(move->isChecked());
        duration->setEnabled(move->isChecked());
    };
    QObject::connect(move, &QCheckBox::toggled, &dialog, refresh);
    refresh();

    return dialog.run([&]() -> QString {
        if (!move->isChecked() && !click->isChecked() && !keyboard->isChecked()) {
            tabs->setCurrentIndex(2);
            return T("Select at least one event to record.", "Выберите хотя бы один тип событий для записи.",
                     "Wählen Sie mindestens eine Ereignisart für die Aufnahme.");
        }
        HotkeyOptions keys;
        QSet<QString> assigned;
        for (const auto& binding : AppSettingsStore::loadHotkeyBindings()) {
            if (binding.enabled) assigned.insert(binding.hotkey.toCaseFolded());
        }
        int i = 0;
        for (auto key : keyFields) {
            auto* field = fields.at(i++);
            const QString value = portableKey(field);
            const bool invalid = field->keySequence().count() > 1 ||
                                 (value.isEmpty() && key == &HotkeyOptions::emergencyStop);
            if (invalid || (!value.isEmpty() && assigned.contains(value.toCaseFolded()))) {
                tabs->setCurrentIndex(1);
                field->setFocus();
                return invalid ? invalidKey() : duplicateKey(value);
            }
            assigned.insert(value.toCaseFolded());
            keys.*key = value;
        }
        options.hotkeys = keys;
        options.showStatusWindow = status->isChecked();
        options.shortIndex = compact->isChecked();
        options.enableLog = log->isChecked();
        options.autoLoadLastFile = reopen->isChecked();
        options.checkUpdatesOnStartup = updates->isChecked();
        options.theme = static_cast<UiTheme>(themeBox->currentData().toInt());
        options.minimizeToTray = minTray->isChecked();
        options.autoStart = autoRun->isChecked();
        options.showVisualOverlay = visOverlay->isChecked();
        options.defaultDelayMs = delay->value();
        options.record.spyMode = minimize->isChecked();
        options.record.spyAutoSave = spySave->isChecked();
        options.record.recordMouseMove = move->isChecked();
        options.record.recordMouseClick = click->isChecked();
        options.record.recordKeyboard = keyboard->isChecked();
        options.record.startDelaySeconds = countdown->value();
        options.record.mergeConsecutiveMoves = optimize->isChecked();
        options.record.optimizeDistancePx = distance->value();
        options.record.optimizeMinDelayMs = duration->value();
        return {};
    });
}

namespace {

QLineEdit* addScriptField(QFormLayout* form, const QString& initial) {
    auto* path = new QLineEdit(QDir::toNativeSeparators(initial));
    path->setPlaceholderText(T("Select a trusted .oamk file", "Выберите доверенный файл .oamk",
                               "Vertrauenswürdige .oamk-Datei auswählen"));
    auto* browse = new QPushButton(L("dlg.compile.browse"));
    browse->setAutoDefault(false);
    auto* row = new QHBoxLayout;
    row->addWidget(path, 1);
    row->addWidget(browse);
    form->addRow(scriptLabel(), row);
    QObject::connect(browse, &QPushButton::clicked, path, [path] {
        const auto file = QFileDialog::getOpenFileName(path, scriptLabel(), path->text(), "OpenAMK (*.oamk)");
        if (!file.isEmpty()) path->setText(QDir::toNativeSeparators(file));
    });
    return path;
}

QString checkPath(QLineEdit* field, QString& path) {
    const QFileInfo file(field->text().trimmed());
    if (!file.isFile() || !file.isReadable() || file.suffix().compare("oamk", Qt::CaseInsensitive) != 0) {
        field->setFocus();
        return T("Select an existing .oamk file.", "Выберите существующий файл .oamk.",
                 "Wählen Sie eine vorhandene .oamk-Datei.");
    }
    path = file.absoluteFilePath();
    return {};
}

bool editBinding(QWidget* parent, HotkeyBinding& binding) {
    SettingsDialog dialog(parent, L("dlg.hotkey.title"));
    auto* form = new QFormLayout;
    dialog.layoutBox->addLayout(form);
    auto* key = shortcut(binding.hotkey);
    auto* description = new QLineEdit(binding.description);
    form->addRow(hotkeyLabel(), key);
    auto* path = addScriptField(form, binding.scriptPath);
    form->addRow(descriptionLabel(), description);
    auto* enabled = check(enabledLabel(), binding.enabled);
    form->addRow(enabled);
    return dialog.run([&]() -> QString {
        if (key->keySequence().count() != 1 || portableKey(key).isEmpty()) return invalidKey();
        const auto error = checkPath(path, binding.scriptPath);
        if (!error.isEmpty()) return error;
        binding.hotkey = portableKey(key);
        binding.description = description->text().trimmed();
        binding.enabled = enabled->isChecked();
        return {};
    });
}

QString dayName(int index) {
    const QLocale locale(languageCode(Localization::instance().currentLanguage()));
    return locale.standaloneDayName(index + 1, QLocale::ShortFormat);
}

QString selectedDays(int mask) {
    if (mask == 0x7f) return T("Every day", "Ежедневно", "Jeden Tag");
    if (mask == 0x1f) return T("Weekdays", "По будням", "Mo–Fr");
    if (mask == 0x60) return T("Weekends", "По выходным", "Sa–So");
    QStringList days;
    for (int i = 0; i < 7; ++i) if (mask & (1 << i)) days << dayName(i);
    return days.join(", ");
}

bool editTask(QWidget* parent, ScheduledTask& task) {
    SettingsDialog dialog(parent, L("dlg.sched.title"));
    auto* form = new QFormLayout;
    dialog.layoutBox->addLayout(form);
    auto* name = new QLineEdit(task.name);
    name->setPlaceholderText(T("Defaults to file name", "По умолчанию — имя файла", "Standardmäßig der Dateiname"));
    form->addRow(taskLabel(), name);
    auto* path = addScriptField(form, task.scriptPath);
    auto* date=new QDateEdit(task.startDate.isValid()?task.startDate:QDate::currentDate());
    date->setCalendarPopup(true);
    form->addRow(T("Start date","Дата начала","Startdatum"),date);
    auto* recurrence=new QComboBox;
    recurrence->addItem(T("Selected weekdays","По дням недели","Wochentage"),"weekdays");
    recurrence->addItem(T("Once","Однократно","Einmal"),"once");
    recurrence->addItem(T("Day","Ежедневно","Täglich"),"day");
    recurrence->addItem(T("Week","Еженедельно","Wöchentlich"),"week");
    recurrence->addItem(T("Month","Ежемесячно","Monatlich"),"month");
    recurrence->addItem(T("Custom interval","Свой интервал","Eigenes Intervall"),"custom");
    recurrence->addItem(T("Computer idle","Простой компьютера","Computer inaktiv"),"idle");
    recurrence->setCurrentIndex(recurrence->findData(task.recurrence));
    auto* time = new QTimeEdit(task.triggerTime);
    time->setDisplayFormat("HH:mm");
    form->addRow(timeLabel(), time);
    form->addRow(T("Every","Периодичность","Häufigkeit"),recurrence);
    auto* days = new QHBoxLayout;
    QVector<QCheckBox*> day;
    for (int i = 0; i < 7; ++i) {
        day.append(check(dayName(i), (task.daysMask & (1 << i)) != 0));
        days->addWidget(day.last());
    }
    form->addRow(daysLabel(), days);
    auto* interval = number(task.repeatMinutes, 0, 525600, mins());
    interval->setSpecialValueText(once());
    form->addRow(repeatLabel(), interval);
    auto* limit=number(task.runLimit,0,1000000);
    limit->setSpecialValueText(T("Unlimited","Без ограничения","Unbegrenzt"));
    form->addRow(T("Number of runs","Число запусков","Anzahl"),limit);
    auto sync=[=]{
        const auto mode=recurrence->currentData().toString();
        bool periodic=mode=="custom" || mode=="idle";
        for(auto* box:day)box->setEnabled(mode=="weekdays");
        interval->setEnabled(periodic || mode=="weekdays");
        interval->setMinimum(periodic?1:0);
        interval->setSpecialValueText(periodic?QString():once());
        limit->setEnabled(mode!="once");
    };
    QObject::connect(recurrence,&QComboBox::currentIndexChanged,&dialog,sync);
    sync();
    auto* enabled = check(enabledLabel(), task.enabled);
    form->addRow(enabled);
    dialog.layoutBox->addWidget(note(T(
        "Keep OpenAMK open. Idle runs once per idle period. Interval is in minutes.",
        "Оставьте OpenAMK открытым. При простое задача срабатывает один раз за период бездействия. Интервал задаётся в минутах.",
        "OpenAMK geöffnet lassen. Ein Start je Leerlaufphase. Intervall in Minuten.")));
    return dialog.run([&]() -> QString {
        int mask = 0;
        for (int i = 0; i < 7; ++i) if (day.at(i)->isChecked()) mask |= 1 << i;
        if (!mask && recurrence->currentData()=="weekdays") return T("Select a day.", "Выберите день недели.", "Wählen Sie einen Wochentag.");
        const auto error = checkPath(path, task.scriptPath);
        if (!error.isEmpty()) return error;
        task.name = name->text().trimmed();
        if (task.name.isEmpty()) task.name = QFileInfo(task.scriptPath).completeBaseName();
        const QTime at(time->time().hour(),time->time().minute());
        const auto mode=recurrence->currentData().toString();
        if(mode.isEmpty())return T("Select schedule","Выберите периодичность","Zeitplan wählen");
        if(task.startDate!=date->date() || task.triggerTime!=at || task.recurrence!=mode ||
            task.repeatMinutes!=interval->value() || mask!=task.daysMask)task.runCount=0;
        task.runLimit=limit->value();task.startDate=date->date();task.recurrence=mode;
        task.triggerTime=at;
        task.daysMask = mask;
        task.repeatMinutes = interval->value();
        task.enabled = enabled->isChecked();
        return {};
    });
}

QString validateItems(const QVector<HotkeyBinding>& entries) {
    const auto hotkeys = AppSettingsStore::load().hotkeys;
    QSet<QString> assigned;
    for (auto key : keyFields) assigned.insert((hotkeys.*key).toCaseFolded());
    for (const auto& entry : entries) {
        if (!entry.enabled) continue;
        const QString key = entry.hotkey.toCaseFolded();
        if (key.isEmpty()) return invalidKey();
        if (assigned.contains(key)) return duplicateKey(entry.hotkey);
        assigned.insert(key);
    }
    return {};
}

QString validateItems(const QVector<ScheduledTask>&) { return {}; }
QString validateItems(const QVector<EventTrigger>&) { return {}; }

bool editTrigger(QWidget* parent, EventTrigger& tr) {
    SettingsDialog dialog(parent, T("Event Trigger", "Триггер события", "Ereignisauslöser"));
    auto* form = new QFormLayout;
    dialog.layoutBox->addLayout(form);
    auto* name = new QLineEdit(tr.name);
    name->setPlaceholderText(T("Defaults to file name", "По умолчанию — имя файла", "Standardmäßig der Dateiname"));
    form->addRow(T("Name", "Название", "Name"), name);
    auto* kind = new QComboBox;
    kind->addItem(T("Window appeared", "Появление окна", "Fenster erschienen"), "window");
    kind->addItem(T("File / folder changed", "Изменение файла / папки", "Datei / Ordner geändert"), "file");
    kind->addItem(T("Clipboard changed", "Изменение буфера обмена", "Zwischenablage geändert"), "clipboard");
    kind->addItem(T("System idle", "Простой системы", "System inaktiv"), "idle");
    kind->setCurrentIndex(qMax(0, kind->findData(tr.kind)));
    form->addRow(T("Event type", "Тип события", "Ereignistyp"), kind);

    auto* targetEdit = new QLineEdit(tr.target);
    auto* browseTarget = new QPushButton(L("dlg.compile.browse"));
    browseTarget->setAutoDefault(false);
    auto* browseFolder = new QPushButton(T("Folder…", "Папка…", "Ordner…"));
    browseFolder->setObjectName(QStringLiteral("browseFolderBtn"));
    browseFolder->setAutoDefault(false);
    auto* targetRow = new QHBoxLayout;
    targetRow->addWidget(targetEdit, 1);
    targetRow->addWidget(browseTarget);
    targetRow->addWidget(browseFolder);
    form->addRow(T("Target (title / path / text)", "Цель (окно / путь / текст)", "Ziel (Fenster / Pfad / Text)"), targetRow);
    QObject::connect(browseTarget, &QPushButton::clicked, &dialog, [targetEdit] {
        const QString f = QFileDialog::getOpenFileName(targetEdit, T("Select file", "Выберите файл", "Datei wählen"), targetEdit->text());
        if (!f.isEmpty()) targetEdit->setText(QDir::toNativeSeparators(f));
    });
    QObject::connect(browseFolder, &QPushButton::clicked, &dialog, [targetEdit] {
        const QString dir = QFileDialog::getExistingDirectory(targetEdit, T("Select folder", "Выберите папку", "Ordner wählen"), targetEdit->text());
        if (!dir.isEmpty()) targetEdit->setText(QDir::toNativeSeparators(dir));
    });
    auto* regexBox = check(T("Use regular expression", "Использовать регулярное выражение", "Regulären Ausdruck verwenden"), tr.useRegex);
    form->addRow(regexBox);
    auto* idleSpin = number(tr.idleSeconds, 5, 86400, sec());
    form->addRow(T("Idle threshold", "Время простоя", "Leerlaufzeit"), idleSpin);
    auto* cooldownSpin = number(tr.cooldownSec, 0, 86400, sec());
    form->addRow(T("Cooldown", "Пауза между срабатываниями", "Abklingzeit"), cooldownSpin);
    auto* path = addScriptField(form, tr.scriptPath);
    auto* enabled = check(enabledLabel(), tr.enabled);
    form->addRow(enabled);

    auto syncFields = [=] {
        const QString k = kind->currentData().toString();
        const bool isIdle = (k == QLatin1String("idle"));
        const bool isFile = (k == QLatin1String("file"));
        targetEdit->setEnabled(!isIdle);
        browseTarget->setVisible(isFile);
        browseFolder->setVisible(isFile);
        regexBox->setEnabled(!isIdle && !isFile);
        idleSpin->setEnabled(isIdle);
    };
    QObject::connect(kind, &QComboBox::currentIndexChanged, &dialog, syncFields);
    syncFields();

    return dialog.run([&]() -> QString {
        const QString k = kind->currentData().toString();
        const QString targetText = targetEdit->text().trimmed();
        if (k == QLatin1String("file") && targetText.isEmpty()) {
            return T("Specify a file or folder path to watch.", "Укажите путь к файлу или папке.", "Datei- oder Ordnerpfad angeben.");
        }
        if (k == QLatin1String("window") && targetText.isEmpty()) {
            return T("Specify a window title pattern.", "Укажите заголовок окна.", "Fenstertitel angeben.");
        }
        if (regexBox->isEnabled() && regexBox->isChecked() && !targetText.isEmpty()) {
            const QRegularExpression rx(targetText);
            if (!rx.isValid()) {
                targetEdit->setFocus();
                return T("Invalid regular expression: %1", "Некорректное регулярное выражение: %1",
                         "Ungültiger regulärer Ausdruck: %1").arg(rx.errorString());
            }
        }
        const auto err = checkPath(path, tr.scriptPath);
        if (!err.isEmpty()) return err;
        tr.name = name->text().trimmed();
        if (tr.name.isEmpty()) tr.name = QFileInfo(tr.scriptPath).completeBaseName();
        tr.kind = k;
        tr.target = targetText;
        tr.useRegex = regexBox->isChecked();
        tr.idleSeconds = idleSpin->value();
        tr.cooldownSec = cooldownSpin->value();
        tr.enabled = enabled->isChecked();
        return {};
    });
}

template<class Item, class Columns>
bool editTable(QWidget* parent, const QString& title, const QStringList& headers,
               QVector<Item>& values, Columns columns, bool (*edit)(QWidget*, Item&)) {
    SettingsDialog dialog(parent, title);
    dialog.resize(780, 400);
    auto entries = values;
    auto* buttons = new QHBoxLayout;
    auto* add = new QPushButton(L("dlg.common.add"));
    auto* change = new QPushButton(T("Edit", "Изменить", "Bearbeiten"));
    auto* remove = new QPushButton(L("dlg.common.remove"));
    for (auto* b : {add, change, remove}) {
        b->setAutoDefault(false);
        buttons->addWidget(b);
    }
    buttons->addStretch();
    auto* table = new QTableWidget(0, static_cast<int>(headers.size()) + 2);
    table->setHorizontalHeaderLabels(QStringList{enabledLabel()} + headers + QStringList{scriptLabel()});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(21);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setTextElideMode(Qt::ElideMiddle);
    dialog.layoutBox->addWidget(table, 1);
    auto* empty = note(T("Click Add to select a script.", "Нажмите «Добавить», чтобы выбрать сценарий.",
                         "Klicken Sie auf „Hinzufügen“, um ein Skript auszuwählen."));
    dialog.layoutBox->addWidget(empty);
    dialog.layoutBox->addLayout(buttons);

    const auto select = [=] {
        const bool selected = table->currentRow() >= 0;
        change->setEnabled(selected);
        remove->setEnabled(selected);
    };
    const auto refresh = [&](int row) {
        QSignalBlocker block(table);
        table->setRowCount(static_cast<int>(entries.size()));
        for (int r = 0; r < table->rowCount(); ++r) {
            const auto& entry = entries.at(r);
            auto* active = new QTableWidgetItem;
            active->setCheckState(entry.enabled ? Qt::Checked : Qt::Unchecked);
            active->setToolTip(enabledLabel());
            table->setItem(r, 0, active);
            QStringList texts = columns(entry);
            texts << QDir::toNativeSeparators(entry.scriptPath);
            int i = 1;
            for (const auto& text : std::as_const(texts)) {
                auto* cell = new QTableWidgetItem(text);
                cell->setToolTip(QStringLiteral("<qt>") + text.toHtmlEscaped() + QStringLiteral("</qt>"));
                table->setItem(r, i++, cell);
            }
        }
        empty->setVisible(entries.isEmpty());
        if (!entries.isEmpty()) table->setCurrentCell(qMin(row, table->rowCount() - 1), 1);
        select();
    };
    QObject::connect(table, &QTableWidget::itemSelectionChanged, &dialog, select);
    QObject::connect(table, &QTableWidget::itemChanged, &dialog, [&](QTableWidgetItem* item) {
        if (item->column() == 0) entries[item->row()].enabled = item->checkState() == Qt::Checked;
    });
    QObject::connect(add, &QPushButton::clicked, &dialog, [&] {
        Item entry;
        if (edit(&dialog, entry)) {
            entries.append(entry);
            refresh(static_cast<int>(entries.size()) - 1);
        }
    });
    QObject::connect(change, &QPushButton::clicked, &dialog, [&] {
        const int row = table->currentRow();
        if (row >= 0 && edit(&dialog, entries[row])) refresh(row);
    });
    QObject::connect(table, &QTableWidget::cellDoubleClicked, &dialog, [=](int, int column) {
        if (column != 0) change->click();
    });
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        const int row = table->currentRow();
        if (row < 0) return;
        entries.removeAt(row);
        refresh(row);
    });

    refresh(0);
    for (int i = 1; i < table->columnCount() - 1; ++i) {
        table->resizeColumnToContents(i);
        table->setColumnWidth(i, qBound(96, table->columnWidth(i), 180));
    }
    if (!dialog.run([&] { return validateItems(entries); })) return false;
    values = std::move(entries);
    return true;
}

} // namespace

bool editBindings(QWidget* parent, QVector<HotkeyBinding>& bindings) {
    return editTable(parent, L("dlg.hotkey.title"), { hotkeyLabel(), descriptionLabel() }, bindings,
                     [](const HotkeyBinding& b) { return QStringList{b.hotkey, b.description}; }, editBinding);
}

bool editTasks(QWidget* parent, QVector<ScheduledTask>& tasks) {
    return editTable(parent, L("dlg.sched.title"), { taskLabel(), timeLabel(), T("Date","Дата","Datum"), repeatLabel(), T("Runs","Запуски","Starts") }, tasks,
                     [](const ScheduledTask& t) {
        auto mode=t.recurrence=="weekdays"?selectedDays(t.daysMask):t.recurrence;
        if(t.recurrence=="once") mode=T("Once","Однократно","Einmal");
        if(t.recurrence=="day") mode=T("Daily","Ежедневно","Täglich");
        if(t.recurrence=="week") mode=T("Weekly","Еженедельно","Wöchentlich");
        if(t.recurrence=="month") mode=T("Monthly","Ежемесячно","Monatlich");
        if(t.recurrence=="custom") mode=T("Interval","Интервал","Intervall");
        if(t.recurrence=="idle") mode=T("Idle","Простой","Inaktiv");
        if(t.repeatMinutes && (t.recurrence=="weekdays" || t.recurrence=="custom" || t.recurrence=="idle"))
            mode+=" "+QString::number(t.repeatMinutes)+mins();
        return QStringList{t.name,t.triggerTime.toString("HH:mm"),t.startDate.toString("dd.MM.yyyy"),mode,
            QString::number(t.runCount)+"/"+(t.runLimit?QString::number(t.runLimit):QString("∞"))};
    }, editTask);
}

bool editEventTriggers(QWidget* parent, QVector<EventTrigger>& triggers) {
    return editTable(parent, T("Event Triggers", "Триггеры событий", "Ereignisauslöser"),
                     { T("Name", "Название", "Name"), T("Event", "Событие", "Ereignis"), T("Target", "Цель", "Ziel") },
                     triggers,
                     [](const EventTrigger& tr) {
        QString k = tr.kind;
        if (tr.kind == QLatin1String("window")) k = T("Window", "Окно", "Fenster");
        else if (tr.kind == QLatin1String("file")) k = T("File", "Файл", "Datei");
        else if (tr.kind == QLatin1String("clipboard")) k = T("Clipboard", "Буфер", "Zwischenablage");
        else if (tr.kind == QLatin1String("idle")) k = T("Idle %1s", "Простой %1с", "Inaktiv %1s").arg(tr.idleSeconds);
        return QStringList{tr.name, k, tr.kind == QLatin1String("idle") ? QStringLiteral("—") : tr.target};
    }, editTrigger);
}

void editSecrets(QWidget* parent) {
    QDialog dlg(parent);
    dlg.setWindowTitle(T("Secrets Manager", "Хранилище секретов", "Geheimnisverwaltung"));
    dlg.resize(520, 340);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addWidget(note(T(
        "Secrets are encrypted by your OS keychain/DPAPI. Reference them in scripts as ${SECRET:name}.",
        "Секреты шифруются средствами ОС (DPAPI / Keychain). В сценариях используйте ${SECRET:имя}.",
        "Geheimnisse werden vom Betriebssystem verschlüsselt. Im Skript als ${SECRET:name} verwenden.")));

    auto* tbl = new QTableWidget(0, 2);
    tbl->setHorizontalHeaderLabels({T("Secret name", "Имя секрета", "Geheimnisname"),
                                    T("Placeholder", "Подстановка", "Platzhalter")});
    tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
    tbl->setSelectionMode(QAbstractItemView::SingleSelection);
    tbl->verticalHeader()->hide();
    tbl->horizontalHeader()->setStretchLastSection(true);
    lay->addWidget(tbl, 1);

    auto* btnRow = new QHBoxLayout;
    auto* addBtn = new QPushButton(L("dlg.common.add"));
    auto* editBtn = new QPushButton(T("Edit", "Изменить", "Bearbeiten"));
    auto* copyBtn = new QPushButton(T("Copy ${SECRET:...}", "Копировать ${SECRET:...}", "${SECRET:...} kopieren"));
    auto* delBtn = new QPushButton(L("dlg.common.remove"));
    auto* closeBtn = new QPushButton(L("dlg.common.close"));
    for (auto* b : {addBtn, editBtn, copyBtn, delBtn, closeBtn}) b->setAutoDefault(false);
    btnRow->addWidget(addBtn);
    btnRow->addWidget(editBtn);
    btnRow->addWidget(copyBtn);
    btnRow->addWidget(delBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    lay->addLayout(btnRow);

    auto refresh = [&] {
        const QStringList names = SecretsStore::listNames();
        tbl->setRowCount(int(names.size()));
        for (int i = 0; i < names.size(); ++i) {
            tbl->setItem(i, 0, new QTableWidgetItem(names.at(i)));
            tbl->setItem(i, 1, new QTableWidgetItem(QStringLiteral("${SECRET:%1}").arg(names.at(i))));
        }
        const bool hasSel = tbl->currentRow() >= 0;
        editBtn->setEnabled(hasSel);
        copyBtn->setEnabled(hasSel);
        delBtn->setEnabled(hasSel);
    };
    QObject::connect(tbl, &QTableWidget::itemSelectionChanged, &dlg, [&] {
        const bool hasSel = tbl->currentRow() >= 0;
        editBtn->setEnabled(hasSel);
        copyBtn->setEnabled(hasSel);
        delBtn->setEnabled(hasSel);
    });

    auto promptSecret = [&](const QString& initialName) {
        SettingsDialog box(&dlg, initialName.isEmpty()
            ? T("Add Secret", "Новый секрет", "Geheimnis hinzufügen")
            : T("Edit Secret", "Изменить секрет", "Geheimnis bearbeiten"));
        auto* f = new QFormLayout;
        box.layoutBox->addLayout(f);
        auto* nameEdit = new QLineEdit(initialName);
        nameEdit->setReadOnly(!initialName.isEmpty());
        nameEdit->setPlaceholderText(QStringLiteral("tg_token"));
        auto* valEdit = new QLineEdit(initialName.isEmpty() ? QString() : SecretsStore::get(initialName).value_or(QString()));
        valEdit->setEchoMode(QLineEdit::Password);
        auto* showChk = check(T("Show value", "Показать значение", "Wert anzeigen"), false);
        QObject::connect(showChk, &QCheckBox::toggled, &box, [valEdit](bool on) {
            valEdit->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        });
        f->addRow(T("Name", "Имя", "Name"), nameEdit);
        f->addRow(T("Value", "Значение", "Wert"), valEdit);
        f->addRow(showChk);
        if (box.run([&]() -> QString {
                const QString n = nameEdit->text().trimmed();
                if (!SecretsStore::isValidName(n)) {
                    return T("Use letters, digits, _, -, . (1..64 chars).",
                             "Допустимы латинские буквы, цифры, _, -, . (1..64 симв.).",
                             "Nur Buchstaben, Ziffern, _, -, . (1..64 Zeichen).");
                }
                QString err;
                if (!SecretsStore::set(n, valEdit->text(), &err)) return err.isEmpty() ? QStringLiteral("Failed to store secret") : err;
                return {};
            })) {
            refresh();
        }
    };

    QObject::connect(addBtn, &QPushButton::clicked, &dlg, [&] { promptSecret({}); });
    QObject::connect(editBtn, &QPushButton::clicked, &dlg, [&] {
        if (tbl->currentRow() >= 0) promptSecret(tbl->item(tbl->currentRow(), 0)->text());
    });
    QObject::connect(tbl, &QTableWidget::cellDoubleClicked, &dlg, [&](int r, int) {
        if (r >= 0) promptSecret(tbl->item(r, 0)->text());
    });
    QObject::connect(copyBtn, &QPushButton::clicked, &dlg, [&] {
        if (tbl->currentRow() < 0) return;
        if (auto* cb = QGuiApplication::clipboard()) {
            cb->setText(tbl->item(tbl->currentRow(), 1)->text());
        }
    });
    QObject::connect(delBtn, &QPushButton::clicked, &dlg, [&] {
        if (tbl->currentRow() < 0) return;
        SecretsStore::remove(tbl->item(tbl->currentRow(), 0)->text());
        refresh();
    });
    QObject::connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    refresh();
    dlg.exec();
}

namespace {

class AutomationDialog : public QDialog {
public:
    QWidget* fields = new QWidget;
    QFormLayout* form = new QFormLayout(fields);
    QSpinBox* count = number(10, 0, 10000000);
    QSpinBox* duration = number(0, 0, 86400, sec());
    QSpinBox* interval = number(100, 5, 3600000, ms());
    QSpinBox* countdown = number(2, 0, 600, sec());
    QLabel* status = note(L("app.ready"));
    QPushButton* start = new QPushButton(L("dlg.clicker.start"));
    QPushButton* stop = new QPushButton(L("dlg.clicker.stop"));

    AutomationDialog(QWidget* parent, const QString& title, bool dry, const HotkeyOptions& hotkeys) : QDialog(parent) {
        setWindowTitle(title);
        setProperty("automationTool", true);
        setWindowFlag(Qt::WindowContextHelpButtonHint, false);
        setMinimumWidth(420);
        start->setObjectName("toolStartBtn");
        stop->setObjectName("toolStopBtn");
        if (!hotkeys.startPlay.isEmpty())
            start->setText(QStringLiteral("%1 (%2)").arg(L("dlg.clicker.start"), hotkeys.startPlay));
        if (!hotkeys.stopPlay.isEmpty())
            stop->setText(QStringLiteral("%1 (%2)").arg(L("dlg.clicker.stop"), hotkeys.stopPlay));
        auto* layout = new QVBoxLayout(this);
        layout->setSpacing(10);
        layout->addWidget(note(dry ? T("Simulation. No input will be sent.", "Пробный режим. Ввод не отправляется.",
                                       "Simulation. Es werden keine Eingaben gesendet.")
                                   : T("Live input. Switch to the target window during the countdown.",
                                       "Реальный ввод. Переключитесь в нужное окно во время отсчёта.",
                                       "Echte Eingaben. Wechseln Sie während des Countdowns zum Zielfenster.")));
        form->setContentsMargins(0, 0, 0, 0);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setVerticalSpacing(9);
        layout->addWidget(fields);
        layout->addWidget(status);
        auto* buttons = new QHBoxLayout;
        auto* close = new QPushButton(L("dlg.common.close"));
        for (auto* b : {start, stop, close}) b->setAutoDefault(false);
        buttons->addWidget(start);
        buttons->addWidget(stop);
        buttons->addStretch();
        buttons->addWidget(close);
        layout->addLayout(buttons);
        stop->setEnabled(false);
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
    }

    template<class Worker, class Config>
    void run(Worker& worker, Config config) {
        const QString noLimit = T("No limit", "Без ограничения", "Unbegrenzt");
        count->setSpecialValueText(noLimit);
        duration->setSpecialValueText(noLimit);
        form->addRow(T("Interval", "Интервал", "Intervall"), interval);
        form->addRow(T("Repetitions", "Повторения", "Wiederholungen"), count);
        form->addRow(T("Time limit", "Ограничение по времени", "Zeitlimit"), duration);
        form->addRow(T("Start delay", "Задержка старта", "Startverzögerung"), countdown);
        connect(start, &QPushButton::clicked, this, [this, &worker, config] {
            auto cfg = config();
            cfg.durationSeconds = duration->value();
            cfg.intervalMs = interval->value();
            cfg.startDelaySeconds = countdown->value();
            fields->setEnabled(false);
            start->setEnabled(false);
            stop->setEnabled(true);
            status->setText(L("msg.playing"));
            worker.start(cfg);
        });
        connect(stop, &QPushButton::clicked, &worker, &Worker::stop);
        connect(&worker, &Worker::statusUpdated, status, &QLabel::setText);
        connect(&worker, &Worker::finished, this, [this] {
            fields->setEnabled(true);
            start->setEnabled(true);
            stop->setEnabled(false);
        });
        exec();
        worker.stop();
    }
};

} // namespace

void showClicker(QWidget* parent, PlatformBackend platform, const HotkeyOptions& hotkeys) {
    AutomationDialog dialog(parent, L("dlg.clicker.title"), platform.isDryRun, hotkeys);
    MouseClickerWorker worker(platform);
    auto* button = new QComboBox;
    button->addItems({ T("Left", "Левая", "Links"), T("Right", "Правая", "Rechts"),
                       T("Middle", "Средняя", "Mitte") });
    dialog.form->addRow(L("dlg.search_pic.button"), button);
    auto* twice = check(T("Double click", "Двойной щелчок", "Doppelklick"));
    dialog.form->addRow(twice);

    auto* fixed = new QGroupBox(T("Fixed position", "Фиксированная точка", "Feste Position"));
    fixed->setCheckable(true);
    fixed->setChecked(false);
    auto* row = new QHBoxLayout(fixed);
    auto* x = number(0, -100000, 100000);
    auto* y = number(0, -100000, 100000);
    auto* capture = new QPushButton(L("dlg.clicker.capture_pos"));
    capture->setAutoDefault(false);
    row->addWidget(new QLabel("X"));
    row->addWidget(x);
    row->addWidget(new QLabel("Y"));
    row->addWidget(y);
    row->addWidget(capture);
    dialog.form->addRow(fixed);
    QTimer captureTimer;
    captureTimer.setInterval(1000);
    captureTimer.setTimerType(Qt::PreciseTimer);
    int left = 0;
    const auto captureStatus = [&] {
        dialog.status->setText(T("Move the pointer to the target. Capturing in %1 s",
                                 "Наведите мышь на точку. Захват через %1 с",
                                 "Zeiger auf das Ziel bewegen. Erfassung in %1 s").arg(left));
    };
    QObject::connect(capture, &QPushButton::clicked, &dialog, [&] {
        dialog.fields->setEnabled(false);
        dialog.start->setEnabled(false);
        left = 3;
        captureStatus();
        captureTimer.start();
    });
    QObject::connect(&captureTimer, &QTimer::timeout, &dialog, [&] {
        if (--left > 0) {
            captureStatus();
            return;
        }
        captureTimer.stop();
        const QPoint pos = platform.isDryRun || !platform.input ? QCursor::pos() : platform.input->cursorPos();
        x->setValue(pos.x());
        y->setValue(pos.y());
        dialog.fields->setEnabled(true);
        dialog.start->setEnabled(true);
        dialog.status->setText(T("Position saved: %1, %2", "Точка сохранена: %1, %2",
                                 "Position gespeichert: %1, %2").arg(pos.x()).arg(pos.y()));
    });
    dialog.run(worker, [&] {
        MouseClickerConfig config;
        config.button = static_cast<MouseButton>(button->currentIndex());
        config.doubleClick = twice->isChecked();
        config.useFixedPosition = fixed->isChecked();
        config.fixedPos = QPoint(x->value(), y->value());
        config.clickCount = dialog.count->value();
        return config;
    });
}

void showPresser(QWidget* parent, PlatformBackend platform, const HotkeyOptions& hotkeys) {
    AutomationDialog dialog(parent, L("dlg.presser.title"), platform.isDryRun, hotkeys);
    KeyPresserWorker worker(platform);
    auto* key = new QComboBox;
    key->addItems({"Space", "Enter", "Tab", "Backspace", "Delete", "Insert",
                   "Home", "End", "PageUp", "PageDown", "Left", "Right", "Up", "Down"});
    for (QChar c : QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")) key->addItem(QString(c));
    for (int i = 1; i <= 12; ++i) key->addItem(QStringLiteral("F%1").arg(i));
    dialog.form->addRow(T("Key", "Клавиша", "Taste"), key);

    auto* modifiers = new QHBoxLayout;
    auto* alt = check("Alt");
    auto* ctrl = check("Ctrl");
    auto* shift = check("Shift");
    for (auto* b : {alt, ctrl, shift}) modifiers->addWidget(b);
    modifiers->addStretch();
    dialog.form->addRow(T("Modifiers", "Модификаторы", "Modifikatoren"), modifiers);
    auto* hold = check(L("dlg.presser.hold"));
    dialog.form->addRow(hold);
    dialog.interval->setMinimum(10);
    QObject::connect(hold, &QCheckBox::toggled, dialog.interval, &QWidget::setDisabled);
    QObject::connect(hold, &QCheckBox::toggled, dialog.count, &QWidget::setDisabled);
    dialog.run(worker, [&] {
        KeyPresserConfig config;
        config.keyName = key->currentText();
        config.alt = alt->isChecked();
        config.ctrl = ctrl->isChecked();
        config.shift = shift->isChecked();
        config.holdDown = hold->isChecked();
        config.pressCount = dialog.count->value();
        return config;
    });
}

} // namespace openamk

#include "gui/MainWindow.hpp"
#include "gui/DebugOverlay.hpp"
#include "gui/Dialogs.hpp"
#include "gui/Icons.hpp"
#include "gui/Picture.hpp"
#include "gui/ToolsDialogs.hpp"
#include "gui/Transfer.hpp"
#include "core/Localization.hpp"
#include "core/Packager.hpp"
#include "core/PlatformDryRun.hpp"
#include "core/RecordText.hpp"
#include <QDesktopServices>
#include <QProcess>
#include <QScopedValueRollback>
#include <QUrl>
#include <QtWidgets>
#include "gui/StepOutline.hpp"

namespace openamk {
using A = ActionType;
namespace {
struct Group { QString title; Icon icon; QVector<A> types; };

QVector<Group> categories() {
    return {
        {L("cat.mouse"), Icon::Mouse, {A::MouseClick, A::MouseDoubleClick, A::MouseMove, A::MouseScroll, A::MouseDown, A::MouseUp,
            A::MouseMoveRelative, A::MouseDrag, A::MouseMoveRandom, A::MouseMoveSmooth, A::GetCursorPos}},
        {L("cat.keyboard"), Icon::Keys, {A::KeyPress, A::TypeText, A::KeyDown, A::KeyUp, A::PasteText}},
        {T("Image / Smart Click", "Картинка / Умный клик", "Bild / Smart-Klick"), Icon::Eye,
            {A::SearchPicture, A::IfPictureExists, A::ReadScreenText, A::IfTextOnScreen, A::ClickText,
             A::SearchPixelColor, A::GetPixelColor, A::IfPixelColor, A::SaveScreenshot}},
        {T("Windows", "Окна", "Fenster"), Icon::Window, {A::SwitchToWindow, A::WaitForWindow, A::CloseWindow,
            A::MinimizeWindow, A::MaximizeWindow, A::MoveResizeWindow, A::IfWindowExists,
            A::ClickUiElement, A::GetUiElementText, A::WaitUiElement}},
        {T("Files & CSV", "Файлы и CSV", "Dateien & CSV"), Icon::Folder, {A::OpenFileOrProgram, A::OpenWebsite,
            A::CopyFile, A::DeleteFile, A::IfFileExists, A::WriteFile, A::ReadFileToVar, A::FindFiles,
            A::WaitForFile, A::GetFileInfo, A::CsvReadCell, A::CsvReadColumn, A::CsvWriteCell}},
        {T("Conditions (If / Else)", "Условия (If / Else)", "Bedingungen (If / Else)"), Icon::Condition,
            {A::IfVariableEquals, A::IfVariableNotEquals, A::IfVariableGreater, A::IfVariableLess,
             A::IfStringContains, A::IfFileExists, A::IfWindowExists, A::IfPictureExists, A::IfTextOnScreen, A::IfPixelColor,
             A::Else, A::EndIf, A::Switch, A::Case, A::Default, A::EndSwitch,
             A::Try, A::Catch, A::EndTry}},
        {T("Variables & Math (XY)", "Переменные и формулы (XY)", "Variablen & Formeln (XY)"), Icon::Variable,
            {A::SetVariable, A::EvalExpression, A::AddVariable, A::SubVariable, A::MulVariable, A::DivVariable,
             A::RandomNumber, A::RemoveVariable, A::ArrayGet, A::ArraySet}},
        {T("Loops (For / While)", "Циклы (For / While)", "Schleifen (For / While)"), Icon::Loop,
            {A::ForLoop, A::ForEach, A::EndFor, A::WhileLoop, A::EndWhile, A::ExitLoop, A::ContinueLoop, A::Label, A::Goto}},
        {T("Functions (Text / Array / JSON)", "Функции (Строки / Массивы / JSON)", "Funktionen (Text / Array / JSON)"), Icon::Function,
            {A::StringUppercase, A::StringLowercase, A::StringRandom, A::StringReplace, A::StringSubstring,
             A::StringLength, A::StringRegexMatch, A::ArraySplit, A::ArrayJoin, A::JsonGet, A::JsonSet}},
        {T("Script", "Сценарий", "Skript"), Icon::Script,
            {A::Delay, A::Comment, A::MessageBox, A::Beep, A::SetClipboard, A::GetClipboard,
             A::RunCommand, A::HttpRequest, A::SendNotification, A::CallScript, A::GetScriptArgument,
             A::ExitScript, A::StopScript, A::PlayRecord}}
    };
}

const QString fileFilter = QStringLiteral("OpenAMK / AMaK (*.oamk *.amk)");

void showDonateDialog(QWidget* parent) {
    static const QString kWalletAddress = QStringLiteral("TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET");
    QDialog dialog(parent);
    dialog.setWindowTitle(L("help.donate_title"));
    dialog.setMinimumWidth(420);
    auto* layout = new QVBoxLayout(&dialog);
    layout->setSpacing(12);

    auto* message = new QLabel(L("help.donate_body"));
    message->setWordWrap(true);
    message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(message);

    auto* addressRow = new QHBoxLayout;
    auto* addressEdit = new QLineEdit(kWalletAddress);
    addressEdit->setReadOnly(true);
    const auto pal = themePalette();
    addressEdit->setStyleSheet(
        QStringLiteral("QLineEdit{background:%1;color:%2;border:1px solid %3;"
                       "border-radius:4px;padding:6px 8px;font-family:monospace;}")
            .arg(pal.surfaceAlt.name(), pal.textPrimary.name(), pal.border.name()));
    addressRow->addWidget(addressEdit, 1);

    auto* copyBtn = new QPushButton(L("help.donate_copy"));
    copyBtn->setAutoDefault(false);
    QObject::connect(copyBtn, &QPushButton::clicked, &dialog, [copyBtn, addressEdit] {
        if (auto* cb = QGuiApplication::clipboard()) cb->setText(kWalletAddress);
        addressEdit->selectAll();
        copyBtn->setText(L("help.donate_copied"));
        QTimer::singleShot(1800, copyBtn, [copyBtn] { copyBtn->setText(L("help.donate_copy")); });
    });
    addressRow->addWidget(copyBtn);
    layout->addLayout(addressRow);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    if (auto* closeBtn = buttons->button(QDialogButtonBox::Close)) {
        closeBtn->setText(T("Close", "Закрыть", "Schließen"));
    }
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);

    dialog.exec();
}
} // namespace

MainWindow::MainWindow(const QString& path, bool renderOnly)
    : native(renderOnly ? createDryRunPlatform() : createNativePlatform()), engine(createDryRunPlatform()) {
    options.language = Localization::instance().currentLanguage();
    setMinimumSize(640, 370);
    const bool wideLang = (options.language == Language::De || options.language == Language::Fr ||
                           options.language == Language::Es || options.language == Language::It);
    resize(QSize(wideLang ? 800 : 720, 420).boundedTo(screen()->availableGeometry().size() - QSize(40, 76)));
    history.clear(script);
    saved = ScriptIO::serializeToJson(script);
    tabs = {TabDocument{script, history, filename, saved, dirty, collapsed, -1}};
    activeTab = 0;
    buildUi();
    if (renderOnly) {
        setAttribute(Qt::WA_DontShowOnScreen);
        dry->setChecked(true);
        if (!path.isEmpty()) {
            Script doc;
            if (ScriptIO::loadFromFile(path,doc)) resetDocument(std::move(doc),path);
            else setProperty("renderError",true);
        }
        return;
    }
    setupTray();
    setupPlayback();
    setupUpdater();
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    if (auto* hints = QGuiApplication::styleHints()) {
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme) {
            if (options.theme != UiTheme::System) return;
            const bool wasDark = isDarkThemeActive();
            applyTheme(options.theme);
            if (isDarkThemeActive() != wasDark) {
                QTimer::singleShot(0, this, [this] { if (!busy()) buildUi(); });
            }
        });
    }
#endif
    if (!path.isEmpty()) load(path);
    else if (options.autoLoadLastFile && QFileInfo::exists(options.lastFilePath)) load(options.lastFilePath);
    if (native.isWayland) status->setText(L("msg.wayland_warn"));
}

MainWindow::~MainWindow() {
    recordCountdownTimer.stop();
    scheduler.stop();
    triggers.stop();
    native.hotkeys->unregisterAll();
    native.hotkeys->setCallback({});
    recording = false;
    if (native.recorder->isRecording()) native.recorder->stop();
    delete panel.data();
}

void MainWindow::buildUi() {
    const bool rebuilding = bar != nullptr;
    bool test = false, useCount = false, useTime = false, errors = true, bg = false, focus = true, poweroff = false, human = false, watchOnly = false;
    int times = 10, mins = 1, unitIdx = 1, rate = 100, row = -1, cJitter = 0, dJitter = 0;
    QString logs;
    if (rebuilding) {
        saveCurrentTabState();
        test = dry->isChecked(); useCount = countMode->isChecked(); useTime = timeMode->isChecked();
        times = count->value(); mins = minutes->value(); unitIdx = timeUnit ? timeUnit->currentIndex() : 1;
        rate = speed->value(); row = table->currentRow();
        errors = stopOnError->isChecked(); bg = background->isChecked(); focus = returnFocus->isChecked();
        poweroff = shutdownAfter && shutdownAfter->isChecked();
        human = humanizeMouse && humanizeMouse->isChecked();
        cJitter = clickJitter ? clickJitter->value() : 0;
        dJitter = delayJitter ? delayJitter->value() : 0;
        watchOnly = watchOnlyCheck && watchOnlyCheck->isChecked();
        logs = log->toPlainText();
        delete takeCentralWidget();
        removeToolBar(bar); delete bar;
        recBtn = nullptr; smartBtn = nullptr; newTabBtn = nullptr; tabBar = nullptr;
        varTable = nullptr; watchOnlyCheck = nullptr;
        smartAction = nullptr;
        stopRemainLabel = nullptr; stopRemainAction = nullptr;
        auto menus = menuBar()->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly);
        menuBar()->clear();
        for (auto* m : menus) m->deleteLater();
        mutating.clear(); selectionOnly.clear(); context.clear();
    }

    auto menu = [this](const char* name) { return menuBar()->addMenu(L(name)); };
    auto* file = menu("menu.file");
    auto* change = menu("menu.edit");
    auto* insertMenu = menu("menu.insert");
    auto* tools = menu("menu.tools");
    auto* lang = menu("menu.language");
    auto* help = menu("menu.help");

    bar = addToolBar("OpenAMK");
    bar->setMovable(false);
    bar->setIconSize(QSize(32, 32));

    auto add = [this](QMenu* m, const QString& text, auto fn, const QKeySequence& key = QKeySequence(), bool lock = true) {
        auto* a = m->addAction(text);
        if (!key.isEmpty()) a->setShortcut(key);
        if (lock) mutating << a;
        connect(a, &QAction::triggered, this, [this, fn, lock] { if (!lock || !busy()) fn(); });
        return a;
    };
    auto button = [this](QAction* a, Icon icon, const QString& label = {}) {
        a->setIcon(iconFor(icon));
        bar->addAction(a);
        auto* b = qobject_cast<QToolButton*>(bar->widgetForAction(a));
        if (!label.isEmpty() && b) {
            a->setIconText(label);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        }
        return b;
    };

    add(file, L("file.new"), [this] { if (canReplace()) resetDocument({}, {}); }, QKeySequence::New);
    add(file, T("New Tab", "Новая вкладка", "Neuer Tab"), [this] { newTab(); }, QKeySequence("Ctrl+T"));
    add(file, T("Close Tab", "Закрыть вкладку", "Tab schließen"), [this] { closeTab(activeTab); }, QKeySequence("Ctrl+W"));
    button(add(file, L("file.open"), [this] {
        const auto path = QFileDialog::getOpenFileName(this, L("file.open"), {}, fileFilter);
        if (!path.isEmpty()) load(path);
    }, QKeySequence::Open), Icon::Folder);
    auto* recent = file->addMenu(L("file.recent"));
    connect(recent, &QMenu::aboutToShow, this, [this, recent] {
        recent->clear();
        if (options.recentFiles.empty()) recent->addAction(L("file.recent_empty"))->setEnabled(false);
        for (const auto& path : options.recentFiles) {
            recent->addAction(QDir::toNativeSeparators(path), this, [this, path] { load(path); });
        }
    });
    button(add(file, L("file.save"), [this] { save(false); }, QKeySequence::Save), Icon::Save);
    add(file, L("file.save_as"), [this] { save(true); }, QKeySequence::SaveAs);
    file->addSeparator();
    add(file,T("Export AMK 109…","Экспорт AMK 109…","AMK 109 exportieren…"),[this] {
        auto path=QFileDialog::getSaveFileName(this,"AMK 109","Export.amk","AMaK (*.amk)");
        if (path.isEmpty()) return;
        if(!path.endsWith(".amk",Qt::CaseInsensitive)) path+=".amk";
        QString err;
        if (!ScriptIO::writeLegacy(path,script,&err)) showError(err);
    });
    file->addSeparator();
    add(file, T("Import steps…", "Импорт шагов…", "Schritte importieren…"), [this] {
        const auto rows = selected();
        const int pos = rows.isEmpty() ? int(script.actions.size()) : rows.last()+1;
        auto draft = script;
        if (importSteps(this, draft, pos)) commit(std::move(draft), pos);
    });
    add(file, T("Batch Import…", "Пакетный импорт…", "Stapelimport…"), [this] { batchImport(); });
    selectionOnly << add(file, T("Export selected steps…", "Экспорт выделенных шагов…",
                                "Ausgewählte Schritte exportieren…"), [this] {
        exportSteps(this, script, selected());
    });
    exportPicAct = add(file, T("Export Picture…", "Экспорт картинки…", "Bild exportieren…"), [this] { exportPicture(); });
    add(file, T("Import recording (.txt)…", "Импорт записи (.txt)…", "Aufnahme importieren (.txt)…"), [this] { importText(); });
    exportRecord = add(file, T("Export recording (.txt)…", "Экспорт записи (.txt)…", "Aufnahme exportieren (.txt)…"), [this] { exportText(); });
#if defined(Q_OS_WIN)
    const QString compileLabel = L("file.compile_exe");
#elif defined(Q_OS_MACOS)
    const QString compileLabel = T("Compile to App…", "Скомпилировать в App…", "Als App kompilieren…");
#else
    const QString compileLabel = T("Compile to Executable…", "Скомпилировать в бинарник…", "Als ausführbare Datei kompilieren…");
#endif
    add(file, compileLabel, [this] { compile(); });
    file->addSeparator();
    add(file, L("file.exit"), [this] { close(); }, QKeySequence::Quit);

    auto restore = [this](Script snapshot) {
        // A Save As or Play Options change does not push onto the step undo stack.
        snapshot.name = script.name;
        snapshot.hasPlayOptions = script.hasPlayOptions;
        snapshot.playOptions = script.playOptions;
        script = std::move(snapshot);
        dirty = ScriptIO::serializeToJson(script) != saved;
        refresh(qMin(table->currentRow(), int(script.actions.size()) - 1));
    };
    undo = add(change, L("edit.undo"), [this, restore] { restore(history.undo()); }, QKeySequence::Undo);
    redo = add(change, L("edit.redo"), [this, restore] { restore(history.redo()); }, QKeySequence::Redo);
    change->addSeparator();
    auto only = [this, change, &add](const QString& name, auto fn, const QKeySequence& key) {
        auto* a = add(change, name, fn, key); selectionOnly << a; return a;
    };
    auto* cut = only(L("edit.cut"), [this] { copy(true); }, QKeySequence::Cut);
    auto* cp = only(L("edit.copy"), [this] { copy(false); }, QKeySequence::Copy);
    pasteAction = add(change, L("edit.paste"), [this] { paste(); }, QKeySequence::Paste);
    change->addSeparator();
    auto* addActionMenu = change->addMenu(T("Add Action", "Добавить действие", "Aktion hinzufügen"));
    auto* update = only(L("dlg.action.title"), [this] { edit(); }, QKeySequence(Qt::Key_Return));
    auto* del = only(L("edit.delete"), [this] { erase(); }, QKeySequence::Delete);
    auto* up = only(L("edit.move_up"), [this] { move(-1); }, QKeySequence("Ctrl+Up"));
    auto* down = only(L("edit.move_down"), [this] { move(1); }, QKeySequence("Ctrl+Down"));
    auto flip = [this](bool bp) {
        const auto rows = bp ? selected() : expandCollapsedSelection(script, collapsed, selected());
        if (rows.isEmpty()) return;
        auto draft = script;
        for (int i : rows) {
            auto& a = draft.actions[i];
            if (bp) a.breakpoint = !a.breakpoint; else a.enabled = !a.enabled;
        }
        commit(draft, table->currentRow());
    };
    auto* enable = only(L("edit.toggle_enable"), [flip] { flip(false); }, QKeySequence("Ctrl+E"));
    auto* bp = only(L("edit.toggle_breakpoint"), [flip] { flip(true); }, QKeySequence("F9"));
    expandRecord = add(change, T("Expand record to steps", "Развернуть запись в шаги", "Aufnahme in Schritte umwandeln"),
                       [this] { expandSelectedRecord(); });
    auto* runFromHere = only(T("Run from selected step", "Запустить с этого шага", "Ab diesem Schritt starten"),
                             [this] {
                                 const auto rows = selected();
                                 if (!rows.isEmpty()) start(false, {}, rows.first());
                             }, QKeySequence("Shift+F5"));
    auto* runSelOnly = only(T("Run selected steps only", "Выполнить только выделенные", "Nur markierte Schritte ausführen"),
                            [this] { runSelectedSteps(); }, QKeySequence("Ctrl+Shift+F5"));
    context = {update, runFromHere, runSelOnly, expandRecord, cut, cp, pasteAction, up, down, enable, bp, del};
    change->addSeparator();
    add(change, L("edit.select_all"), [this] { table->selectAll(); }, QKeySequence::SelectAll);
    add(change, L("edit.find"), [this] { find(false); }, QKeySequence::Find);
    add(change, T("Find next", "Найти далее", "Weitersuchen"), [this] { find(true); }, QKeySequence("F3"));
    add(change, T("Replace…", "Заменить…", "Ersetzen…"), [this] { findReplace(); }, QKeySequence("Ctrl+H"));
    add(change, L("edit.batch_delays"), [this] { batchDelay(); });
    add(change, T("Batch Enable / Disable / Delete…", "Пакетное вкл./выкл./удаление…", "Stapel: Aktivieren / Deaktivieren / Löschen…"), [this] { batchSteps(); });
    add(change, T("Quick Input…", "Быстрый ввод команды…", "Schnelleingabe…"), [this] { quickInput(); }, QKeySequence("Ctrl+K"));

    // --- Hero Toolbar Buttons: RECORD, SMART CLICK, PLAY ---
    bar->addSeparator();

    recAction = add(insertMenu, L("tools.record"), [this] { record(); },
                    QKeySequence::fromString(options.hotkeys.recordToggle, QKeySequence::PortableText), false);
    recBtn = button(recAction, Icon::Record, L("tb.record"));
    recBtn->setObjectName("recordBtn");
    recBtn->setPopupMode(QToolButton::MenuButtonPopup);
    auto* recMenu = new QMenu(recBtn);
    connect(recMenu, &QMenu::aboutToShow, this, [this, recMenu] {
        recMenu->clear();
        auto* startAct = recMenu->addAction(iconFor(Icon::Record),
            capturing()
                ? T("Stop Recording (%1)", "Остановить запись (%1)", "Aufnahme stoppen (%1)").arg(options.hotkeys.stopPlay)
                : T("Start Recording (%1)", "Начать запись (%1)", "Aufnahme starten (%1)").arg(options.hotkeys.recordToggle));
        connect(startAct, &QAction::triggered, this, [this] { record(); });
        recMenu->addSeparator();
        auto makeOpt = [&](const QString& label, bool current, auto setter) {
            auto* a = recMenu->addAction(label);
            a->setCheckable(true);
            a->setChecked(current);
            a->setEnabled(!busy());
            connect(a, &QAction::toggled, this, [this, setter](bool on) {
                setter(on);
                AppSettingsStore::save(options);
            });
        };
        makeOpt(L("dlg.options.rec_move"), options.record.recordMouseMove,
                [this](bool on) { options.record.recordMouseMove = on; });
        makeOpt(L("dlg.options.rec_click"), options.record.recordMouseClick,
                [this](bool on) { options.record.recordMouseClick = on; });
        makeOpt(L("dlg.options.rec_key"), options.record.recordKeyboard,
                [this](bool on) { options.record.recordKeyboard = on; });
        makeOpt(L("dlg.options.spy_mode"), options.record.spyMode,
                [this](bool on) { options.record.spyMode = on; });
        makeOpt(T("Auto-save recording in compact mode", "Автосохранение записи в компактном режиме",
                  "Aufnahme im Kompaktmodus automatisch speichern"), options.record.spyAutoSave,
                [this](bool on) { options.record.spyAutoSave = on; });
        recMenu->addSeparator();
        auto* openDlg = recMenu->addAction(L("dlg.record.title") + QStringLiteral("…"));
        openDlg->setEnabled(!busy());
        connect(openDlg, &QAction::triggered, this, [this] { insert(A::PlayRecord, false); });
        auto* impAct = recMenu->addAction(T("Import recording (.txt)…", "Импорт записи (.txt)…", "Aufnahme importieren (.txt)…"));
        impAct->setEnabled(!busy());
        connect(impAct, &QAction::triggered, this, [this] { importText(); });
    });
    recBtn->setMenu(recMenu);

    smartAction = add(insertMenu, L("tb.smart_click"), [this] { quickSmartClick(A::SearchPicture, true); },
                      QKeySequence::fromString(options.hotkeys.cutPicture, QKeySequence::PortableText));
    smartBtn = button(smartAction, Icon::Eye, L("tb.smart_click"));
    smartBtn->setObjectName("smartBtn");
    smartBtn->setPopupMode(QToolButton::MenuButtonPopup);
    auto* smartMenu = new QMenu(smartBtn);
    connect(smartMenu, &QMenu::aboutToShow, this, [this, smartMenu] {
        smartMenu->clear();
        auto* setup = smartMenu->addAction(iconFor(Icon::Edit),
            T("Configure Smart Click…", "Настроить умный клик…", "Smart-Klick einstellen…"));
        setup->setEnabled(!busy());
        connect(setup, &QAction::triggered, this, [this] { insert(A::SearchPicture); });
        smartMenu->addSeparator();
        auto* cutClick = smartMenu->addAction(iconFor(Icon::Eye),
            T("Smart Click — Cut from Screen (%1)", "Умный клик — вырезать с экрана (%1)",
              "Smart-Klick — vom Bildschirm (%1)").arg(options.hotkeys.cutPicture));
        cutClick->setEnabled(!busy());
        connect(cutClick, &QAction::triggered, this, [this] { quickSmartClick(A::SearchPicture, true); });

        auto* cutCond = smartMenu->addAction(iconFor(Icon::Condition),
            T("If Image Found — Cut from Screen", "Если картинка найдена — вырезать с экрана",
              "Wenn Bild gefunden — vom Bildschirm"));
        cutCond->setEnabled(!busy());
        connect(cutCond, &QAction::triggered, this, [this] { quickSmartClick(A::IfPictureExists, true); });

        smartMenu->addSeparator();
        auto* fromFile = smartMenu->addAction(iconFor(Icon::Folder),
            T("Search Picture — Load from File…", "Поиск картинки — загрузить из файла…",
              "Bild suchen — aus Datei laden…"));
        fromFile->setEnabled(!busy());
        connect(fromFile, &QAction::triggered, this, [this] { quickSmartClick(A::SearchPicture, false); });
    });
    smartBtn->setMenu(smartMenu);

    insertMenu->addSeparator();
    playAction = add(tools, L("tools.run"), [this] { start(); }, QKeySequence("F5"));
    stopRemainLabel = new QLabel;
    stopRemainLabel->setObjectName("stopRemainLabel");
    {
        const auto pal = themePalette();
        stopRemainLabel->setStyleSheet(
            QStringLiteral("QLabel#stopRemainLabel{color:%1;font-weight:600;padding:0 6px;}")
                .arg(pal.textPrimary.name()));
    }
    stopRemainAction = bar->addWidget(stopRemainLabel);
    stopRemainAction->setVisible(false);
    button(playAction, Icon::Play, L("tb.play"))->setObjectName("play");
    pauseAction = add(tools, L("tools.pause"), [this] { pause(); }, QKeySequence("F6"), false);
    pauseAction->setIcon(iconFor(Icon::Pause));
    stopAction = add(tools, L("tools.stop"), [this] { stop(); }, QKeySequence("Esc"), false);
    stopAction->setIcon(iconFor(Icon::Stop));
    stepAction = add(tools, T("Step Over", "Шаг с обходом (Step Over)", "Überspringen (Step Over)"), [this] { runStep(true, false); }, QKeySequence("F8"), false);
    stepAction->setShortcuts({QKeySequence("F8"), QKeySequence("F10")});
    stepAction->setIcon(iconFor(Icon::Step));
    stepIntoAction = add(tools, T("Step Into", "Шаг с заходом (Step Into)", "Einzelschritt hinein (Step Into)"), [this] { runStep(true, true); }, QKeySequence("F7"), false);
    stepIntoAction->setIcon(iconFor(Icon::Step));

    bar->addSeparator();
    button(update, Icon::Edit);
    button(down, Icon::Down);
    button(up, Icon::Up);
    button(del, Icon::Remove);
    bar->addSeparator();

    auto* aboutAct = add(help, L("help.about"), [this] { QMessageBox::about(this, "OpenAMK", L("help.about_body")); });
    add(help, T("Check for updates...", "Проверить обновления…", "Nach Updates suchen..."), [this] { checkForUpdates(true); });
    add(help, L("help.donate"), [this] { showDonateDialog(this); });
    add(help, T("Example script", "Пример сценария", "Beispielskript"), [this] { example(); });
    add(help, T("Smart Click help","Как настроить умный клик","Hilfe zu Smart-Klick"),
        [this]{ showSmartClickHelp(this); },QKeySequence::HelpContents);
    button(aboutAct, Icon::Help);

    auto* spacer = new QWidget;
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(spacer);
    dry = new QCheckBox(T("Simulate", "Симуляция", "Simulation"));
    dry->setObjectName("simulate");
    dry->setChecked(test);
    dry->setToolTip(L("playopt.dry_run"));

    connect(dry, &QCheckBox::toggled, this, [this](bool safe) {
        if (!safe && native.ensurePermissions) {
            QString diag;
            if (!native.ensurePermissions(true, &diag) && !diag.isEmpty()) {
                QMessageBox::information(this, "OpenAMK", diag);
            }
        }
        syncState();
    });

    tools->addSeparator();
    add(tools, L("tools.auto_hotkey"), [this] {
        native.hotkeys->unregisterAll();
        if (editBindings(this, bindings)) AppSettingsStore::saveHotkeyBindings(bindings);
        bindShortcuts();
    });
    add(tools, L("tools.scheduler"), [this] {
        auto tasks = scheduler.tasks();
        if (editTasks(this, tasks)) { scheduler.setTasks(tasks); AppSettingsStore::saveScheduledTasks(scheduler.tasks()); }
    });
    add(tools, T("Event Triggers…", "Триггеры событий…", "Ereignisauslöser…"), [this] {
        auto list = triggers.triggers();
        if (editEventTriggers(this, list)) {
            triggers.setTriggers(list);
            AppSettingsStore::saveEventTriggers(triggers.triggers());
        }
    });
    add(tools, T("Secrets Manager…", "Хранилище секретов…", "Geheimnisverwaltung…"), [this] {
        editSecrets(this);
    });
    add(tools, L("tools.mouse_clicker"), [this] { tool(true); });
    add(tools, L("tools.key_presser"), [this] { tool(false); });
    add(tools, L("tools.rename_var"), [this] { rename(); });
    add(tools, T("Get Distance…", "Линейка / Замер расстояния…", "Abstand messen…"), [this] {
        QScopedValueRollback modal(editing, true);
        native.hotkeys->unregisterAll();
        PlatformBackend plat = dry->isChecked() ? createDryRunPlatform() : native;
        measureScreenDistance(this, plat);
        bindShortcuts();
    }, QKeySequence("Ctrl+F12"));
    add(tools, T("Dump Execution Log…", "Сохранить журнал выполнения…", "Ausführungsprotokoll speichern…"), [this] { dumpLog(); });
    add(tools, T("Clipboard to Bin…", "Буфер обмена в Hex (Bin)…", "Zwischenablage zu Bin…"), [this] {
        QDialog d(this);
        d.setWindowTitle(T("Clipboard to Bin", "Буфер обмена в Hex (Bin)", "Zwischenablage zu Bin"));
        d.resize(500, 320);
        auto* lay = new QVBoxLayout(&d);
        auto* hexEdit = new QPlainTextEdit;
        hexEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        auto loadFromClip = [hexEdit] {
            if (auto* cb = QGuiApplication::clipboard()) {
                hexEdit->setPlainText(QString::fromLatin1(cb->text().toUtf8().toHex(' ').toUpper()));
            }
        };
        loadFromClip();
        lay->addWidget(new QLabel(T("UTF-8 hexadecimal bytes of clipboard text:",
                                    "Шестнадцатеричные байты UTF-8 из буфера обмена:",
                                    "Hexadezimale UTF-8-Bytes aus der Zwischenablage:")));
        lay->addWidget(hexEdit);
        auto* row = new QHBoxLayout;
        auto* refreshBtn = new QPushButton(T("Read clipboard", "Прочитать буфер", "Zwischenablage lesen"));
        auto* copyHexBtn = new QPushButton(T("Copy hex", "Копировать Hex", "Hex kopieren"));
        auto* toTextBtn = new QPushButton(T("Decode hex to clipboard", "Декодировать в буфер", "Hex in Zwischenablage"));
        auto* closeBtn = new QPushButton(L("dlg.common.close"));
        row->addWidget(refreshBtn); row->addWidget(copyHexBtn); row->addWidget(toTextBtn); row->addStretch(); row->addWidget(closeBtn);
        lay->addLayout(row);
        connect(refreshBtn, &QPushButton::clicked, &d, loadFromClip);
        connect(copyHexBtn, &QPushButton::clicked, &d, [hexEdit] {
            if (auto* cb = QGuiApplication::clipboard()) cb->setText(hexEdit->toPlainText());
        });
        connect(toTextBtn, &QPushButton::clicked, &d, [hexEdit] {
            QString hex = hexEdit->toPlainText();
            hex.remove(QStringLiteral("0x"), Qt::CaseInsensitive);
            hex.remove(QRegularExpression(QStringLiteral("[\\s:,-]+")));
            if (auto* cb = QGuiApplication::clipboard()) cb->setText(QString::fromUtf8(QByteArray::fromHex(hex.toLatin1())));
        });
        connect(closeBtn, &QPushButton::clicked, &d, &QDialog::accept);
        d.exec();
    });
    add(tools, L("tools.debug_run"), [this] { start(true); }, QKeySequence("Ctrl+F5"));
    tools->addAction(runFromHere);
    tools->addAction(runSelOnly);
    tools->addSeparator();
    add(tools, L("tools.options"), [this] {
        native.hotkeys->unregisterAll();
        const UiTheme prevTheme = options.theme;
        const bool prevAutoStart = options.autoStart;
        if (editOptions(this, options)) {
            AppSettingsStore::save(options);
            if (options.autoStart != prevAutoStart) {
                QString asErr;
                if (!AppSettingsStore::setAutoStart(options.autoStart, &asErr) && !asErr.isEmpty()) {
                    showError(asErr);
                }
            }
            if (options.theme != prevTheme) {
                applyTheme(options.theme);
                QTimer::singleShot(0, this, [this] { if (!busy()) buildUi(); });
            } else {
                if (recAction) recAction->setShortcut(QKeySequence::fromString(options.hotkeys.recordToggle, QKeySequence::PortableText));
                if (smartAction) smartAction->setShortcut(QKeySequence::fromString(options.hotkeys.cutPicture, QKeySequence::PortableText));
                refresh(table->currentRow());
            }
        }
        bindShortcuts();
        syncState();
    }, QKeySequence("Ctrl+,"));

    auto* languageGroup = new QActionGroup(lang);
    const bool followSystem = Localization::instance().usesSystemLanguage();
    const Language sysLang = Localization::detectSystemLanguage();
    auto* sysAct = add(lang, L("lang.system_default").arg(languageNativeName(sysLang)), [this] {
        if (Localization::instance().usesSystemLanguage()) return;
        Localization::instance().setFollowSystemLanguage(true);
        options.language = Localization::instance().currentLanguage();
        QTimer::singleShot(0, this, [this] { if (!busy()) buildUi(); });
    });
    sysAct->setCheckable(true);
    languageGroup->addAction(sysAct);
    sysAct->setChecked(followSystem);
    lang->addSeparator();
    for (auto language : allLanguages()) {
        auto* a = add(lang, languageNativeName(language), [this, language] {
            if (!Localization::instance().usesSystemLanguage() && language == options.language) return;
            options.language = language;
            Localization::instance().setLanguage(language, true);
            QTimer::singleShot(0, this, [this] { if (!busy()) buildUi(); });
        });
        a->setCheckable(true);
        languageGroup->addAction(a);
        a->setChecked(!followSystem && language == options.language);
    }

    // --- Central Compact Layout: Narrow Left Icon Rail + Steps Table + Slim Play Options ---
    auto* center = new QWidget;
    setCentralWidget(center);
    auto* body = new QHBoxLayout(center);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);

    rail = new QFrame;
    rail->setObjectName("railPanel");
    rail->setFixedWidth(46);
    auto* stack = new QVBoxLayout(rail);
    stack->setContentsMargins(3, 4, 3, 4);
    stack->setSpacing(0);
    body->addWidget(rail);

    for (const auto& group : categories()) {
        auto* m = insertMenu->addMenu(iconFor(group.icon), group.title);
        auto* b = new RailButton(m);
        auto* editSub = addActionMenu->addMenu(iconFor(group.icon), group.title);
        b->setObjectName("rail");
        b->setToolTip(group.title);
        b->setAccessibleName(group.title);
        b->setIcon(iconFor(group.icon));
        b->setIconSize(QSize(24, 24));
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        b->setFixedSize(40, 28);
        stack->addWidget(b);
        if (group.icon==Icon::Function) {
            auto* call=add(m,T("Functions…","Вызвать функцию…","Funktionen…"),[this]{
                QDialog box(this);
                box.setWindowTitle(T("Call Function","Вызов функции","Funktionsaufruf"));
                auto* layout=new QVBoxLayout(&box);
                layout->addWidget(new QLabel(T("Select a built-in function. Type part of its name to filter the list.",
                    "Введите часть имени для поиска. После выбора откроются параметры.",
                    "Zum Filtern einen Teil des Funktionsnamens eingeben.")));
                auto* choice=new QComboBox;
                choice->setEditable(true);
                choice->setInsertPolicy(QComboBox::NoInsert);
                choice->setMaxVisibleItems(24);
                QMap<QString,QPair<A,QString>> functions;
#define AMK_ACTION(id,schema) functions.insert(QStringLiteral(#id),qMakePair(A::id,QStringLiteral(schema)));
#include "core/DataActions.inc"
#undef AMK_ACTION
                choice->addItems(functions.keys());
                choice->completer()->setFilterMode(Qt::MatchContains);
                choice->completer()->setCaseSensitivity(Qt::CaseInsensitive);
                auto* select=new QFormLayout;
                select->setRowWrapPolicy(QFormLayout::DontWrapRows);
                select->addRow(T("Select Function","Выберите функцию","Funktion auswählen"),choice);
                layout->addLayout(select);
                auto* groupBox=new QGroupBox(box.windowTitle());
                auto* args=new QVBoxLayout(groupBox);
                auto* signature=new QLabel;
                signature->setMinimumWidth(420);
                signature->setWordWrap(true);
                args->addWidget(signature);
                layout->addWidget(groupBox,1);
                auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
                buttons->setCenterButtons(true);
                buttons->button(QDialogButtonBox::Ok)->setText(L("dlg.common.ok"));
                buttons->button(QDialogButtonBox::Cancel)->setText(L("dlg.common.cancel"));
                buttons->button(QDialogButtonBox::Cancel)->setMinimumWidth(86);
                buttons->button(QDialogButtonBox::Ok)->setMinimumWidth(86);
                layout->addWidget(buttons);
                auto updateSignature=[&]{
                    auto it=functions.constFind(choice->currentText());
                    buttons->button(QDialogButtonBox::Ok)->setEnabled(it!=functions.cend());
                    if(it==functions.cend()){signature->clear();return;}
                    auto argsList=it.value().second.split(' ');
                    const bool out=argsList.removeAll("var")>0;
                    const auto pal = themePalette();
                    const QString prefix = out
                        ? (T("Set", "Задать", "Setzen") + QStringLiteral(" <u>ReturnValue</u> = "))
                        : (T("Call", "Вызов", "Aufruf") + QStringLiteral(" "));
                    signature->setText(prefix + it.key() +
                        QStringLiteral("(<span style='color:%1'><u>").arg(pal.accentError.name()) +
                        argsList.join(QStringLiteral("</u>, <u>")) + QStringLiteral("</u></span>)"));
                };
                connect(choice,&QComboBox::currentTextChanged,&box,updateSignature);
                connect(buttons,&QDialogButtonBox::accepted,&box,&QDialog::accept);
                connect(buttons,&QDialogButtonBox::rejected,&box,&QDialog::reject);
                updateSignature();
                box.setMinimumSize(515,210);
                choice->lineEdit()->selectAll();
                if(box.exec()==QDialog::Accepted && functions.contains(choice->currentText()))
                    insert(functions.value(choice->currentText()).first);
            });
            call->setObjectName("functionPicker");
            editSub->addAction(call);
            m->addSeparator();
            QMap<QString,QMenu*> sets;
            for(int i=int(A::Array_Create);i<int(A::PlayRecord);++i) {
                if(i>=int(A::CreateWindow) && i<=int(A::EndWindow))continue;
                auto type=A(i);
                const auto cmd=actionTypeToString(type);
                const auto category=type>=A::CreateObject && type<=A::OleRelease?QString("COM / OLE"):
                    (type>=A::SetWindowCommandHandler && type<=A::GetDlgCtrlID) || type==A::EnableControl || type==A::InvokeDefaultHandler?T("Controls","Элементы окна","Steuerelemente"):
                    type>=A::DateTime && type<=A::DayOfWeek?QString("DateTime"):
                    type==A::CreateRect?QString("Rect"):cmd.contains('_')?cmd.section('_',0,0):QString("System");
                if(!sets.contains(category)) {
                    const QString label=category=="XLS"?T("Excel Functions","Функции Excel","Excel-Funktionen"):
                        category=="Array"?T("Array Functions","Массивы","Array-Funktionen"):
                        category=="Database"?T("Database Functions","Базы данных","Datenbanken"):
                        category=="String"?T("String Functions","Строки","Textfunktionen"):
                        category=="System"?T("System Functions","Системные функции","Systemfunktionen"):
                        category=="Rect"?T("Rectangles","Прямоугольники","Rechtecke"):
                        category=="DateTime"?T("Date and time","Дата и время","Datum und Uhrzeit"):category;
                    sets[category]=m->addMenu(label);
                    editSub->addMenu(sets[category]);
                }
                add(sets[category],cmd,[this,type]{insert(type);});
            }
            m->addSeparator();
        }
        QMenu* targetMenu=m;
        for (A t : group.types) {
            if(group.icon==Icon::Folder && t==A::WriteFile){
                m->addSeparator();
                targetMenu=m->addMenu(T("Text files and CSV","Текстовые файлы и CSV","Textdateien und CSV"));
            }
            if(t==A::MouseMove || t==A::MouseMoveRelative || t==A::MouseMoveRandom || t==A::KeyDown)m->addSeparator();
            const auto title=t==A::MouseClick?T("Left Click","Левый щелчок","Linksklick"):actionLabel(t);
            auto* a = add(targetMenu, title, [this, t] {
                if(t==A::MouseClick || t==A::MouseDoubleClick){insertWithParams(t,{{"button","left"}});return;}
                if (t == A::SearchPicture || t == A::IfPictureExists) quickSmartClick(t, true);
                else insert(t, false);
            });
            a->setObjectName("insert_" + actionTypeToString(t));
            editSub->addAction(a);
            if (t == A::MouseClick) {
                auto* rClick = add(m, T("Right click", "Правый щелчок", "Rechtsklick"), [this] {
                    insertWithParams(A::MouseClick, {{"button", "right"}});
                });
                editSub->addAction(rClick);
            } else if(t==A::MouseDoubleClick){
                auto* custom=add(m,T("Click at position…","Щелчок по координатам…","Klick an Position…"),[this]{insert(A::MouseClick);});
                editSub->addAction(custom);
            } else if (t == A::MouseDrag) {
                auto* relDrag = add(m, T("Relative drag", "Относительное перетаскивание", "Relatives Ziehen"), [this] {
                    insertWithParams(A::MouseDrag, {{"relative", true}});
                });
                editSub->addAction(relDrag);
            }
        }
        if(group.icon==Icon::Window){
            m->addSeparator();
            QMenu* controls=nullptr;
            for(int i=int(A::CreateWindow);i<=int(A::EndWindow);++i){
                auto t=A(i);
                if(t==A::CreateEdit){
                    controls=m->addMenu(T("Create Control","Создать элемент","Steuerelement erstellen"));
                    editSub->addMenu(controls);
                }
                if(t==A::RunModalWindow){
                    for(auto handler:{A::SetWindowCommandHandler,A::SetWindowMessageHandler}){
                        auto* h=add(m,handler==A::SetWindowCommandHandler?T("Command Handler","Обработчик команды","Befehlsbehandlung"):
                            T("Message Handler","Обработчик сообщения","Nachrichtenbehandlung"),[this,handler]{insert(handler);});
                        editSub->addAction(h);
                    }
                }
                bool child=t>=A::CreateEdit && t<=A::CreatePictureBox;
                auto* a=add(child?controls:m,actionTypeToString(t),[this,t]{insert(t);});
                if(!child)editSub->addAction(a);
            }
        }
    }
    insertMenu->addSeparator();
    add(insertMenu,actionLabel(A::Comment),[this]{insert(A::Comment);});
    stack->addStretch();

    auto* right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);
    body->addLayout(right, 1);

    auto* tabStrip = new QHBoxLayout;
    tabStrip->setContentsMargins(2, 2, 2, 0);
    tabStrip->setSpacing(2);
    tabBar = new QTabBar;
    tabBar->setObjectName("scriptTabs");
    tabBar->setTabsClosable(true);
    tabBar->setExpanding(false);
    tabBar->setDocumentMode(true);
    tabBar->setElideMode(Qt::ElideRight);
    newTabBtn = new QToolButton;
    newTabBtn->setObjectName("newTabBtn");
    newTabBtn->setText(QStringLiteral("+"));
    newTabBtn->setToolTip(T("New Tab (Ctrl+T)", "Новая вкладка (Ctrl+T)", "Neuer Tab (Ctrl+T)"));
    newTabBtn->setFixedSize(22, 22);
    tabStrip->addWidget(tabBar, 1);
    tabStrip->addWidget(newTabBtn);
    right->addLayout(tabStrip);
    connect(tabBar, &QTabBar::currentChanged, this, [this](int idx) {
        if (!busy() && idx >= 0 && idx < tabs.size() && idx != activeTab) {
            saveCurrentTabState();
            loadTabState(idx);
        }
    });
    connect(tabBar, &QTabBar::tabCloseRequested, this, [this](int idx) {
        if (!busy()) closeTab(idx);
    });
    connect(newTabBtn, &QToolButton::clicked, this, [this] { if (!busy()) newTab(); });

    auto* stepsTbl = new StepsTableWidget(0, 3);
    stepsTbl->setDragEnabled(true);
    stepsTbl->setAcceptDrops(true);
    stepsTbl->setDropIndicatorShown(true);
    stepsTbl->setDragDropMode(QAbstractItemView::InternalMove);
    stepsTbl->setDefaultDropAction(Qt::MoveAction);
    stepsTbl->onRowsMoved = [this](const QList<int>& rows, int insertBefore) {
        if (!busy()) moveRowsTo(rows, insertBefore);
    };
    stepsTbl->resolveInsertRow = [this](int targetRow, bool belowItem) {
        return resolveDropInsertRow(script, collapsed, targetRow, belowItem);
    };
    table = stepsTbl;
    table->setObjectName("steps");
    {
        // Keep StepDelegate's right-margin selection fill aligned with QTableView#steps QSS.
        QPalette tp = table->palette();
        if (isDarkThemeActive()) {
            tp.setColor(QPalette::Active, QPalette::Highlight, QColor("#2a4878"));
            tp.setColor(QPalette::Active, QPalette::HighlightedText, QColor("#ffffff"));
            tp.setColor(QPalette::Inactive, QPalette::Highlight, QColor("#263754"));
            tp.setColor(QPalette::Inactive, QPalette::HighlightedText, QColor("#e6edf7"));
        } else {
            tp.setColor(QPalette::Active, QPalette::Highlight, QColor("#cfe2ff"));
            tp.setColor(QPalette::Active, QPalette::HighlightedText, QColor("#0f2e66"));
            tp.setColor(QPalette::Inactive, QPalette::Highlight, QColor("#dbe8fa"));
            tp.setColor(QPalette::Inactive, QPalette::HighlightedText, QColor("#17283d"));
        }
        table->setPalette(tp);
    }
    auto* outlineDelegate=new StepDelegate(table);
    table->setItemDelegateForColumn(0,outlineDelegate);
    outlineDelegate->toggle=[this](int row){
        auto id=script.actions.at(row).id;
        if(!collapsed.remove(id))collapsed.insert(id);
        table->selectRow(row);
        updateFolds();
    };
    for(auto key:{Qt::Key_Left,Qt::Key_Right}){
        auto* shortcut=new QShortcut(QKeySequence(key),table);
        shortcut->setContext(Qt::WidgetShortcut);
        connect(shortcut,&QShortcut::activated,table,[this,key,outlineDelegate]{
            int row=table->currentRow();
            auto* item=table->item(row,0);
            if(!item)return;
            auto state=item->data(Qt::UserRole);
            if(state.isValid() && state.toBool()==(key==Qt::Key_Right))outlineDelegate->toggle(row);
            else if(key==Qt::Key_Left && item->data(Qt::UserRole+1).toInt()>=0)
                table->selectRow(item->data(Qt::UserRole+1).toInt());
        });
    }
    table->setHorizontalHeaderLabels({L("tbl.step"), L("tbl.description"), L("tbl.delay")});
    auto* header = table->horizontalHeader();
    header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    header->setSectionResizeMode(1, QHeaderView::Stretch);
    header->resizeSection(0, 125);
    header->resizeSection(2, qMax(90, header->fontMetrics().horizontalAdvance(L("tbl.delay")) + 20));
    table->verticalHeader()->hide();
    table->verticalHeader()->setMinimumSectionSize(16);
    table->verticalHeader()->setDefaultSectionSize(17);
    table->setShowGrid(false);
    table->setAlternatingRowColors(false);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setContextMenuPolicy(Qt::CustomContextMenu);
    right->addWidget(table, 1);

    auto* blankLayout = new QVBoxLayout(table->viewport());
    empty = new QWidget;
    auto* welcome = new QVBoxLayout(empty);
    welcome->setSpacing(4);
    auto* title = new QLabel(T("New script", "Новый сценарий", "Neues Skript"));
    title->setObjectName("heading");
    auto* subtitle = new QLabel(T("Choose an action on the left, click SMART CLICK, or start RECORD.",
        "Выберите действие слева, нажмите УМНЫЙ КЛИК или ЗАПИСЬ.",
        "Aktion links wählen, SMART-KLICK oder AUFNAHME starten."));
    subtitle->setObjectName("caption");
    auto* demo = new QPushButton(T("Open example", "Открыть пример", "Beispiel öffnen"));
    welcome->addWidget(title, 0, Qt::AlignCenter);
    welcome->addWidget(subtitle, 0, Qt::AlignCenter);
    welcome->addSpacing(4);
    welcome->addWidget(demo, 0, Qt::AlignCenter);
    blankLayout->addWidget(empty, 0, Qt::AlignCenter);

    connect(demo, &QPushButton::clicked, this, [this] { if (!busy()) example(); });
    connect(table, &QTableWidget::cellDoubleClicked, this, [this](int, int) { edit(); });
    connect(table, &QTableWidget::itemSelectionChanged, this, [this] { syncState(); });
    connect(table, &QTableWidget::customContextMenuRequested, this, [this, insertMenu](QPoint p) {
        if (busy()) return;
        QMenu pop;
        pop.addMenu(insertMenu);
        pop.addAction(T("Expand all","Развернуть всё","Alle ausklappen"),this,[this]{collapsed.clear();updateFolds();});
        pop.addAction(T("Collapse all","Свернуть всё","Alle einklappen"),this,[this]{
            for(int i=0;i<table->rowCount();++i)
                if(table->item(i,0)->data(Qt::UserRole).isValid())collapsed.insert(script.actions[i].id);
            updateFolds();
        });
        pop.addSeparator();
        pop.addActions(context);
        pop.exec(table->viewport()->mapToGlobal(p));
    });

    details = new QTabWidget;
    details->setMaximumHeight(165);
    log = new QPlainTextEdit;
    log->setReadOnly(true);
    log->setMaximumBlockCount(3000);
    log->setPlainText(logs);

    auto* varsPanel = new QWidget;
    auto* varsLayout = new QVBoxLayout(varsPanel);
    varsLayout->setContentsMargins(2, 2, 2, 2);
    varsLayout->setSpacing(2);
    auto* varsBar = new QHBoxLayout;
    varsBar->setContentsMargins(2, 0, 2, 0);
    watchOnlyCheck = new QCheckBox(T("Watch only", "Только Watch", "Nur Watch"));
    watchOnlyCheck->setChecked(watchOnly);
    auto* addWatchBtn = new QPushButton(T("+ Watch / Set", "+ Watch / Задать", "+ Watch / Setzen"));
    addWatchBtn->setAutoDefault(false);
    varsBar->addWidget(watchOnlyCheck);
    varsBar->addStretch();
    varsBar->addWidget(addWatchBtn);
    varsLayout->addLayout(varsBar);

    varTable = new QTableWidget(0, 3);
    varTable->setObjectName("varTable");
    varTable->setHorizontalHeaderLabels({QStringLiteral("★"), T("Variable", "Переменная", "Variable"), T("Value", "Значение", "Wert")});
    varTable->verticalHeader()->hide();
    varTable->verticalHeader()->setDefaultSectionSize(19);
    varTable->horizontalHeader()->resizeSection(0, 28);
    varTable->horizontalHeader()->resizeSection(1, 150);
    varTable->horizontalHeader()->setStretchLastSection(true);
    varTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    varTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    varsLayout->addWidget(varTable, 1);

    connect(watchOnlyCheck, &QCheckBox::toggled, this, [this] {
        refreshVariablesTable(lastVars, lastArrays);
    });
    connect(varTable, &QTableWidget::cellClicked, this, [this](int r, int c) {
        if (c != 0 || r < 0 || r >= varTable->rowCount()) return;
        const QString vName = varTable->item(r, 1) ? varTable->item(r, 1)->data(Qt::UserRole).toString() : QString();
        if (vName.isEmpty()) return;
        if (!watchVars.remove(vName)) watchVars.insert(vName);
        refreshVariablesTable(lastVars, lastArrays);
    });
    connect(varTable, &QTableWidget::cellDoubleClicked, this, [this](int r, int c) {
        if (c != 2 || r < 0 || r >= varTable->rowCount()) return;
        const auto st = engine.state();
        if (st != EngineState::Paused && st != EngineState::Stepping) return;
        const QString vName = varTable->item(r, 1) ? varTable->item(r, 1)->data(Qt::UserRole).toString() : QString();
        if (vName.isEmpty()) return;
        bool ok = false;
        const QString next = QInputDialog::getText(
            this, T("Edit Variable", "Изменить переменную", "Variable bearbeiten"),
            QStringLiteral("%1 =").arg(vName), QLineEdit::Normal, lastVars.value(vName), &ok);
        if (ok) {
            const auto afterSt = engine.state();
            if (afterSt == EngineState::Paused || afterSt == EngineState::Stepping) {
                engine.setVariable(vName, next);
            }
        }
    });
    connect(addWatchBtn, &QPushButton::clicked, this, [this] {
        QDialog d(this);
        d.setWindowTitle(T("Watch / Set Variable", "Watch / Задать переменную", "Variable beobachten / setzen"));
        auto* f = new QFormLayout(&d);
        auto* nEdit = new QLineEdit;
        nEdit->setObjectName(QStringLiteral("watchVarName"));
        auto* setValueCheck = new QCheckBox(T("Set value (allows empty string)", "Задать значение (можно пустое)", "Wert setzen (auch leer erlaubt)"));
        setValueCheck->setObjectName(QStringLiteral("watchSetValue"));
        auto* vEdit = new QLineEdit;
        vEdit->setObjectName(QStringLiteral("watchVarValue"));
        auto syncEditControls = [this, setValueCheck, vEdit] {
            const auto st = engine.state();
            const bool canEdit = (st == EngineState::Paused || st == EngineState::Stepping);
            setValueCheck->setEnabled(canEdit);
            vEdit->setEnabled(canEdit);
            vEdit->setPlaceholderText(canEdit ? T("New value (leave empty to set \"\")", "Новое значение (пусто — задать \"\")", "Neuer Wert (leer für \"\")")
                                              : T("Pause debugger to edit value", "Поставьте паузу для изменения", "Für Änderung pausieren"));
        };
        syncEditControls();
        connect(&engine, &ScriptEngine::stateChanged, &d, [syncEditControls](EngineState) { syncEditControls(); });
        connect(vEdit, &QLineEdit::textChanged, &d, [setValueCheck](const QString& txt) {
            if (!txt.isEmpty()) setValueCheck->setChecked(true);
        });
        f->addRow(T("Variable", "Переменная", "Variable"), nEdit);
        f->addRow(setValueCheck);
        f->addRow(T("Value", "Значение", "Wert"), vEdit);
        auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        f->addRow(btns);
        connect(btns, &QDialogButtonBox::accepted, &d, &QDialog::accept);
        connect(btns, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        if (d.exec() != QDialog::Accepted) return;
        const QString vName = nEdit->text().trimmed();
        if (vName.isEmpty()) return;
        watchVars.insert(vName);
        const auto afterSt = engine.state();
        const bool canEditAfter = (afterSt == EngineState::Paused || afterSt == EngineState::Stepping);
        if (canEditAfter && setValueCheck->isChecked()) {
            engine.setVariable(vName, vEdit->text());
        } else {
            refreshVariablesTable(lastVars, lastArrays);
        }
    });

    details->addTab(log, L("tbl.log"));
    details->addTab(varsPanel, L("tbl.vars"));
    details->hide();
    right->addWidget(details);
    refreshVariablesTable(lastVars, lastArrays);

    // Slim original-style Play Options header bar + compact body
    auto* optHeader = new QFrame;
    optHeader->setObjectName("optionsHeader");
    auto* head = new QHBoxLayout(optHeader);
    head->setContentsMargins(6, 1, 8, 1);
    auto* fold = new QToolButton;
    fold->setObjectName("foldBtn");
    fold->setText(L("playopt.title"));
    fold->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    fold->setCheckable(true);
    fold->setChecked(true);
    fold->setArrowType(Qt::DownArrow);
    head->addWidget(fold);
    head->addStretch();
    head->addWidget(dry);
    auto* viewLog = new QToolButton;
    viewLog->setObjectName("foldBtn");
    viewLog->setText(T("View Execution Log", "Журнал выполнения", "Ausführungsprotokoll"));
    {
        const auto pal = themePalette();
        viewLog->setStyleSheet(isDarkThemeActive()
            ? QStringLiteral("QToolButton { background:transparent; border:1px solid transparent; padding:0px 3px;"
                             " font-weight:normal; text-decoration:underline; color:%1; }"
                             "QToolButton:hover { background:#27344a; border-color:#4b648f; color:#bfdbfe; }"
                             "QToolButton:pressed { background:#314568; border-color:%1; color:#ffffff; }"
                             "QToolButton:disabled { color:%2; }").arg(pal.link.name(), pal.textMuted.name())
            : QStringLiteral("QToolButton { background:transparent; border:1px solid transparent; padding:0px 3px;"
                             " font-weight:normal; text-decoration:underline; color:%1; }"
                             "QToolButton:hover { background:#dce8f8; border-color:#9db9e2; color:#0f2e66; }"
                             "QToolButton:pressed { background:#c7dcf8; border-color:#7aa2d8; color:#0d2340; }"
                             "QToolButton:disabled { color:%2; }").arg(pal.link.name(), pal.textMuted.name()));
    }
    connect(viewLog, &QToolButton::clicked, this, [this] { details->setVisible(details->isHidden()); });
    right->addWidget(optHeader);

    auto* footer = new QFrame;
    footer->setObjectName("options");
    right->addWidget(footer);
    auto* lower = new QVBoxLayout(footer);
    lower->setContentsMargins(8, 4, 10, 5);
    lower->setSpacing(0);

    playPanel = new QWidget;
    connect(fold, &QToolButton::toggled, this, [this, fold, footer](bool show) {
        footer->setVisible(show);
        fold->setArrowType(show ? Qt::DownArrow : Qt::RightArrow);
    });
    auto* grid = new QGridLayout(playPanel);
    grid->setContentsMargins(2, 1, 2, 1);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(3);
    lower->addWidget(playPanel);

    QScopedValueRollback playOptGuard(syncingPlayOptions, true);
    once = new QRadioButton(T("Repeat once", "Один раз", "Einmal"));
    countMode = new QRadioButton(T("Repeat", "Повторить", "Wiederholen"));
    timeMode = new QRadioButton(T("Repeat for", "В течение", "Dauer"));
    (useTime ? timeMode : useCount ? countMode : once)->setChecked(true);
    auto spin = [](int min, int max, int value, const QString& unit) {
        auto* s = new QSpinBox;
        s->setRange(min, max);
        s->setValue(value);
        s->setSuffix(" " + unit);
        s->setMaximumWidth(105);
        return s;
    };
    count = spin(0, PlayOptions::maxRepeatCount, times, T("times", "раз", "Mal"));
    count->setSpecialValueText("∞");
    count->setMaximumWidth(125);
    minutes = new QSpinBox;
    minutes->setRange(1, PlayOptions::maxTimeValue(unitIdx));
    minutes->setValue(mins);
    minutes->setMaximumWidth(86);
    timeUnit = new QComboBox;
    timeUnit->addItem(T("sec", "сек", "Sek."), 1);
    timeUnit->addItem(T("min", "мин", "Min."), 60);
    timeUnit->addItem(T("hr", "ч", "Std."), 3600);
    timeUnit->setCurrentIndex(qBound(0, unitIdx, 2));
    connect(timeUnit, &QComboBox::currentIndexChanged, minutes, [spinBox = minutes](int unit) {
        spinBox->setMaximum(PlayOptions::maxTimeValue(unit));
    });
    timeUnit->setMaximumWidth(64);
    auto* durRow = new QHBoxLayout;
    durRow->setContentsMargins(0, 0, 0, 0);
    durRow->setSpacing(4);
    durRow->addWidget(minutes);
    durRow->addWidget(timeUnit);
    speed = spin(10, 1000, rate, "%");
    speed->setSingleStep(10);
    speed->setMaximumWidth(82);
    count->setEnabled(useCount);
    minutes->setEnabled(useTime);
    timeUnit->setEnabled(useTime);
    connect(countMode, &QRadioButton::toggled, count, &QSpinBox::setEnabled);
    connect(timeMode, &QRadioButton::toggled, minutes, &QSpinBox::setEnabled);
    connect(timeMode, &QRadioButton::toggled, timeUnit, &QComboBox::setEnabled);

    grid->addWidget(once, 0, 0, 1, 2);
    grid->addWidget(countMode, 1, 0);
    grid->addWidget(count, 1, 1);
    grid->addWidget(timeMode, 2, 0);
    grid->addLayout(durRow, 2, 1);

    auto* vSep = new QFrame;
    vSep->setFrameShape(QFrame::VLine);
    vSep->setStyleSheet(QStringLiteral("color:%1;").arg(themePalette().border.name()));
    grid->addWidget(vSep, 0, 2, 3, 1);

    auto* speedRow = new QHBoxLayout;
    speedRow->setContentsMargins(0, 0, 0, 0);
    speedRow->setSpacing(6);
    speedRow->addWidget(new QLabel(T("Speed:", "Скорость:", "Tempo:")));
    speedRow->addWidget(speed);
    background = new QCheckBox(L("playopt.background"));
    background->setChecked(bg);
    speedRow->addSpacing(6);
    speedRow->addWidget(background);
    speedRow->addStretch();
#ifndef Q_OS_WIN
    background->hide();
#endif
    auto* extra = new QWidget(footer);
    auto* moreLayout=new QVBoxLayout(extra);
    moreLayout->setContentsMargins(2,2,2,2);
    moreLayout->setSpacing(3);
    moreLayout->addLayout(speedRow);

    humanizeMouse = new QCheckBox(T("Human-like mouse (Bezier)", "Плавная мышь (Безье)", "Menschliche Maus (Bézier)"));
    humanizeMouse->setChecked(human);
    clickJitter = spin(0, 50, cJitter, "px");
    clickJitter->setPrefix(QStringLiteral("±"));
    clickJitter->setMaximumWidth(74);
    delayJitter = spin(0, 80, dJitter, "%");
    delayJitter->setPrefix(QStringLiteral("±"));
    delayJitter->setMaximumWidth(74);
    auto* humanRow = new QHBoxLayout;
    humanRow->setContentsMargins(0, 0, 0, 0);
    humanRow->setSpacing(6);
    humanRow->addWidget(humanizeMouse);
    humanRow->addSpacing(6);
    humanRow->addWidget(new QLabel(T("Click jitter:", "Разброс клика:", "Klick-Streuung:")));
    humanRow->addWidget(clickJitter);
    humanRow->addSpacing(6);
    humanRow->addWidget(new QLabel(T("Delay jitter:", "Разброс пауз:", "Pausen-Streuung:")));
    humanRow->addWidget(delayJitter);
    humanRow->addStretch();
    moreLayout->addLayout(humanRow);

    stopOnError = new QCheckBox(L("playopt.stop_error"));
    stopOnError->setChecked(errors);
    shutdownAfter = new QCheckBox(T("Shutdown computer when finished",
                                    "Выключить ПК после завершения",
                                    "PC nach Abschluss herunterfahren"));
    shutdownAfter->setChecked(poweroff);
    auto* optsRow = new QHBoxLayout;
    optsRow->setContentsMargins(0, 0, 0, 0);
    optsRow->setSpacing(10);
    speedRow->insertWidget(3,stopOnError);
    optsRow->addWidget(shutdownAfter);
    optsRow->addStretch();
    returnFocus = new QCheckBox(T("Restore editor when playback stops", "Возвращать окно редактора после стопа",
                                  "Editor nach Wiedergabe anzeigen"));
    returnFocus->setChecked(focus);
    grid->addLayout(optsRow, 0, 3);
    grid->addWidget(returnFocus, 1, 3);
    auto* links=new QHBoxLayout;
    links->addWidget(viewLog);
    links->addStretch();
    auto* expand=new QToolButton;
    expand->setObjectName("foldBtn");
    expand->setText(T("More…","Ещё…","Mehr…"));
    expand->setCheckable(true);
    links->addWidget(expand);
    grid->addLayout(links,2,3);
    lower->addWidget(extra);
    extra->hide();
    connect(expand,&QToolButton::toggled,extra,&QWidget::setVisible);
    connect(fold,&QToolButton::toggled,viewLog,[viewLog,links,head](bool on){
        if(on) links->insertWidget(0,viewLog); else head->insertWidget(2,viewLog);
        viewLog->show();
    });
    grid->setColumnStretch(3, 1);

    // Sync Play Options edits back into the script so .oamk saves repeat/time/humanize settings
    for (auto* rb : {once, countMode, timeMode}) {
        connect(rb, &QRadioButton::toggled, this, [this](bool checked) { if (checked) syncPlayOptionsToScript(); });
    }
    for (auto* sp : {count, minutes, speed, clickJitter, delayJitter}) {
        connect(sp, &QSpinBox::valueChanged, this, [this] { syncPlayOptionsToScript(); });
    }
    connect(timeUnit, &QComboBox::currentIndexChanged, this, [this] { syncPlayOptionsToScript(); });
    for (auto* cb : {background, stopOnError, returnFocus, shutdownAfter, humanizeMouse}) {
        connect(cb, &QCheckBox::toggled, this, [this] { syncPlayOptionsToScript(); });
    }

    if (!rebuilding) {
        stats = new QLabel;
        status = new QLabel;
        statusBar()->setSizeGripEnabled(true);
        statusBar()->addWidget(status, 1);
        statusBar()->addPermanentWidget(stats);
    }
    statusBar()->hide();
    status->setText(L("app.ready"));
    if (tray) rebuildTrayMenu();
    updateTabBar();
    refresh(row);
}

void MainWindow::setupUpdater() {
    connect(&updater, &UpdateManager::updateAvailable, this, [this](const ReleaseInfo& info, bool) {
        promptForUpdate(info);
    });
    connect(&updater, &UpdateManager::upToDate, this, [this](const QString& ver, bool manual) {
        if (!manual) return;
        QMessageBox::information(this, "OpenAMK",
            T("You are using the latest version (%1).",
              "У вас установлена последняя версия (%1).",
              "Sie verwenden bereits die neueste Version (%1).").arg(ver));
    });
    connect(&updater, &UpdateManager::checkFailed, this, [this](const QString& err, bool manual) {
        if (!manual) return;
        QMessageBox::warning(this, "OpenAMK",
            T("Failed to check for updates:\n%1",
              "Не удалось проверить обновления:\n%1",
              "Update-Prüfung fehlgeschlagen:\n%1").arg(err));
    });

    if (options.checkUpdatesOnStartup &&
        QGuiApplication::platformName() != QStringLiteral("offscreen") &&
        !qEnvironmentVariableIsSet("OPENAMK_NO_UPDATE_CHECK")) {
        QTimer::singleShot(3000, this, [this] { checkForUpdates(false); });
    }
}

void MainWindow::checkForUpdates(bool manual) {
    if (updater.isBusy()) {
        if (manual) {
            QMessageBox::information(this, "OpenAMK",
                T("Update check is already in progress.",
                  "Проверка обновлений уже выполняется.",
                  "Update-Prüfung läuft bereits."));
        }
        return;
    }
    const QString ver = QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral(OPENAMK_VERSION)
        : QCoreApplication::applicationVersion();
    updater.checkForUpdates(ver, manual);
}

void MainWindow::promptForUpdate(const ReleaseInfo& info) {
    const QString currentVer = QCoreApplication::applicationVersion().isEmpty()
        ? QStringLiteral(OPENAMK_VERSION)
        : QCoreApplication::applicationVersion();
    const QString portableExe = portableLauncherPath();
    const bool canPortableUpdate = !portableExe.isEmpty() && !info.assetUrl.isEmpty();
    const bool canDirectoryUpdate = !canPortableUpdate && canSelfUpdateDirectory(info);
    const bool canSelfUpdate = canPortableUpdate || canDirectoryUpdate;

    QMessageBox box(this);
    box.setWindowTitle(T("Update available", "Доступно обновление", "Update verfügbar"));
    box.setIcon(QMessageBox::Information);
    box.setText(T("OpenAMK %1 is available (current: %2).",
                  "Доступна новая версия OpenAMK %1 (текущая: %2).",
                  "OpenAMK %1 ist verfügbar (aktuell: %2).").arg(info.version, currentVer));
    if (!info.notes.isEmpty()) {
        QString notes = info.notes;
        if (notes.size() > 1200) notes = notes.left(1200) + QStringLiteral("\n...");
        box.setDetailedText(notes);
    }

    QPushButton* installBtn = nullptr;
    if (canSelfUpdate) {
        installBtn = box.addButton(T("Update and restart", "Обновить и перезапустить", "Aktualisieren und neu starten"),
                                   QMessageBox::AcceptRole);
    }
    auto* openPageBtn = box.addButton(T("Open release page", "Открыть страницу релиза", "Release-Seite öffnen"),
                                      canSelfUpdate ? QMessageBox::ActionRole : QMessageBox::AcceptRole);
    box.addButton(T("Later", "Позже", "Später"), QMessageBox::RejectRole);
    if (installBtn) box.setDefaultButton(installBtn);
    box.exec();

    if (box.clickedButton() == openPageBtn) {
        QDesktopServices::openUrl(QUrl(info.htmlUrl));
        return;
    }
    if (!canSelfUpdate || box.clickedButton() != installBtn) return;

    if (busy()) {
        QMessageBox::warning(this, "OpenAMK",
            T("Stop playback or recording before updating.",
              "Остановите воспроизведение или запись перед обновлением.",
              "Stoppen Sie Wiedergabe oder Aufnahme vor dem Update."));
        return;
    }
    if (!confirmCloseAllTabs()) return;

    auto* progress = new QProgressDialog(
        T("Preparing update...", "Подготовка обновления…", "Update wird vorbereitet..."),
        T("Cancel", "Отмена", "Abbrechen"), 0, 100, this);
    progress->setWindowTitle(T("Updating OpenAMK", "Обновление OpenAMK", "OpenAMK wird aktualisiert"));
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->show();

    auto* connCtx = new QObject(progress);
    connect(progress, &QProgressDialog::canceled, connCtx, [this, progress] {
        updater.cancel();
        progress->deleteLater();
    });
    connect(&updater, &UpdateManager::statusText, connCtx, [progress](const QString& text) {
        progress->setLabelText(text);
    });
    connect(&updater, &UpdateManager::downloadProgress, connCtx, [progress](qint64 rec, qint64 tot) {
        if (tot > 0) {
            progress->setRange(0, 100);
            progress->setValue(static_cast<int>(std::clamp<qint64>((rec * 100) / tot, 0, 100)));
        } else {
            progress->setRange(0, 0);
        }
    });
    connect(&updater, &UpdateManager::installFailed, connCtx, [this, progress](const QString& err) {
        progress->close();
        progress->deleteLater();
        QMessageBox::critical(this, "OpenAMK",
            T("Update failed:\n%1", "Не удалось установить обновление:\n%1", "Update fehlgeschlagen:\n%1").arg(err));
    });
    connect(&updater, &UpdateManager::installReadyToRestart, connCtx, [this, progress](const QString& exePath) {
        progress->close();
        progress->deleteLater();
        if (!confirmCloseAllTabs()) return;
        QStringList args;
        if (!filename.isEmpty()) args << filename;
        if (!QProcess::startDetached(exePath, args)) {
            QMessageBox::warning(this, "OpenAMK",
                T("Update installed, please restart OpenAMK manually.",
                  "Обновление установлено. Перезапустите OpenAMK вручную.",
                  "Update installiert. Bitte starten Sie OpenAMK manuell neu."));
            return;
        }
        for (auto& t : tabs) t.dirty = false;
        dirty = false;
        QCoreApplication::quit();
    });
    connect(&updater, &UpdateManager::updateScriptLaunched, connCtx, [this, progress] {
        progress->close();
        progress->deleteLater();
        if (!confirmCloseAllTabs()) return;
        for (auto& t : tabs) t.dirty = false;
        dirty = false;
        QCoreApplication::quit();
    });

    if (canPortableUpdate) {
        updater.downloadAndInstallPortable(info, portableExe);
    } else {
        QStringList args;
        if (!filename.isEmpty()) args << filename;
        updater.downloadAndInstallDirectory(info, QCoreApplication::applicationFilePath(), args);
    }
}

void MainWindow::expandSelectedRecord() {
    const auto rows = selected();
    if (rows.size() != 1) return;
    const int row = rows.first();
    if (row < 0 || row >= script.actions.size()) return;
    const auto& act = script.actions.at(row);
    if (act.type != A::PlayRecord) return;
    const auto expanded = record::expand(act);
    if (expanded.isEmpty()) {
        QMessageBox::information(this, "OpenAMK",
            T("The selected recording is empty.", "Выбранная запись пуста.", "Die ausgewählte Aufnahme ist leer."));
        return;
    }
    auto draft = script;
    draft.actions.removeAt(row);
    for (int i = 0; i < expanded.size(); ++i) {
        draft.actions.insert(row + i, expanded.at(i));
    }
    commit(std::move(draft), row);
}

} // namespace openamk

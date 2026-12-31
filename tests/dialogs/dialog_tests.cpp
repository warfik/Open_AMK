#include "core/Localization.hpp"
#include "core/Engine.hpp"
#include "core/PlatformDryRun.hpp"
#include "core/ScriptIO.hpp"
#include "core/Vision.hpp"
#include "gui/Dialogs.hpp"
#include "gui/DebugOverlay.hpp"
#include "gui/Picture.hpp"
#include "gui/ScriptForm.hpp"
#include "gui/StepOutline.hpp"
#include "gui/MainWindow.hpp"
#include "gui/Icons.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QEventLoop>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QToolButton>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace openamk;

namespace {

void check(bool pass, const char* message) {
    if (pass) return;
    const auto* modal = QApplication::activeModalWidget();
    const auto* box = qobject_cast<const QMessageBox*>(modal);
    std::fprintf(stderr, "%s (%s) %s\n", message, modal ? qPrintable(modal->windowTitle()) : "no modal",
                 box ? qPrintable(box->text()) : "");
    std::exit(EXIT_FAILURE);
}

QDialog* activeDialog() {
    auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
    check(dialog, "Expected a modal dialog");
    return dialog;
}

void checkActions(QWidget& parent, PlatformBackend& dry) {
    using A = ActionType;
    Script script;
    QImage tile(10, 10, QImage::Format_ARGB32);
    tile.fill(Qt::cyan);
    script.embeddedImages["tile"] = VisionEngine::encodePng(tile);
    for (int i = int(A::MouseMove); i <= int(A::PlayRecord); ++i) {
        Action a;
        a.type = A(i);
        a.comment = "note";
        if (a.type == A::SearchPicture || a.type == A::IfPictureExists) a.params["imageId"] = "tile";
        if (a.type == A::PlayRecord) a.recordedEvents.append(RecordedEvent{});
        check(!actionLabel(a.type).isEmpty(), "Missing action label");
        QTimer::singleShot(0, [&] {
            auto* dialog = activeDialog();
            check(dialog->windowTitle() == actionLabel(a.type), "Wrong dialog title");
            // Populate mandatory names, file paths and titles. Never run these actions.
            for (const auto* key : {"var", "name", "path", "dsn", "command", "title", "src", "dst", "search"}) {
                auto* field = dialog->findChild<QLineEdit*>(key);
                if (field && field->text().isEmpty()) field->setText("example");
            }
            if (auto* url = dialog->findChild<QLineEdit*>("url")) url->setText("https://example.org");
            if (a.type == A::GetFileInfo) {
                auto* prop = dialog->findChild<QComboBox*>("property");
                check(prop && prop->count() == 5, "File properties missing");
                if (prop) prop->setCurrentIndex(prop->findData("size"));
            }
            if (auto* delay = dialog->findChild<QSpinBox*>("delayMs")) delay->setValue(42);
            if (auto* ms = dialog->findChild<QLineEdit*>("ms")) ms->setText("42");
            dialog->accept();
        });
        check(editAction(&parent, a, script, dry), "Failed to apply action");
        check(a.delayMs == 42, "Wrong delay");
        if (a.type == A::GetFileInfo) check(a.params.value("property") == "size", "Wrong file property");
        if (a.type == A::ForEach) check(a.params.value("varIndex") == "index" && a.params.value("var") == "item", "Wrong loop variables");
        if (a.type == A::WaitForFile) check(a.params.value("timeoutMs").toInt() == 10000, "Wrong file timeout");
        if (a.type == A::CsvReadColumn) check(!a.params.contains("row") && a.params.value("name") == "items", "Invalid column settings");
        if (a.type == A::MouseClick) check(!a.params.contains("x") && !a.params.contains("y"), "Cursor click added coordinates");
        if (a.type == A::KeyPress) check(a.params.value("key").toString() == "Enter", "Wrong default key");
        if (a.type == A::SearchPicture) {
            check(a.params.value("similarity").toInt() == 95, "Wrong similarity");
            check(a.params.value("timeoutMs").toInt() == 10000, "Wrong timeout");
            check(a.params.value("onNotFound").toString() == "stop", "Wrong timeout behavior");
            check(a.params.value("clickOnFound").toBool(), "Expected a smart click");
            check(!a.params.value("circularMask").toBool(), "Circular mask should default to false");
            check(!a.params.value("neighborCircularMask").toBool(), "Neighbor circular mask should default to false");
        }
        if (a.type == A::IfPictureExists) check(!a.params.value("clickOnFound").toBool(), "Condition would click");
        if (a.type == A::PlayRecord) check(a.recordedEvents.size() == 1, "Recording lost");

        script.actions = {a};
        const auto before = ScriptIO::serializeToJson(script);
        QTimer::singleShot(0, [] {
            auto* dialog = activeDialog();
            for (auto* spin : dialog->findChildren<QSpinBox*>()) spin->setValue(12);
            for (auto* field : dialog->findChildren<QLineEdit*>()) field->clear();
            dialog->reject();
        });
        check(!editAction(&parent, script.actions[0], script, dry), "Cancel accepted changes");
        check(before == ScriptIO::serializeToJson(script), "Cancel changed document");
    }
}

enum class Gesture { Click, Drag, Cancel };

void checkSnipper(QWidget& parent, PlatformBackend& dry, Gesture gesture) {
    Script script;
    Action action;
    action.type = ActionType::SearchPicture;
    enum class Phase { Select, Test, Result, Finish };
    Phase phase = Phase::Select;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &driver, [&] {
        auto* dialog = activeDialog();
        if (phase == Phase::Select) {
            if (dialog->objectName() != "snipper") return;
            if (gesture == Gesture::Cancel) {
                phase = Phase::Finish;
                dialog->reject();
                return;
            }
            // Direct Qt events on the offscreen widget, never OS-level input.
            const auto click = [&](QEvent::Type type, QPointF point) {
                QMouseEvent event(type, point, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(dialog, &event);
            };
            const QPointF point(dialog->rect().center());
            click(QEvent::MouseButtonPress, point);
            if(gesture==Gesture::Click && QCoreApplication::arguments().contains("--dump-dialogs")){
                QDir().mkpath(QCoreApplication::arguments().last());
                dialog->grab(QRect(point.toPoint()-QPoint(80,60),QSize(160,120))).save(QCoreApplication::arguments().last()+"/capture.png");
            }
            click(QEvent::MouseButtonRelease, gesture == Gesture::Drag ? point + QPointF(49, 59) : point);
            phase = gesture == Gesture::Drag ? Phase::Test : Phase::Finish;
        } else if (phase == Phase::Test) {
            auto* test = dialog->findChild<QPushButton*>("testPosition");
            check(test && test->isEnabled(), "Captured template unavailable");
            phase = Phase::Result;
            test->click();
        } else if (phase == Phase::Result) {
            auto* box = qobject_cast<QMessageBox*>(dialog);
            if (!box) return;
            check(box->text().contains("100"), "Expected exact position match");
            phase = Phase::Finish;
            box->accept();
        } else {
            driver.stop();
            if (gesture == Gesture::Cancel) dialog->reject();
            else dialog->accept();
        }
    });
    driver.start(10);
    const bool saved = editAction(&parent, action, script, dry, true);
    check(saved == (gesture != Gesture::Cancel), "Wrong capture result");
    if (saved) {
        const auto id = action.params.value("imageId").toString();
        const auto tile = VisionEngine::decodePng(script.embeddedImages.value(id));
        for(int y=0;y<tile.height();++y)for(int x=0;x<tile.width();++x)
            check(tile.pixelColor(x,y)==Qt::cyan,"Cursor, border or loupe leaked into template");
        check(tile.size() == (gesture == Gesture::Click ? QSize(32, 32) : QSize(50, 60)), "Wrong crop size");
    } else {
        check(script.embeddedImages.isEmpty(), "Canceled capture left embedded data");
    }
}

void checkTrackingSettings(QWidget& parent, PlatformBackend& dry) {
    Script script;
    QImage tile(12,12,QImage::Format_ARGB32);
    tile.fill(Qt::blue);
    script.embeddedImages["target"]=VisionEngine::encodePng(tile);
    tile.fill(Qt::red);
    script.embeddedImages["marker"]=VisionEngine::encodePng(tile);
    Action a;
    a.type=ActionType::SearchPicture;
    a.params={{"imageId","target"},{"neighborImageId","marker"}};
    for (int pass=0;pass<2;++pass) {
        QTimer::singleShot(0,[&]{
            auto* dialog=activeDialog();
            if (!pass) {
                auto* help=dialog->findChild<QPushButton*>("smartClickHelp");
                check(help,"Missing help button");
                QTimer::singleShot(0,[]{
                    auto* guide=activeDialog();
                    auto* page=guide->findChild<QTextBrowser*>();
                    check(page && page->toPlainText().contains("360°"),"Missing Smart Click guide");
                    guide->reject();
                });
                help->click();
            }
            auto* mode=dialog->findChild<QComboBox*>("neighborMode");
            check(mode && mode->findData("excluded")>=0,"Missing marker filter");
            if (!pass) mode->setCurrentIndex(mode->findData("excluded"));
            check(mode->currentData()=="excluded","Filter changed after load");
            for (const auto* name:{"rotation360","moveOnFound","onlyMoving","follow","neighborCircularMask"}) {
                auto* field=dialog->findChild<QCheckBox*>(name);
                check(field && field->isEnabled(),name);
                if (!pass) field->setChecked(true);
                check(field->isChecked(),name);
            }
            auto* click=dialog->findChild<QCheckBox*>("clickOnFound");
            check(click && !click->isChecked(),"Move only must turn off clicking");
            auto* radius=dialog->findChild<QSpinBox*>("neighborRadius");
            check(radius && radius->isEnabled(),"Radius unavailable");
            if (!pass) radius->setValue(46);
            check(radius->value()==46,"Radius changed");
            dialog->accept();
        });
        check(editAction(&parent,a,script,dry),"Failed to save tracking options");
        check(a.params.value("trackMs").toInt()>0 && !a.params.value("clickOnFound").toBool(),"Tracking not retained");
        check(a.params.value("imageId")=="target" && a.params.value("neighborImageId")=="marker","Image reference lost");
        script.actions={a};
        Script loaded;
        check(ScriptIO::deserializeFromJson(ScriptIO::serializeToJson(script),loaded),"Tracking round trip failed");
        script=std::move(loaded);
        a=script.actions.first();
    }
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    {
        using A=ActionType;
        QVector<Action> steps;
        for(auto t:{A::IfWindowExists,A::ForLoop,A::Delay,A::EndFor,A::Else,A::Switch,A::Case,A::Delay,A::Default,A::Delay,A::EndSwitch,A::EndIf}){
            Action a;a.type=t;steps.append(a);
        }
        auto rows=stepOutline(steps);
        check(rows[2].number=="1.1.1" && rows[3].number=="1.2" && rows[0].last==3,"Nested loop numbering");
        check(rows[4].number=="2" && rows[7].number=="2.1.1.1" && rows[9].number=="2.1.2.1" &&
              rows[10].number=="2.2" && rows[11].number=="3","Else and switch numbering");
    }
    {
        // Try / Catch / EndTry outline folding & numbering
        using A = ActionType;
        QVector<Action> steps;
        for (auto t : {A::Try, A::Delay, A::Catch, A::Delay, A::EndTry}) {
            Action a; a.type = t; steps.append(a);
        }
        auto rows = stepOutline(steps);
        check(rows[0].number == "1" && rows[0].last == 1 && rows[1].number == "1.1" &&
              rows[2].number == "2" && rows[2].last == 3 && rows[3].number == "2.1" &&
              rows[4].number == "3", "Try/Catch/EndTry outline numbering");
    }
    app.setQuitOnLastWindowClosed(false);
    applyTheme();
    QVariantList controls{
        QVariantMap{{"type","CreateEdit"},{"id","field"},{"var","answer"},{"value","начало"},{"width",180},{"height",25}},
        QVariantMap{{"type","CreateButton"},{"id","go"},{"value","Да"},{"y",40},{"width",90},{"height",30}}
    };
    QTimer::singleShot(30,[]{
        auto* d=activeDialog();
        auto* field=d->findChild<QLineEdit*>("field");
        auto* btn=d->findChild<QPushButton*>("go");
        check(field && field->text()=="начало" && btn,"User dialog controls");
        field->setText("ответ");
        btn->click();
    });
    auto result=showScriptForm(nullptr,{{"controls",controls},{"width",300},{"height",120}});
    check(result && result->value("button")=="go" && result->value("fields").toMap().value("answer")=="ответ","User dialog result");
    QTimer::singleShot(30,[]{activeDialog()->reject();});
    check(!showScriptForm(nullptr,{{"controls",controls},{"width",300},{"height",120}}),"Cancel user dialog");
    QVariantMap msg={{"messageBox",true},{"style",0x24},{"title","Test"},{"text","Continue?"},{"timeoutMs",1000}};
    QTimer::singleShot(40,[]{
        auto* box=qobject_cast<QMessageBox*>(activeDialog());
        check(box && box->icon()==QMessageBox::Question && box->button(QMessageBox::Yes),"Message style");
        box->button(QMessageBox::Yes)->click();
    });
    auto yes=showScriptForm(nullptr,msg);
    check(yes && yes->value("button").toInt()==6,"Message button result");
    msg["timeoutMs"]=30;
    auto expired=showScriptForm(nullptr,msg);
    check(expired && expired->value("button").toInt()==0,"Message timeout");
    {
        auto backend=createDryRunPlatform();
        backend.isDryRun=false; // Real form, no input devices or third-party programs.
        ScriptEngine engine(backend);
        engine.setBaseDirectory(DEMO_DIR);
        Script demo;
        check(ScriptIO::loadFromFile(QString(DEMO_DIR)+"/demo_events.oamk",demo),"Load event example");
        engine.setFormHandler([&](const QVariantMap& spec,const FormDispatch& send){
            QTimer::singleShot(30,[&]{
                auto* d=activeDialog();
                auto* edit=d->findChild<QLineEdit*>("name");
                auto* apply=d->findChild<QPushButton*>("apply");
                auto* close=d->findChild<QPushButton*>("close");
                auto* status=d->findChild<QLabel*>("status");
                check(edit && apply && close && status,"Script control not found");
                edit->setText("Иван");
                apply->click();
                check(d->isVisible() && status->text()=="Здравствуйте, Иван!","Command did not refresh form");
                if(argc==3 && std::strcmp(argv[1],"--dump-dialogs")==0){
                    QDir().mkpath(QString::fromLocal8Bit(argv[2]));
                    d->grab().save(QString::fromLocal8Bit(argv[2])+"/events.png");
                }
                close->click();
            });
            return showScriptForm(nullptr,spec,send);
        });
        auto run=engine.executeSync(demo);
        check(run.success && run.finalVariables.value("pressed")=="apply" &&
            run.finalVariables.value("lastEvent")=="WM_DESTROY" && run.finalVariables.value("choice")=="close",
            "Window handler results");
        Action closeAction;
        closeAction.type=ActionType::SetWindowCommandHandler;
        closeAction.delayMs=0;
        closeAction.params={{"form","main"},{"id","close"},{"path","on_close.oamk"}};
        demo.actions.insert(7,closeAction);
        run=engine.executeSync(demo);
        check(run.success && run.finalVariables.value("lastEvent")=="WM_DESTROY","EndWindow sends WM_DESTROY");
        demo.actions[7].params["path"]="on_default.oamk";
        run=engine.executeSync(demo);
        check(run.success && run.finalVariables.value("defaultResult")=="0" && run.finalVariables.value("choice")=="close","Default window command");
    }
    {
        MainWindow editor(QString(DEMO_DIR)+"/demo_variables_and_loops.oamk",true);
        editor.show();
        app.processEvents();
        auto* table=editor.findChild<QTableWidget*>("steps");
        check(table && table->rowCount()>4 && table->item(3,0)->text().startsWith("3.1"),"Step numbers");
        auto clickFold=[&]{
            const auto r=table->visualItemRect(table->item(2,0));
            QPointF pt=StepDelegate::marker(r).center();
            for(auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}){
                QMouseEvent mouse(type,pt,pt,Qt::LeftButton,type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(table->viewport(),&mouse);
            }
        };
        clickFold();
        check(table->isRowHidden(3),"Fold for loop");
        clickFold();
        check(!table->isRowHidden(3),"Expand for loop");
        auto buttons=editor.findChildren<QToolButton*>("rail");
        check(buttons.size()>=5,"Rail");
        auto* files=buttons.at(4);
        files->click();
        app.processEvents();
        auto* popup=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        check(popup && popup->x()>=files->mapToGlobal(QPoint(files->width(),0)).x()-3,"Side menu position");
        popup->hide();
    }
    QWidget parent;
    QImage screen(app.primaryScreen()->size(), QImage::Format_ARGB32);
    screen.fill(Qt::cyan);
    auto dry = createDryRunPlatform(screen);
    QTimer::singleShot(120000, [] { check(false, "Dialog test timeout"); });
    for (auto lang : allLanguages()) {
        Localization::instance().setLanguage(lang, false);
        checkActions(parent, dry);
        checkTrackingSettings(parent,dry);
    }
    for (auto gesture : {Gesture::Click, Gesture::Drag, Gesture::Cancel}) checkSnipper(parent, dry, gesture);
    auto input = std::static_pointer_cast<DryRunInputInjector>(dry.input);
    check(input->takeLog().isEmpty(), "Editor generated input");
    if (argc >= 3 && std::strcmp(argv[1], "--dump-dialogs") == 0) {
        const QString outDir = QString::fromLocal8Bit(argv[2]);
        QDir().mkpath(outDir);
        Localization::instance().setLanguage(Language::Ru, false);
        Script s;
        QImage tpl(36, 36, QImage::Format_ARGB32);
        tpl.fill(QColor(25, 40, 75));
        for (int y = 6; y < 30; ++y)
            for (int x = 6; x < 30; ++x)
                tpl.setPixelColor(x, y, QColor(50, 150, 235));
        QImage mrk(16, 16, QImage::Format_ARGB32);
        mrk.fill(QColor(240, 145, 20));
        s.embeddedImages["tpl"] = VisionEngine::encodePng(tpl);
        s.embeddedImages["mrk"] = VisionEngine::encodePng(mrk);
        Action a;
        a.type = ActionType::SearchPicture;
        a.params = {{"imageId", "tpl"}, {"neighborImageId", "mrk"}, {"neighborMode", "excluded"},
                    {"rotation360", true}, {"circularMask", true}, {"neighborCircularMask", true},
                    {"onlyMoving", true}, {"trackMs", 350}};
        QTimer::singleShot(30, [&] {
            auto* dialog = activeDialog();
            auto* tabs = dialog->findChild<QTabWidget*>();
            if (tabs) {
                for (int t = 0; t < tabs->count(); ++t) {
                    tabs->setCurrentIndex(t);
                    QApplication::processEvents();
                    dialog->grab().save(outDir + QStringLiteral("/smart_click_tab%1.png").arg(t + 1), "PNG");
                }
            }
            dialog->reject();
        });
        editAction(&parent, a, s, dry, false);
    }
    {
        Localization::instance().setLanguage(Language::Ru, false);
        MainWindow editor(QString(), true);
        editor.show();
        app.processEvents();
        QMenu* helpMenu = nullptr;
        for (auto* m : editor.menuBar()->findChildren<QMenu*>()) {
            if (m->title().contains(QStringLiteral("Справка")) || m->title().contains(QStringLiteral("Help"))) {
                helpMenu = m;
                break;
            }
        }
        check(helpMenu != nullptr, "Help menu exists");
        int updIdx = -1, donateIdx = -1, exampleIdx = -1;
        QAction* exampleAct = nullptr;
        QAction* donateAct = nullptr;
        const auto acts = helpMenu->actions();
        for (int i = 0; i < acts.size(); ++i) {
            const QString txt = acts[i]->text();
            if (txt.contains(QStringLiteral("обновлен")) || txt.contains(QStringLiteral("updates"))) updIdx = i;
            if (txt == L("help.donate")) { donateIdx = i; donateAct = acts[i]; }
            if (txt.contains(QStringLiteral("Пример сценария")) || txt.contains(QStringLiteral("Example script"))) { exampleIdx = i; exampleAct = acts[i]; }
        }
        check(updIdx >= 0 && donateIdx == updIdx + 1 && exampleIdx == donateIdx + 1, "Donate item sits between Updates and Example script");
        // Verify Donate dialog opens and contains the wallet address.
        bool sawDonate = false;
        QTimer::singleShot(30, [&] {
            auto* d = activeDialog();
            auto* edit = d ? d->findChild<QLineEdit*>() : nullptr;
            sawDonate = edit && edit->text() == QStringLiteral("TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET");
            if (d) d->reject();
        });
        donateAct->trigger();
        check(sawDonate, "Donate dialog shows wallet address");
        // Load showcase example script via menu action, save to temp file, and execute it.
        exampleAct->trigger();
        app.processEvents();
        auto* steps = editor.findChild<QTableWidget*>("steps");
        check(steps && steps->rowCount() >= 25, "Showcase example loaded into editor");
        // Execute the showcase example script directly in dry-run mode and verify all computed outputs.
        ScriptEngine showcaseEngine(createDryRunPlatform());
        QString msgOut;
        QObject::connect(&showcaseEngine, &ScriptEngine::logMessage, [&](const QString& line) {
            if (line.contains(QStringLiteral("[MSG]"))) msgOut = line;
        });
        const Script showcase = buildExampleScript();
        check(showcase.actions.size() >= 25, "Showcase example has rich multi-step coverage");
        const auto run = showcaseEngine.executeSync(showcase);
        if (!run.success) {
            std::fprintf(stderr, "SHOWCASE ERROR: %s\n", qPrintable(run.errorMessage));
        }
        check(run.success, "Showcase example script executes cleanly");
        check(run.finalVariables.value(QStringLiteral("total")) == QStringLiteral("15"), "Showcase loop sum == 15");
        check(run.finalVariables.value(QStringLiteral("score")) == QStringLiteral("78"), "Showcase math score == 78");
        check(run.finalVariables.value(QStringLiteral("statusUpper")) == QStringLiteral("OK"), "Showcase statusUpper == OK");
        check(run.finalVariables.value(QStringLiteral("sorted")) == QStringLiteral("7, 19, 42"), "Showcase sorted array == 7, 19, 42");
        check(run.finalVariables.value(QStringLiteral("xVal")) == QStringLiteral("4"), "Showcase equation x == 4");
        check(run.finalVariables.value(QStringLiteral("json")).contains(QStringLiteral("\"status\":\"OK\"")), "Showcase JSON contains status OK");
        check(run.finalVariables.value(QStringLiteral("digest")).size() == 32, "Showcase MD5 digest length == 32");
        check(msgOut.contains(QStringLiteral("15")) && msgOut.contains(QStringLiteral("7, 19, 42")) && msgOut.contains(QStringLiteral("x = 4")),
              "Showcase summary message contains computed values");
        // Verify Russian Smart Click help text is concise and free of personal/local paths.
        bool ruHelpConcise = false;
        QTimer::singleShot(30, [&] {
            auto* d = activeDialog();
            auto* browser = d ? d->findChild<QTextBrowser*>() : nullptr;
            const QString plain = browser ? browser->toPlainText() : QString();
            ruHelpConcise = !plain.isEmpty() && plain.size() < 950 && plain.contains(QStringLiteral("Выбор цели"));
            if (d) d->reject();
        });
        showSmartClickHelp(&editor);
        check(ruHelpConcise, "Russian Smart Click help is concise and clean");

        // v1.5.0 GUI checks: PlayOptions round-trip in MainWindow, Multi-Tab & Dark/Light Theme switching
        QTemporaryDir tmpDir;
        check(tmpDir.isValid(), "Temp dir for PlayOptions GUI test");
        Script poScript;
        poScript.name = "SavedOpts";
        poScript.hasPlayOptions = true;
        poScript.playOptions.repeatMode = 2;
        poScript.playOptions.repeatTimeValue = 5;
        poScript.playOptions.repeatTimeUnit = 1;
        poScript.playOptions.repeatSeconds = 300;
        poScript.playOptions.repeatMinutes = 5;
        poScript.playOptions.speedPercent = 150;
        poScript.playOptions.humanizeMouse = true;
        poScript.playOptions.clickJitterPx = 4;
        poScript.playOptions.delayJitterPercent = 15;
        Action d; d.type = ActionType::Delay; d.params["ms"] = 10;
        poScript.actions.append(d);
        const QString poFile = tmpDir.path() + "/saved_opts.oamk";
        check(ScriptIO::saveToFile(poFile, poScript), "Save script with playOptions");
        MainWindow poEditor(poFile, true);
        poEditor.show();
        app.processEvents();
        auto* tabBar = poEditor.findChild<QTabBar*>("scriptTabs");
        auto* newTabBtn = poEditor.findChild<QToolButton*>("newTabBtn");
        check(tabBar && tabBar->count() == 1 && newTabBtn, "Tab bar initialized");
        newTabBtn->click();
        app.processEvents();
        check(tabBar->count() == 2 && tabBar->currentIndex() == 1, "New tab added and activated");
        newTabBtn->click();
        app.processEvents();
        check(tabBar->count() == 3 && tabBar->currentIndex() == 2, "Third tab added and activated");
        // Bug #10: closing a background tab must preserve the active document
        tabBar->setCurrentIndex(0);
        app.processEvents();
        check(tabBar->currentIndex() == 0, "Switched back to tab 0");
        emit tabBar->tabCloseRequested(2);
        app.processEvents();
        check(tabBar->count() == 2 && tabBar->currentIndex() == 0, "Closing background tab 2 kept tab 0 active");
        tabBar->setCurrentIndex(1);
        app.processEvents();
        const QString tab1Title = tabBar->tabText(1);
        emit tabBar->tabCloseRequested(0);
        app.processEvents();
        check(tabBar->count() == 1 && tabBar->currentIndex() == 0 && tabBar->tabText(0) == tab1Title,
              "Closing background tab 0 shifted active index to keep same document");
        // Verify Dark and Light theme switching succeeds cleanly
        applyTheme(UiTheme::Dark);
        check(isDarkThemeActive(), "Dark theme activated");
        applyTheme(UiTheme::Light);
        check(!isDarkThemeActive(), "Light theme restored");
    }
    // Wave 1 helpers: H21d toWindowRelativeRoi & H21e folding selection / drop row
    {
        const QRect rel = toWindowRelativeRoi(QRect(150, 220, 80, 40), QRect(100, 200, 500, 400));
        check(rel == QRect(50, 20, 80, 40), "toWindowRelativeRoi offset");
        const QRect clipped = toWindowRelativeRoi(QRect(80, 190, 50, 40), QRect(100, 200, 500, 400));
        check(clipped == QRect(0, 0, 30, 30), "toWindowRelativeRoi clips to window");

        Script s;
        Action a0; a0.id = "if1"; a0.type = ActionType::IfVariableEquals;
        Action a1; a1.id = "c1"; a1.type = ActionType::Delay;
        Action a2; a2.id = "c2"; a2.type = ActionType::Delay;
        Action a3; a3.id = "e1"; a3.type = ActionType::EndIf;
        Action a4; a4.id = "after"; a4.type = ActionType::Delay;
        s.actions = {a0, a1, a2, a3, a4};
        const QSet<QString> collapsed{"if1"};
        const QList<int> exp = expandCollapsedSelection(s, collapsed, {0});
        check(exp == QList<int>({0, 1, 2}), "expandCollapsedSelection expands collapsed body");
        check(resolveDropInsertRow(s, collapsed, 0, true) == 3, "resolveDropInsertRow maps below collapsed header");
        check(resolveDropInsertRow(s, collapsed, 0, false) == 0, "resolveDropInsertRow maps above header");

        // H21e: Input::Integer validator accepts ${= 1 + 2}
        Action delayAct;
        delayAct.type = ActionType::Delay;
        delayAct.params["ms"] = QStringLiteral("10");
        QWidget dummyParent;
        PlatformBackend dryLocal = createDryRunPlatform();
        QTimer::singleShot(0, [&] {
            auto* d = activeDialog();
            auto* msEdit = d->findChild<QLineEdit*>("ms");
            check(msEdit != nullptr, "Delay ms line edit present");
            msEdit->setText(QStringLiteral("${= 1 + 2}"));
            check(msEdit->hasAcceptableInput(), "Input::Integer accepts ${= 1 + 2}");
            d->reject();
        });
        editAction(&dummyParent, delayAct, s, dryLocal);
    }
    // Wave 3 helpers: M-6 protected replace param keys & replaceInAction, M-23 actionMatchesBatchFilter
    {
        check(isProtectedReplaceParamKey(QStringLiteral("button")), "button is protected enum key");
        check(isProtectedReplaceParamKey(QStringLiteral("method")), "method is protected enum key");
        check(isProtectedReplaceParamKey(QStringLiteral("onNotFound")), "onNotFound is protected enum key");
        check(!isProtectedReplaceParamKey(QStringLiteral("value")), "value is replaceable");

        Action a;
        a.type = ActionType::MouseClick;
        a.comment = QStringLiteral("click left foo button");
        a.params = {{"button", "left"}, {"label", "left foo"}};
        const int n1 = replaceInAction(a, QStringLiteral("left"), QStringLiteral("right"), Qt::CaseInsensitive);
        check(n1 >= 2, "replaceInAction replaced comment and non-protected param");
        check(a.params.value("button").toString() == QStringLiteral("left"), "protected enum key button preserved");
        check(a.params.value("label").toString() == QStringLiteral("right foo"), "non-protected param replaced");

        // Self-containing replacement ("foo" -> "foobar") completes in one pass
        const int n2 = replaceInAction(a, QStringLiteral("foo"), QStringLiteral("foobar"), Qt::CaseSensitive);
        check(n2 >= 2 && a.params.value("label").toString() == QStringLiteral("right foobar"),
              "self-containing replacement does not loop");

        // M-23: actionMatchesBatchFilter matches comments as well as action descriptions
        Action cAct;
        cAct.type = ActionType::Delay;
        cAct.params = {{"ms", 100}};
        cAct.comment = QStringLiteral("Wait for Invoice Sync");
        check(actionMatchesBatchFilter(cAct, QStringLiteral("invoice sync")), "batch filter matches comment");
        check(!actionMatchesBatchFilter(cAct, QStringLiteral("nonexistent_xyz")), "batch filter rejects non-match");
    }
    // Wave 4 helpers: M-24 ThemePalette contrast >= 4.5 & L6 DebugOverlay::computeLayout
    {
        const ThemePalette light = themePalette(false);
        const ThemePalette dark = themePalette(true);
        check(themeContrastRatio(light.accentError, light.surface) >= 4.5,
              "Light ThemePalette accentError contrast >= 4.5");
        check(themeContrastRatio(dark.accentError, dark.surface) >= 4.5,
              "Dark ThemePalette accentError contrast >= 4.5");
        check(themeContrastRatio(dark.textPrimary, dark.windowBg) >= 7.0,
              "Dark ThemePalette textPrimary contrast >= 7.0");

        const QRect scrBounds(0, 0, 1920, 1080);
        const auto topFlip = DebugOverlay::computeLayout(QRect(100, 4, 80, 30), QSize(180, 22), scrBounds);
        check(topFlip.placedBelow, "DebugOverlay flips badge below near screen top");
        check(topFlip.badgeRect.top() >= topFlip.boxRect.bottom(), "Flipped badge sits below box");

        const auto wideBadge = DebugOverlay::computeLayout(QRect(400, 300, 60, 30), QSize(380, 22), scrBounds);
        check(!wideBadge.placedBelow, "DebugOverlay places badge above when room exists");
        check(wideBadge.badgeRect.width() >= 380 && wideBadge.widgetRect.width() >= 380,
              "DebugOverlay dynamically expands width for long labels");
    }
    std::puts("Action editors, cancellation, snipping and position check passed.");
}

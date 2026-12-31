#include "gui/MainWindow.hpp"
#include "gui/DebugOverlay.hpp"
#include "gui/ScriptForm.hpp"
#include "gui/Dialogs.hpp"
#include "gui/Icons.hpp"
#include "gui/Picture.hpp"
#include "gui/ToolsDialogs.hpp"
#include "gui/Transfer.hpp"
#include "core/Localization.hpp"
#include "core/Packager.hpp"
#include "core/PlatformDryRun.hpp"
#include "core/RecordText.hpp"
#include "core/Vision.hpp"

#include <QImageReader>
#include <QScopedValueRollback>
#include <QtWidgets>
#include "gui/StepOutline.hpp"
#include <algorithm>

namespace openamk {
namespace {

using A = ActionType;

const QString kScriptFilter = QStringLiteral("OpenAMK (*.oamk)");
const QString kRecordFilter = QStringLiteral("Record (*.txt)");

enum BuiltinHotkey {
    HkStartPlay = 1,
    HkStopPlay = 2,
    HkPausePlay = 3,
    HkRecordToggle = 4,
    HkCutPicture = 5,
    HkEmergencyStop = 6,
    HkUserBase = 100
};

// Only this visible, explicitly focused field records keys. Losing focus must
// also balance any modifier held while switching to another application.
class RecordKeys final : public QLineEdit {
    std::function<void(RecordedEvent)> append;
    QMap<int, QString> pressed;

    void post(int code, const QString& name, bool down) {
        RecordedEvent ev;
        ev.type = down ? RecordedEventType::KeyDown : RecordedEventType::KeyUp;
        ev.keyCode = code;
        ev.keyName = name;
        append(ev);
    }

    bool event(QEvent* e) override {
        if (e->type() == QEvent::FocusOut) {
            for (auto it = pressed.cbegin(); it != pressed.cend(); ++it)
                post(it.key(), it.value(), false);
            pressed.clear();
            clear();
        }
        if (hasFocus() && (e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease ||
                           e->type() == QEvent::ShortcutOverride)) {
            auto* key = static_cast<QKeyEvent*>(e);
            int code = key->key();
            if (code == Qt::Key_Escape) return QLineEdit::event(e);
            e->accept();
            if (e->type() == QEvent::ShortcutOverride || key->isAutoRepeat()) return true;
            if (code == Qt::Key_Backtab) code = Qt::Key_Tab;
            if (e->type() == QEvent::KeyRelease) {
                if (pressed.contains(code)) post(code, pressed.take(code), false);
                return true;
            }
            if (pressed.contains(code) || code == Qt::Key_unknown) return true;
            QString name;
            switch (code) {
            case Qt::Key_Control: name = "Ctrl"; break;
            case Qt::Key_Shift: name = "Shift"; break;
            case Qt::Key_Alt: name = "Alt"; break;
            case Qt::Key_Meta: name = "Meta"; break;
            default: name = QKeySequence(code).toString(QKeySequence::PortableText); break;
            }
            if (name.isEmpty() || name.contains(' ')) return true;
            pressed.insert(code, name);
            setText(name);
            post(code, name, true);
            return true;
        }
        return QLineEdit::event(e);
    }

public:
    explicit RecordKeys(std::function<void(RecordedEvent)> callback)
        : append(std::move(callback)) {
        setFocusPolicy(Qt::ClickFocus);
        setReadOnly(true);
        setContextMenuPolicy(Qt::NoContextMenu);
        setPlaceholderText(T("Click here to record keys", "Нажмите здесь для записи клавиш",
                             "Hier klicken, um Tasten aufzunehmen"));
        setMinimumWidth(fontMetrics().horizontalAdvance(placeholderText()) + 24);
        const auto pal = themePalette();
        setStyleSheet(QStringLiteral(
            "QLineEdit {background:%1; color:%2; border:1px solid %3; border-radius:3px; padding:1px 5px;}"
            "QLineEdit:focus {background:%1; color:%2; border:2px solid %4;}")
            .arg(pal.surface.name(), pal.textPrimary.name(), pal.border.name(), pal.accentError.name()));
    }
};

class StopPanel final : public QWidget {
public:
    explicit StopPanel(std::function<void()> callback)
        : QWidget(nullptr, Qt::Tool | Qt::WindowStaysOnTopHint | Qt::FramelessWindowHint),
          requestStop(std::move(callback)) {}
private:
    std::function<void()> requestStop;
    void closeEvent(QCloseEvent* e) override {
        e->ignore();
        requestStop();
    }
};

constexpr const char* imageKeys[] = {"imageId", "neighborImageId"};

QSet<QString> referencedImages(const QVector<Action>& actions) {
    QSet<QString> ids;
    for (const auto& action : actions) {
        for (const auto* key : imageKeys) {
            auto id = action.params.value(key).toString();
            if (!id.isEmpty()) ids.insert(id);
        }
    }
    return ids;
}

bool isBlockOpen(A t) {
    return isBlockOpenAction(t);
}

bool isBlockClose(A t) {
    return isBlockCloseAction(t);
}

std::optional<A> matchingBlockEnd(A t) {
    if (isIfAction(t)) return A::EndIf;
    if (t == A::Switch) return A::EndSwitch;
    if (t == A::Try) return A::EndTry;
    if (t == A::ForLoop || t == A::ForEach) return A::EndFor;
    if (t == A::WhileLoop) return A::EndWhile;
    return std::nullopt;
}

int insertStep(Script& draft, int pos, const Action& action) {
    draft.actions.insert(pos, action);
    if (const auto closer = matchingBlockEnd(action.type)) {
        if (action.type == A::Switch) {
            Action first;
            first.type = A::Case;
            first.params["value"] = "1";
            first.delayMs = 0;
            draft.actions.insert(++pos, first);
        } else if (action.type == A::Try) {
            Action catchAct;
            catchAct.type = A::Catch;
            catchAct.params["var"] = "lastError";
            catchAct.delayMs = 0;
            draft.actions.insert(++pos, catchAct);
        }
        Action endAct;
        endAct.type = *closer;
        endAct.delayMs = 0;
        draft.actions.insert(pos + 1, endAct);
    }
    return pos;
}

QString describeStep(const Action& a) {
    QString text = actionLabel(a.type);

    if(a.type==A::Delay){
        auto ms=a.params.value("ms",a.delayMs).toString();
        return a.params.value("randomDelay").toBool()?T("Delay 0 to %1 ms","Пауза от 0 до %1 мс","Warten 0 bis %1 ms").arg(ms)
            :T("Delay %1 ms","Пауза %1 мс","Warten %1 ms").arg(ms);
    }
    if(a.type>=A::Array_Create && a.type<A::PlayRecord){
        QString schema;
        switch(a.type){
#define AMK_ACTION(id,args) case A::id:schema=QStringLiteral(args);break;
#include "core/DataActions.inc"
#undef AMK_ACTION
        default:break;
        }
        auto keys=schema.split(' ');
        const bool returns=keys.removeAll("var")>0;
        QStringList values;
        for(const auto& k:keys)values<<a.params.value(k).toString().left(80);
        const auto prefix=returns?a.params.value("var").toString()+" = ":T("Call ","Вызов ","Aufruf ");
        return (prefix+actionTypeToString(a.type)+"("+values.join(", ")+")").simplified();
    }
    if (a.type == A::PlayRecord) {
        qint64 ms = 0;
        for (const auto& ev : a.recordedEvents) ms += ev.delayMs;
        text += T("   %1 events   %2 s", "   Событий: %1   %2 с", "   %1 Ereignisse   %2 s")
                    .arg(a.recordedEvents.size())
                    .arg(ms / 1000.0, 0, 'f', 2);
    } else if (a.type == A::SearchPicture || a.type == A::IfPictureExists) {
        const auto& p = a.params;
        QStringList details;
        if (a.type==A::IfPictureExists && p.value("conditionClick").toBool()) details << T("Click", "Клик", "Klick");
        int count=p.value("variants").toList().size();
        if(count) details << T("%1 pictures","Образцов %1","%1 Bilder").arg(count+1);
        if(p.value("disappear").toBool()) details << T("Until gone", "До исчезновения", "Bis weg");
        if(!p.value("windowTitle").toString().trimmed().isEmpty()) details << p.value("windowTitle").toString().trimmed();
        if(p.value("neverTimeout").toBool()) details << T("Wait until found","Ждать до совпадения","Bis zum Treffer warten");
        if (p.value("rotation360").toBool()) details << QStringLiteral("360°");
        if (p.value("circularMask").toBool()) details << T("Circle", "Круг", "Kreis");
        if (p.value("onlyMoving").toBool()) details << T("Moving", "Движ.", "Bewegt");
        const auto mode = p.value("neighborMode").toString();
        if (mode == "required") details << T("With marker", "С меткой", "Mit Marke");
        if (mode == "excluded") details << T("Without marker", "Без метки", "Ohne Marke");
        if (a.type == A::SearchPicture) {
            const int duration = p.value("trackMs").toInt();
            if (duration > 0) details << T("Follow %1 ms", "Вести %1 мс", "%1 ms folgen").arg(duration);
            if (p.value("clickOnFound", true).toBool()) details << T("Click", "Клик", "Klick");
            else if (p.value("moveOnFound").toBool()) details << T("Move pointer", "Навести курсор", "Maus bewegen");
            else details << T("Find only", "Только поиск", "Nur suchen");
        }
        details << p.value("similarity", 90).toString() + "%";
        if (p.value("matchIndex", 1).toInt() > 1) details << "#" + p.value("matchIndex").toString();
        text += "   ·   " + details.join("   ·   ");
    } else if (a.type == A::ForEach) {
        const auto& p = a.params;
        const auto index = p.value("varIndex", "index").toString();
        text += "   ·   " + p.value("name", "files").toString() + "[" + index + "] → " + p.value("var", "item").toString();
    } else if (a.type == A::GetFileInfo) {
        const auto& p = a.params;
        text += "   ·   " + filePropertyLabel(p.value("property", "name").toString())
                + " (" + p.value("path").toString() + ") → " + p.value("var", "fileName").toString();
    } else if (a.type == A::CsvReadColumn) {
        const auto& p = a.params;
        text += "   ·   " + p.value("path").toString() + "[" + p.value("col", "0").toString()
                + "] → " + p.value("name", "items").toString();
        if (p.value("skipHeader").toBool()) text += "   ·   " + T("Skip header row", "Пропустить строку заголовков", "Kopfzeile überspringen");
        if (p.value("skipEmpty").toBool()) text += "   ·   " + T("Skip empty items", "Пропускать пустые", "Leere überspringen");
    } else if (a.type == A::WaitForFile) {
        const auto& p = a.params;
        const auto ms = T(" ms", " мс", " ms");
        if (p.value("disappear").toBool()) text = T("Wait for removal", "Ждать удаления файла", "Auf Löschung warten");
        text += "   ·   " + p.value("path").toString() + "   ·   " + p.value("timeoutMs", 10000).toString() + ms;
        const auto stable = p.value("stableMs", 0).toString();
        if (!p.value("disappear").toBool() && !stable.isEmpty() && stable != "0")
            text += "   ·   " + T("Stable for", "Без изменений", "Unverändert für") + " " + stable + ms;
    } else if (a.type == A::ForLoop && a.params.value("loopMode") == "time") {
        text += T("   ·   %1 ms   ·   %2 from %3, step %4", "   ·   %1 мс   ·   %2 от %3, шаг %4",
                  "   ·   %1 ms   ·   %2 ab %3, Schritt %4")
                    .arg(a.params.value("durationMs").toString(), a.params.value("var", "i").toString(),
                         a.params.value("start", 1).toString(), a.params.value("step", 1).toString());
    } else if (a.type == A::MouseDrag && a.params.value("relative").toBool()) {
        text += QStringLiteral("   ·   %1 (%2, %3)")
            .arg(T("Relative", "Относ.", "Relativ"),
                 a.params.contains("dx") ? a.params.value("dx").toString() : a.params.value("x2", "0").toString(),
                 a.params.contains("dy") ? a.params.value("dy").toString() : a.params.value("y2", "0").toString());
    } else {
        const auto& p = a.params;
        QStringList details;
        if (p.value("disappear").toBool()) details << T("Until closed","До исчезновения","Bis geschlossen");
        if (p.value("neverTimeout").toBool()) details << T("No timeout","Без тайм-аута","Ohne Zeitlimit");
        if (p.value("activate").toBool()) details << T("Activate","Активировать","Aktivieren");
        if (p.value("scanCode").toBool()) details << T("Scan code","Скан-код","Scancode");
        for (const char* k : {"object","progId","member","form","id","message","var", "statusVar", "expr", "op", "value", "name", "automationId", "controlType", "method", "channel", "target", "language", "index", "delimiter", "row", "col",
                              "title", "path", "mask", "pattern", "group", "src", "dst", "url", "text", "search", "color",
                              "command", "argument", "key", "button", "windowTitle", "childPath", "x", "y", "dx", "dy", "x1", "y1", "x2",
                              "y2", "delta", "durationMs", "start", "end", "step", "ms", "similarity", "timeoutMs"}) {
            const QString key = QString::fromLatin1(k);
            if (key=="timeoutMs" && p.value("neverTimeout").toBool()) continue;
            if (p.contains(key) && !p.value(key).toString().isEmpty() && p.value(key).toString() != a.comment) {
                details << key + QLatin1Char('=') + p.value(key).toString();
            }
        }
        if (!details.isEmpty()) text += QStringLiteral("    ") + details.join(QStringLiteral("   "));
    }
    if (a.retryCount > 0) {
        text += T("   ·   retry ×%1", "   ·   повт. ×%1", "   ·   Wdh. ×%1").arg(a.retryCount);
    }
    return text.simplified();
}

QString findRunnerBinary() {
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
    const QStringList candidates = {
        appDir + QStringLiteral("/OpenAMKRunner.exe"),
        appDir + QStringLiteral("/../bin/OpenAMKRunner.exe"),
    };
#else
    const QStringList candidates = {
        appDir + QStringLiteral("/open_amk_runner"),
        appDir + QStringLiteral("/OpenAMKRunner"),
        appDir + QStringLiteral("/../bin/open_amk_runner"),
        appDir + QStringLiteral("/../bin/OpenAMKRunner"),
        appDir + QStringLiteral("/../../../OpenAMKRunner"),
        appDir + QStringLiteral("/../../../open_amk_runner"),
    };
#endif
    for (const auto& path : candidates) {
        if (QFileInfo::exists(path)) return QFileInfo(path).absoluteFilePath();
    }
    return {};
}

#ifdef Q_OS_WIN
// The dynamically linked runner needs the same Qt runtime for native playback.
// Never overwrite another installation's DLLs or plugins.
QString deployRuntime(const QString& runner, const QString& output) {
    const QDir origin = QFileInfo(runner).absoluteDir();
    const QDir dest = QFileInfo(output).absoluteDir();
    struct RuntimeFile { QString srcPath; QString destRel; };
    QVector<RuntimeFile> files;
    auto resolveSrc = [&](const QStringList& candidates) -> QString {
        for (const auto& rel : candidates) {
            const QString p = origin.filePath(rel);
            if (QFileInfo::exists(p)) return p;
        }
        return {};
    };
    const QString coreSrc = resolveSrc({QStringLiteral("Qt6Core.dll")});
    const QString guiSrc  = resolveSrc({QStringLiteral("Qt6Gui.dll")});
    const QString platSrc = resolveSrc({QStringLiteral("platforms/qwindows.dll"),
                                        QStringLiteral("../plugins/platforms/qwindows.dll")});
    if (coreSrc.isEmpty()) return QStringLiteral("Qt6Core.dll");
    if (guiSrc.isEmpty())  return QStringLiteral("Qt6Gui.dll");
    if (platSrc.isEmpty()) return QStringLiteral("platforms/qwindows.dll");
    files.append({coreSrc, QStringLiteral("Qt6Core.dll")});
    files.append({guiSrc,  QStringLiteral("Qt6Gui.dll")});
    for (QString file:{"Qt6Sql.dll","Qt6Xml.dll","sqldrivers/qsqlite.dll","sqldrivers/qsqlodbc.dll"}) {
        const auto src=resolveSrc({file,"../plugins/"+file});
        if(!src.isEmpty())files.append({src,file});
    }
    files.append({platSrc, QStringLiteral("platforms/qwindows.dll")});
    for (const auto& crt : {QStringLiteral("vcruntime140.dll"), QStringLiteral("vcruntime140_1.dll"),
                            QStringLiteral("msvcp140.dll")}) {
        const QString crtSrc = resolveSrc({crt});
        if (!crtSrc.isEmpty()) files.append({crtSrc, crt});
    }

    QVector<RuntimeFile> copy;
    for (const auto& rf : std::as_const(files)) {
        QFile source(rf.srcPath);
        QFile target(dest.filePath(rf.destRel));
        if (!source.open(QIODevice::ReadOnly)) return rf.destRel;
        if (!target.exists()) {
            copy.append(rf);
        } else if (QFileInfo(source) != QFileInfo(target)) {
            if (!target.open(QIODevice::ReadOnly) || target.size() != source.size() ||
                target.readAll() != source.readAll()) return target.fileName();
        }
    }
    for (const auto& rf : std::as_const(copy)) {
        const QString path = dest.filePath(rf.destRel);
        if (!dest.mkpath(QFileInfo(path).absolutePath()) || !QFile::copy(rf.srcPath, path))
            return path;
    }
    return {};
}
#endif

} // namespace

bool isProtectedReplaceParamKey(const QString& key) {
    static const QSet<QString> kProtected = {
        QStringLiteral("imageId"), QStringLiteral("neighborImageId"), QStringLiteral("png"),
        QStringLiteral("button"), QStringLiteral("loopMode"), QStringLiteral("comparison"),
        QStringLiteral("onNotFound"), QStringLiteral("method"), QStringLiteral("channel"),
        QStringLiteral("op"), QStringLiteral("matchMode"), QStringLiteral("kind"),
        QStringLiteral("unit"), QStringLiteral("action"), QStringLiteral("mode"),
        QStringLiteral("neighborMode"), QStringLiteral("property"), QStringLiteral("flag")
    };
    return kProtected.contains(key);
}

int replaceInAction(Action& action, const QString& needle, const QString& replacement, Qt::CaseSensitivity cs) {
    if (needle.isEmpty()) return 0;
    int total = 0;
    if (action.comment.contains(needle, cs)) {
        total += action.comment.count(needle, cs);
        action.comment.replace(needle, replacement, cs);
    }
    for (auto it = action.params.begin(); it != action.params.end(); ++it) {
        if (isProtectedReplaceParamKey(it.key())) continue;
        if (it.value().typeId() != QMetaType::QString) continue;
        QString v = it.value().toString();
        if (v.contains(needle, cs)) {
            total += v.count(needle, cs);
            v.replace(needle, replacement, cs);
            it.value() = v;
        }
    }
    return total;
}

bool actionMatchesBatchFilter(const Action& action, const QString& needle) {
    const QString trimmed = needle.trimmed();
    if (trimmed.isEmpty()) return false;
    return action.comment.contains(trimmed, Qt::CaseInsensitive) ||
           describeStep(action).contains(trimmed, Qt::CaseInsensitive);
}

Script buildExampleScript() {
    Script s;
    s.name = T("Example workflow", "Пример сценария", "Beispielablauf");
    auto make = [](A type, QVariantMap params, int delayMs = 60, const QString& comment = {}) {
        Action a;
        a.type = type;
        a.params = std::move(params);
        a.delayMs = delayMs;
        a.comment = comment;
        return a;
    };
    const QString summaryText = L("example.summary");
    s.actions = {
        make(A::Comment, {}, 0, T(
            "Safe cross-platform showcase: system info, loop, math, conditions, arrays, JSON, solver & MD5",
            "Безопасный демо-сценарий: экран, цикл, формулы, условия, массив, JSON, уравнение и MD5",
            "Sichere Demo: Systemdaten, Schleife, Mathe, Bedingungen, Array, JSON, Gleichung & MD5")),
        make(A::GetCurrentDateTime, {{"var", "now"}}, 30, T("Read current date and time", "Получить текущую дату и время", "Aktuelles Datum und Uhrzeit lesen")),
        make(A::GetScreenWidth, {{"var", "screenW"}}, 20),
        make(A::GetScreenHeight, {{"var", "screenH"}}, 20),
        make(A::GetMousePositionX, {{"var", "mouseX"}}, 20),
        make(A::GetMousePositionY, {{"var", "mouseY"}}, 20),
        make(A::StringFormat, {{"format", "%1x%2"}, {"params", "[\"${screenW}\",\"${screenH}\"]"}, {"var", "screenSize"}}, 40,
             T("Format screen resolution", "Форматирование разрешения экрана", "Bildschirmauflösung formatieren")),
        make(A::SetVariable, {{"var", "total"}, {"value", "0"}}, 30, T("Compute sum 1..5 in a loop", "Подсчёт суммы 1..5 в цикле", "Summe 1..5 in Schleife berechnen")),
        make(A::ForLoop, {{"var", "i"}, {"start", "1"}, {"end", "5"}, {"step", "1"}}, 30),
        make(A::AddVariable, {{"var", "total"}, {"value", "${i}"}}, 25),
        make(A::EndFor, {}, 30),
        make(A::EvalExpression, {{"var", "score"}, {"expr", "round(sin(0.5) * 100) + ${total} * 2"}}, 40,
             T("Evaluate trigonometric expression", "Вычисление формулы с тригонометрией", "Trigonometrischen Ausdruck berechnen")),
        make(A::IfVariableEquals, {{"var", "total"}, {"value", "15"}}, 30, T("Branch on computed result", "Ветвление по результату", "Verzweigung nach Ergebnis")),
        make(A::SetVariable, {{"var", "status"}, {"value", "ok"}}, 20),
        make(A::Else, {}, 20),
        make(A::SetVariable, {{"var", "status"}, {"value", "check"}}, 20),
        make(A::EndIf, {}, 20),
        make(A::StringUppercase, {{"var", "statusUpper"}, {"value", "${status}"}}, 30),
        make(A::Array_Create, {{"name", "items"}}, 20, T("Create and sort numeric array", "Создание и сортировка числового массива", "Zahlen-Array erstellen und sortieren")),
        make(A::Array_Push, {{"name", "items"}, {"value", "42"}}, 20),
        make(A::Array_Push, {{"name", "items"}, {"value", "7"}}, 20),
        make(A::Array_Push, {{"name", "items"}, {"value", "19"}}, 20),
        make(A::Array_Sort, {{"name", "items"}, {"descending", false}, {"numeric", true}}, 30),
        make(A::ArrayJoin, {{"name", "items"}, {"delimiter", ", "}, {"var", "sorted"}}, 30),
        make(A::NamedData_Create, {{"name", "report"}}, 20, T("Build JSON summary object", "Сборка JSON-объекта с результатами", "JSON-Zusammenfassung erstellen")),
        make(A::NamedData_Set, {{"name", "report"}, {"key", "screen"}, {"value", "${screenSize}"}}, 20),
        make(A::NamedData_Set, {{"name", "report"}, {"key", "sum"}, {"value", "${total}"}}, 20),
        make(A::NamedData_Set, {{"name", "report"}, {"key", "status"}, {"value", "${statusUpper}"}}, 20),
        make(A::NamedData_ToJSON, {{"name", "report"}, {"var", "json"}}, 30),
        make(A::CreateSolver, {{"name", "eq"}, {"equation", "2*x + 6 = 14"}}, 30, T("Solve linear equation", "Решение линейного уравнения", "Lineare Gleichung lösen")),
        make(A::Solve, {{"name", "eq"}, {"var", "xVal"}}, 30),
        make(A::MD5, {{"value", "${json}"}, {"var", "digest"}}, 30, T("Compute MD5 checksum of JSON", "Вычисление MD5-хэша для JSON", "MD5-Prüfsumme für JSON berechnen")),
        make(A::MessageBox, {{"text", summaryText}}, 100, T("Show summary dialog", "Показать сводку результатов", "Zusammenfassung anzeigen")),
    };
    return s;
}

void MainWindow::rebuildTrayMenu() {
    if (!tray) return;
    if (QMenu* old = tray->contextMenu()) old->deleteLater();
    auto* trayMenu = new QMenu(this);
    trayMenu->addAction(T("Show / Hide OpenAMK", "Показать / Скрыть OpenAMK", "OpenAMK anzeigen / ausblenden"), this, [this] {
        if (QWidget* modal = QApplication::activeModalWidget()) {
            if (isMinimized() || isHidden()) showNormal();
            raise();
            modal->raise();
            modal->activateWindow();
            return;
        }
        if (isVisible() && !isMinimized()) {
            hide();
        } else {
            showNormal();
            raise();
            activateWindow();
        }
    });
    trayMenu->addSeparator();
    trayMenu->addAction(L("tools.run"), this, [this] { if (!busy()) start(); });
    trayMenu->addAction(L("tools.pause"), this, [this] { pause(); });
    trayMenu->addAction(L("tools.stop"), this, [this] { stop(); });
    trayMenu->addSeparator();
    trayMenu->addAction(L("file.exit"), this, [this] {
        if (active()) stop();
        if (capturing()) endRecording(true);
        if (engine.isBusy()) {
            pendingClose = true;
            return;
        }
        if (editing || utility || QApplication::activeModalWidget()) {
            if (isMinimized() || isHidden()) showNormal();
            raise();
            if (QWidget* modal = QApplication::activeModalWidget()) {
                modal->raise();
                modal->activateWindow();
            } else {
                activateWindow();
            }
            return;
        }
        close();
    });
    tray->setContextMenu(trayMenu);
}

void MainWindow::setupTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable() || QGuiApplication::platformName() == QLatin1String("offscreen")) return;
    tray = new QSystemTrayIcon(qApp->windowIcon(), this);
    tray->setToolTip(QStringLiteral("OpenAMK"));
    rebuildTrayMenu();
    connect(tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            if (isMinimized() || isHidden()) showNormal();
            raise();
            if (QWidget* modal = QApplication::activeModalWidget()) {
                modal->raise();
                modal->activateWindow();
            } else {
                activateWindow();
            }
        }
    });
    tray->show();
}

void MainWindow::startMinimized() {
    if (options.minimizeToTray && tray && tray->isVisible()) {
        hide();
    } else {
        showMinimized();
    }
}

void MainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && isMinimized() &&
        options.minimizeToTray && tray && tray->isVisible() && !playing && !capturing()) {
        QTimer::singleShot(0, this, [this] { if (isMinimized() && !playing && !capturing()) hide(); });
    }
}

void MainWindow::refreshVariablesTable(const QMap<QString, QString>& vars, const QMap<QString, QStringList>& arrays) {
    lastVars = vars;
    lastArrays = arrays;
    if (!varTable) return;
    const bool watchOnly = watchOnlyCheck && watchOnlyCheck->isChecked();
    QStringList pinned, normal;
    for (const QString& w : std::as_const(watchVars)) pinned << w;
    pinned.sort(Qt::CaseInsensitive);
    if (!watchOnly) {
        for (auto it = vars.constBegin(); it != vars.constEnd(); ++it) {
            if (!watchVars.contains(it.key())) normal << it.key();
        }
        normal.sort(Qt::CaseInsensitive);
    }
    QStringList arrayKeys;
    if (!watchOnly) {
        arrayKeys = arrays.keys();
        arrayKeys.sort(Qt::CaseInsensitive);
    }

    QSignalBlocker block(varTable);
    varTable->setRowCount(int(pinned.size() + normal.size() + arrayKeys.size()));
    int r = 0;
    auto addVarRow = [&](const QString& name, bool isPinned) {
        auto* pinItem = new QTableWidgetItem(isPinned ? QStringLiteral("★") : QStringLiteral("☆"));
        pinItem->setTextAlignment(Qt::AlignCenter);
        if (isPinned) pinItem->setForeground(QColor(QStringLiteral("#eab308")));
        auto* nameItem = new QTableWidgetItem(name);
        nameItem->setData(Qt::UserRole, name);
        const bool exists = vars.contains(name);
        auto* valItem = new QTableWidgetItem(exists ? vars.value(name) : T("<unset>", "<не задано>", "<nicht gesetzt>"));
        if (!exists) valItem->setForeground(themePalette().textMuted);
        varTable->setItem(r, 0, pinItem);
        varTable->setItem(r, 1, nameItem);
        varTable->setItem(r, 2, valItem);
        ++r;
    };
    for (const QString& k : pinned) addVarRow(k, true);
    for (const QString& k : normal) addVarRow(k, false);
    for (const QString& ak : arrayKeys) {
        const auto& list = arrays.value(ak);
        auto* pinItem = new QTableWidgetItem(QString());
        auto* nameItem = new QTableWidgetItem(QStringLiteral("%1[%2]").arg(ak).arg(list.size()));
        auto* valItem = new QTableWidgetItem(QStringLiteral("[%1]").arg(list.join(QStringLiteral(", "))));
        varTable->setItem(r, 0, pinItem);
        varTable->setItem(r, 1, nameItem);
        varTable->setItem(r, 2, valItem);
        ++r;
    }
}

void MainWindow::setupPlayback() {
    connect(&engine, &ScriptEngine::logMessage, this, [this](const QString& msg) {
        if (options.enableLog && log) log->appendPlainText(msg);
    });
    connect(&engine, &ScriptEngine::variablesChanged, this, [this](const QMap<QString, QString>& vars) {
        refreshVariablesTable(vars, engine.arrays());
    });
    connect(&engine, &ScriptEngine::visualHighlight, this, [this](const QRect& rect, const QString& label) {
        if (!options.showVisualOverlay || (playing ? simulatePlayback : (dry && dry->isChecked())) ||
            testAttribute(Qt::WA_DontShowOnScreen)) return;
        if (!overlay) overlay = std::make_unique<DebugOverlay>(nullptr);
        overlay->flash(rect, label);
    });
    connect(&engine, &ScriptEngine::notificationRequested, this, [this](const QString& title, const QString& message) {
        if (tray && tray->isVisible()) {
            tray->showMessage(title, message, QSystemTrayIcon::Information, 5000);
        } else if (status) {
            status->setText(QStringLiteral("%1: %2").arg(title, message));
        }
    });
    connect(&engine, &ScriptEngine::beepRequested, this, [] {
        QApplication::beep();
    });
    connect(&engine, &ScriptEngine::stepStarted, this, [this](int index, const QString&) {
        if (external || index < 0 || index >= table->rowCount()) return;
        // Change just the selection, without rebuilding all rows during playback.
        QSignalBlocker block(table);
        if(!table->isRowHidden(index))table->selectRow(index);
    });
    connect(&engine, &ScriptEngine::breakpointHit, this, [this](int index) {
        QString msg = T("Breakpoint at step %1", "Точка останова: шаг %1", "Haltepunkt bei Schritt %1").arg(index + 1);
        if (engine.isInSubscript()) {
            msg += QStringLiteral(" · ") + T("In sub-script", "В подпрограмме", "Im Unterskript");
        }
        status->setText(msg);
        updateDebugHighlight();
        syncState();
    });
    connect(&engine, &ScriptEngine::stateChanged, this, [this](EngineState st) {
        updateTickInterval();
        if (st == EngineState::Paused || st == EngineState::Stepping) updateDebugHighlight();
        else clearDebugHighlight();
        syncState();
        if (playing) refreshPlaybackProgressUi(true);
    });
    engine.setFormHandler([this](const QVariantMap& form, const FormDispatch& dispatch) -> std::optional<QVariantMap> {
        updateTickInterval();
        if (engine.remainingTimeMs() == 0) {
            stop();
            return std::nullopt;
        }
        QTimer deadlineTimer;
        deadlineTimer.setInterval(200);
        connect(&deadlineTimer, &QTimer::timeout, this, [this, &deadlineTimer] {
            if (engine.remainingTimeMs() == 0) {
                deadlineTimer.stop();
                stop();
            }
        });
        if (engine.remainingTimeMs() >= 0) deadlineTimer.start();
        return showScriptForm(this, form, dispatch, [this] {
            const auto st = engine.state();
            if (st == EngineState::Stopped || st == EngineState::Completed || st == EngineState::Error) return true;
            if (engine.remainingTimeMs() == 0) {
                stop();
                return true;
            }
            return false;
        });
    });
    engine.setInputHandler([this](QString prompt, QString initial) -> std::optional<QString> {
        updateTickInterval();
        if (engine.remainingTimeMs() == 0) {
            stop();
            return std::nullopt;
        }
        QInputDialog dlg(this);
        dlg.setWindowTitle(QStringLiteral("OpenAMK"));
        dlg.setLabelText(prompt);
        dlg.setTextEchoMode(QLineEdit::Normal);
        dlg.setTextValue(initial);
        auto conn = connect(&engine, &ScriptEngine::stateChanged, &dlg, [&dlg](EngineState st) {
            if (st == EngineState::Stopped || st == EngineState::Completed || st == EngineState::Error) dlg.reject();
        });
        QTimer deadlineTimer(&dlg);
        deadlineTimer.setInterval(200);
        connect(&deadlineTimer, &QTimer::timeout, &dlg, [this, &dlg, &deadlineTimer] {
            if (engine.remainingTimeMs() == 0) {
                deadlineTimer.stop();
                stop();
                dlg.reject();
            }
        });
        if (engine.remainingTimeMs() >= 0) deadlineTimer.start();
        const bool ok = (dlg.exec() == QDialog::Accepted);
        disconnect(conn);
        if (!ok) return std::nullopt;
        return dlg.textValue();
    });
    engine.setMessageHandler([this](const QString& text, int timeoutMs) {
        updateTickInterval();
        if (engine.remainingTimeMs() == 0) {
            stop();
            return;
        }
        QMessageBox box(QMessageBox::Information, QStringLiteral("OpenAMK"), text, QMessageBox::Ok, this);
        box.setTextFormat(Qt::PlainText);
        if (timeoutMs > 0) QTimer::singleShot(timeoutMs, &box, &QDialog::accept);
        auto conn = connect(&engine, &ScriptEngine::stateChanged, &box, [&box](EngineState st) {
            if (st == EngineState::Stopped || st == EngineState::Completed || st == EngineState::Error) box.reject();
        });
        QTimer deadlineTimer(&box);
        deadlineTimer.setInterval(200);
        connect(&deadlineTimer, &QTimer::timeout, &box, [this, &box, &deadlineTimer] {
            if (engine.remainingTimeMs() == 0) {
                deadlineTimer.stop();
                stop();
                box.reject();
            }
        });
        if (engine.remainingTimeMs() >= 0) deadlineTimer.start();
        box.exec();
        disconnect(conn);
    });

    scheduler.canStart = [this] {
        return !busy() && !QApplication::activeModalWidget() && !QApplication::activePopupWidget();
    };
    scheduler.launchHandler = [this](const ScheduledTask& task) -> bool {
        if (busy() || task.scriptPath.isEmpty() || QApplication::activeModalWidget() ||
            QApplication::activePopupWidget()) return false;
        return start(false, task.scriptPath);
    };
    scheduler.setTasks(AppSettingsStore::loadScheduledTasks());
    connect(&scheduler, &SchedulerService::taskTriggered, this, [this](const ScheduledTask&) {
        AppSettingsStore::saveScheduledTasks(scheduler.tasks());
    });
    scheduler.start();

    triggers.canStart = [this] {
        return !busy() && !QApplication::activeModalWidget() && !QApplication::activePopupWidget();
    };
    triggers.launchHandler = [this](const EventTrigger& tr) -> bool {
        if (busy() || tr.scriptPath.isEmpty() || QApplication::activeModalWidget() ||
            QApplication::activePopupWidget()) return false;
        return start(false, tr.scriptPath);
    };
    triggers.listWindows = [this] {
        return native.windows ? native.windows->listWindows() : QVector<WindowInfo>{};
    };
    triggers.setTriggers(AppSettingsStore::loadEventTriggers());
    connect(&triggers, &TriggerService::triggerFired, this, [this](const EventTrigger&) {
        AppSettingsStore::saveEventTriggers(triggers.triggers());
    });
    triggers.start();

    recordCountdownTimer.setInterval(1000);
    connect(&recordCountdownTimer, &QTimer::timeout, this, [this] {
        --recordCountdownLeft;
        if (recordCountdownLeft <= 0) {
            recordCountdownTimer.stop();
            beginRecordingNow();
        } else {
            const QString txt = T("Rec in %1 s…", "Запись через %1 с…", "Aufn. in %1 s…").arg(recordCountdownLeft);
            status->setText(txt);
            if (recordStatus) recordStatus->setText(txt);
        }
    });

    tick.setInterval(40);
    connect(&tick, &QTimer::timeout, this, [this] { updatePlayback(); });
    tick.start();

    native.hotkeys->setCallback([this](int id) { handleHotkey(id); });
    bindShortcuts();
}

void MainWindow::bindShortcuts() {
    if (!native.hotkeys) return;
    native.hotkeys->setCallback([this](int id) { handleHotkey(id); });
    native.hotkeys->unregisterAll();
    const auto& hk = options.hotkeys;
    if (playing || capturing() || utility) {
        // Escape must remain available to the OS, dialogs and screen snipper when idle.
        if (!hk.emergencyStop.isEmpty()) native.hotkeys->registerHotkey(HkEmergencyStop, hk.emergencyStop);
        if (!hk.stopPlay.isEmpty()) native.hotkeys->registerHotkey(HkStopPlay, hk.stopPlay);
        if (utility && !hk.startPlay.isEmpty()) native.hotkeys->registerHotkey(HkStartPlay, hk.startPlay);
        if (playing && !hk.pausePlay.isEmpty()) native.hotkeys->registerHotkey(HkPausePlay, hk.pausePlay);
        if (capturing() && !hk.recordToggle.isEmpty()) native.hotkeys->registerHotkey(HkRecordToggle, hk.recordToggle);
        return;
    }
    if (!hk.startPlay.isEmpty())     native.hotkeys->registerHotkey(HkStartPlay, hk.startPlay);
    if (!hk.recordToggle.isEmpty())  native.hotkeys->registerHotkey(HkRecordToggle, hk.recordToggle);
    if (!hk.cutPicture.isEmpty())    native.hotkeys->registerHotkey(HkCutPicture, hk.cutPicture);

    for (int i = 0; i < bindings.size(); ++i) {
        const auto& b = bindings.at(i);
        if (b.enabled && !b.hotkey.isEmpty() && !b.scriptPath.isEmpty()) {
            native.hotkeys->registerHotkey(HkUserBase + i, b.hotkey);
        }
    }
}

void MainWindow::handleHotkey(int id) {
    if (utility) {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog && dialog->property("automationTool").toBool()) {
            if (id == HkStartPlay) {
                if (auto* btn = dialog->findChild<QPushButton*>("toolStartBtn"); btn && btn->isEnabled()) btn->click();
                return;
            }
            if (id == HkStopPlay || id == HkEmergencyStop) {
                if (auto* btn = dialog->findChild<QPushButton*>("toolStopBtn"); btn && btn->isEnabled()) {
                    btn->click();
                } else if (id == HkEmergencyStop) {
                    dialog->reject();
                }
                return;
            }
        }
        return;
    }
    if (id == HkEmergencyStop || id == HkStopPlay) {
        if (active() || capturing()) stop();
        return;
    }
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget() || editing) return;
    if (id == HkPausePlay) {
        if (active()) pause();
        return;
    }
    if (id == HkRecordToggle) {
        if (capturing()) endRecording();
        else if (!busy()) record();
        return;
    }
    if (id == HkCutPicture) {
        if (!busy()) quickSmartClick(A::SearchPicture, true);
        return;
    }
    if (id == HkStartPlay) {
        if (!busy()) start(false);
        return;
    }
    if (id >= HkUserBase) {
        const int idx = id - HkUserBase;
        if (idx >= 0 && idx < bindings.size() && !busy()) {
            start(false, bindings.at(idx).scriptPath);
        }
    }
}

bool MainWindow::active() const {
    const auto st = engine.state();
    return playing && (st == EngineState::Running || st == EngineState::Paused || st == EngineState::Stepping);
}

bool MainWindow::busy() const {
    return playing || capturing() || utility || editing || engine.isBusy();
}

bool MainWindow::capturing() const {
    return recording || recordCountdownTimer.isActive();
}

void MainWindow::resetDocument(Script next, const QString& file) {
    collapsed.clear();
    script = std::move(next);
    filename = file;
    if (script.name.isEmpty()) script.name = L("app.untitled");
    applyPlayOptionsToUi(script.hasPlayOptions ? script.playOptions : PlayOptions{});
    history.clear(script);
    saved = ScriptIO::serializeToJson(script);
    dirty = false;
    if (log) log->clear();
    refreshVariablesTable({}, {});
    if (details) details->hide();
    if (status) status->setText(L("app.ready"));
    refresh(script.actions.isEmpty() ? -1 : 0);
    saveCurrentTabState();
    updateTabBar();
}

void MainWindow::rememberFile() {
    if (filename.isEmpty()) return;
    AppSettingsStore::addRecentFile(filename);
    options.recentFiles.removeAll(filename);
    options.recentFiles.prepend(filename);
    while (options.recentFiles.size() > 10) options.recentFiles.removeLast();
    options.lastFilePath = filename;
}

bool MainWindow::load(const QString& file) {
    if (busy()) return false;
    const QString absPath = QFileInfo(file).absoluteFilePath();
    saveCurrentTabState();
    for (int i = 0; i < tabs.size(); ++i) {
        if (sameScriptFilePath(tabs.at(i).filename, absPath)) {
            loadTabState(i);
            return true;
        }
    }
    Script loaded;
    QString err;
    if (!ScriptIO::loadFromFile(file, loaded, &err)) {
        showError(L("msg.file_error").arg(err));
        return false;
    }
    const bool currentBlank = script.actions.isEmpty() && filename.isEmpty() && !dirty;
    if (!currentBlank) {
        newTab();
    }
    if (file.endsWith(".amk",Qt::CaseInsensitive)) {
        loaded.name=QFileInfo(file).completeBaseName();
        resetDocument(std::move(loaded),{});
        dirty=true;
        dry->setChecked(true);
        saveCurrentTabState();
        syncState();
        status->setText(T("AMK import · verify steps before live playback","Импорт AMK · проверьте шаги перед запуском","AMK-Import · Schritte vor Ausführung prüfen"));
        return true;
    }
    resetDocument(std::move(loaded), absPath);
    rememberFile();
    return true;
}

bool MainWindow::canReplace() {
    if (busy()) return false;
    if (!dirty) return true;
    const auto ans = QMessageBox::question(
        this, QStringLiteral("OpenAMK"), L("msg.save_changes"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (ans == QMessageBox::Cancel) return false;
    if (ans == QMessageBox::Discard) return true;
    return save(false);
}

bool MainWindow::save(bool choose) {
    QString path = filename;
    if (choose || path.isEmpty()) {
        path = QFileDialog::getSaveFileName(this, L("file.save_as"), path, kScriptFilter);
        if (path.isEmpty()) return false;
        if (!path.endsWith(QStringLiteral(".oamk"), Qt::CaseInsensitive)) {
            path += QStringLiteral(".oamk");
        }
    }
    Script draft = script;
    draft.hasPlayOptions = true;
    draft.playOptions = playOptions();
    if (draft.name.isEmpty() || draft.name == QStringLiteral("Untitled") || draft.name == L("app.untitled") ||
        (!filename.isEmpty() && QFileInfo(filename).completeBaseName() == draft.name)) {
        draft.name = QFileInfo(path).completeBaseName();
    }
    QString err;
    if (!ScriptIO::saveToFile(path, draft, &err)) {
        showError(L("msg.file_error").arg(err));
        return false;
    }
    script = std::move(draft);
    filename = QFileInfo(path).absoluteFilePath();
    saved = ScriptIO::serializeToJson(script);
    dirty = false;
    rememberFile();
    saveCurrentTabState();
    updateTabBar();
    syncState();
    return true;
}

void MainWindow::compile() {
    if (script.actions.isEmpty()) {
        QMessageBox::warning(this, L("dlg.compile.title"), L("dlg.compile.empty"));
        return;
    }
    QDialog d(this);
    d.setWindowTitle(L("dlg.compile.title"));
    d.resize(470, 145);
    auto* form = new QFormLayout(&d);
    auto* runnerEdit = new QLineEdit(findRunnerBinary());
    const auto base = filename.isEmpty() ? QStringLiteral("OpenAMKScript") : QFileInfo(filename).completeBaseName();
    auto* outEdit = new QLineEdit(QDir::homePath() + QLatin1Char('/') +
#if defined(Q_OS_WIN)
        base + QLatin1Char('/') + base + QStringLiteral(".exe")
#elif defined(Q_OS_MACOS)
        base + QStringLiteral(".app")
#else
        base
#endif
    );
    auto makeBrowse = [&d](QLineEdit* target, bool saveMode, const QString& filter) {
        auto* row = new QHBoxLayout;
        row->addWidget(target, 1);
        auto* btn = new QPushButton(L("dlg.compile.browse"));
        row->addWidget(btn);
        QObject::connect(btn, &QPushButton::clicked, &d, [target, saveMode, filter, &d] {
            const QString chosen = saveMode
                ? QFileDialog::getSaveFileName(&d, L("dlg.compile.title"), target->text(), filter)
                : QFileDialog::getOpenFileName(&d, L("dlg.compile.title"), target->text(), filter);
            if (!chosen.isEmpty()) target->setText(chosen);
        });
        return row;
    };
#if defined(Q_OS_WIN)
    const QString exeFilter = QStringLiteral("Executable (*.exe)");
#elif defined(Q_OS_MACOS)
    const QString exeFilter = QStringLiteral("macOS Application (*.app);;Unix Executable (*)");
#else
    const QString exeFilter = QStringLiteral("All files (*)");
#endif
    form->addRow(L("dlg.compile.runner"), makeBrowse(runnerEdit, false, exeFilter));
    form->addRow(L("dlg.compile.output"), makeBrowse(outEdit, true, exeFilter));
    auto* iconEdit = new QLineEdit;
#if defined(Q_OS_WIN)
    iconEdit->setPlaceholderText(T("Optional (.ico)", "Необязательно (.ico)", "Optional (.ico)"));
    const QString iconFilter = QStringLiteral("Icon (*.ico);;All files (*)");
#elif defined(Q_OS_MACOS)
    iconEdit->setPlaceholderText(T("Optional (.icns)", "Необязательно (.icns)", "Optional (.icns)"));
    const QString iconFilter = QStringLiteral("macOS Icon (*.icns);;All files (*)");
#else
    iconEdit->setPlaceholderText(T("Optional (.png / .svg — creates .desktop)", "Необязательно (.png / .svg — создаст .desktop)", "Optional (.png / .svg — erstellt .desktop)"));
    const QString iconFilter = QStringLiteral("Icon (*.png *.svg);;All files (*)");
#endif
    form->addRow(T("Icon", "Иконка", "Symbol"), makeBrowse(iconEdit, false, iconFilter));
    auto* copyEdit = new QLineEdit;
    copyEdit->setPlaceholderText(T("Optional copyright notice", "Необязательно: авторские права", "Optionaler Urheberrechtshinweis"));
    form->addRow(T("Copyright", "Авторские права", "Urheberrecht"), copyEdit);
#if defined(Q_OS_WIN)
    auto* note = new QLabel(T("Use a separate folder. OpenAMK will copy the required Qt DLLs there.",
        "Выберите отдельную папку. OpenAMK скопирует туда необходимые библиотеки Qt.",
        "Verwenden Sie einen eigenen Ordner für die Anwendung und die benötigten Qt-Bibliotheken."));
    note->setWordWrap(true);
    form->addRow(note);
#elif !defined(Q_OS_MACOS)
    auto* note = new QLabel(T("Creates a native Linux executable (ELF, chmod +x). Adding an icon also creates a clickable .desktop launcher.",
        "Создаётся нативный исполняемый файл Linux (ELF, chmod +x). Если указать иконку, рядом создастся ярлык .desktop.",
        "Erstellt eine native Linux-Datei (ELF, chmod +x). Mit Symbol wird zusätzlich eine .desktop-Verknüpfung erstellt."));
    note->setWordWrap(true);
    form->addRow(note);
#endif
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    btns->button(QDialogButtonBox::Ok)->setText(L("dlg.compile.ok"));
    form->addRow(btns);
    connect(btns, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;

    const auto runner = runnerEdit->text().trimmed();
    auto output = outEdit->text().trimmed();
    if (output.isEmpty() || !QFileInfo(runner).isFile()) {
        showError(T("Choose a runner and an output path.", "Укажите раннер и выходной файл.",
                    "Runner und Ausgabepfad auswählen."));
        return;
    }
#ifdef Q_OS_WIN
    if (!output.endsWith(".exe", Qt::CaseInsensitive)) output += ".exe";
#endif
    const QFileInfo target(output);
    const bool isMacAppBundle = output.endsWith(QStringLiteral(".app"), Qt::CaseInsensitive);
    if ((target.isDir() && !isMacAppBundle) || target.isSymLink() || target == QFileInfo(runner) ||
        target == QFileInfo(QCoreApplication::applicationFilePath()) ||
        (!filename.isEmpty() && target == QFileInfo(filename))) {
        showError(T("Choose a different output file.", "Выберите другой выходной файл.",
                    "Eine andere Ausgabedatei auswählen."));
        return;
    }
    if (target.exists() && QMessageBox::question(this, d.windowTitle(),
        T("Replace %1?", "Заменить %1?", "%1 ersetzen?").arg(output),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
#ifdef Q_OS_WIN
    const auto failed = deployRuntime(runner, output);
    if (!failed.isEmpty()) {
        showError(T("Cannot copy the Qt runtime. Check the runner folder and select an empty output directory.\n%1",
                    "Не удалось скопировать библиотеки Qt. Проверьте папку раннера и выберите пустую папку для результата.\n%1",
                    "Qt-Bibliotheken konnten nicht kopiert werden. Runner-Ordner prüfen und leeren Zielordner wählen.\n%1")
                      .arg(failed));
        return;
    }
#endif
    CompileMetadata meta;
    meta.iconPath = iconEdit->text().trimmed();
    meta.copyright = copyEdit->text().trimmed();
    QString err;
    if (!Packager::compileToExe(runner, script, playOptions(), output, &err, meta)) {
        showError(err);
        return;
    }
    QMessageBox::information(this, L("dlg.compile.title"), L("dlg.compile.success").arg(output) +
        T("\nDouble-click the generated executable to run it. Use --dry-run to simulate without OS input.",
          "\nЗапустите созданный файл для выполнения сценария. Ключ --dry-run запускает тестовый прогон без ввода.",
          "\nStarten Sie die erzeugte Datei zum Ausführen. Mit --dry-run erfolgt eine Simulation ohne Eingabe."));
}

void MainWindow::quickSmartClick(ActionType type, bool fromScreen) {
    if (busy()) return;
    QImage captured;
    if (fromScreen) {
        QScopedValueRollback capturingImage(editing, true);
        if (!captureScreenTemplate(this, native, captured)) {
            raise();
            activateWindow();
            return;
        }
    } else {
        const QString path = QFileDialog::getOpenFileName(
            this, L("dlg.search_pic.load"), {},
            T("Images", "Изображения", "Bilder") + QStringLiteral(" (*.png *.bmp *.jpg *.jpeg *.webp)"));
        if (path.isEmpty()) return;
        QImageReader reader(path);
        reader.setAutoTransform(true);
        captured = reader.read();
        if (captured.isNull()) {
            showError(reader.errorString());
            return;
        }
    }

    if (isMinimized() || isHidden()) showNormal();
    raise();
    activateWindow();

    Action a;
    a.type = type;
    a.delayMs = options.defaultDelayMs;
    const QString imageId = QStringLiteral("img_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
    a.params.insert(QStringLiteral("imageId"), imageId);
    a.params.insert(QStringLiteral("clickOnFound"), type == A::SearchPicture);

    Script draft = script;
    draft.embeddedImages.insert(imageId, VisionEngine::encodePng(captured));

    if (!editDraft(a, draft)) return;

    const auto sel = selected();
    const int pos = sel.isEmpty() ? draft.actions.size() : (sel.last() + 1);
    const int row = insertStep(draft, pos, a);
    commit(std::move(draft), row);
}

bool MainWindow::editDraft(Action& action, Script& draft, bool snip) {
    // The editor can run nested capture dialogs. Do not steal input or dispatch
    // a second recording / scheduled run while those dialogs own the screen.
    QScopedValueRollback modal(editing, true);
    native.hotkeys->unregisterAll();
    const bool accepted = editAction(this, action, draft, native, snip);
    bindShortcuts();
    return accepted;
}

void MainWindow::insertWithParams(ActionType type, const QVariantMap& initialParams) {
    if (busy()) return;
    Action a;
    a.type = type;
    a.delayMs = (type == A::Comment || isBlockClose(type) || type == A::Else || type == A::Catch || isSwitchBranch(type))
                    ? 0
                    : options.defaultDelayMs;
    a.params = initialParams;

    Script draft = script;
    if (type!=A::MouseClick && type!=A::MouseDoubleClick && !editDraft(a, draft, false)) return;

    const auto sel = selected();
    const int pos = sel.isEmpty() ? draft.actions.size() : (sel.last() + 1);
    const int row = insertStep(draft, pos, a);
    commit(std::move(draft), row);
}

void MainWindow::insert(ActionType type, bool snip) {
    if (busy()) return;
    if (snip && (type == A::SearchPicture || type == A::IfPictureExists)) {
        quickSmartClick(type, true);
        return;
    }
    Action a;
    a.type = type;
    a.delayMs = (type == A::Comment || isBlockClose(type) || type == A::Else || type == A::Catch || isSwitchBranch(type))
                    ? 0
                    : options.defaultDelayMs;
    if (type == A::Delay) a.params.insert(QStringLiteral("ms"), options.defaultDelayMs);

    Script draft = script;
    if (!editDraft(a, draft, snip)) return;

    const auto sel = selected();
    const int pos = sel.isEmpty() ? draft.actions.size() : (sel.last() + 1);
    const int row = insertStep(draft, pos, a);
    commit(std::move(draft), row);
}

bool MainWindow::insertRecording(QVector<RecordedEvent> events) {
    if (events.isEmpty()) {
        status->setText(L("app.ready"));
        return false;
    }
    Action a;
    a.type = A::PlayRecord;
    a.delayMs = options.defaultDelayMs;
    a.params.insert(QStringLiteral("mode"), QStringLiteral("fixed"));
    a.params.insert(QStringLiteral("speedPercent"), 100);
    a.recordedEvents = std::move(events);

    Script draft = script;
    if (!editDraft(a, draft)) {
        status->setText(L("msg.stopped"));
        return false;
    }
    const auto sel = selected();
    const int pos = sel.isEmpty() ? draft.actions.size() : (sel.last() + 1);
    draft.actions.insert(pos, a);
    commit(std::move(draft), pos);
    status->setText(L("dlg.record.events").arg(a.recordedEvents.size()));
    return true;
}

void MainWindow::edit() {
    if (busy()) return;
    const auto sel = selected();
    if (sel.size() != 1) return;
    const int idx = sel.first();
    Script draft = script;
    Action copyAction = draft.actions.at(idx);
    if (!editDraft(copyAction, draft)) return;
    draft.actions[idx] = std::move(copyAction);
    commit(std::move(draft), idx);
}

void MainWindow::commit(Script next, int row) {
    // Preserve unrelated imported assets. Remove an image only when an edit
    // or deletion has removed its last primary or neighboring reference.
    auto removed = referencedImages(script.actions);
    removed.subtract(referencedImages(next.actions));
    for (const auto& id : std::as_const(removed)) next.embeddedImages.remove(id);
    script = std::move(next);
    history.push(script);
    dirty = (ScriptIO::serializeToJson(script) != saved);
    refresh(row);
}

void MainWindow::updateFolds(){
    const int current=table->currentRow();
    int visible=current;
    for(int i=0;i<table->rowCount();++i){
        auto* item=table->item(i,0);
        const int parent=item->data(Qt::UserRole+1).toInt();
        if(item->data(Qt::UserRole).isValid())item->setData(Qt::UserRole,collapsed.contains(script.actions.at(i).id));
        const bool hide=parent>=0 && (table->isRowHidden(parent) || table->item(parent,0)->data(Qt::UserRole).toBool());
        if(table->isRowHidden(i)!=hide)table->setRowHidden(i,hide);
    }
    while(visible>=0 && table->isRowHidden(visible))visible=table->item(visible,0)->data(Qt::UserRole+1).toInt();
    if(visible>=0 && visible!=current)table->selectRow(visible);
}
void MainWindow::showStep(int row){
    if(table->isRowHidden(row)){
        for(int p=table->item(row,0)->data(Qt::UserRole+1).toInt();p>=0;p=table->item(p,0)->data(Qt::UserRole+1).toInt())
            collapsed.remove(script.actions.at(p).id);
        updateFolds();
    }
    table->selectRow(row);
}

void MainWindow::clearDebugHighlight() {
    if (!table || debugHighlightRow < 0 || debugHighlightRow >= table->rowCount()) {
        debugHighlightRow = -1;
        return;
    }
    const int r = debugHighlightRow;
    debugHighlightRow = -1;
    const auto pal = themePalette();
    const bool disabled = (r < script.actions.size() && !script.actions.at(r).enabled);
    const QBrush bg = disabled ? QBrush(pal.disabledBg) : QBrush();
    if (auto* item0 = table->item(r, 0)) {
        const QString txt = item0->text();
        if (txt.startsWith(QStringLiteral("▶ "))) item0->setText(txt.mid(2));
    }
    for (int c = 0; c < table->columnCount(); ++c) {
        if (auto* it = table->item(r, c)) it->setBackground(bg);
    }
}

void MainWindow::updateDebugHighlight() {
    clearDebugHighlight();
    if (!table || external || !playing) return;
    const auto st = engine.state();
    if (st != EngineState::Paused && st != EngineState::Stepping) return;
    const int nextPc = engine.currentStepIndex();
    if (nextPc < 0 || nextPc >= table->rowCount()) return;
    debugHighlightRow = nextPc;
    const auto pal = themePalette();
    if (auto* item0 = table->item(nextPc, 0)) {
        if (!item0->text().startsWith(QStringLiteral("▶ "))) {
            item0->setText(QStringLiteral("▶ ") + item0->text());
        }
    }
    for (int c = 0; c < table->columnCount(); ++c) {
        if (auto* it = table->item(nextPc, c)) it->setBackground(pal.debugHighlightBg);
    }
    showStep(nextPc);
    if (auto* item1 = table->item(nextPc, 1)) table->scrollToItem(item1);
}

void MainWindow::refresh(int focusRow) {
    QSignalBlocker block(table);
    debugHighlightRow = -1;
    table->setRowCount(0);
    table->setRowCount(int(script.actions.size()));
    if (empty) empty->setVisible(script.actions.isEmpty());

    const auto pal = themePalette();
    const auto outline=stepOutline(script.actions);
    for(int i=0;i<script.actions.size();++i){
        const auto& a=script.actions[i];
        const auto& node=outline[i];
        const auto number=options.shortIndex?node.number.section('.',-1):node.number;
        auto* stepItem=new QTableWidgetItem(number+"  "+a.comment);
        stepItem->setData(Qt::UserRole+1,node.parent);
        if(node.last>i)stepItem->setData(Qt::UserRole,collapsed.contains(a.id));
        stepItem->setToolTip(a.comment);
        if (a.breakpoint) {
            stepItem->setForeground(pal.accentError);
            stepItem->setText("● "+stepItem->text());
        }
        const int depth = node.depth;
        const QString prefix = QString(qMin(24, depth) * 4, QLatin1Char(' '));
        auto* descItem = new QTableWidgetItem(prefix + describeStep(a));
        descItem->setToolTip(QStringLiteral("<qt>") + descItem->text().trimmed().left(1024).toHtmlEscaped() + QStringLiteral("</qt>"));
        if (a.type == A::SearchPicture || a.type == A::IfPictureExists) {
            const auto png = script.embeddedImages.value(a.params.value("imageId").toString());
            QPixmap thumbnail;
            if (thumbnail.loadFromData(png, "PNG"))
                descItem->setIcon(QIcon(thumbnail.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        }
        auto* delayItem = new QTableWidgetItem(a.type == A::Delay ? a.params.value("afterMs",0).toString()
                                                                : QString::number(a.delayMs));
        delayItem->setText(delayItem->text()+" "+T("ms","мс","ms"));
        delayItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);

        if (!a.enabled) {
            QFont f = stepItem->font();
            f.setItalic(true);
            for (auto* cell : {stepItem, descItem, delayItem}) {
                cell->setForeground(pal.textMuted);
                cell->setBackground(pal.disabledBg);
                cell->setFont(f);
            }
        }

        table->setItem(i, 0, stepItem);
        table->setItem(i, 1, descItem);
        table->setItem(i, 2, delayItem);

    }
    updateFolds();
    if(focusRow>=0 && focusRow<table->rowCount())showStep(focusRow);
    syncState();
}

void MainWindow::syncState() {
    const QString base = filename.isEmpty() ? L("app.untitled") : QFileInfo(filename).fileName();
    setWindowTitle((dirty ? QStringLiteral("* ") : QString()) + base + QStringLiteral(" — ") + L("app.title"));
    updateTabBar();

    const bool isRec = capturing();
    const bool isBusy = busy();
    const bool isPlaying = active();
    if (tabBar) tabBar->setEnabled(!isBusy);
    if (newTabBtn) newTabBtn->setEnabled(!isBusy);
    if (table) table->setDragEnabled(!isBusy);
    if (playPanel && playPanel->parentWidget()) playPanel->parentWidget()->setEnabled(!isBusy);
    const bool hasSel = table->selectionModel()->hasSelection();

    for (auto* a : mutating) a->setEnabled(!isBusy);
    for (auto* a : selectionOnly) a->setEnabled(!isBusy && hasSel);
    if (exportRecord || expandRecord || exportPicAct) {
        const auto rows = table->selectionModel()->selectedRows();
        const bool single = !isBusy && rows.size() == 1 && rows.first().row() < script.actions.size();
        const bool isRecRow = single && script.actions.at(rows.first().row()).type == A::PlayRecord;
        const bool hasPic = single && !script.actions.at(rows.first().row()).params.value("imageId").toString().isEmpty();
        if (exportRecord) exportRecord->setEnabled(isRecRow);
        if (expandRecord) expandRecord->setEnabled(isRecRow);
        if (exportPicAct) exportPicAct->setEnabled(hasPic);
    }
    if (undo) undo->setEnabled(!isBusy && history.canUndo());
    if (redo) redo->setEnabled(!isBusy && history.canRedo());
    if (pasteAction) pasteAction->setEnabled(!isBusy && !copied.actions.isEmpty());
    if (playAction) playAction->setEnabled(!isBusy);
    if (recAction) {
        recAction->setEnabled(!isBusy || isRec);
        recAction->setToolTip(T("Record mouse and keyboard actions (%1)",
                                "Запись действий мыши и клавиатуры (%1)",
                                "Maus- und Tastaturaktionen aufzeichnen (%1)").arg(options.hotkeys.recordToggle));
    }
    if (recBtn) {
        if (recBtn->property("recording").toBool() != isRec) {
            recBtn->setProperty("recording", isRec);
            recBtn->style()->unpolish(recBtn);
            recBtn->style()->polish(recBtn);
        }
        recBtn->setToolTip(recAction ? recAction->toolTip() : QString());
    }
    if (smartBtn) {
        smartBtn->setToolTip(T("Smart Click — cut target image from screen (%1)",
                               "Умный клик — вырезать элемент с экрана (%1)",
                               "Smart-Klick — Zielbild vom Bildschirm ausschneiden (%1)").arg(options.hotkeys.cutPicture));
    }
    if (pauseAction && bar) {
        pauseAction->setEnabled(isPlaying);
        QAction* anchor = stopRemainAction ? stopRemainAction : playAction;
        auto toggle = [this, anchor](QAction* a, bool show) {
            if (show && !bar->actions().contains(a)) bar->insertAction(anchor, a);
            if (!show && bar->actions().contains(a)) bar->removeAction(a);
        };
        toggle(pauseAction, isPlaying);
        toggle(stopAction, isPlaying || isRec);
    }
    if (stopRemainAction && stopRemainLabel) {
        const QString rem = isPlaying ? playbackRemainingText() : QString();
        if (stopRemainLabel->text() != rem) stopRemainLabel->setText(rem);
        stopRemainAction->setVisible(isPlaying && !rem.isEmpty());
    }
    statusBar()->setVisible(isBusy || native.isWayland);
    if (stopAction) stopAction->setEnabled(isPlaying || isRec);
    const bool canStep = (isPlaying && !engine.isBusy()) || (!isBusy && !script.actions.isEmpty());
    if (stepAction) stepAction->setEnabled(canStep);
    if (stepIntoAction) stepIntoAction->setEnabled(canStep);
    if (rail) rail->setEnabled(!isBusy);
    if (empty) empty->setEnabled(!isBusy);
    if (playPanel) playPanel->setEnabled(!isBusy);
    if (dry) dry->setEnabled(!isBusy);

    if (stats) {
        const bool simulate = dry->isChecked();
        const auto pal = themePalette();
        stats->setStyleSheet(simulate ? QString() : QStringLiteral("color:%1; font-weight:600;").arg(pal.accentError.name()));
        stats->setText(QStringLiteral("%1 · %2 · %3 %4")
                           .arg(simulate ? T("Simulation", "Симуляция", "Simulation")
                                         : T("Live input", "Реальный ввод", "Echte Eingabe"), native.backendName)
                           .arg(script.actions.size())
                           .arg(T("steps", "шаг.", "Schritte")));
    }
}

QList<int> MainWindow::selected() const {
    QSet<int> rows;
    for (const auto& idx : table->selectionModel()->selectedRows()) rows.insert(idx.row());
    QList<int> sorted = rows.values();
    std::sort(sorted.begin(), sorted.end());
    return sorted;
}

void MainWindow::copy(bool cut) {
    const auto rows = expandCollapsedSelection(script, collapsed, selected());
    if (rows.isEmpty()) return;
    copied.clear();
    for (int r : rows) copied.actions.append(script.actions.at(r));
    const auto ids = referencedImages(copied.actions);
    for (const auto& id : ids) {
        if (script.embeddedImages.contains(id))
            copied.embeddedImages.insert(id, script.embeddedImages.value(id));
    }
    if (cut) erase();
    else syncState();
}

void MainWindow::paste() {
    if (copied.actions.isEmpty()) return;
    const auto rows = expandCollapsedSelection(script, collapsed, selected());
    const int pos = rows.isEmpty() ? int(script.actions.size()) : rows.last()+1;
    Script draft = script;
    QString error;
    if (!transfer::insertSteps(copied,draft,pos,error)) {
        showError(error);
        return;
    }
    commit(std::move(draft), pos + int(copied.actions.size()) - 1);
}

void MainWindow::erase() {
    const auto rows = expandCollapsedSelection(script, collapsed, selected());
    if (rows.isEmpty()) return;
    Script draft = script;
    for (int i = rows.size() - 1; i >= 0; --i) {
        draft.actions.removeAt(rows.at(i));
    }
    const int focus = std::min(rows.first(), static_cast<int>(draft.actions.size()) - 1);
    commit(std::move(draft), focus);
}

void MainWindow::move(int direction) {
    const auto rows = expandCollapsedSelection(script, collapsed, selected());
    if (rows.isEmpty() || direction == 0) return;
    const bool contiguous = (rows.last() - rows.first() + 1 == int(rows.size()));
    if (contiguous) {
        const auto outline = stepOutline(script.actions);
        auto isRowCollapsedHidden = [&](int idx) {
            for (int p = outline.at(idx).parent; p >= 0; p = outline.at(p).parent) {
                if (collapsed.contains(script.actions.at(p).id)) return true;
            }
            return false;
        };
        if (direction < 0) {
            if (rows.first() == 0) return;
            int target = rows.first() - 1;
            while (target > 0 && isRowCollapsedHidden(target)) --target;
            moveRowsTo(rows, target);
            return;
        }
        int after = rows.last() + 1;
        if (after >= int(script.actions.size())) return;
        if (collapsed.contains(script.actions.at(after).id) && outline.at(after).last > after) {
            after = outline.at(after).last;
        }
        moveRowsTo(rows, after + 1);
        return;
    }

    Script draft = script;
    int first = rows.first();
    int last = rows.last();
    if (direction < 0 && first == 0) return;
    if (direction > 0 && last + 1 >= int(draft.actions.size())) return;

    if (direction < 0) {
        for (int r : rows) draft.actions.swapItemsAt(r, r - 1);
        first -= 1;
    } else {
        for (int i = int(rows.size()) - 1; i >= 0; --i) {
            const int r = rows.at(i);
            draft.actions.swapItemsAt(r, r + 1);
        }
        first += 1;
    }
    commit(std::move(draft), first);
    QItemSelection selection;
    for (int row : rows) {
        const int movedRow = row + direction;
        if (movedRow >= 0 && movedRow < table->rowCount() && !table->isRowHidden(movedRow)) {
            selection.select(table->model()->index(movedRow, 0), table->model()->index(movedRow, 2));
        }
    }
    if (!selection.isEmpty()) {
        table->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    }
}

void MainWindow::moveRowsTo(const QList<int>& rows, int insertBeforeRow) {
    if (rows.isEmpty() || script.actions.isEmpty()) return;
    const QList<int> toMove = expandCollapsedSelection(script, collapsed, rows);
    if (toMove.isEmpty()) return;

    int target = std::clamp(insertBeforeRow, 0, int(script.actions.size()));
    int removedBefore = 0;
    for (int r : toMove) {
        if (r < target) ++removedBefore;
    }
    const int dest = target - removedBefore;
    if (dest == toMove.first() && toMove.last() - toMove.first() + 1 == toMove.size()) return;

    Script draft = script;
    QVector<Action> moved;
    moved.reserve(toMove.size());
    for (int r : toMove) moved.append(draft.actions.at(r));
    for (int i = toMove.size() - 1; i >= 0; --i) draft.actions.removeAt(toMove.at(i));
    for (int i = 0; i < moved.size(); ++i) draft.actions.insert(dest + i, moved.at(i));
    commit(std::move(draft), dest);
    QItemSelection selection;
    for (int i = 0; i < moved.size(); ++i) {
        const int r = dest + i;
        if (r >= 0 && r < table->rowCount() && !table->isRowHidden(r)) {
            selection.select(table->model()->index(r, 0), table->model()->index(r, 2));
        }
    }
    if (!selection.isEmpty()) {
        table->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    }
}

void MainWindow::findReplace() {
    if (script.actions.isEmpty()) return;
    const QList<int> initialSelection = expandCollapsedSelection(script, collapsed, selected());
    QDialog d(this);
    d.setWindowTitle(T("Find and Replace", "Найти и заменить", "Suchen und Ersetzen"));
    d.resize(440, 170);
    auto* lay = new QVBoxLayout(&d);
    auto* f = new QFormLayout;
    auto* findEdit = new QLineEdit(search);
    auto* replEdit = new QLineEdit;
    auto* csBox = new QCheckBox(T("Case Sensitive", "Учитывать регистр", "Groß-/Kleinschreibung"));
    csBox->setChecked(caseSensitive);
    auto* selBox = new QCheckBox(L("dlg.batch.selected_only"));
    selBox->setEnabled(!initialSelection.isEmpty());
    f->addRow(L("dlg.find.prompt"), findEdit);
    f->addRow(T("Replace with:", "Заменить на:", "Ersetzen durch:"), replEdit);
    f->addRow(csBox);
    f->addRow(selBox);
    lay->addLayout(f);

    auto* row = new QHBoxLayout;
    auto* replNextBtn = new QPushButton(T("Replace Next", "Заменить далее", "Nächstes ersetzen"));
    auto* replAllBtn = new QPushButton(T("Replace All", "Заменить все", "Alle ersetzen"));
    auto* closeBtn = new QPushButton(L("dlg.common.close"));
    row->addWidget(replNextBtn);
    row->addWidget(replAllBtn);
    row->addStretch();
    row->addWidget(closeBtn);
    lay->addLayout(row);

    int nextStartPos = std::max(0, table->currentRow());
    connect(findEdit, &QLineEdit::textChanged, &d, [&] {
        nextStartPos = std::max(0, table->currentRow());
    });

    auto doReplace = [&](bool all) {
        const QString needle = findEdit->text();
        if (needle.isEmpty()) return;
        const QString replacement = replEdit->text();
        const Qt::CaseSensitivity cs = csBox->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
        search = needle;
        caseSensitive = csBox->isChecked();

        QList<int> indices;
        if (selBox->isChecked() && !initialSelection.isEmpty()) {
            for (int r : initialSelection) {
                if (r >= 0 && r < script.actions.size()) indices.append(r);
            }
        } else {
            for (int i = 0; i < script.actions.size(); ++i) indices.append(i);
        }
        if (indices.isEmpty()) return;

        Script draft = script;
        int total = 0;
        int lastRow = table->currentRow();
        const int countIdx = int(indices.size());
        int offset = 0;
        if (!all) {
            bool foundOffset = false;
            for (int k = 0; k < countIdx; ++k) {
                if (indices.at(k) >= nextStartPos) { offset = k; foundOffset = true; break; }
            }
            if (!foundOffset) offset = 0;
        }
        for (int step = 0; step < countIdx; ++step) {
            const int idx = indices.at((offset + step) % countIdx);
            const int replaced = replaceInAction(draft.actions[idx], needle, replacement, cs);
            if (replaced > 0) {
                total += replaced;
                lastRow = idx;
                if (!all) break;
            }
        }
        if (total > 0) {
            commit(std::move(draft), lastRow);
            nextStartPos = lastRow + 1;
            status->setText(T("Replaced %1 occurrence(s).", "Заменено совпадений: %1.", "%1 Treffer ersetzt.").arg(total));
        } else {
            status->setText(T("Not found: %1", "Не найдено: %1", "Nicht gefunden: %1").arg(needle));
        }
    };

    connect(replNextBtn, &QPushButton::clicked, &d, [&] { doReplace(false); });
    connect(replAllBtn, &QPushButton::clicked, &d, [&] { doReplace(true); });
    connect(closeBtn, &QPushButton::clicked, &d, &QDialog::accept);
    findEdit->selectAll();
    findEdit->setFocus();
    d.exec();
}

void MainWindow::find(bool next) {
    if (!next || search.isEmpty()) {
        QDialog dlg(this);
        dlg.setWindowTitle(L("dlg.find.title"));
        auto* grid=new QGridLayout(&dlg);
        auto* query=new QLineEdit(search);
        auto* sensitive=new QCheckBox(T("Case Sensitive","Учитывать регистр","Groß-/Kleinschreibung"));
        sensitive->setChecked(caseSensitive);
        auto* names=new QCheckBox(T("Find Step Name Only","Только имена шагов","Nur Schrittnamen"));
        names->setChecked(stepNamesOnly);
        auto* direction=new QGroupBox(T("Direction","Направление","Richtung"));
        auto* row=new QHBoxLayout(direction);
        auto* up=new QRadioButton(T("Up","Вверх","Aufwärts"));
        auto* down=new QRadioButton(T("Down","Вниз","Abwärts"));
        (searchUp?up:down)->setChecked(true);
        row->addWidget(up);row->addWidget(down);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,Qt::Vertical);
        auto* go=buttons->button(QDialogButtonBox::Ok);
        go->setText(T("Find Next","Найти далее","Weitersuchen"));
        go->setEnabled(!search.isEmpty());
        connect(query,&QLineEdit::textChanged,go,[go](QString q){go->setEnabled(!q.isEmpty());});
        connect(buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
        grid->addWidget(new QLabel(L("dlg.find.prompt")),0,0);
        grid->addWidget(query,0,1,1,2);
        grid->addWidget(sensitive,1,0,1,2);
        grid->addWidget(names,2,0,1,2);
        grid->addWidget(direction,1,2,2,1);
        grid->addWidget(buttons,0,3,3,1);
        query->selectAll();query->setFocus();
        dlg.resize(460,160);
        if(dlg.exec()!=QDialog::Accepted || query->text().isEmpty())return;
        search=query->text();caseSensitive=sensitive->isChecked();
        stepNamesOnly=names->isChecked();searchUp=up->isChecked();
    }
    const int n = table->rowCount();
    if (n == 0) return;
    const int inc=searchUp?-1:1;
    const int start=table->currentRow()<0?(searchUp?n-1:0):table->currentRow()+(next?inc:0);
    for (int offset = 0; offset < n; ++offset) {
        const int r = (start + inc*offset + n) % n;
        const auto name=script.actions.at(r).comment;
        const auto text=stepNamesOnly?name:name+" "+table->item(r,1)->text();
        if (text.contains(search,caseSensitive?Qt::CaseSensitive:Qt::CaseInsensitive)) {
            showStep(r);
            table->scrollToItem(table->item(r, 1));
            return;
        }
    }
    status->setText(T("Not found: %1", "Не найдено: %1", "Nicht gefunden: %1").arg(search));
}

void MainWindow::batchDelay() {
    if (script.actions.isEmpty()) return;
    QDialog d(this);
    d.setWindowTitle(L("dlg.batch.title"));
    auto* form = new QFormLayout(&d);
    auto* mode = new QComboBox;
    mode->addItems({T("Set (=)", "Установить (=)", "Setzen (=)"),
                    T("Add (+)", "Прибавить (+)", "Addieren (+)"),
                    T("Multiply (%)", "Масштаб (%)", "Skalieren (%)")});
    auto* val = new QSpinBox;
    val->setRange(0, 600000);
    val->setValue(100);
    auto* selOnly = new QCheckBox(L("dlg.batch.selected_only"));
    selOnly->setChecked(!selected().isEmpty());
    selOnly->setEnabled(selOnly->isChecked());
    form->addRow(L("dlg.batch.mode"), mode);
    form->addRow(L("dlg.batch.value"), val);
    form->addRow(selOnly);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(btns);
    connect(btns, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;

    Script draft = script;
    QList<int> targets;
    if (selOnly->isChecked() && !selected().isEmpty()) {
        targets = selected();
    } else {
        for (int i = 0; i < draft.actions.size(); ++i) targets.append(i);
    }
    const int op = mode->currentIndex();
    const int v = val->value();
    for (int idx : targets) {
        Action& a = draft.actions[idx];
        const qint64 old = a.type == A::Delay ? a.params.value("afterMs",0).toInt() : a.delayMs;
        const qint64 ms = op == 0 ? v : op == 1 ? old + v : (old * v + 50) / 100;
        const int value = int(std::clamp<qint64>(ms, 0, 86400000));
        if (a.type == A::Delay) a.params.insert("afterMs",value);
        else a.delayMs=value;
    }
    commit(std::move(draft), table->currentRow());
}

void MainWindow::batchSteps() {
    if (script.actions.isEmpty()) return;
    QDialog d(this);
    d.setWindowTitle(T("Batch Enable / Disable / Delete", "Пакетное управление шагами", "Stapel: Aktivieren / Deaktivieren / Löschen"));
    auto* form = new QFormLayout(&d);
    auto* opBox = new QComboBox;
    opBox->addItems({T("Enable", "Включить", "Aktivieren"),
                     T("Disable", "Отключить", "Deaktivieren"),
                     T("Delete", "Удалить", "Löschen")});
    auto* scopeBox = new QComboBox;
    scopeBox->addItems({T("Selected steps", "Выделенные шаги", "Markierte Schritte"),
                        T("Step range", "Диапазон шагов", "Schrittbereich"),
                        T("Matching text", "По фильтру текста", "Nach Textfilter")});
    if (selected().isEmpty()) scopeBox->setCurrentIndex(1);
    auto* rangeRow = new QHBoxLayout;
    auto* fromSpin = new QSpinBox;
    fromSpin->setRange(1, int(script.actions.size()));
    fromSpin->setValue(1);
    auto* toSpin = new QSpinBox;
    toSpin->setRange(1, int(script.actions.size()));
    toSpin->setValue(int(script.actions.size()));
    rangeRow->addWidget(fromSpin);
    rangeRow->addWidget(new QLabel(QStringLiteral("—")));
    rangeRow->addWidget(toSpin);
    auto* filterEdit = new QLineEdit;
    filterEdit->setPlaceholderText(T("Text in step description…", "Текст в описании шага…", "Text in Schrittbeschreibung…"));
    form->addRow(L("dlg.batch.mode"), opBox);
    form->addRow(T("Scope", "Область", "Bereich"), scopeBox);
    form->addRow(T("Range", "Диапазон", "Bereich"), rangeRow);
    form->addRow(T("Filter", "Фильтр", "Filter"), filterEdit);
    auto syncScope = [=](int idx) {
        fromSpin->setEnabled(idx == 1);
        toSpin->setEnabled(idx == 1);
        filterEdit->setEnabled(idx == 2);
    };
    connect(scopeBox, QOverload<int>::of(&QComboBox::currentIndexChanged), &d, syncScope);
    syncScope(scopeBox->currentIndex());
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(btns);
    connect(btns, &QDialogButtonBox::accepted, &d, [&] {
        if (scopeBox->currentIndex() == 2 && filterEdit->text().trimmed().isEmpty()) {
            QMessageBox::warning(&d, d.windowTitle(),
                T("Enter filter text to match steps.", "Введите текст фильтра для отбора шагов.",
                  "Geben Sie Filtertext für die Schritte ein."));
            filterEdit->setFocus();
            return;
        }
        d.accept();
    });
    connect(btns, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;

    QList<int> targets;
    const int scope = scopeBox->currentIndex();
    if (scope == 0) {
        targets = expandCollapsedSelection(script, collapsed, selected());
    } else if (scope == 1) {
        const int a = std::min(fromSpin->value(), toSpin->value()) - 1;
        const int b = std::max(fromSpin->value(), toSpin->value()) - 1;
        for (int i = a; i <= b && i < script.actions.size(); ++i) targets.append(i);
    } else {
        const QString needle = filterEdit->text().trimmed();
        if (needle.isEmpty()) return;
        for (int i = 0; i < script.actions.size(); ++i) {
            if (actionMatchesBatchFilter(script.actions.at(i), needle))
                targets.append(i);
        }
    }
    if (targets.isEmpty()) return;

    Script draft = script;
    const int op = opBox->currentIndex();
    if (op == 2) {
        const auto ans = QMessageBox::question(
            this, d.windowTitle(),
            T("Delete %1 matching step(s)?", "Удалить шагов: %1?", "%1 passende Schritte löschen?").arg(targets.size()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (ans != QMessageBox::Yes) return;
        std::sort(targets.begin(), targets.end(), std::greater<int>());
        for (int idx : targets) draft.actions.removeAt(idx);
        const auto keep = referencedImages(draft.actions);
        for (auto it = draft.embeddedImages.begin(); it != draft.embeddedImages.end();) {
            if (!keep.contains(it.key())) it = draft.embeddedImages.erase(it);
            else ++it;
        }
    } else {
        for (int idx : targets) draft.actions[idx].enabled = (op == 0);
    }
    commit(std::move(draft), std::min(table->currentRow(), int(draft.actions.size()) - 1));
}

void MainWindow::dumpLog() {
    if (!log || log->toPlainText().trimmed().isEmpty()) {
        QMessageBox::information(this, QStringLiteral("OpenAMK"),
            T("Execution log is empty.", "Журнал выполнения пуст.", "Das Ausführungsprotokoll ist leer."));
        return;
    }
    QString outPath = QFileDialog::getSaveFileName(
        this, T("Dump Execution Log", "Сохранить журнал выполнения", "Ausführungsprotokoll speichern"),
        QDir::homePath() + QStringLiteral("/openamk_log.txt"), QStringLiteral("Text (*.txt)"));
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(QStringLiteral(".txt"), Qt::CaseInsensitive)) outPath += QStringLiteral(".txt");
    QSaveFile f(outPath);
    const QByteArray bytes = log->toPlainText().toUtf8();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        showError(f.errorString());
        return;
    }
    status->setText(T("Log saved: %1", "Журнал сохранён: %1", "Protokoll gespeichert: %1").arg(QFileInfo(outPath).fileName()));
}

void MainWindow::exportPicture() {
    const auto rows = selected();
    if (rows.size() != 1) return;
    const Action& a = script.actions.at(rows.first());
    const QString imgId = a.params.value("imageId").toString();
    if (imgId.isEmpty() || !script.embeddedImages.contains(imgId)) return;
    QString outPath = QFileDialog::getSaveFileName(
        this, T("Export Picture", "Экспорт картинки", "Bild exportieren"),
        QDir::homePath() + QStringLiteral("/template.png"), QStringLiteral("PNG (*.png);;BMP (*.bmp)"));
    if (outPath.isEmpty()) return;
    const QImage img = VisionEngine::decodePng(script.embeddedImages.value(imgId));
    if (img.isNull() || !img.save(outPath)) {
        showError(T("Failed to export picture.", "Не удалось сохранить картинку.", "Bild konnte nicht exportiert werden."));
    }
}

void MainWindow::batchImport() {
    const QStringList files = QFileDialog::getOpenFileNames(
        this, T("Batch Import", "Пакетный импорт", "Stapelimport"),
        filename.isEmpty() ? QDir::homePath() : QFileInfo(filename).absolutePath(),
        QStringLiteral("Scripts & Images (*.oamk *.amk *.png *.bmp)"));
    if (files.isEmpty()) return;
    Script draft = script;
    const int startPos = int(draft.actions.size());
    int added = 0;
    QStringList errors;
    for (const QString& fp : files) {
        const QString lower = fp.toLower();
        if (lower.endsWith(QStringLiteral(".png")) || lower.endsWith(QStringLiteral(".bmp"))) {
            QImage img(fp);
            if (img.isNull()) {
                errors << QStringLiteral("%1: %2").arg(QFileInfo(fp).fileName(),
                    T("Cannot read image.", "Не удалось прочитать изображение.", "Bild konnte nicht gelesen werden."));
                continue;
            }
            const QByteArray png = VisionEngine::encodePng(img);
            if (png.isEmpty()) {
                errors << QStringLiteral("%1: %2").arg(QFileInfo(fp).fileName(),
                    T("Cannot encode PNG.", "Не удалось закодировать PNG.", "PNG-Kodierung fehlgeschlagen."));
                continue;
            }
            const QString id = QStringLiteral("img_") + QUuid::createUuid().toString(QUuid::Id128);
            draft.embeddedImages.insert(id, png);
            Action a;
            a.type = A::SearchPicture;
            a.comment = QFileInfo(fp).completeBaseName();
            a.delayMs = options.defaultDelayMs;
            a.params = {{"imageId", id}, {"similarity", 90}, {"timeoutMs", 5000}, {"clickOnFound", true}};
            draft.actions.append(std::move(a));
            ++added;
        } else {
            const int before = int(draft.actions.size());
            QString err;
            if (!transfer::importFile(fp, draft, before, err)) {
                errors << QStringLiteral("%1: %2").arg(QFileInfo(fp).fileName(), err);
                continue;
            }
            added += int(draft.actions.size()) - before;
        }
    }
    if (added > 0) commit(std::move(draft), startPos);
    if (!errors.isEmpty()) showError(errors.join(QLatin1Char('\n')));
}

void MainWindow::quickInput() {
    QDialog d(this);
    d.setWindowTitle(T("Quick Input", "Быстрый ввод команды", "Schnelleingabe"));
    d.resize(460, 380);
    auto* lay = new QVBoxLayout(&d);
    auto* filter = new QLineEdit;
    filter->setPlaceholderText(T("Type action name or function…", "Введите название действия или функции…", "Aktions- oder Funktionsnamen eingeben…"));
    auto* list = new QListWidget;
    lay->addWidget(filter);
    lay->addWidget(list, 1);

    struct Entry { A type; QString display; QString id; };
    QVector<Entry> all;
    for (int i = int(A::MouseMove); i <= int(A::PlayRecord); ++i) {
        const auto t = static_cast<A>(i);
        const QString id = actionTypeToString(t);
        const QString lbl = actionLabel(t);
        all.append({t, lbl == id ? id : QStringLiteral("%1  (%2)").arg(lbl, id), id});
    }

    auto populate = [&](const QString& q) {
        list->clear();
        const QString needle = q.trimmed();
        for (const auto& e : all) {
            if (needle.isEmpty() || e.display.contains(needle, Qt::CaseInsensitive) || e.id.contains(needle, Qt::CaseInsensitive)) {
                auto* item = new QListWidgetItem(e.display);
                item->setData(Qt::UserRole, int(e.type));
                list->addItem(item);
            }
        }
        if (list->count() > 0) list->setCurrentRow(0);
    };
    populate({});
    connect(filter, &QLineEdit::textChanged, &d, populate);
    connect(filter, &QLineEdit::returnPressed, &d, [&d, list] { if (list->currentItem()) d.accept(); });
    connect(list, &QListWidget::itemDoubleClicked, &d, [&d](QListWidgetItem*) { d.accept(); });

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    lay->addWidget(btns);
    connect(btns, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    filter->setFocus();
    if (d.exec() != QDialog::Accepted || !list->currentItem()) return;
    const auto chosen = static_cast<A>(list->currentItem()->data(Qt::UserRole).toInt());
    insert(chosen, false);
}

void MainWindow::rename() {
    if (script.actions.isEmpty()) return;
    QDialog d(this);
    d.setWindowTitle(L("dlg.rename.title"));
    auto* form = new QFormLayout(&d);
    auto* oldEdit = new QLineEdit;
    auto* newEdit = new QLineEdit;
    form->addRow(L("dlg.rename.old"), oldEdit);
    form->addRow(L("dlg.rename.new"), newEdit);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(btns);
    connect(btns, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;

    Script draft = script;
    const int countChanged = ScriptIO::renameVariable(draft, oldEdit->text().trimmed(), newEdit->text().trimmed());
    if (countChanged > 0) commit(std::move(draft), table->currentRow());
    QMessageBox::information(this, L("dlg.rename.title"), L("dlg.rename.done").arg(countChanged));
}

void MainWindow::importText() {
    const QString path = QFileDialog::getOpenFileName(this,
        T("Import recording", "Импорт записи", "Aufnahme importieren"), {}, "Record (*.txt)");
    if (path.isEmpty()) return;
    QVector<RecordedEvent> events;
    QString err;
    if (!record::read(path, events, err)) {
        showError(err);
        return;
    }
    insertRecording(std::move(events));
}

void MainWindow::exportText() {
    const auto sel = selected();
    if (sel.size()!=1 || script.actions.at(sel.first()).type!=A::PlayRecord) return;
    const auto path = QFileDialog::getSaveFileName(this,
        T("Export recording", "Экспорт записи", "Aufnahme exportieren"), "Record.txt", "Record (*.txt)");
    if (path.isEmpty()) return;
    QString error;
    if (!record::write(path,script.actions.at(sel.first()).recordedEvents,error)) showError(error);
}

void MainWindow::example() {
    if (!canReplace()) return;
    resetDocument(buildExampleScript(), {});
}

void MainWindow::showError(const QString& message) {
    QMessageBox::warning(this, QStringLiteral("OpenAMK"), message);
}

void MainWindow::showLog(bool debug) {
    if (details) {
        details->show();
        details->setCurrentIndex(debug ? 1 : 0);
    }
}

PlayOptions MainWindow::playOptions() const {
    PlayOptions o;
    o.repeatMode = timeMode->isChecked() ? 2 : (countMode->isChecked() ? 1 : 0);
    o.repeatCount = (o.repeatMode == 2) ? 0 : (o.repeatMode == 1 ? count->value() : 1);
    o.repeatTimeValue = minutes ? minutes->value() : 1;
    o.repeatTimeUnit = timeUnit ? timeUnit->currentIndex() : 1;
    if (o.repeatMode == 2) {
        const int mult = timeUnit ? timeUnit->currentData().toInt() : 60;
        const qint64 secs = std::min<qint64>(qint64(minutes->value()) * mult, PlayOptions::maxRepeatSeconds);
        o.repeatSeconds = int(secs);
        o.repeatMinutes = mult >= 60 ? int(secs / 60) : 0;
    } else {
        o.repeatSeconds = 0;
        o.repeatMinutes = 0;
    }
    o.speedPercent = speed->value();
    o.backgroundMode = background->isChecked();
    o.stopOnError = stopOnError->isChecked();
    o.returnFocus = returnFocus ? returnFocus->isChecked() : true;
    o.shutdownAfter = shutdownAfter && shutdownAfter->isChecked();
    o.logExecution = options.enableLog;
    o.showStatusWindow = options.showStatusWindow;
    o.defaultDelayMs = options.defaultDelayMs;
    o.humanizeMouse = humanizeMouse && humanizeMouse->isChecked();
    o.clickJitterPx = clickJitter ? clickJitter->value() : 0;
    o.delayJitterPercent = delayJitter ? delayJitter->value() : 0;
    return o;
}

void MainWindow::applyPlayOptionsToUi(const PlayOptions& o) {
    if (!once || !countMode || !timeMode || !count || !minutes || !timeUnit || !speed) return;
    QScopedValueRollback guard(syncingPlayOptions, true);
    const int mode = qBound(0, o.repeatMode, 2);
    (mode == 2 ? timeMode : mode == 1 ? countMode : once)->setChecked(true);
    count->setValue(mode == 1 ? std::max(0, o.repeatCount) : (o.repeatCount > 1 ? o.repeatCount : 10));
    timeUnit->setCurrentIndex(qBound(0, o.repeatTimeUnit, 2));
    minutes->setValue(o.repeatTimeValue);
    count->setEnabled(mode == 1);
    minutes->setEnabled(mode == 2);
    timeUnit->setEnabled(mode == 2);
    speed->setValue(std::clamp(o.speedPercent, 10, 1000));
    if (background) background->setChecked(o.backgroundMode);
    if (stopOnError) stopOnError->setChecked(o.stopOnError);
    if (returnFocus) returnFocus->setChecked(o.returnFocus);
    if (shutdownAfter) shutdownAfter->setChecked(o.shutdownAfter);
    if (humanizeMouse) humanizeMouse->setChecked(o.humanizeMouse);
    if (clickJitter) clickJitter->setValue(std::clamp(o.clickJitterPx, 0, 50));
    if (delayJitter) delayJitter->setValue(std::clamp(o.delayJitterPercent, 0, 80));
}

void MainWindow::syncPlayOptionsToScript() {
    if (syncingPlayOptions) return;
    const PlayOptions next = playOptions();
    const PlayOptions prev = script.hasPlayOptions ? script.playOptions : PlayOptions{};
    const bool unchanged =
        next.repeatMode == prev.repeatMode &&
        next.repeatCount == prev.repeatCount &&
        next.repeatMinutes == prev.repeatMinutes &&
        next.repeatSeconds == prev.repeatSeconds &&
        next.repeatTimeValue == prev.repeatTimeValue &&
        next.repeatTimeUnit == prev.repeatTimeUnit &&
        next.speedPercent == prev.speedPercent &&
        next.backgroundMode == prev.backgroundMode &&
        next.stopOnError == prev.stopOnError &&
        next.returnFocus == prev.returnFocus &&
        next.shutdownAfter == prev.shutdownAfter &&
        next.humanizeMouse == prev.humanizeMouse &&
        next.clickJitterPx == prev.clickJitterPx &&
        next.delayJitterPercent == prev.delayJitterPercent;
    if (unchanged) return;
    script.hasPlayOptions = true;
    script.playOptions = next;
    dirty = (ScriptIO::serializeToJson(script) != saved);
    syncState();
}

void MainWindow::showFloatingStopPill(const QString& labelText, bool forRecording) {
    hideFloatingStopPill();
    pillAtLeft = false;
    auto* pill = new StopPanel([this] { stop(); });
    pill->setAttribute(Qt::WA_ShowWithoutActivating);
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), pill);
    connect(escape, &QShortcut::activated, this, [this] { stop(); });
    pill->setObjectName(QStringLiteral("stopPill"));
    const auto pal = themePalette();
    pill->setStyleSheet(isDarkThemeActive()
        ? QStringLiteral(
              "QWidget#stopPill{background:%1;border:1px solid %3;border-radius:4px;}"
              "QLabel{background:transparent;border:none;color:%2;font-weight:600;padding:0 3px;}"
              "QPushButton{border:1px solid %5;border-radius:3px;padding:2px 8px;background:%4;color:%2;font-weight:600;}"
              "QPushButton:hover{background:#5c1d24;border-color:#ef4444;color:#fecaca;}"
              "QToolButton{border:1px solid %5;border-radius:3px;padding:2px 5px;background:%4;color:%2;font-weight:600;}"
              "QToolButton:hover{background:#313e57;border-color:#60a5fa;color:#ffffff;}")
              .arg(pal.pillBg.name(), pal.pillFg.name(), pal.pillBorder.name(), pal.surfaceAlt.name(), pal.border.name())
        : QStringLiteral(
              "QWidget#stopPill{background:%1;border:1px solid %3;border-radius:4px;}"
              "QLabel{background:transparent;border:none;color:%2;font-weight:600;padding:0 3px;}"
              "QPushButton{border:1px solid %5;border-radius:3px;padding:2px 8px;background:%4;color:%2;font-weight:600;}"
              "QPushButton:hover{background:#fee2e2;border-color:#dc2626;color:#881313;}"
              "QPushButton:pressed{background:#fecaca;border-color:#b91c1c;color:#7f1d1d;}"
              "QToolButton{border:1px solid %5;border-radius:3px;padding:2px 5px;background:%4;color:%2;font-weight:600;}"
              "QToolButton:hover{background:#e3eeff;border-color:#2463cc;color:#0f2847;}"
              "QToolButton:pressed{background:#cfe2ff;border-color:#1c4ea8;color:#0d2340;}")
              .arg(pal.pillBg.name(), pal.pillFg.name(), pal.pillBorder.name(), pal.surfaceAlt.name(), pal.border.name()));
    auto* hl = new QHBoxLayout(pill);
    hl->setContentsMargins(6, 3, 6, 3);
    hl->setSpacing(4);

    auto* lbl = new QLabel(labelText);
    auto* stopBtn = new QPushButton(L("tools.stop") +
        (options.hotkeys.stopPlay.isEmpty() ? QString() : " (" + options.hotkeys.stopPlay + ")"));
    if (forRecording && options.record.spyMode) {
        stopBtn->setToolTip(stopBtn->text());
        stopBtn->setAccessibleName(stopBtn->text());
        stopBtn->setText(QStringLiteral("■"));
        stopBtn->setFixedWidth(32);
    }
    stopBtn->setCursor(Qt::PointingHandCursor);
    auto* swapBtn = new QToolButton;
    swapBtn->setText(QStringLiteral("⇄"));
    swapBtn->setToolTip(T("Move to opposite corner", "Переместить в другой угол", "In andere Ecke verschieben"));
    swapBtn->setCursor(Qt::PointingHandCursor);

    hl->addWidget(lbl);
    if (forRecording && recording && native.isWayland && options.record.recordKeyboard) {
        hl->addWidget(new RecordKeys([this](RecordedEvent ev) { appendEvent(std::move(ev)); }));
    }
    hl->addWidget(stopBtn);
    hl->addWidget(swapBtn);

    connect(stopBtn, &QPushButton::clicked, this, [this] { stop(); });
    connect(swapBtn, &QToolButton::clicked, this, [this] {
        pillAtLeft = !pillAtLeft;
        updatePillDodge();
    });

    recordStatus = lbl;
    panel = pill;
    pill->adjustSize();
    updatePillDodge();
    pill->show();
    lastPillGeometry = pill->frameGeometry().adjusted(-4, -4, 4, 4);
}

void MainWindow::hideFloatingStopPill() {
    if (!panel) return;
    panel->hide();
    panel->deleteLater();
    panel = nullptr;
    recordStatus = nullptr;
    lastPillGeometry = {};
}

void MainWindow::updatePillDodge() {
    if (!panel) return;
    QScreen* scr = screen() ? screen() : QGuiApplication::primaryScreen();
    if (!scr) return;
    panel->adjustSize();
    const QRect av = scr->availableGeometry();
    const int x = pillAtLeft ? (av.left() + 6) : (av.right() - panel->width() - 6);
    const int y = av.bottom() - panel->height() - 6;
    panel->move(x, y);
    lastPillGeometry = panel->frameGeometry().adjusted(-4, -4, 4, 4);
}

QString MainWindow::playbackRemainingText() const {
    if (!playing || !showRepeatRemaining) return {};
    if (const qint64 remMs = engine.remainingTimeMs(); remMs >= 0) {
        return L("msg.left_time").arg(formatRemainingClock(remMs));
    }
    if (const int remIter = engine.remainingIterations(); remIter >= 0) {
        return L("msg.left_runs").arg(std::max(1, remIter)).arg(engine.playOptions().repeatCount);
    }
    if (engine.playOptions().repeatCount == 0) {
        return L("msg.left_inf").arg(std::max(1, engine.iteration()));
    }
    return {};
}

void MainWindow::updateTickInterval() {
    const int desired = (playing && engine.state() == EngineState::Running && !engine.isBusy()) ? 1 : 40;
    if (tick.interval() != desired) tick.setInterval(desired);
}

void MainWindow::refreshPlaybackProgressUi(bool force) {
    if (!force && progressUiClock.isValid() && progressUiClock.elapsed() < 120) return;
    progressUiClock.restart();
    const bool isPlaying = active();
    const QString rem = isPlaying ? playbackRemainingText() : QString();
    if (stopRemainAction && stopRemainLabel) {
        if (stopRemainLabel->text() != rem) stopRemainLabel->setText(rem);
        const bool showBadge = isPlaying && !rem.isEmpty();
        if (stopRemainAction->isVisible() != showBadge) stopRemainAction->setVisible(showBadge);
    }
    if (!isPlaying) return;
    const QString baseState = (engine.state() == EngineState::Paused) ? L("msg.paused") : L("msg.playing");
    const QString pillText = rem.isEmpty() ? baseState : (baseState + QStringLiteral("  ·  ") + rem);
    if (panel && recordStatus && !capturing() && recordStatus->text() != pillText) {
        const int prevWidth = recordStatus->width();
        recordStatus->setText(pillText);
        if (std::abs(recordStatus->sizeHint().width() - prevWidth) > 2) updatePillDodge();
    }
    if (!debugPlayback && status && status->text() != pillText) {
        status->setText(pillText);
    }
}

bool MainWindow::start(bool debug, const QString& externalFile, int startIndex) {
    if (busy() || QApplication::activeModalWidget()) return false;

    Script target = script;
    const bool isExt = !externalFile.isEmpty();
    if (isExt) {
        QString err;
        if (!ScriptIO::loadFromFile(externalFile, target, &err)) {
            showError(L("msg.file_error").arg(err));
            return false;
        }
    }
    return startScript(std::move(target), debug, isExt ? externalFile : filename, startIndex, isExt, !isExt);
}

void MainWindow::runSelectedSteps() {
    if (busy() || QApplication::activeModalWidget()) return;
    const auto rows = selected();
    if (rows.isEmpty()) return;
    Script subset;
    subset.name = script.name;
    for (int r : rows) {
        if (r >= 0 && r < script.actions.size()) subset.actions.append(script.actions.at(r));
    }
    for (const QString& id : referencedImages(subset.actions)) {
        if (script.embeddedImages.contains(id)) subset.embeddedImages.insert(id, script.embeddedImages.value(id));
    }
    startScript(std::move(subset), false, filename, 0, true, true);
}

bool MainWindow::startScript(Script target, bool debug, const QString& baseFile, int startIndex, bool isExternal, bool useCurrentTabOptions) {
    external = isExternal;
    if (target.actions.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("OpenAMK"),
            T("There is no Action, please create some Actions first!",
              "В сценарии нет шагов — сначала добавьте действия.",
              "Keine Aktionen vorhanden — bitte zuerst Schritte hinzufügen."));
        external = false;
        return false;
    }

    if (log) log->clear();
    refreshVariablesTable({}, {});
    if (options.enableLog || debug) showLog(debug);

    // Toolbar "Simulate" applies only to interactive editor runs (useCurrentTabOptions == true),
    // never forcing background Scheduler / Trigger / external hotkey scripts into Dry Run.
    const bool simulate = useCurrentTabOptions && dry && dry->isChecked();
    simulatePlayback = simulate;
    engine.setPlatform(simulate ? createDryRunPlatform() : native);
    engine.setBaseDirectory(baseFile.isEmpty() ? QDir::currentPath() : QFileInfo(baseFile).absolutePath());
    PlayOptions opts = useCurrentTabOptions
        ? playOptions()
        : (target.hasPlayOptions ? target.playOptions : PlayOptions{});
    opts.logExecution = options.enableLog;
    opts.showStatusWindow = options.showStatusWindow;
    opts.defaultDelayMs = options.defaultDelayMs;
    engine.prepare(target, opts, debug, startIndex);
    if (engine.state() == EngineState::Error || engine.state() == EngineState::Completed) {
        external = false;
        simulatePlayback = false;
        const auto error = engine.state() == EngineState::Error ? engine.lastError() : QString();
        syncState();
        status->setText(error.isEmpty() ? T("No enabled steps", "Нет активных шагов", "Keine aktiven Schritte") : error);
        if (!error.isEmpty()) showError(error);
        return false;
    }
    playing = true;
    debugPlayback = debug;
    showRepeatRemaining = opts.repeatMode != 0 || opts.repeatSeconds > 0 || opts.repeatMinutes > 0 || opts.repeatCount != 1;
    bindShortcuts();
    const QString initialRem = playbackRemainingText();
    const QString initialPlayText = initialRem.isEmpty()
        ? L("msg.playing")
        : (L("msg.playing") + QStringLiteral("  ·  ") + initialRem);
    status->setText(debug ? T("F7 Step Into · F8/F10 Step Over · F6 Run", "F7 шаг внутрь · F8/F10 шаг поверх · F6 старт", "F7 Hinein · F8/F10 Überspringen · F6 Start")
                          : initialPlayText);
    if (debug) updateDebugHighlight();

    if (options.showStatusWindow && !debug && !simulate) {
        showFloatingStopPill(initialPlayText, false);
    }

    if (!debug && !simulate && !opts.backgroundMode) {
        showMinimized();
    }
    // Let the script own its delays, switching back to 40 ms whenever paused, stepping, busy, or stopped.
    updateTickInterval();
    syncState();
    refreshPlaybackProgressUi(true);
    return true;
}

void MainWindow::pause() {
    if (!active()) return;
    const bool nowPaused = engine.state() == EngineState::Running;
    engine.setPaused(nowPaused);
    if (debugPlayback || nowPaused) {
        QString txt = nowPaused ? L("msg.paused") : L("msg.playing");
        if (engine.isInSubscript()) {
            txt += QStringLiteral(" · ") + T("In sub-script", "В подпрограмме", "Im Unterskript");
        }
        status->setText(txt);
    }
    updateDebugHighlight();
    updateTickInterval();
    refreshPlaybackProgressUi(true);
    syncState();
}

void MainWindow::runStep(bool manual, bool stepInto) {
    if (!active()) {
        start(true);
        if (!active()) return;
    }
    if (engine.isBusy()) return;
    const bool more = engine.stepOnce(manual, stepInto);
    if (!more && playing) {
        const bool wasSimulated = simulatePlayback;
        playing = false;
        showRepeatRemaining = false;
        debugPlayback = false;
        simulatePlayback = false;
        external = false;
        clearDebugHighlight();
        progressUiClock.invalidate();
        updateTickInterval();
        hideFloatingStopPill();
        bindShortcuts();
        if (engine.playOptions().returnFocus && (isMinimized() || isHidden())) {
            showNormal();
            raise();
            activateWindow();
        }
        if (engine.state() == EngineState::Error) {
            status->setText(engine.lastError());
            showError(engine.lastError());
        } else if (engine.state() == EngineState::Stopped) {
            status->setText(L("msg.stopped"));
        } else {
            status->setText(L("msg.finished"));
            if (!manual && !wasSimulated && engine.playOptions().shutdownAfter) {
                QTimer::singleShot(0, this, [this] { triggerShutdownCountdown(); });
            }
        }
    } else {
        updateTickInterval();
        if (engine.state() == EngineState::Paused || engine.state() == EngineState::Stepping) {
            updateDebugHighlight();
            if (engine.isInSubscript()) {
                const int pc = engine.currentStepIndex();
                QString subLabel;
                if (!external && pc >= 0 && pc < script.actions.size() && script.actions.at(pc).type == A::CallScript) {
                    subLabel = QFileInfo(script.actions.at(pc).params.value(QStringLiteral("path")).toString()).fileName();
                }
                status->setText(subLabel.isEmpty()
                    ? T("Stepping sub-script (step %1)", "Отладка подпрограммы (шаг %1)", "Unterskript-Schritt (Schritt %1)").arg(pc + 1)
                    : T("Stepping sub-script: %1 (step %2)", "Отладка подпрограммы: %1 (шаг %2)", "Unterskript: %1 (Schritt %2)").arg(subLabel).arg(pc + 1));
            } else if (manual) {
                const int nextPc = engine.currentStepIndex();
                status->setText(T("Next step: %1 · F7 Step Into · F8/F10 Step Over · F6 Run",
                                  "Следующий шаг: %1 · F7 внутрь · F8/F10 поверх · F6 старт",
                                  "Nächster Schritt: %1 · F7 Hinein · F8/F10 Überspringen · F6 Start").arg(nextPc + 1));
            }
        }
    }
    // stateChanged may have fired inside stepOnce while the engine was busy.
    if (!more || manual || engine.state() != EngineState::Running) syncState();
    if (pendingClose && !engine.isBusy()) {
        pendingClose = false;
        QTimer::singleShot(0, this, [this] { close(); });
    }
}

void MainWindow::updatePlayback() {
    native.hotkeys->poll();
    if (pendingClose && !engine.isBusy()) {
        pendingClose = false;
        QTimer::singleShot(0, this, [this] { close(); });
        return;
    }
    updateTickInterval();
    if (recording && recordStatus) {
        const auto text = QStringLiteral("● REC  %1").arg(buffer.size());
        if (text != recordStatus->text()) {
            recordStatus->setText(text);
            if (recordStatus->sizeHint().width() > recordStatus->width()) updatePillDodge();
        }
        if (buffer.size() >= 500000) endRecording();
    }
    if (!active()) return;
    refreshPlaybackProgressUi(false);
    if (engine.state() == EngineState::Running && !engine.isBusy()) {
        runStep(false);
        updateTickInterval();
        if (active()) refreshPlaybackProgressUi(false);
    }
}

void MainWindow::stop() {
    if (capturing()) {
        endRecording();
        return;
    }
    if (!active()) return;
    engine.stop();
    playing = false;
    showRepeatRemaining = false;
    debugPlayback = false;
    simulatePlayback = false;
    external = false;
    clearDebugHighlight();
    progressUiClock.invalidate();
    updateTickInterval();
    hideFloatingStopPill();
    bindShortcuts();
    status->setText(L("msg.stopped"));
    if (engine.playOptions().returnFocus && (isMinimized() || isHidden())) {
        showNormal();
        raise();
        activateWindow();
    }
    syncState();
}

void MainWindow::record() {
    if (capturing()) {
        endRecording();
        return;
    }
    if (busy() || QApplication::activeModalWidget()) return;
    if (!options.record.recordMouseClick && !options.record.recordMouseMove && !options.record.recordKeyboard) {
        showError(T("Choose at least one recording option.", "Выберите хотя бы один вид событий для записи.",
                    "Mindestens einen Ereignistyp auswählen."));
        return;
    }

    buffer.clear();
    lastPillGeometry = QRect();
    const int countdown = std::max(0, options.record.startDelaySeconds);
    if (countdown > 0) {
        recordCountdownLeft = countdown;
        const QString txt = T("Rec in %1 s…", "Запись через %1 с…", "Aufn. in %1 s…").arg(recordCountdownLeft);
        status->setText(txt);
        recordCountdownTimer.start();
        bindShortcuts();
        showFloatingStopPill(txt, true);
        syncState();
        return;
    }
    beginRecordingNow();
}

void MainWindow::beginRecordingNow() {
    if (recording) return;
    recording = true;
    showMinimized();
    bindShortcuts();
    showFloatingStopPill(QStringLiteral("● REC  0"), true);
    auto recOpts = options.record;
    if (native.isWayland) recOpts.recordKeyboard = false;
    lastEventMs = 0;
    recordingClock.start();
    if ((recOpts.recordMouseMove || recOpts.recordMouseClick || recOpts.recordKeyboard) &&
        !native.recorder->start(recOpts, [this](const RecordedEvent& ev) {
            const bool isMouse = (ev.type == RecordedEventType::MouseMove ||
                                  ev.type == RecordedEventType::MouseDown ||
                                  ev.type == RecordedEventType::MouseUp ||
                                  ev.type == RecordedEventType::MouseWheel);
            if (!isMouse || !lastPillGeometry.contains(QCursor::pos())) appendEvent(ev);
        })) {
        recording = false;
        hideFloatingStopPill();
        bindShortcuts();
        if (isMinimized() || isHidden()) {
            showNormal();
            raise();
            activateWindow();
        }
        showError(T("Failed to start input recorder.", "Не удалось запустить запись ввода.",
                    "Eingabeaufnahme konnte nicht gestartet werden."));
        syncState();
        return;
    }
    status->setText(L("msg.recording_active").arg(options.hotkeys.stopPlay));
    syncState();
}

void MainWindow::appendEvent(RecordedEvent event) {
    if (!recording || buffer.size() >= 500000) return;
    const qint64 now = recordingClock.elapsed();
    event.delayMs = now - lastEventMs;
    lastEventMs = now;
    buffer.append(std::move(event));
}

void MainWindow::endRecording(bool discard) {
    if (!capturing()) return;
    const bool wasCountingDown = recordCountdownTimer.isActive();
    recordCountdownTimer.stop();
    if (native.recorder->isRecording()) native.recorder->stop();
    hideFloatingStopPill();
    recording = false;
    auto events = std::exchange(buffer, {});
    bindShortcuts();

    if (discard) {
        status->setText(L("msg.stopped"));
        syncState();
        return;
    }

    if (isMinimized() || isHidden()) {
        showNormal();
        raise();
        activateWindow();
    }

    if (wasCountingDown && events.isEmpty()) {
        status->setText(L("msg.stopped"));
        syncState();
        return;
    }

    const bool committed = insertRecording(std::move(events));
    if (committed && options.record.spyMode && options.record.spyAutoSave && !script.actions.isEmpty()) {
        const QString dirPath = filename.isEmpty()
            ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/OpenAMK")
            : QFileInfo(filename).absolutePath();
        QDir().mkpath(dirPath);
        const QString autoPath = QDir(dirPath).filePath(
            QStringLiteral("SpyModeAutoSaved_%1.oamk").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"))));
        QString saveErr;
        if (ScriptIO::saveToFile(autoPath, script, &saveErr)) {
            status->setText(T("Auto-saved: %1", "Автосохранено: %1", "Automatisch gespeichert: %1").arg(QFileInfo(autoPath).fileName()));
        }
    }
    syncState();
}

void MainWindow::tool(bool mouse) {
    utility = true;
    bindShortcuts();
    syncState();
    PlatformBackend plat = dry->isChecked() ? createDryRunPlatform() : native;
    if (mouse) showClicker(this, plat, options.hotkeys);
    else showPresser(this, plat, options.hotkeys);
    utility = false;
    bindShortcuts();
    syncState();
}

void MainWindow::triggerShutdownCountdown() {
    QDialog d(this);
    d.setWindowTitle(T("Scheduled Shutdown", "Выключение компьютера", "Herunterfahren"));
    d.setWindowFlag(Qt::WindowStaysOnTopHint, true);
    auto* lay = new QVBoxLayout(&d);
    int secs = 15;
    auto* lbl = new QLabel;
    lbl->setWordWrap(true);
    auto updateText = [&] {
        lbl->setText(T("Script finished. Shutting down computer in %1 s…",
                       "Сценарий завершён. Выключение компьютера через %1 с…",
                       "Skript beendet. Computer wird in %1 s heruntergefahren…").arg(secs));
    };
    updateText();
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    btns->button(QDialogButtonBox::Ok)->setText(T("Shutdown now", "Выключить сейчас", "Jetzt herunterfahren"));
    btns->button(QDialogButtonBox::Cancel)->setText(L("dlg.common.cancel"));
    lay->addWidget(lbl);
    lay->addWidget(btns);
    QTimer t(&d);
    t.setInterval(1000);
    connect(&t, &QTimer::timeout, &d, [&] {
        if (--secs <= 0) { t.stop(); d.accept(); }
        else updateText();
    });
    connect(btns, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    t.start();
    if (d.exec() != QDialog::Accepted) return;
#if defined(Q_OS_WIN)
    QProcess::startDetached(QStringLiteral("shutdown"), {QStringLiteral("/s"), QStringLiteral("/t"), QStringLiteral("0")});
#elif defined(Q_OS_MACOS)
    QProcess::startDetached(QStringLiteral("osascript"), {QStringLiteral("-e"), QStringLiteral("tell app \"System Events\" to shut down")});
#else
    QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")});
#endif
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (testAttribute(Qt::WA_DontShowOnScreen)) { event->accept(); return; }
    if (active()) stop();
    if (capturing()) endRecording(true);
    if (engine.isBusy()) {
        // A wait or modal dialog can dispatch a nested close event. Defer closing
        // until stepOnce() finishes unwinding instead of spinning on a 0-ms timer.
        pendingClose = true;
        event->ignore();
        return;
    }
    if (editing || utility || QApplication::activeModalWidget()) {
        if (isMinimized() || isHidden()) showNormal();
        raise();
        if (QWidget* modal = QApplication::activeModalWidget()) {
            modal->raise();
            modal->activateWindow();
        } else {
            activateWindow();
        }
        event->ignore();
        return;
    }
    pendingClose = false;
    if (!confirmCloseAllTabs()) {
        event->ignore();
        return;
    }
    options.lastFilePath = filename;
    AppSettingsStore::save(options);
    if (tray) tray->hide();
    event->accept();
}

void MainWindow::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (capturing()) {
            endRecording();
            event->accept();
            return;
        }
        if (active()) {
            stop();
            event->accept();
            return;
        }
    }
    QMainWindow::keyPressEvent(event);
}

} // namespace openamk

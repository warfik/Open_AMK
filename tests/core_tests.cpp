#include "core/Engine.hpp"
#include "core/OcrEngine.hpp"
#include "core/SecretsStore.hpp"
#include "core/Tools.hpp"
#include "core/UiAutomation.hpp"
#include "core/Expression.hpp"
#include "core/PlatformDryRun.hpp"
#include "core/ScriptIO.hpp"
#include "core/Vision.hpp"
#include "core/Packager.hpp"
#include "core/Updater.hpp"
#include "core/WinExtras.hpp"
#include "core/Localization.hpp"
#include <QCoreApplication>
#include <iostream>

#include "core/RecordText.hpp"
#include <QDirIterator>
#include <QFile>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>
#include <QTimer>
#include <QThread>
#include <QProcess>
#ifdef Q_OS_WIN
#include <windows.h>
#undef CopyFile
#undef DeleteFile
#undef MessageBox
#undef LoadImage
#undef SendMessage
#undef CreateDialog
#endif

using namespace openamk;
using A = ActionType;
using E = RecordedEventType;

namespace {
int checks = 0;
int failed = 0;
#define CHECK(test) do { ++checks; if (!(test)) { ++failed; \
    std::cerr << __FILE__ << ":" << __LINE__ << " failed: " #test << '\n'; \
} } while (false)

Action act(ActionType type, QVariantMap params = {}, int delay = 0) {
    Action a;
    a.type = type;
    a.params = std::move(params);
    a.delayMs = delay;
    return a;
}
Script script(QVector<Action> actions) {
    Script s;
    s.actions = std::move(actions);
    return s;
}

RecordedEvent event(E type, int x, int y, int delay, const QString& name = {}) {
    RecordedEvent e;
    e.type = type;
    e.x = x;
    e.y = y;
    e.delayMs = delay;
    e.keyName = name;
    return e;
}

void batchActions(const QString& dir) {
    ScriptEngine engine(createDryRunPlatform());
    const QString path = dir + "/report.daily.csv";
    const QString csv = QStringLiteral("id;name\r\n1;\"Анна; А.\"\r\n2;\r\n3;\"Jo\"\"e\"\r\n");
    const auto write = act(A::WriteFile, {{"path", path}, {"text", csv}});
    const auto read = act(A::CsvReadColumn, {{"path", path}, {"delimiter", ";"}, {"col", "1"},
                                             {"skipHeader", true}, {"skipEmpty", true}, {"name", "files"}});
    const auto each = act(A::ForEach);
    const auto end = act(A::EndFor);
    const auto wrong = act(A::SetVariable, {{"var", "wrong"}, {"value", "1"}});
    const auto wait = act(A::WaitForFile, {{"path", path}, {"timeoutMs", 1500}, {"stableMs", 60}});
    const auto gone = act(A::WaitForFile, {{"path", path}, {"disappear", true}, {"timeoutMs", 1500}});
    const auto size = act(A::GetFileInfo, {{"path", path}, {"property", "size"}, {"var", "bytes"}});
    auto r = engine.executeSync(script({
        gone, write, wait, size,
        act(A::GetFileInfo, {{"path", path}}),
        act(A::GetFileInfo, {{"path", path}, {"property", "stem"}, {"var", "base"}}),
        act(A::GetFileInfo, {{"path", path}, {"property", "extension"}, {"var", "ext"}}),
        act(A::GetFileInfo, {{"path", path}, {"property", "folder"}, {"var", "folder"}}),
        read, act(A::SetVariable, {{"var", "initialCount"}, {"value", "%files_len%"}}),
        act(A::SetVariable, {{"var", "out"}, {"value", ""}}),
        each,
          act(A::ArraySet, {{"name", "files"}, {"index", "-1"}, {"value", "extra"}}),
          act(A::ForEach, {{"var", "inner"}, {"varIndex", ""}}), act(A::ExitLoop), wrong, end,
          act(A::SetVariable, {{"var", "out"}, {"value", "%out%%index%=%item%|"}}),
          act(A::ContinueLoop), wrong,
        end
    }));
    CHECK(r.success && !QFile::exists(path));
    CHECK(r.finalVariables.value("fileName") == "report.daily.csv");
    CHECK(r.finalVariables.value("base") == "report.daily" && r.finalVariables.value("ext") == "csv");
    CHECK(r.finalVariables.value("folder") == dir);
    CHECK(r.finalVariables.value("bytes").toLongLong() == csv.toUtf8().size());
    CHECK(r.finalVariables.value("initialCount") == "2");
    CHECK(r.finalVariables.value("files_len") == "4" && engine.arrays().value("files").size() == 4);
    CHECK(r.finalVariables.value("out") == "0=Анна; А.|1=Jo\"e|" && !r.finalVariables.contains("wrong"));
    CHECK(!engine.executeSync(script({each, end})).success);
    CHECK(!engine.executeSync(script({write, read, each})).success);
    CHECK(!engine.executeSync(script({write, read, act(A::ForEach, {{"var", "index"}}), end})).success);
    r = engine.executeSync(script({act(A::WriteFile, {{"path", path}, {"text", "id;name\n"}}),
                                   read, each, wrong, end}));
    CHECK(r.success && r.finalVariables.value("files_len") == "0" && !r.finalVariables.contains("wrong"));
    r = engine.executeSync(script({write, read,
        act(A::WriteFile, {{"path", path}, {"text", "id;name\n1;ok\n2"}}), read}));
    CHECK(!r.success && engine.arrays().value("files").size() == 2);
    CHECK(!engine.executeSync(script({write, gone})).success);
    CHECK(!engine.executeSync(script({size})).success);
    r = engine.executeSync(script({
        write,
        act(A::CsvReadColumn, {{"path", path}, {"delimiter", ";"}, {"col", "1"}, {"skipHeader", true}, {"name", "rows"}}),
        act(A::SetVariable, {{"var", "loopIdx"}, {"value", ""}}),
        act(A::ForEach, {{"name", "rows"}, {"var", "rowVal"}, {"varIndex", "rowIdx"}}),
          act(A::GetCurrentLoopIndex, {{"var", "curIdx"}}),
          act(A::SetVariable, {{"var", "loopIdx"}, {"value", "%loopIdx%%curIdx%(%rowIdx%),"}}),
        end
    }));
    CHECK(r.success && r.finalVariables.value("loopIdx") == "0(0),1(1),2(2),");

    auto platform = createDryRunPlatform();
    platform.isDryRun = false; // Only the test directory is accessed.
    ScriptEngine live(platform);
    QElapsedTimer elapsed;
    elapsed.start();
    QTimer::singleShot(20, &live, [&] {
        QFile f(path);
        CHECK(f.open(QIODevice::WriteOnly));
        CHECK(f.write(csv.toUtf8()) == csv.toUtf8().size());
    });
    r = live.executeSync(script({wait, size, act(A::CsvReadColumn, {{"path", path}, {"delimiter", ";"},
                                      {"col", 1}, {"skipHeader", true}})}));
    CHECK(r.success && elapsed.elapsed() >= 60);
    CHECK(r.finalVariables.value("bytes").toLongLong() == csv.toUtf8().size());
    CHECK(live.arrays().value("items").size() == 3 && live.arrays().value("items").at(1).isEmpty());
    CHECK(!live.executeSync(script({act(A::CsvReadColumn, {{"path", dir}, {"col", 0}})})).success);
    CHECK(live.executeSync(script({act(A::WaitForFile, {{"path", path}, {"timeoutMs", 40}, {"stableMs", 40}})})).success);
    CHECK(!engine.executeSync(script({wait})).success); // A dry run cannot see the real file.
    QTimer::singleShot(20, &live, [path] { CHECK(QFile::remove(path)); });
    CHECK(live.executeSync(script({gone})).success && !QFile::exists(path));
    CHECK(!live.executeSync(script({act(A::WaitForFile, {{"path", path}, {"timeoutMs", 20}})})).success);
    QTimer::singleShot(10, &live, &ScriptEngine::stop);
    live.executeSync(script({wait, wrong}));
    CHECK(live.state() == EngineState::Stopped && !live.variables().contains("wrong"));
}

void serialization(const QString& dir) {
    for (int i = 0; i <= int(A::PlayRecord); ++i) {
        const auto type = A(i);
        CHECK(actionTypeFromString(actionTypeToString(type)) == type);
    }
    const auto path = dir + "/сценарий.oamk";
    Script s = script({act(A::SetVariable, {{"var", "город"}, {"value", "Köln"}}),
                       act(A::PlayRecord), act(A::SearchPicture, {{"imageId", "image"}})});
    s.name = "Демонстрация";
    s.actions[0].comment = "Проверка";
    s.actions[0].enabled = false;
    s.actions[0].breakpoint = true;
    s.actions[1].recordedEvents = {event(E::MouseMove, -40, 260, 55),
                                   event(E::KeyDown, 0, 0, 100, "Space")};
    QImage icon(3, 5, QImage::Format_ARGB32);
    icon.fill(Qt::yellow);
    s.embeddedImages["image"] = VisionEngine::encodePng(icon);
    QString err;
    CHECK(ScriptIO::saveToFile(path, s, &err));
    Script loaded;
    CHECK(ScriptIO::loadFromFile(path, loaded, &err));
    CHECK(ScriptIO::serializeToJson(s) == ScriptIO::serializeToJson(loaded));
    CHECK(!ScriptIO::saveToFile(dir, s, &err));
    CHECK(!ScriptIO::loadFromFile(path + ".missing", loaded, &err));
    const QList<QByteArray> malformed = {
        "", "{}", "[]", R"({"format":"other","version":1,"actions":[]})",
        R"({"format":"openamk","version":2,"actions":[]})",
        R"({"format":"openamk","version":1,"actions":[123]})",
        R"({"format":"openamk","version":1,"actions":[{"type":"Unknown"}]})",
        R"({"format":"openamk","version":1,"actions":[{"type":"Delay","delayMs":-2}]})",
        R"({"format":"openamk","version":1,"actions":[{"type":"Delay","params":[]}]})",
        R"({"format":"openamk","version":1,"actions":[{"type":"KeyDown","enabled":"false"}]})",
        R"({"format":"openamk","version":1,"actions":[{"type":"PlayRecord","events":[{"t":"oops"}]}]})",
        R"({"format":"openamk","version":1,"actions":[{"type":"PlayRecord","events":[{"t":"kdown"}]}]})",
        R"({"format":"openamk","version":1,"actions":[],"images":{"broken":"123?"}})"
    };
    for (const auto& data : malformed) {
        err.clear();
        CHECK(!ScriptIO::deserializeFromJson(data, loaded, &err));
        CHECK(!err.isEmpty());
        CHECK(loaded.name == s.name);
    }
    CHECK(ScriptIO::deserializeFromJson(R"({"format":"openamk","version":1,"actions":[{"type":"Delay"}]})", loaded));
}

void editing() {
    Script s = script({act(A::SetVariable, {{"var", "name"}, {"value", 12}}),
                       act(A::StringUppercase, {{"var", "x"}, {"value", "${name} %name% ${name2}"}}),
                       act(A::SearchPicture, {{"varX", "name"}, {"varY", "y"}})});
    CommandStack history(3);
    history.clear(s);
    CHECK(!history.canUndo());
    CHECK(ScriptIO::renameVariable(s, "name", "city") == 4);
    CHECK(s.actions[1].params.value("value") == "${city} %city% ${name2}");
    CHECK(s.actions[0].params.value("value").typeId() == QMetaType::Int);
    history.push(s);
    CHECK(history.undo().actions[0].params.value("var") == "name");
    CHECK(history.canRedo());
    CHECK(history.redo().actions[0].params.value("var") == "city");
    history.undo();
    history.push({});
    CHECK(!history.canRedo());
    history.push(s);
    history.push({});
    history.undo();
    CHECK(history.undo().actions.isEmpty());
    CHECK(!history.canUndo());
}

void recording(const QString& dir) {
    QVector<RecordedEvent> events = {
        event(E::MouseMove, -2, 10, 1),
        event(E::MouseMove, -1, 10, 4),
        event(E::MouseMove, 25, 30, 20),
        event(E::MouseDown, 25, 30, 30),
        event(E::MouseUp, 25, 30, 40),
        event(E::MouseWheel, 25, 30, 12),
        event(E::KeyDown, 0, 0, 66, "Space"),
        event(E::KeyUp, 0, 0, 11, "Space")};
    events[5].wheelDelta = -120;
    const auto compressed = TrajectoryOptimizer::optimize(events);
    CHECK(compressed.size() == events.size() - 1);
    CHECK(compressed.value(1).delayMs == 24);
    CHECK(compressed.value(2).type == E::MouseDown);
    const auto rows = record::lines(events);
    QVector<RecordedEvent> parsed;
    int badLine = 0;
    CHECK(record::parse(rows, parsed, badLine));
    CHECK(record::lines(parsed) == rows);
    const auto path = dir + "/record.txt";
    QString err;
    CHECK(record::write(path, events, err));
    CHECK(record::read(path, parsed, err));
    CHECK(record::lines(parsed) == rows);
    CHECK(!record::parse({"Delay : 7 ms", "Mouse Event : Right Down"}, parsed, badLine));
    CHECK(badLine == 2);
    CHECK(!record::parse({"Mouse Position : X:34 Y:0", "Delay : 4 ms"}, parsed, badLine));
    CHECK(!record::parse({"Invalid row"}, parsed, badLine));
    CHECK(record::lines(parsed) == rows);
    const auto platform = createDryRunPlatform();
    ScriptEngine engine(platform);
    Action playback = act(A::PlayRecord, {{"mode", "relative"}, {"speedPercent", 300}});
    playback.recordedEvents = compressed;
    CHECK(engine.executeSync(script({playback})).success);
    CHECK(platform.input->cursorPos() == QPoint(27, 20));
    const auto log = std::static_pointer_cast<DryRunInputInjector>(platform.input)->takeLog();
    CHECK(log.contains("mouseScroll(-120)"));
    CHECK(log.contains("keyUp(SPACE)"));
}


void controlFlow() {
    ScriptEngine engine(createDryRunPlatform());
    const auto test = script({
        act(A::SetVariable, {{"var", "сумма"}, {"value", 0}}),
        act(A::ForLoop, {{"var", "i"}, {"start", 5}, {"end", 1}, {"step", -1}}),
        act(A::IfVariableEquals, {{"var", "i"}, {"value", "3"}}),
        act(A::ContinueLoop), act(A::EndIf),
        act(A::IfVariableLess, {{"var", "i"}, {"value", 2}}),
        act(A::ExitLoop),
        act(A::Else),
        act(A::AddVariable, {{"var", "сумма"}, {"value", "%i%"}}),
        act(A::EndIf),
        act(A::EndFor),
        act(A::SetVariable, {{"var", "answer"}, {"value", "${сумма} %сумма%"}}),
        act(A::Goto, {{"name", "done"}}),
        act(A::RemoveVariable, {{"var", "answer"}}),
        act(A::Label, {{"name", "done"}}),
        act(A::StringUppercase, {{"value", "Привет"}, {"var", "upper"}}),
        act(A::StringReplace, {{"var", "word"}, {"value", "${upper}"}, {"search", "ПРИ"}, {"replace", "С"}}),
        act(A::StringLength, {{"var", "length"}, {"value", "${word}"}}),
        act(A::RandomNumber, {{"var", "large"}, {"min", INT_MAX}, {"max", INT_MAX}})});
    const auto result = engine.executeSync(test);
    CHECK(result.success);
    CHECK(result.finalVariables.value("answer") == "11 11");
    CHECK(result.finalVariables.value("word") == "СВЕТ");
    CHECK(result.finalVariables.value("length") == "4");
    CHECK(result.finalVariables.value("large") == QString::number(INT_MAX));
    auto inactive = act(A::AddVariable, {{"var", "x"}});
    inactive.enabled = false;
    PlayOptions opts;
    opts.repeatCount = 3;
    CHECK(engine.executeSync(script({inactive, act(A::AddVariable, {{"var", "x"}})}), opts)
          .finalVariables.value("x") == "3");
    opts.repeatCount = 0;
    engine.prepare(script({inactive}), opts);
    CHECK(engine.state() == EngineState::Completed);
    const auto branch = act(A::IfFileExists, {{"path", "fictional"}});
    const auto loop = act(A::ForLoop);
    const auto duplicate = act(A::Label, {{"name", "x"}});
    const QList<Script> invalid {
        script({branch}),
        script({branch, act(A::Else), act(A::Else), act(A::EndIf)}),
        script({loop, branch, act(A::EndFor), act(A::EndIf)}),
        script({branch, loop, act(A::EndIf), act(A::EndFor)}),
        script({act(A::ExitLoop)}),
        script({act(A::ForLoop, {{"step", 0}}), act(A::EndFor)}),
        script({act(A::EndFor)}),
        script({act(A::EndIf)}),
        script({act(A::Else)}),
        script({duplicate, duplicate}),
        script({act(A::Goto, {{"name", "x"}}), loop, duplicate, act(A::EndFor)}),
        script({act(A::DivVariable, {{"var", "x"}, {"value", 0}})}),
        script({act(A::StringRandom, {{"var", "x"}, {"length", INT_MAX}})}),
        script({act(A::MouseMove, {{"x", "${missing}"}, {"y", 3}})}),
        script({act(A::CloseWindow)})};
    for (const auto& entry : invalid) {
        const auto error = engine.executeSync(entry);
        CHECK(!error.success);
        CHECK(!error.errorMessage.isEmpty());
    }
}

void timedFor() {
    ScriptEngine engine(createDryRunPlatform());
    const auto timed = act(A::ForLoop, {{"loopMode", "time"}, {"durationMs", "%limit%"},
                                      {"var", "round"}, {"start", 7}, {"step", -2}, {"end", 100}});
    const auto end = act(A::EndFor);
    const auto wrong = act(A::SetVariable, {{"var", "wrong"}, {"value", "yes"}});
    Script loaded;
    const auto source = script({
        act(A::SetVariable, {{"var", "limit"}, {"value", 5000}}),
        act(A::ForLoop, {{"var", "outer"}, {"end", 2}}), timed,
        act(A::AddVariable, {{"var", "visits"}}),
        act(A::IfVariableEquals, {{"var", "round"}, {"value", "7"}}),
        act(A::ContinueLoop), act(A::EndIf), act(A::ExitLoop), wrong, end, end
    });
    CHECK(ScriptIO::deserializeFromJson(ScriptIO::serializeToJson(source), loaded));
    const auto result = engine.executeSync(loaded);
    CHECK(result.success && !result.finalVariables.contains("wrong"));
    CHECK(result.finalVariables.value("visits") == "4");
    CHECK(result.finalVariables.value("round") == "5");

    // Pausing longer than the entire budget must leave the next pass available.
    // Waiting while running completes the current pass before leaving the loop.
    const auto shortLoop = act(A::ForLoop, {{"loopMode", "time"}, {"durationMs", 80}});
    engine.prepare(script({shortLoop, act(A::ContinueLoop), wrong, end}));
    CHECK(engine.stepOnce());
    engine.setPaused(true);
    QThread::msleep(100);
    engine.setPaused(false);
    CHECK(engine.stepOnce() && engine.currentStepIndex() == 3);
    CHECK(engine.stepOnce() && engine.currentStepIndex() == 1);
    CHECK(engine.variables().value("i") == "2");
    QThread::msleep(100);
    CHECK(engine.stepOnce() && !engine.stepOnce());
    CHECK(engine.state() == EngineState::Completed && !engine.variables().contains("wrong"));

    for (const auto& invalid : QStringList{"0", "-1", "3.5", "%missing%"}) {
        const auto bad = act(A::ForLoop, {{"loopMode", "time"}, {"durationMs", invalid}});
        const auto res = engine.executeSync(script({bad, wrong, end}));
        CHECK(!res.success && !res.finalVariables.contains("wrong"));
    }
    PlayOptions options;
    options.stopOnError = false;
    const auto ignored = engine.executeSync(script({timed, wrong, end}), options);
    CHECK(ignored.success && !ignored.finalVariables.contains("wrong") && !ignored.errorMessage.isEmpty());

    QTimer::singleShot(10, &engine, &ScriptEngine::stop);
    engine.executeSync(script({act(A::ForLoop, {{"loopMode", "time"}, {"durationMs", 4000}}),
                               act(A::Delay, {{"ms", 5}}), end, wrong}));
    CHECK(engine.state() == EngineState::Stopped && !engine.variables().contains("wrong"));
}

void switchBranches() {
    ScriptEngine engine(createDryRunPlatform());
    const auto pick = act(A::Switch, {{"value", "x"}});
    const auto match = act(A::Case, {{"value", "x"}});
    const auto fallback = act(A::Default);
    const auto end = act(A::EndSwitch);
    const auto wrong = act(A::SetVariable, {{"var", "wrong"}, {"value", "yes"}});
    const auto nested = script({
        act(A::SetVariable, {{"var", "two"}, {"value", 2}}),
        act(A::SetVariable, {{"var", "word"}, {"value", "Начало"}}),
        act(A::ForLoop, {{"var", "i"}, {"start", 1}, {"end", 3}}),
          act(A::Switch, {{"value", "${i}"}, {"comparison", "integer"}}),
            act(A::Case, {{"value", "01"}}),
              act(A::Switch, {{"value", "${word}"}, {"comparison", "folded"}}),
                act(A::Case, {{"value", "НАЧАЛО"}}),
                  act(A::AddVariable, {{"var", "sum"}, {"value", 1}}),
                  act(A::IfVariableEquals, {{"var", "i"}, {"value", 9}}), wrong, act(A::EndIf),
                fallback, wrong,
              end,
            act(A::Case, {{"value", "%two%"}}), act(A::ContinueLoop),
            fallback, act(A::AddVariable, {{"var", "sum"}, {"value", 100}}),
          end,
          act(A::AddVariable, {{"var", "count"}, {"value", 1}}),
        act(A::EndFor)
    });
    Script saved;
    CHECK(ScriptIO::deserializeFromJson(ScriptIO::serializeToJson(nested), saved));
    auto result = engine.executeSync(saved);
    CHECK(result.success);
    CHECK(result.finalVariables.value("sum") == "101");
    CHECK(result.finalVariables.value("count") == "2");
    CHECK(!result.finalVariables.contains("wrong"));

    auto disabled = act(A::Case, {{"value", "z"}});
    disabled.enabled = false;
    result = engine.executeSync(script({
        pick, match, disabled, wrong, fallback, wrong, end,
        pick, act(A::Case, {{"value", "X"}}), wrong, end,
        act(A::Switch, {{"value", "z"}}), disabled, wrong, fallback,
        act(A::SetVariable, {{"var", "ok"}, {"value", "yes"}}), end
    }));
    CHECK(result.success && !result.finalVariables.contains("wrong"));
    CHECK(result.finalVariables.value("ok") == "yes");

    const auto loop = act(A::ForLoop);
    const auto cond = act(A::IfVariableEquals, {{"var", "x"}, {"value", "x"}});
    const QList<Script> invalid {
        script({match}), script({fallback}), script({end}), script({pick, match}),
        script({pick, end}), script({pick, wrong, match, end}),
        script({pick, match, match, end}), script({pick, fallback, match, end}),
        script({pick, fallback, fallback, end}), script({pick, act(A::Case), end}),
        script({pick, match, cond, fallback, act(A::EndIf), end}),
        script({pick, match, loop, end, act(A::EndFor)}),
        script({loop, pick, match, act(A::EndFor), end}),
        script({cond, pick, match, act(A::EndIf), end}),
        script({act(A::Switch, {{"value", "1"}, {"comparison", "integer"}}), match, end})
    };
    for (const auto& test : invalid) {
        const auto error = engine.executeSync(test);
        CHECK(!error.success && !error.errorMessage.isEmpty() && error.stepsExecuted == 0);
    }
    PlayOptions options;
    options.stopOnError = false;
    result = engine.executeSync(script({
        act(A::Switch, {{"value", "oops"}, {"comparison", "integer"}}), fallback, wrong, end,
        act(A::SetVariable, {{"var", "after"}, {"value", 1}})
    }), options);
    CHECK(!result.errorMessage.isEmpty() && !result.finalVariables.contains("wrong"));
    CHECK(result.finalVariables.value("after") == "1");
}

void simulatedIO(const QString& dir) {
    // All operations below must run only on the mock filesystem and clipboard.
    const QString path = dir + "/unwritten.txt";
    const QString copy = path + ".copy";
    const auto platform = createDryRunPlatform();
    ScriptEngine engine(platform);
    bool prompted = false;
    engine.setMessageHandler([&](const QString&,int) { prompted = true; });
    const auto result = engine.executeSync(script({
        act(A::IfFileExists, {{"path", QCoreApplication::applicationFilePath()}}),
        act(A::SetVariable, {{"var", "realFile"}, {"value", "found"}}), act(A::EndIf),
        act(A::ReadFileToVar, {{"var", "missing"}, {"path", path}}),
        act(A::WriteFile, {{"path", path}, {"text", "Hello"}}),
        act(A::WriteFile, {{"path", path}, {"text", ", мир!"}, {"append", true}}),
        act(A::CopyFile, {{"src", path}, {"dst", copy}}),
        act(A::DeleteFile, {{"path", path}}),
        act(A::IfFileExists, {{"path", copy}}),
        act(A::ReadFileToVar, {{"var", "content"}, {"path", copy}}),
        act(A::SetClipboard, {{"text", "${content}"}}),
        act(A::GetClipboard, {{"var", "fromClipboard"}}),
        act(A::EndIf),
        act(A::MessageBox, {{"text", "${content}"}}),
        act(A::RunCommand, {{"command", "nonexistent_simulated_only"}})}));
    CHECK(result.success);
    CHECK(!prompted && !QFile::exists(copy) && !QFile::exists(path));
    CHECK(!result.finalVariables.contains("realFile"));
    CHECK(result.finalVariables.value("missing").isEmpty());
    CHECK(result.finalVariables.value("fromClipboard") == "Hello, мир!");
    PlayOptions bg;
    bg.backgroundMode = true;
    CHECK(!engine.executeSync(script({act(A::KeyPress, {{"key", "A"}, {"windowTitle", "Absent"}})}), bg).success);
    CHECK(engine.executeSync(script({act(A::MouseClick, {{"x", 10}, {"y", 5}, {"windowTitle", "Mock"}})}), bg).success);
    const auto log = std::static_pointer_cast<DryRunInputInjector>(platform.input)->takeLog();
    CHECK(log.size() == 1 && log.first().startsWith("bgClick"));
    CHECK(engine.executeSync(script({act(A::TypeText,{{"text","Привет"},{"windowTitle","Mock"}})}),bg).success);
    CHECK(std::static_pointer_cast<DryRunInputInjector>(platform.input)->takeLog().first().startsWith("bgText"));
    CHECK(!engine.executeSync(script({act(A::PasteText,{{"text","test"},{"windowTitle","Absent"}})}),bg).success);
    CHECK(engine.executeSync(script({act(A::KeyPress,{{"key","F1"},{"scanCode",true}})})).success);
    auto sim=std::static_pointer_cast<DryRunInputInjector>(platform.input);
    sim->takeLog();
    CHECK(engine.executeSync(script({act(A::KeyDown,{{"key","A"},{"scanCode",true}})})).success);
    CHECK(sim->takeLog().join(",")=="scanDown(A),scanUp(A)");
    bg.stopOnError = false;
    const auto badIf = engine.executeSync(script({
        act(A::IfWindowExists),
        act(A::SetVariable, {{"var", "body"}, {"value", "ran"}}),
        act(A::EndIf)}), bg);
    CHECK(badIf.success && !badIf.finalVariables.contains("body") && !badIf.errorMessage.isEmpty());
}

void debugger() {
    auto platform = createDryRunPlatform();
    ScriptEngine engine(platform);
    auto counter = act(A::AddVariable, {{"var", "n"}});
    counter.breakpoint = true;
    const auto program = script({counter, counter});
    engine.prepare(program, {}, true);
    CHECK(engine.state() == EngineState::Stepping);
    engine.setPaused(false);
    CHECK(engine.stepOnce());
    CHECK(engine.state() == EngineState::Paused);
    CHECK(engine.currentStepIndex() == 0 && engine.stepsExecuted() == 0);
    engine.setPaused(false);
    CHECK(engine.stepOnce());
    CHECK(engine.variables().value("n") == "1");
    CHECK(engine.stepOnce());
    CHECK(engine.state() == EngineState::Paused);
    CHECK(!engine.stepOnce(true));
    CHECK(engine.variables().value("n") == "2");
    CHECK(engine.state() == EngineState::Completed);
    engine.prepare(script({act(A::KeyDown, {{"key", "Ctrl"}}), act(A::MouseDown), counter}));
    CHECK(engine.stepOnce());
    CHECK(engine.stepOnce());
    engine.stop();
    CHECK(engine.state() == EngineState::Stopped);
    CHECK(!engine.stepOnce());
    auto log = std::static_pointer_cast<DryRunInputInjector>(platform.input)->takeLog();
    CHECK(log.contains("keyUp(CTRL)") && log.contains("mouseUp(left)"));
    // L3: mixed-case KeyDown("ctrl") + KeyUp("CTRL") normalizes cleanly without double-release on stop
    engine.prepare(script({act(A::KeyDown, {{"key", "ctrl"}}), act(A::KeyUp, {{"key", "CTRL"}})}));
    while (engine.stepOnce()) {}
    auto mixLog = std::static_pointer_cast<DryRunInputInjector>(platform.input)->takeLog();
    CHECK(mixLog.count("keyUp(CTRL)") == 1);

    // Test a long wait using a mock input backend and real clock only.
    platform.isDryRun = false;
    engine.setPlatform(platform);
    QElapsedTimer stopwatch;
    stopwatch.start();
    bool paused = false;
    QTimer::singleShot(20, &engine, [&] {
        paused = engine.isBusy();
        engine.setPaused(true);
        CHECK(!engine.stepOnce(true));
        QTimer::singleShot(20, &engine, [&] {
            CHECK(engine.state() == EngineState::Paused);
            engine.setPaused(false);
            QTimer::singleShot(20, &engine, &ScriptEngine::stop);
        });
    });
    engine.executeSync(script({act(A::Delay, {{"ms", 4000}}), counter}));
    CHECK(paused && engine.state() == EngineState::Stopped);
    CHECK(stopwatch.elapsed() < 2000);
    CHECK(!engine.variables().contains("n"));
}

void vision() {
    QImage scene(100, 80, QImage::Format_ARGB32);
    scene.fill(Qt::white);
    for (int y = 30; y < 36; ++y)
        for (int x = 70; x < 76; ++x)
            scene.setPixelColor(x, y, Qt::red);
    QImage needle = scene.copy(70, 30, 6, 6);
    needle.setPixelColor(2, 2, Qt::transparent);
    TemplateSearchParams params;
    params.minSimilarity = 1.0;
    auto match = VisionEngine::findTemplate(scene, needle, params);
    CHECK(match.found && match.topLeft == QPoint(70, 30));
    CHECK(match.center == QPoint(73, 33) && match.similarity == 1.0);
    CHECK(!VisionEngine::findTemplate(scene, needle, params, []{ return false; }).found);
    params.useAlphaMask = false;
    CHECK(!VisionEngine::findTemplate(scene, needle, params).found);
    needle.setPixelColor(2, 2, QColor("#ff00ff"));
    params.useTransparentColor = true;
    CHECK(VisionEngine::findTemplate(scene, needle, params).found);
    params.roi = QRect(0, 0, 60, 60);
    CHECK(!VisionEngine::findTemplate(scene, needle, params).found);
    auto platform = createDryRunPlatform(scene);
    params.roi = QRect(150, 70, 80, 80);
    CHECK(!VisionEngine::findOnScreen(platform, needle, params, false, false).found);
    params.roi = QRect(40, 20, 50, 50);
    CHECK(VisionEngine::findOnScreen(platform, needle, params, false, false).center == QPoint(73, 33));
    const auto png = VisionEngine::encodePng(needle);
    CHECK(VisionEngine::decodePng(png) == needle);
    ScriptEngine engine(platform);
    auto s = script({act(A::SearchPicture, {{"imageId", "btn"}, {"similarity", 100},
                                             {"useTransparentColor", true}, {"varX", "x"},
                                             {"varY", "y"}, {"offsetX", -3}, {"offsetY", 1}})});
    s.embeddedImages["btn"] = png;
    CHECK(engine.executeSync(s).success);
    CHECK(engine.variables().value("x") == "70" && engine.variables().value("y") == "34");
    CHECK(platform.input->cursorPos() == QPoint(70, 34));
    PlayOptions opts;
    opts.stopOnError = false;
    s.actions.first().params.insert("onNotFound", "stop");
    s.actions.first().params.insert("roiW", 30);
    s.actions.first().params.insert("roiH", 30);
    CHECK(!engine.executeSync(s, opts).success);
    needle.fill(Qt::transparent);
    params.useAlphaMask = true;
    CHECK(!VisionEngine::findTemplate(scene, needle, params).found);
    params.roi = {};
    auto large = scene.copy(60, 22, 24, 24);
    CHECK(VisionEngine::findTemplate(scene, large, params).topLeft == QPoint(60, 22));
    // Mostly white toolbar button on white background. Use an odd offset to
    // ensure the fine scan finds the exact match, not only a coarse neighbor.
    QImage toolbar(1280, 720, QImage::Format_ARGB32);
    toolbar.fill(Qt::white);
    for (int y = 620; y < 628; ++y)
        for (int x = 1190; x < 1198; ++x)
            toolbar.setPixelColor(x, y, Qt::black);
    params.minSimilarity = 0.95;
    const auto button = toolbar.copy(1151, 583, 80, 80);
    CHECK(VisionEngine::findTemplate(toolbar, button, params).topLeft == QPoint(1151, 583));
}

void packaging(const QString& dir) {
    const QString stub = dir + "/stub", out = dir + "/test1", out2 = dir + "/test2";
    QFile base(stub);
    CHECK(base.open(QIODevice::WriteOnly));
    CHECK(base.write("OpenAMK test stub") == 17);
    base.close();
    const auto s = script({act(A::AddVariable, {{"var", "x"}})});
    PlayOptions opts;
    opts.repeatCount = 3;
    opts.speedPercent = 250;
    opts.defaultDelayMs = 80;
    CHECK(!Packager::compileToExe(stub, {}, opts, out));
    CHECK(!Packager::compileToExe(stub, s, opts, stub));
    CHECK(!Packager::hasEmbeddedPayload(stub));
    CHECK(Packager::compileToExe(stub, s, opts, out));
    CHECK(Packager::hasEmbeddedPayload(out));
    auto payload = Packager::extractFromFile(out);
    CHECK(payload && payload->playOptions.repeatCount == 3 && payload->playOptions.speedPercent == 250);
    CHECK(payload && payload->playOptions.defaultDelayMs == 80);
    CHECK(payload && ScriptIO::serializeToJson(payload->script) == ScriptIO::serializeToJson(s));
    CHECK(Packager::compileToExe(out, s, opts, out2));
    CHECK(QFile(out).size() == QFile(out2).size());
    QFile malformed(out2);
    CHECK(malformed.open(QIODevice::ReadWrite));
    CHECK(malformed.seek(malformed.size() - Packager::kTrailerSize));
    CHECK(malformed.write(QByteArray(8, '\xff')) == 8);
    malformed.close();
    CHECK(!Packager::extractFromFile(out2));

    // Verify macOS .app bundle packaging (sidecar resource keeping Mach-O stub untouched)
    const QString macApp = dir + "/DemoBundle.app";
    CHECK(Packager::compileToExe(stub, s, opts, macApp));
    const QString macBin = macApp + "/Contents/MacOS/DemoBundle";
    const QString macRes = macApp + "/Contents/Resources/embedded.oamkpkg";
    const QString macPlist = macApp + "/Contents/Info.plist";
    CHECK(QFile::exists(macBin) && QFile::exists(macRes) && QFile::exists(macPlist));
    CHECK(QFile(macBin).size() == 17); // Binary remains unmodified for Apple Silicon code signing
    const auto macPayload = Packager::extractForExecutable(macBin);
    CHECK(macPayload && macPayload->playOptions.repeatCount == 3);
    CHECK(macPayload && ScriptIO::serializeToJson(macPayload->script) == ScriptIO::serializeToJson(s));
}

void commandLine(const QString& dir, const QString& runner) {
    auto run = [](const QString& exe, QStringList args, int expected, QByteArray message) {
        QProcess child;
        child.setProcessChannelMode(QProcess::MergedChannels);
        child.start(exe, args);
        const bool finished = child.waitForFinished(5000);
        const QByteArray output = child.readAll();
        if (!finished || child.exitCode() != expected || !output.contains(message))
            std::cerr << "CLI output: " << output.toStdString() << std::endl;
        CHECK(finished);
        CHECK(child.exitStatus() == QProcess::NormalExit && child.exitCode() == expected);
        CHECK(output.contains(message));
    };
    const auto test = script({act(A::SetVariable, {{"var", "test"}, {"value", "value"}})});
    const auto path = dir + "/test.oamk";
    CHECK(ScriptIO::saveToFile(path, test));
    run(runner, {path}, 0, "Dry run");
    run(runner, {"--dry-run", "--verbose", "--repeat", "3", path}, 0, "Steps executed: 3");
    run(runner, {"--repeat", "abc", path}, 2, "Invalid --repeat");
    run(runner, {"--speed", "0", path}, 2, "Invalid --speed");
    run(runner, {path + ".missing"}, 2, "Failed to load script");
    const auto motionPath = dir + "/motion.oamk";
    auto motion = script({act(A::SearchPicture, {{"imageId","dot"},{"similarity",100},
                        {"onlyMoving",true},{"trackMs",20},{"trackIntervalMs",20},
                        {"clickOnFound",false},{"onNotFound","stop"}})});
    QImage dot(5,5,QImage::Format_ARGB32);
    dot.fill(Qt::red);
    motion.embeddedImages["dot"] = VisionEngine::encodePng(dot);
    CHECK(ScriptIO::saveToFile(motionPath,motion));
    QStringList sequence = {"--verbose",motionPath};
    for (int x : {10,14,18}) {
        QImage canvas(80,40,QImage::Format_RGB32);
        canvas.fill(Qt::black);
        for (int j=0;j<5;++j) for (int i=0;i<5;++i) canvas.setPixelColor(x+i,10+j,Qt::red);
        const auto frame = dir + "/" + QString::number(x) + ".png";
        CHECK(canvas.save(frame));
        sequence << "--frame" << frame;
    }
    run(runner,sequence,0,"Found 'dot' at (20,12)");
    run(runner,sequence.mid(0,6),3,"Execution failed");
    run(runner,{"--frame",path + ".missing",motionPath},2,"Invalid --frame");
#ifndef Q_OS_MACOS
    // Appending a payload invalidates a macOS code signature. Only run the
    // packaged integration test where the loader permits appended payloads.
    const auto package = dir + "/bundled.exe";
    PlayOptions options;
    options.repeatCount = 2;
    CHECK(Packager::compileToExe(runner, test, options, package));
    run(package, {"--verbose"}, 0, "Steps executed: 2");

    // Wave 3 (M-5): Embedded runner resolves relative sub-script from executable directory (baseDir)
    {
        const QString relDir = dir + "/rel_pkg_dir";
        const QString otherCwd = dir + "/other_cwd";
        CHECK(QDir().mkpath(relDir) && QDir().mkpath(otherCwd));
        const QString relChild = relDir + "/rel_child.oamk";
        CHECK(ScriptIO::saveToFile(relChild, script({
            act(A::SetVariable, {{"var", "fromRel"}, {"value", "ok"}})
        })));
        const Script relParent = script({
            act(A::CallScript, {{"path", "rel_child.oamk"}})
        });
        const QString relPkg = relDir + "/bundled_rel.exe";
        PlayOptions relOpts;
        relOpts.repeatCount = 1;
        CHECK(Packager::compileToExe(runner, relParent, relOpts, relPkg));
        QProcess p;
        p.setWorkingDirectory(otherCwd);
        p.start(relPkg, {"--dry-run", "--verbose"});
        CHECK(p.waitForFinished(10000));
        const QString out = QString::fromUtf8(p.readAllStandardOutput()) + QString::fromUtf8(p.readAllStandardError());
        CHECK(p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0);
        CHECK(out.contains(QStringLiteral("Steps executed: 1")));
    }
#endif
}

void expressionsAndWhile() {
    QString err;
    CHECK(ExpressionEvaluator::evaluate("clamp(sqrt(16) + pow(2, 3), 0, 10)", &err) == 10.0);
    CHECK(ExpressionEvaluator::evaluate("-5 + 17 % 5 * 2", &err) == -1.0);
    CHECK(!ExpressionEvaluator::evaluate("10 / (3 - 3)", &err) && !err.isEmpty());
    CHECK(!ExpressionEvaluator::evaluate("2 + * 3", &err));
    CHECK(ExpressionEvaluator::evaluate("1e-18 / 1e-18", &err) == 1.0);
    err.clear();
    CHECK(!ExpressionEvaluator::evaluate("1e308 * 10", &err) && err == "Numeric overflow");

    auto platform = createDryRunPlatform();
    ScriptEngine engine(platform);
    const auto s = script({
        act(A::SetVariable, {{"var", "n"}, {"value", "1"}}),
        act(A::SetVariable, {{"var", "acc"}, {"value", "0"}}),
        act(A::WhileLoop, {{"var", "n"}, {"op", "<="}, {"value", "5"}}),
        act(A::EvalExpression, {{"var", "n"}, {"expr", "${n} + 1"}}),
        act(A::IfVariableEquals, {{"var", "n"}, {"value", "3"}}),
        act(A::ContinueLoop),
        act(A::EndIf),
        act(A::IfVariableGreater, {{"var", "n"}, {"value", "5"}}),
        act(A::ExitLoop),
        act(A::EndIf),
        act(A::SetVariable, {{"var", "acc"}, {"value", "${= ${acc} + ${n} * 10 }"}}),
        act(A::EndWhile),
        act(A::SetVariable, {{"var", "tag"}, {"value", "Order #4821 OK (${SCREEN_W})"}}),
        act(A::IfStringContains, {{"value", "${tag}"}, {"search", R"(#\d{4}\s+OK)"}, {"useRegex", true}}),
        act(A::SetVariable, {{"var", "matched"}, {"value", "yes"}}),
        act(A::EndIf)
    });
    const auto res = engine.executeSync(s);
    CHECK(res.success);
    CHECK(res.finalVariables.value("acc") == "110"); // n=2 (+20), n=3 skipped, n=4 (+40), n=5 (+50), n=6 exits
    CHECK(res.finalVariables.value("matched") == "yes");
    CHECK(res.finalVariables.value("tag").contains("1280"));

    // Runaway WHILE protection & mismatched block errors
    const auto runaway = script({
        act(A::SetVariable, {{"var", "k"}, {"value", "1"}}),
        act(A::WhileLoop, {{"var", "k"}, {"op", "=="}, {"value", "1"}, {"maxIterations", 15}}),
        act(A::EndWhile)
    });
    CHECK(!engine.executeSync(runaway).success);
    CHECK(!engine.executeSync(script({act(A::WhileLoop), act(A::EndFor)})).success);
    CHECK(!engine.executeSync(script({act(A::ForLoop), act(A::EndWhile)})).success);
}

void dataAndSubscripts(const QString& dir) {
    const QString csvPath = dir + "/simulated_table.csv";
    const QString subPath = dir + "/sub.oamk";
    const QString loopPath = dir + "/self_loop.oamk";

    const Script subScript = script({
        act(A::GetScriptArgument,{{"var","received"}}),
        act(A::EvalExpression, {{"var", "shared"}, {"expr", "${shared} * 3"}}),
        act(A::ArraySet, {{"name", "items"}, {"index", "-1"}, {"value", "from_sub"}}),
        act(A::ExitScript,{{"value","%shared%"}}),
        act(A::SetVariable,{{"var","shared"},{"value","wrong"}})
    });
    CHECK(ScriptIO::saveToFile(subPath, subScript));

    const Script selfRecurse = script({act(A::CallScript, {{"path", loopPath}})});
    CHECK(ScriptIO::saveToFile(loopPath, selfRecurse));

    auto platform = createDryRunPlatform();
    ScriptEngine engine(platform);
    const auto mainScript = script({
        act(A::ArraySplit, {{"name", "items"}, {"value", "alpha,beta"}, {"delimiter", ","}}),
        act(A::SetVariable, {{"var", "shared"}, {"value", "7"}}),
        act(A::CallScript, {{"path", subPath},{"argument","№%shared%"},{"var","returned"}}),
        act(A::GetScriptArgument,{{"var","parentArgument"}}),
        act(A::ArrayGet, {{"name", "items"}, {"index", "2"}, {"var", "third"}}),
        act(A::ArrayJoin, {{"name", "items"}, {"delimiter", "|"}, {"var", "joined"}}),
        act(A::JsonSet, {{"var", "payload"}, {"path", "user.scores[1]"}, {"value", "42"}}),
        act(A::JsonSet, {{"var", "payload"}, {"path", "user.name"}, {"value", "Ada"}}),
        act(A::JsonGet, {{"var", "score"}, {"json", "${payload}"}, {"path", "user.scores[1]"}}),
        act(A::JsonGet, {{"var", "who"}, {"json", "${payload}"}, {"path", "user.name"}}),
        act(A::CsvWriteCell, {{"path", csvPath}, {"row", "1"}, {"col", "2"}, {"value", "Hello, \"CSV\""}}),
        act(A::CsvReadCell, {{"path", csvPath}, {"row", "1"}, {"col", "2"}, {"var", "cell"}})
    });
    const auto res = engine.executeSync(mainScript);
    CHECK(res.success);
    CHECK(!QFile::exists(csvPath)); // Dry-run must keep CSV writes in memory
    CHECK(res.finalVariables.value("returned")=="21");
    CHECK(res.finalVariables.value("received")=="№7" && res.finalVariables.value("parentArgument").isEmpty());
    CHECK(res.finalVariables.value("shared") == "21");
    CHECK(res.finalVariables.value("third") == "from_sub");
    CHECK(res.finalVariables.value("joined") == "alpha|beta|from_sub");
    CHECK(res.finalVariables.value("score") == "42");
    CHECK(res.finalVariables.value("who") == "Ada");
    CHECK(res.finalVariables.value("cell") == "Hello, \"CSV\"");

    // Recursion guard must stop circular CallScript cleanly
    const auto recErr = engine.executeSync(selfRecurse);
    CHECK(!recErr.success && recErr.errorMessage.contains("recursion"));
}

void regexAndFileSearch() {
    ScriptEngine engine(createDryRunPlatform());
    Script source = script({
        act(A::SetVariable, {{"var","line"},{"value","Метка 42, МЕТКА 73"}}),
        act(A::StringRegexMatch, {{"var","whole"},{"value","${line}"},{"pattern",R"(метка (\d+))"}}),
        act(A::StringRegexMatch, {{"var","id"},{"value","${line}"},{"pattern",R"(МЕТКА (\d+))"},
                                  {"group",1},{"caseSensitive",true}}),
        act(A::SetVariable, {{"var","missing"},{"value","stale"}}),
        act(A::StringRegexMatch, {{"var","missing"},{"value","abc"},{"pattern",R"(\d+)"}}),
        act(A::WriteFile, {{"path","mock/z.TXT"},{"text","z"}}),
        act(A::WriteFile, {{"path","mock/a.txt"},{"text","a"}}),
        act(A::WriteFile, {{"path","mock/b.log"}}),
        act(A::WriteFile, {{"path","mock/inner/no.txt"}}),
        act(A::WriteFile, {{"path","mock2/no.txt"}}),
        act(A::FindFiles, {{"path","mock/"},{"mask","*.txt"},{"name","files"}}),
        act(A::ArrayJoin, {{"name","files"},{"delimiter",","},{"var","list"}}),
        act(A::FindFiles, {{"path","mock"},{"mask","?.txt"},{"name","exact"},{"caseSensitive",true},{"varLen","total"}}),
        act(A::ArrayGet, {{"name","exact"},{"index",0},{"var","first"}}),
        act(A::ReadFileToVar, {{"path","${first}"},{"var","content"}}),
        act(A::FindFiles, {{"path","mock"},{"mask","*.png"},{"name","files"}})
    });
    Script restored;
    CHECK(ScriptIO::deserializeFromJson(ScriptIO::serializeToJson(source),restored));
    const auto res = engine.executeSync(restored);
    CHECK(res.success);
    CHECK(res.finalVariables.value("whole")=="Метка 42");
    CHECK(res.finalVariables.value("id")=="73");
    CHECK(res.finalVariables.contains("missing") && res.finalVariables.value("missing").isEmpty());
    CHECK(res.finalVariables.value("list")=="mock/a.txt,mock/z.TXT");
    CHECK(res.finalVariables.value("total")=="1" && res.finalVariables.value("content")=="a");
    CHECK(res.finalVariables.value("files_len")=="0" && engine.arrays().value("files").isEmpty());
    CHECK(!engine.executeSync(script({act(A::StringRegexMatch,{{"var","x"},{"pattern","("}})})).success);
    CHECK(!engine.executeSync(script({act(A::StringRegexMatch,{{"var","x"},{"pattern","a"},{"group",1}})})).success);
    CHECK(!engine.executeSync(script({act(A::FindFiles,{{"path","mock"},{"mask","../*"},{"name","files"}})})).success);
}

void screenshotFiles(const QString& dir) {
    class VirtualDesktop final : public IScreenCapturer {
    public:
        QImage image{64, 18, QImage::Format_ARGB32};
        int requests = 0;
        bool fail = false;
        QRect virtualScreenGeometry() const override { return {-32, -4, 64, 18}; }
        double devicePixelRatio() const override { return 1.; }
        QImage capture(const QRect& region) override {
            ++requests;
            if (fail || !virtualScreenGeometry().contains(region)) return {};
            return image.copy(region.translated(-virtualScreenGeometry().topLeft()));
        }
    };
    auto platform = createDryRunPlatform();
    auto desktop = std::make_shared<VirtualDesktop>();
    desktop->image.fill(Qt::yellow);
    desktop->image.setPixelColor(31, 4, Qt::blue);
    platform.screen = desktop;
    ScriptEngine engine(platform);
    const auto path = dir + "/снимок.PNG";
    const auto all = act(A::SaveScreenshot, {{"path", path}});
    auto crop = act(A::SaveScreenshot, {{"path", path}, {"useRegion", true}, {"overwrite", true},
                                       {"x", "${left}"}, {"y", 0}, {"w", 4}, {"h", 3}});
    const auto flow = script({
        all, act(A::ReadFileToVar, {{"path", path}, {"var", "full"}}),
        act(A::SetVariable, {{"var", "left"}, {"value", -2}}), crop,
        act(A::IfFileExists, {{"path", path}}),
        act(A::ReadFileToVar, {{"path", path}, {"var", "crop"}}), act(A::EndIf)
    });
    Script restored;
    CHECK(ScriptIO::deserializeFromJson(ScriptIO::serializeToJson(flow), restored));
    const auto res = engine.executeSync(restored);
    CHECK(res.success && desktop->requests == 2);
    const auto full = VisionEngine::decodePng(res.finalVariables.value("full").toLatin1());
    const auto area = VisionEngine::decodePng(res.finalVariables.value("crop").toLatin1());
    CHECK(full.size() == desktop->image.size() && full.pixelColor(31, 4) == QColor(Qt::blue));
    CHECK(area.size() == QSize(4, 3) && area.pixelColor(1, 0) == QColor(Qt::blue));
    CHECK(!engine.executeSync(script({all, all})).success);
    const int before = desktop->requests;
    crop.params["x"] = 31;
    CHECK(!engine.executeSync(script({crop})).success);
    crop.params["x"] = 0;
    crop.params["w"] = 0;
    CHECK(!engine.executeSync(script({crop})).success);
    CHECK(!engine.executeSync(script({act(A::SaveScreenshot, {{"path", "image.jpg"}})})).success);
    CHECK(desktop->requests == before);
    desktop->fail = true;
    CHECK(!engine.executeSync(script({all})).success);
    CHECK(!QFile::exists(path));
}

void pixelAndMultiVision() {
    QImage scene(200, 120, QImage::Format_ARGB32);
    scene.fill(Qt::white);
    // Paint 3 identical 6x6 blue badges at (20,20), (80,20), (140,70) and one green pixel at (155, 95)
    for (const QPoint pt : {QPoint(20, 20), QPoint(80, 20), QPoint(140, 70)}) {
        for (int dy = 0; dy < 6; ++dy)
            for (int dx = 0; dx < 6; ++dx)
                scene.setPixelColor(pt.x() + dx, pt.y() + dy, QColor("#1d4ed8"));
    }
    scene.setPixelColor(155, 95, QColor("#10b981"));
    const QImage badge = scene.copy(20, 20, 6, 6);

    TemplateSearchParams tp;
    tp.minSimilarity = 0.99;
    const auto all = VisionEngine::findAllTemplates(scene, badge, tp);
    CHECK(all.size() == 3);
    CHECK(all.value(0).topLeft == QPoint(20, 20));
    CHECK(all.value(1).topLeft == QPoint(80, 20));
    CHECK(all.value(2).topLeft == QPoint(140, 70));

    auto platform = createDryRunPlatform(scene);
    ScriptEngine engine(platform);
    Script s = script({
        act(A::MouseMoveSmooth, {{"x", "45"}, {"y", "65"}, {"durationMs", "120"}}),
        act(A::GetCursorPos, {{"varX", "cx"}, {"varY", "cy"}}),
        act(A::GetPixelColor, {{"x", "155"}, {"y", "95"}, {"var", "hex"}}),
        act(A::IfPixelColor, {{"x", "155"}, {"y", "95"}, {"color", "#10B981"}, {"colorTolerance", 4}}),
        act(A::SearchPixelColor, {{"color", "#10B981"}, {"colorTolerance", 4}, {"varX", "px"}, {"varY", "py"}}),
        act(A::EndIf),
        act(A::SearchPicture, {{"imageId", "b"}, {"similarity", 99}, {"matchIndex", 2},
                               {"varCount", "cnt"}, {"varX", "bx"}, {"varY", "by"}})
    });
    s.embeddedImages["b"] = VisionEngine::encodePng(badge);
    const auto res = engine.executeSync(s);
    CHECK(res.success);
    CHECK(res.finalVariables.value("cx") == "45" && res.finalVariables.value("cy") == "65");
    CHECK(res.finalVariables.value("hex") == "#10B981");
    CHECK(res.finalVariables.value("px") == "155" && res.finalVariables.value("py") == "95");
    CHECK(res.finalVariables.value("cnt") == "3");
    CHECK(res.finalVariables.value("bx") == "83" && res.finalVariables.value("by") == "23");
}

void engineReviewRegressions(const QString& dir) {
    // 1.4: values substituted into a template must not be rescanned for
    // further %variables% or ${= expressions} (data-only injection).
    {
        ScriptEngine engine(createDryRunPlatform());
        const auto res = engine.executeSync(script({
            act(A::SetVariable, {{"var", "secret"}, {"value", "LEAK"}, {"literalText", true}}),
            act(A::SetVariable, {{"var", "fromHttp"}, {"value", "%secret%"}, {"literalText", true}}),
            act(A::SetVariable, {{"var", "formula"}, {"value", "${= 2 * 3 }"}, {"literalText", true}}),
            act(A::SetVariable, {{"var", "safePercent"}, {"value", "${fromHttp}"}}),
            act(A::SetVariable, {{"var", "safeFormula"}, {"value", "${formula}"}}),
            act(A::SetVariable, {{"var", "safeFormula2"}, {"value", "%formula%"}}),
            act(A::SetVariable, {{"var", "normal"}, {"value", "${secret}-%secret%-${= 2 * 3 }"}})
        }));
        CHECK(res.success);
        CHECK(res.finalVariables.value("safePercent") == "%secret%");
        CHECK(res.finalVariables.value("safeFormula") == "${= 2 * 3 }");
        CHECK(res.finalVariables.value("safeFormula2") == "${= 2 * 3 }");
        CHECK(res.finalVariables.value("normal") == "LEAK-LEAK-6");
        CHECK(engine.expandVariables("%fromHttp%") == "%secret%");
        CHECK(engine.expandVariables("${unknown}") == "${unknown}");
        engine.setVariable("a", "2");
        engine.setVariable("b", "3");
        CHECK(engine.expandVariables("${= ${a} + %b% * 10 }") == "32");
    }

    // 1.1: a CallScript ending a CASE body must still skip the following
    // branches when stepping into the sub-script in debug mode.
    {
        const QString childPath = dir + "/step_into_switch_child.oamk";
        CHECK(ScriptIO::saveToFile(childPath, script({
            act(A::SetVariable, {{"var", "childRan"}, {"value", "yes"}}),
            act(A::ExitScript, {{"value", "child-ok"}})
        })));
        const auto wrong = act(A::SetVariable, {{"var", "wrong"}, {"value", "yes"}});
        const Script parent = script({
            act(A::Switch, {{"value", "x"}}),
            act(A::Case, {{"value", "x"}}),
            act(A::CallScript, {{"path", childPath}, {"var", "ret"}}),
            act(A::Case, {{"value", "y"}}),
            wrong,
            act(A::Default),
            wrong,
            act(A::EndSwitch),
            act(A::SetVariable, {{"var", "after"}, {"value", "done"}})
        });
        ScriptEngine dbg(createDryRunPlatform());
        dbg.prepare(parent, {}, true);
        CHECK(dbg.stepOnce(true, true)); // SWITCH -> CASE
        CHECK(dbg.stepOnce(true, true)); // CASE -> CALL SCRIPT
        CHECK(dbg.stepOnce(true, true)); // CALL SCRIPT -> enter child
        CHECK(dbg.isInSubscript());
        CHECK(dbg.stepOnce(true, true)); // child: set childRan
        CHECK(dbg.stepOnce(true, true)); // child: EXIT SCRIPT -> back to parent
        CHECK(!dbg.isInSubscript());
        CHECK(dbg.variables().value("ret") == "child-ok");
        CHECK(dbg.variables().value("childRan") == "yes");
        CHECK(!dbg.variables().contains("wrong"));
        CHECK(dbg.currentStepIndex() == 7); // END SWITCH, not the next CASE
        CHECK(dbg.stepOnce(true, true)); // END SWITCH -> after
        CHECK(!dbg.stepOnce(true, true)); // set after -> completed
        CHECK(dbg.variables().value("after") == "done");
        CHECK(!dbg.variables().contains("wrong"));
    }

    // 1.2: paused time must not consume the playback time limit.
    {
        auto platform = createDryRunPlatform();
        platform.isDryRun = false;
        ScriptEngine engine(platform);
        PlayOptions options;
        options.repeatSeconds = 1;
        bool pauseIssued = false;
        bool resumed = false;
        QElapsedTimer stopwatch;
        stopwatch.start();
        QTimer::singleShot(20, &engine, [&] {
            pauseIssued = true;
            engine.setPaused(true);
            QTimer::singleShot(1100, &engine, [&] {
                engine.setPaused(false);
                resumed = true;
            });
        });
        const auto res = engine.executeSync(script({
            act(A::Delay, {{"ms", 200}}),
            act(A::SetVariable, {{"var", "afterPause"}, {"value", "yes"}})
        }), options);
        CHECK(res.success);
        CHECK(res.finalVariables.value("afterPause") == "yes");
        CHECK(engine.state() == EngineState::Completed);
        CHECK(pauseIssued && resumed);
        CHECK(stopwatch.elapsed() >= 1100);
    }

    // 1.3: pixel polling uses active playback time and an unscaled interval.
    {
        class DelayedRedScreen final : public IScreenCapturer {
        public:
            DelayedRedScreen()
                : ready(10, 10, QImage::Format_ARGB32), blank(10, 10, QImage::Format_ARGB32) {
                blank.fill(Qt::white);
                ready = blank;
                ready.setPixelColor(3, 4, QColor(QStringLiteral("#ff0000")));
                clock.start();
            }
            QRect virtualScreenGeometry() const override { return QRect(0, 0, 10, 10); }
            double devicePixelRatio() const override { return 1.0; }
            QImage capture(const QRect& region = QRect()) override {
                QImage out = clock.elapsed() >= 900 ? ready : blank;
                if (!region.isEmpty()) out = out.copy(region.intersected(out.rect()));
                return out;
            }
        private:
            QElapsedTimer clock;
            QImage ready;
            QImage blank;
        };

        auto platform = createDryRunPlatform();
        platform.screen = std::make_shared<DelayedRedScreen>();
        platform.isDryRun = false;
        ScriptEngine engine(platform);
        PlayOptions options;
        options.speedPercent = 10; // Old waitScaled(80) polling would become 800 ms.
        bool pauseIssued = false;
        bool resumed = false;
        QElapsedTimer stopwatch;
        stopwatch.start();
        QTimer::singleShot(40, &engine, [&] {
            pauseIssued = true;
            engine.setPaused(true);
            QTimer::singleShot(700, &engine, [&] {
                engine.setPaused(false);
                resumed = true;
            });
        });
        const auto res = engine.executeSync(script({
            act(A::SearchPixelColor, {{"color", "#FF0000"}, {"timeoutMs", 500},
                                      {"varX", "px"}, {"varY", "py"}, {"onNotFound", "stop"}})
        }), options);
        CHECK(res.success);
        CHECK(res.finalVariables.value("px") == "3" && res.finalVariables.value("py") == "4");
        CHECK(pauseIssued && resumed);
        CHECK(stopwatch.elapsed() >= 900);
    }
}
} // namespace

#ifdef Q_OS_WIN
// Exercise the real PID wait, copy and relaunch without downloading a release.
static bool directoryUpdateRelaunches(const QString& root) {
    const QString extracted = root + "/update stage/extracted";
    const QString bin = root + "/test install/bin";
    const QString exe = bin + "/OpenAMK.exe";
    const QString marker = bin + "/restarted";
    if (!QDir().mkpath(extracted + "/package/bin") || !QDir().mkpath(bin) ||
        !QFile::copy(QCoreApplication::applicationFilePath(), extracted + "/package/bin/OpenAMK.exe"))
        return false;

    QProcess previous;
    previous.start(QCoreApplication::applicationFilePath(), {"--update-probe"});
    if (!previous.waitForStarted()) return false;
    const qint64 pid = previous.processId();
    if (!previous.waitForFinished() || previous.exitCode() != 0) return false;

    QString batch, installDir, error;
    if (!stageDirectoryUpdateScript(extracted, exe, pid, {"--update-probe", marker},
                                    &batch, &installDir, &error) ||
        !launchDirectoryUpdateScript(batch, installDir, &error)) {
        std::cerr << error.toStdString() << '\n';
        return false;
    }
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 15000) {
        if (QFileInfo::exists(marker) && !QFileInfo::exists(batch)) return true;
        QThread::msleep(50);
    }
    return false;
}
#endif

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
#ifdef Q_OS_WIN
    if (app.arguments().value(1) == "--update-probe") {
        if (argc == 2) return 0;
        QFile marker(app.arguments().at(2));
        return marker.open(QIODevice::WriteOnly | QIODevice::NewOnly) ? 0 : 1;
    }
#endif
    {
        ScheduledTask task;
        task.scriptPath="test";
        task.startDate=QDate(2024,1,31);
        task.recurrence="month";
        const QDateTime now(QDate(2024,2,29),QTime(9,0));
        CHECK(SchedulerService::isDue(task,now));
        CHECK(!SchedulerService::isDue(task,now.addDays(-1)));
        task.runLimit=task.runCount=1;
        CHECK(!SchedulerService::isDue(task,now));
        task.runCount=0;
        task.recurrence="once";
        CHECK(!SchedulerService::isDue(task,now));
        task.startDate=now.date();
        CHECK(SchedulerService::isDue(task,now));
        task.recurrence="custom";
        task.repeatMinutes=5;
        CHECK(SchedulerService::isDue(task,now.addSecs(300)));
        CHECK(!SchedulerService::isDue(task,now.addSecs(240)));
        task.recurrence="idle";
        CHECK(SchedulerService::isDue(task,now,300000));
        task.lastRun=now.addSecs(-120);
        CHECK(!SchedulerService::isDue(task,now,300000));
        ScriptEngine e(createDryRunPlatform());
        CHECK(e.executeSync(script({act(A::WaitForWindow,{{"title","Dry* Mock ?indow"},{"timeoutMs",0}})})).success);
    }
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 2;
#ifdef Q_OS_WIN
    CHECK(directoryUpdateRelaunches(tmp.path()));
#endif
    if (argc > 1) commandLine(tmp.path(), app.arguments().at(1));
    serialization(tmp.path());
    batchActions(tmp.path());
    editing();
    recording(tmp.path());
    controlFlow();
    timedFor();
    switchBranches();
    simulatedIO(tmp.path());
    debugger();
    engineReviewRegressions(tmp.path());
    vision();
    packaging(tmp.path());
    expressionsAndWhile();
    dataAndSubscripts(tmp.path());
    regexAndFileSearch();
    screenshotFiles(tmp.path());
    pixelAndMultiVision();
    // Updater unit tests: version comparison, GitHub JSON parsing, SHA-256 verification, portable trailer & atomic swap
    {
        CHECK(compareVersions("v1.0.1", "1.0.0") > 0);
        CHECK(compareVersions("1.10.0", "1.2.0") > 0);
        CHECK(compareVersions("1.0.0", "v1.0.0") == 0);
        CHECK(compareVersions("1.0.0-beta.1", "1.0.0") < 0);
        CHECK(compareVersions("2.0.0", "1.99.99") > 0);

        const QByteArray sampleJson = R"({
            "tag_name": "v1.2.3",
            "draft": false,
            "html_url": "https://github.com/warfik/Open_AMK/releases/tag/v1.2.3",
            "body": "Bug fixes",
            "assets": [
                {"name": "OpenAMK-Windows-x64.exe", "size": 123456, "browser_download_url": "https://github.com/warfik/Open_AMK/releases/download/v1.2.3/OpenAMK-Windows-x64.exe"},
                {"name": "OpenAMK-Windows-x64.zip", "size": 654321, "browser_download_url": "https://github.com/warfik/Open_AMK/releases/download/v1.2.3/OpenAMK-Windows-x64.zip"},
                {"name": "SHA256SUMS.txt", "size": 512, "browser_download_url": "https://github.com/warfik/Open_AMK/releases/download/v1.2.3/SHA256SUMS.txt"}
            ]
        })";
        const auto parsed = parseGitHubReleaseJson(sampleJson, QStringLiteral("OpenAMK-Windows-x64.exe"));
        CHECK(parsed.has_value());
        if (parsed) {
            CHECK(parsed->version == "1.2.3");
            CHECK(parsed->assetName == "OpenAMK-Windows-x64.exe");
            CHECK(parsed->assetUrl.startsWith("https://"));
            CHECK(parsed->zipAssetName == "OpenAMK-Windows-x64.zip");
            CHECK(parsed->zipAssetUrl.endsWith("OpenAMK-Windows-x64.zip"));
            CHECK(parsed->zipAssetSize == 654321);
            CHECK(parsed->checksumsUrl.endsWith("SHA256SUMS.txt"));
            CHECK(parsed->assetSize == 123456);
        }
        // Draft releases and non-HTTPS URLs must be rejected
        CHECK(!parseGitHubReleaseJson(R"({"tag_name":"v2.0.0","draft":true,"html_url":"https://example.com"})").has_value());
        CHECK(!parseGitHubReleaseJson(R"({"tag_name":"v2.0.0","draft":false,"html_url":"http://insecure.example.com"})").has_value());

        const QByteArray sums =
            "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  OpenAMK-Windows-x64.exe\n"
            "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210 *OpenAMK-Linux-x86_64.deb\n";
        CHECK(parseSha256ForAsset(sums, "OpenAMK-Windows-x64.exe") == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
        CHECK(parseSha256ForAsset(sums, "OpenAMK-Linux-x86_64.deb") == "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210");
        CHECK(parseSha256ForAsset(sums, "Missing.bin").isEmpty());

        const QString oldExe = tmp.path() + "/OpenAMK-test.exe";
        const QString newExe = tmp.path() + "/OpenAMK-test.exe.download";
        {
            QFile f1(oldExe);
            CHECK(f1.open(QIODevice::WriteOnly));
            f1.write("old-binary");
        }
        CHECK(!isValidPortablePackage(oldExe));
        {
            QFile f2(newExe);
            CHECK(f2.open(QIODevice::WriteOnly));
            f2.write(QByteArray(64, 'X')); // fake stub + payload
            struct { quint64 comp; quint64 raw; quint64 hash; char magic[8]; } tr{16, 32, 42, {'O','A','M','K','P','O','R','T'}};
            f2.write(reinterpret_cast<const char*>(&tr), sizeof(tr));
        }
        CHECK(isValidPortablePackage(newExe));
        const QString newHash = computeFileSha256(newExe);
        CHECK(newHash.size() == 64);
        QString swapErr;
        CHECK(applyPortableUpdate(oldExe, newExe, &swapErr));
        CHECK(computeFileSha256(oldExe) == newHash);
        CHECK(QFileInfo::exists(oldExe + ".old"));

        // Directory update script staging (bin/ layout)
        const QString stageRoot = tmp.path() + "/stage-dir-test";
        const QString extDir = stageRoot + "/extracted";
        const QString pkgBin = extDir + "/OpenAMK-1.4.4-win64/bin";
        CHECK(QDir().mkpath(pkgBin));
        {
            QFile fe(pkgBin + "/OpenAMK.exe");
            CHECK(fe.open(QIODevice::WriteOnly));
            fe.write("MZ");
        }
        const QString fakeInstallBin = tmp.path() + "/install-app/bin";
        CHECK(QDir().mkpath(fakeInstallBin));
        QString scriptPath;
        QString installDir;
        QString stageErr;
        CHECK(stageDirectoryUpdateScript(extDir, fakeInstallBin + "/OpenAMK.exe", 12345, {"demo.oamk"},
                                         &scriptPath, &installDir, &stageErr));
        CHECK(QFileInfo::exists(scriptPath));
        CHECK(QDir(installDir).dirName() == "install-app");
        {
            QFile sf(scriptPath);
            CHECK(sf.open(QIODevice::ReadOnly));
            const QString content = QString::fromUtf8(sf.readAll());
            CHECK(content.contains("12345"));
            CHECK(content.contains("robocopy"));
            CHECK(content.contains("demo.oamk"));
        }
    }
    // Clean-room high-priority actions: HttpGet (dry-run), interactive dialogs, PlayRandomScript, and record::expand
    {
        ScriptEngine e(createDryRunPlatform());
        // Dry-run HttpGet & interactive dialogs
        const auto subA = tmp.path() + "/rand_a.oamk";
        const auto subB = tmp.path() + "/rand_b.oamk";
        CHECK(ScriptIO::saveToFile(subA, script({act(A::ExitScript, {{"value", "from_a"}})})));
        CHECK(ScriptIO::saveToFile(subB, script({act(A::ExitScript, {{"value", "from_b"}})})));
        auto s = script({
            act(A::HttpGet, {{"url", "https://example.com/api"}, {"timeoutMs", "5000"}, {"var", "httpBody"}}),
            act(A::ConfirmBox, {{"prompt", "Continue?"}, {"title", "Test"}, {"var", "confirmed"}}),
            act(A::InputBox, {{"prompt", "Name"}, {"value", "Alice"}, {"var", "name"}}),
            act(A::InputBoxMultiLine, {{"prompt", "Notes"}, {"value", "Line1\nLine2"}, {"var", "notes"}}),
            act(A::InputNumber, {{"prompt", "Count"}, {"value", "42"}, {"var", "num"}}),
            act(A::SelectList, {{"prompt", "Pick"}, {"items", "Red;Green;Blue"}, {"value", "Green"}, {"var", "color"}}),
            act(A::PlayRandomScript, {{"paths", subA + ";" + subB}, {"var", "picked"}})
        });
        const auto res = e.executeSync(s);
        CHECK(res.success);
        CHECK(res.finalVariables.value("confirmed") == "1");
        CHECK(res.finalVariables.value("name") == "Alice");
        CHECK(res.finalVariables.value("notes") == "Line1\nLine2");
        CHECK(res.finalVariables.value("num") == "42");
        CHECK(res.finalVariables.value("color") == "Green");
        CHECK(res.finalVariables.value("picked") == "from_a" || res.finalVariables.value("picked") == "from_b");
        // Invalid HTTP URL rejected
        CHECK(!e.executeSync(script({act(A::HttpGet, {{"url", "file:///etc/passwd"}, {"var", "bad"}})})).success);
        // Empty SelectList rejected
        CHECK(!e.executeSync(script({act(A::SelectList, {{"prompt", "Pick"}, {"items", ""}, {"var", "bad"}})})).success);

        // Expand PlayRecord into editable steps
        Action rec;
        rec.type = A::PlayRecord;
        rec.delayMs = 250;
        rec.params = {{"mode", "fixed"}, {"speedPercent", 100}};
        RecordedEvent ev1; ev1.type = E::MouseMove; ev1.x = 100; ev1.y = 200; ev1.delayMs = 0;
        RecordedEvent ev2; ev2.type = E::MouseDown; ev2.x = 100; ev2.y = 200; ev2.button = MouseButton::Left; ev2.delayMs = 50;
        RecordedEvent ev3; ev3.type = E::MouseUp;   ev3.x = 100; ev3.y = 200; ev3.button = MouseButton::Left; ev3.delayMs = 20;
        RecordedEvent ev4; ev4.type = E::KeyDown;   ev4.keyName = "A"; ev4.delayMs = 10;
        rec.recordedEvents = {ev1, ev2, ev3, ev4};
        const auto expanded = record::expand(rec);
        CHECK(expanded.size() == 7); // Move, Delay(50), MouseDown, Delay(20), MouseUp, Delay(10), KeyDown
        CHECK(expanded.first().type == A::MouseMove && expanded.first().params.value("x").toInt() == 100);
        CHECK(expanded.at(1).type == A::Delay && expanded.at(1).delayMs == 50);
        CHECK(expanded.last().type == A::KeyDown && expanded.last().params.value("key").toString() == "A");
        CHECK(expanded.last().delayMs == 250);
    }
    // Group 2 clean-room tests: trig/exp/log/mod math, MD5, Yesterday, StringFormat, PlaySound, TaskKill
    {
        auto approx = [](const QString& expr, double expected, double eps = 1e-6) {
            const auto v = ExpressionEvaluator::evaluate(expr);
            return v.has_value() && std::abs(*v - expected) <= eps;
        };
        CHECK(approx("sin(0)", 0.0));
        CHECK(approx("cos(0)", 1.0));
        CHECK(approx("tan(0)", 0.0));
        CHECK(approx("asin(1)", std::acos(0.0)));
        CHECK(approx("acos(1)", 0.0));
        CHECK(approx("atan(1)", std::acos(0.0) / 2.0));
        CHECK(approx("atan2(0, 1)", 0.0));
        CHECK(approx("sinh(0)", 0.0));
        CHECK(approx("cosh(0)", 1.0));
        CHECK(approx("tanh(0)", 0.0));
        CHECK(approx("exp(1)", std::exp(1.0)));
        CHECK(approx("log(exp(2))", 2.0));
        CHECK(approx("log10(1000)", 3.0));
        CHECK(approx("mod(10, 3)", 1.0));
        CHECK(!ExpressionEvaluator::evaluate("asin(2)").has_value());
        CHECK(!ExpressionEvaluator::evaluate("log(0)").has_value());
        CHECK(!ExpressionEvaluator::evaluate("mod(5, 0)").has_value());

        ScriptEngine e(createDryRunPlatform());
        auto s = script({
            act(A::MD5, {{"value", ""}, {"var", "md5Empty"}}),
            act(A::MD5, {{"value", "abc"}, {"var", "md5Abc"}}),
            act(A::Yesterday, {{"var", "yday"}}),
            act(A::StringFormat, {{"format", "User {0} (%2%%)"}, {"params", "[\"Alice\", 12.5]"}, {"var", "fmt1"}}),
            act(A::StringFormat, {{"format", "%s=%d (%.2f)"}, {"params", "[\"count\", 7, 12.5]"}, {"var", "fmt2"}}),
            act(A::PlaySound, {{"path", "alert.wav"}}),
            act(A::TaskKill, {{"name", "notepad.exe"}})
        });
        const auto res = e.executeSync(s);
        CHECK(res.success);
        CHECK(res.finalVariables.value("md5Empty") == "d41d8cd98f00b204e9800998ecf8427e");
        CHECK(res.finalVariables.value("md5Abc") == "900150983cd24fb0d6963f7d28e17f72");
        CHECK(QDateTime::fromString(res.finalVariables.value("yday"), Qt::ISODate).isValid());
        CHECK(res.finalVariables.value("fmt1") == "User Alice (12.5%)");
        CHECK(res.finalVariables.value("fmt2") == "count=7 (12.50)");
        // Reject unsafe TaskKill process name
        CHECK(!e.executeSync(script({act(A::TaskKill, {{"name", "bad;rm -rf /"}})})).success);
    }
    // Group 3 clean-room tests: in-memory image manipulation, clipboard image, CaptureWindow, LoadImage/SaveImage
    {
        // Create a real PNG on disk to test LoadImage (M-21: dry-run isolation + live disk load)
        const QString srcPng = tmp.path() + "/sample_img.png";
        {
            QImage diskImg(20, 10, QImage::Format_ARGB32);
            diskImg.fill(QColor(10, 20, 30));
            CHECK(diskImg.save(srcPng));
        }
        ScriptEngine e(createDryRunPlatform());
        // M-21: Dry-run LoadImage must NOT read unmocked files from host disk
        CHECK(!e.executeSync(script({act(A::LoadImage, {{"name", "loaded"}, {"path", srcPng}})})).success);
        // Dry-run SaveImage -> LoadImage uses virtual mock storage
        auto s = script({
            act(A::CreateImage, {{"name", "seed"}, {"width", "20"}, {"height", "10"}, {"background", "#0a141e"}}),
            act(A::SaveImage, {{"name", "seed"}, {"path", "mock_sample.png"}, {"overwrite", true}}),
            act(A::LoadImage, {{"name", "loaded"}, {"path", "mock_sample.png"}}),
            act(A::GetImageWidth, {{"path", "loaded"}, {"var", "lw"}}),
            act(A::GetImageHeight, {{"path", "loaded"}, {"var", "lh"}}),
            act(A::CreateImage, {{"name", "canvas"}, {"width", "40"}, {"height", "30"}, {"background", "#ffffff"}}),
            act(A::CopyImage, {{"src", "loaded"}, {"dest", "canvas"}, {"x", "5"}, {"y", "5"}}),
            act(A::GetSubImage, {{"src", "canvas"}, {"dest", "crop"}, {"x", "5"}, {"y", "5"}, {"width", "12"}, {"height", "8"}}),
            act(A::GetImageWidth, {{"path", "crop"}, {"var", "cw"}}),
            act(A::GetImageHeight, {{"path", "crop"}, {"var", "ch"}}),
            act(A::SetClipboardImage, {{"name", "crop"}}),
            act(A::GetClipboardImage, {{"name", "fromCb"}}),
            act(A::GetImageWidth, {{"path", "fromCb"}, {"var", "cbw"}}),
            act(A::SaveImage, {{"name", "fromCb"}, {"path", tmp.path() + "/out_crop.png"}, {"overwrite", true}}),
            act(A::CaptureWindow, {{"title", "DryRun Mock Window"}, {"name", "winCap"}}),
            act(A::GetImageWidth, {{"path", "winCap"}, {"var", "ww"}}),
            act(A::GetImageHeight, {{"path", "winCap"}, {"var", "wh"}})
        });
        const auto res = e.executeSync(s);
        CHECK(res.success);
        CHECK(res.finalVariables.value("lw") == "20");
        CHECK(res.finalVariables.value("lh") == "10");
        CHECK(res.finalVariables.value("cw") == "12");
        CHECK(res.finalVariables.value("ch") == "8");
        CHECK(res.finalVariables.value("cbw") == "12");
        CHECK(res.finalVariables.value("ww") == "800");
        CHECK(res.finalVariables.value("wh") == "600");
        // Live mode (isDryRun = false) loads the real PNG from disk
        {
            auto liveImgPlat = createDryRunPlatform();
            liveImgPlat.isDryRun = false;
            ScriptEngine liveImgEng(liveImgPlat);
            const auto liveRes = liveImgEng.executeSync(script({
                act(A::LoadImage, {{"name", "diskLoaded"}, {"path", srcPng}}),
                act(A::GetImageWidth, {{"path", "diskLoaded"}, {"var", "dw"}}),
                act(A::GetImageHeight, {{"path", "diskLoaded"}, {"var", "dh"}})
            }));
            CHECK(liveRes.success && liveRes.finalVariables.value("dw") == "20" &&
                  liveRes.finalVariables.value("dh") == "10");
        }
        // Out-of-bounds crop fails cleanly
        CHECK(!e.executeSync(script({
            act(A::CreateImage, {{"name", "small"}, {"width", "10"}, {"height", "10"}, {"background", "#000000"}}),
            act(A::GetSubImage, {{"src", "small"}, {"dest", "bad"}, {"x", "50"}, {"y", "50"}, {"width", "5"}, {"height", "5"}})
        })).success);
        // SetFileCreationTime / SetFileLastModifyTime (dry-run validation + live timestamp update on temp file)
        CHECK(e.executeSync(script({
            act(A::SetFileCreationTime, {{"path", srcPng}, {"value", "2024-05-01T12:30:00"}}),
            act(A::SetFileLastModifyTime, {{"path", srcPng}, {"value", "2024-05-02 08:15:00"}})
        })).success);
        CHECK(!e.executeSync(script({act(A::SetFileLastModifyTime, {{"path", srcPng}, {"value", "not-a-date"}})})).success);
        auto livePlatform = createDryRunPlatform();
        livePlatform.isDryRun = false;
        ScriptEngine liveEng(livePlatform);
        CHECK(liveEng.executeSync(script({
            act(A::SetFileLastModifyTime, {{"path", srcPng}, {"value", "2024-05-02 08:15:00"}}),
            act(A::GetFileLastModifyTime, {{"path", srcPng}, {"var", "mtime"}})
        })).success);
        CHECK(QFileInfo(srcPng).lastModified().date() == QDate(2024, 5, 2));
    }
    // Advanced Win32 / Solver / BinData / CPUID / Window alignment tests (cross-platform Dry-Run + pure math)
    {
        ScriptEngine e(createDryRunPlatform());
        auto s = script({
            // Process memory (mocked 64 KiB buffer at 0x400000 in dry-run)
            act(A::OpenProcess, {{"proc", "p"}, {"name", "mock.exe"}}),
            act(A::GetModuleBaseAddress, {{"proc", "p"}, {"module", ""}, {"var", "base"}}),
            act(A::WriteProcessMemoryInt, {{"proc", "p"}, {"address", "0x400010"}, {"value", "123456789"}}),
            act(A::ReadProcessMemoryInt, {{"proc", "p"}, {"address", "0x400010"}, {"var", "memInt"}}),
            act(A::WriteProcessMemoryByte, {{"proc", "p"}, {"address", "0x400020"}, {"value", "205"}}),
            act(A::ReadProcessMemoryByte, {{"proc", "p"}, {"address", "0x400020"}, {"var", "memByte"}}),
            act(A::CloseProcess, {{"proc", "p"}}),
            // Algebraic equation solver
            act(A::CreateSolver, {{"name", "lin"}, {"equation", "3*x - 12 = 0"}}),
            act(A::Solve, {{"name", "lin"}, {"var", "xLin"}}),
            act(A::CreateSolver, {{"name", "quad"}, {"equation", "(x - 3)*(x - 3) = 0"}}),
            act(A::Solve, {{"name", "quad"}, {"var", "xQuad"}}),
            // BinData
            act(A::BinData_FromText, {{"name", "bin"}, {"value", "48 65 6C 6C 6F"}}),
            act(A::BinData_GetSize, {{"name", "bin"}, {"var", "binLen"}}),
            act(A::BinData_GetByte, {{"name", "bin"}, {"index", "0"}, {"var", "b0"}}),
            act(A::BinData_SetByte, {{"name", "bin"}, {"index", "0"}, {"value", "74"}}),
            act(A::BinData_ToHex, {{"name", "bin"}, {"var", "hexOut"}}),
            // CPUID, SendMessage, WindowFromPoint, MoveWindowToCenter & Align*
            act(A::GetCPUID, {{"var", "cpu"}}),
            act(A::SendMessage, {{"title", "DryRun Mock Window"}, {"message", "WM_COMMAND"}, {"wParam", "1"}, {"lParam", "0"}, {"var", "msgRes"}}),
            act(A::WindowFromPoint, {{"x", "100"}, {"y", "100"}, {"var", "winPt"}}),
            act(A::MoveWindowToCenter, {{"title", "DryRun Mock Window"}}),
            act(A::AlignLeft, {{"title", "DryRun Mock Window"}, {"reference", ""}, {"value", "10"}}),
            act(A::AlignRight, {{"title", "DryRun Mock Window"}, {"reference", ""}, {"value", "-10"}}),
            act(A::AlignTop, {{"title", "DryRun Mock Window"}, {"reference", ""}, {"value", "5"}}),
            act(A::AlignBottom, {{"title", "DryRun Mock Window"}, {"reference", ""}, {"value", "-5"}}),
            act(A::AlignHMid, {{"title", "DryRun Mock Window"}, {"reference", ""}, {"value", "0"}}),
            act(A::AlignVMid, {{"title", "DryRun Mock Window"}, {"reference", ""}, {"value", "0"}})
        });
        const auto res = e.executeSync(s);
        CHECK(res.success);
        CHECK(res.finalVariables.value("base") == "4194304");
        CHECK(res.finalVariables.value("memInt") == "123456789");
        CHECK(res.finalVariables.value("memByte") == "205");
        CHECK(res.finalVariables.value("xLin") == "4");
        CHECK(res.finalVariables.value("xQuad") == "3");
        CHECK(res.finalVariables.value("binLen") == "5");
        CHECK(res.finalVariables.value("b0") == "72");
        CHECK(res.finalVariables.value("hexOut") == "4A 65 6C 6C 6F");
        CHECK(res.finalVariables.value("cpu") == "DryRunCPU-00000000");
        CHECK(res.finalVariables.value("msgRes") == "0");
        CHECK(res.finalVariables.value("winPt") == "DryRun Mock Window");
        // Invalid hex rejected
        CHECK(!e.executeSync(script({act(A::BinData_FromText, {{"name", "bad"}, {"value", "ZZZ"}})})).success);
        // Unsolvable real equation rejected
        CHECK(!e.executeSync(script({
            act(A::CreateSolver, {{"name", "nosol"}, {"equation", "x*x + 1 = 0"}}),
            act(A::Solve, {{"name", "nosol"}, {"var", "r"}})
        })).success);

        // Live cross-platform self-process memory & CPUID verification (Windows / Linux / macOS)
        CHECK(!winextras::getCpuId().isEmpty());
        QString procErr;
        const uint64_t selfProc = winextras::openProcessByNameOrPid(
            QString::number(QCoreApplication::applicationPid()), &procErr);
        CHECK(selfProc != 0);
        if (selfProc != 0) {
            const auto selfBase = winextras::getModuleBaseAddress(selfProc, QString(), &procErr);
            CHECK(selfBase.has_value() && *selfBase != 0);
            volatile int32_t memIntTarget = 0x13572468;
            volatile uint8_t memByteTarget = 0x5A;
            const auto intAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(const_cast<int32_t*>(&memIntTarget)));
            const auto byteAddr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(const_cast<uint8_t*>(&memByteTarget)));
            const auto rInt = winextras::readProcessInt(selfProc, intAddr, &procErr);
            CHECK(rInt.has_value() && *rInt == 0x13572468);
            CHECK(winextras::writeProcessInt(selfProc, intAddr, 0x24681357, &procErr));
            CHECK(memIntTarget == 0x24681357);
            const auto rByte = winextras::readProcessByte(selfProc, byteAddr, &procErr);
            CHECK(rByte.has_value() && *rByte == 0x5A);
            CHECK(winextras::writeProcessByte(selfProc, byteAddr, 0xA5, &procErr));
            CHECK(memByteTarget == 0xA5);
            winextras::closeProcessHandle(selfProc);
        }

        // Cross-platform 9-language localization & system-default verification
        {
            CHECK(allLanguages().size() == 9);
            for (const auto lang : allLanguages()) {
                const QString code = languageCode(lang);
                CHECK(!code.isEmpty());
                CHECK(languageFromCode(code) == lang);
                CHECK(!languageNativeName(lang).isEmpty());
                Localization::instance().setLanguage(lang, false);
                CHECK(Localization::instance().currentLanguage() == lang);
                CHECK(!Localization::instance().usesSystemLanguage());
                CHECK(!L("menu.file").isEmpty());
                CHECK(!L("lang.system_default").isEmpty());
                CHECK(!L("help.smart_click_body").isEmpty());
                const QString about = L("help.about_body");
                CHECK(about.contains(QStringLiteral("Juri Warfolomejew")));
                CHECK(about.contains(QStringLiteral("warfik")));
                CHECK(about.contains(QStringLiteral("MIT")));
                CHECK(!about.contains(QStringLiteral("TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET")));
                CHECK(!L("help.donate").isEmpty());
                CHECK(!L("help.donate_title").isEmpty());
                const QString donate = L("help.donate_body");
                CHECK(donate.contains(QStringLiteral("TChzU6f9FNkpDJgtRAqEZcy39YeUADvPET")));
                CHECK(donate.contains(QStringLiteral("Tron")));
                CHECK(!L("help.donate_copy").isEmpty());
                CHECK(!L("help.donate_copied").isEmpty());
                CHECK(!L("msg.left_runs").isEmpty() && L("msg.left_runs") != QStringLiteral("msg.left_runs"));
                CHECK(!L("msg.left_inf").isEmpty() && L("msg.left_inf") != QStringLiteral("msg.left_inf"));
                CHECK(!L("msg.left_time").isEmpty() && L("msg.left_time") != QStringLiteral("msg.left_time"));
                const QString inlineStr = T("Move mouse", "Переместить мышь", "Maus bewegen");
                CHECK(!inlineStr.isEmpty());
                if (lang != Language::En) CHECK(inlineStr != QStringLiteral("Move mouse"));
            }
            CHECK(languageFromCode(QStringLiteral("fr_FR")) == Language::Fr);
            CHECK(languageFromCode(QStringLiteral("es-MX")) == Language::Es);
            CHECK(languageFromCode(QStringLiteral("it_IT")) == Language::It);
            CHECK(languageFromCode(QStringLiteral("hi_IN")) == Language::Hi);
            CHECK(languageFromCode(QStringLiteral("ja_JP")) == Language::Ja);
            CHECK(languageFromCode(QStringLiteral("zh-Hans-CN")) == Language::Zh);
            // Unsupported primary system languages must default to English (even with supported secondary languages)
            CHECK(Localization::resolveSystemLanguage({QStringLiteral("pl-PL"), QStringLiteral("ru-RU")}, QStringLiteral("pl_PL")) == Language::En);
            CHECK(Localization::resolveSystemLanguage({QStringLiteral("pt-BR")}, QStringLiteral("pt_BR")) == Language::En);
            CHECK(Localization::resolveSystemLanguage({QStringLiteral("ko-KR")}, QStringLiteral("ko_KR")) == Language::En);
            CHECK(Localization::resolveSystemLanguage({}, QStringLiteral("ar_SA")) == Language::En);
            CHECK(Localization::resolveSystemLanguage({QStringLiteral("fr-FR")}, QStringLiteral("en_US")) == Language::Fr);
            Localization::instance().setFollowSystemLanguage(false);
            CHECK(Localization::instance().usesSystemLanguage());
            CHECK(Localization::instance().currentLanguage() == Localization::detectSystemLanguage());
        }

        // Playback remaining clock & iteration helpers
        {
            CHECK(formatRemainingClock(300000) == QStringLiteral("05:00"));
            CHECK(formatRemainingClock(299100) == QStringLiteral("05:00"));
            CHECK(formatRemainingClock(299000) == QStringLiteral("04:59"));
            CHECK(formatRemainingClock(50) == QStringLiteral("00:01"));
            CHECK(formatRemainingClock(0) == QStringLiteral("00:00"));
            CHECK(formatRemainingClock(3661000) == QStringLiteral("01:01:01"));

            Script remScr = script({act(A::SetVariable, {{"var", "x"}, {"value", "1"}})});
            ScriptEngine remEng(createDryRunPlatform());
            PlayOptions opts;
            opts.repeatCount = 3;
            remEng.prepare(remScr, opts, false);
            CHECK(remEng.remainingTimeMs() == -1);
            CHECK(remEng.remainingIterations() == 3);
            CHECK(remEng.stepOnce()); // completes iteration 1
            CHECK(remEng.stepOnce()); // starts & completes iteration 2
            CHECK(remEng.remainingIterations() == 2);
            CHECK(!remEng.stepOnce()); // starts & completes iteration 3 -> finished
            CHECK(remEng.remainingIterations() == 1);

            PlayOptions infOpts;
            infOpts.repeatCount = 0;
            remEng.prepare(remScr, infOpts, false);
            CHECK(remEng.remainingIterations() == -1);
            CHECK(remEng.remainingTimeMs() == -1);

            PlayOptions timeOpts;
            timeOpts.repeatCount = 0;
            timeOpts.repeatSeconds = 120;
            remEng.prepare(remScr, timeOpts, false);
            CHECK(remEng.remainingIterations() == -1);
            const qint64 rem = remEng.remainingTimeMs();
            CHECK(rem > 0 && rem <= 120000);
        }

        // Phase 1-4 parity tests: string/data/log/power/form-rect/FindScreenImages/ScreenMonitor/Alias/SetScriptOptions/recursive FindFiles/StepInto-Over/Packager metadata
        {
            // Synthetic 160x100 screen with TWO identical 12x12 orange-and-blue targets at (20,20) and (100,50)
            QImage mockScreen(160, 100, QImage::Format_ARGB32);
            mockScreen.fill(QColor(25, 30, 40));
            QImage tpl(12, 12, QImage::Format_ARGB32);
            for (int y = 0; y < 12; ++y)
                for (int x = 0; x < 12; ++x)
                    tpl.setPixelColor(x, y, ((x + y) % 2 == 0) ? QColor(240, 140, 20) : QColor(40, 170, 245));
            auto stamp = [&](int ox, int oy) {
                for (int y = 0; y < 12; ++y)
                    for (int x = 0; x < 12; ++x)
                        mockScreen.setPixelColor(ox + x, oy + y, tpl.pixelColor(x, y));
            };
            stamp(20, 20);
            stamp(100, 50);
            const QString tplPath = tmp.path() + "/multi_tpl.png";
            CHECK(tpl.save(tplPath));

            // Create nested directory for recursive FindFiles + IsDir + CreateLog
            const QString nestedDir = tmp.path() + "/scan_root/sub_a";
            CHECK(QDir().mkpath(nestedDir));
            {
                QFile f1(tmp.path() + "/scan_root/a.txt"); CHECK(f1.open(QIODevice::WriteOnly)); f1.write("1");
                QFile f2(nestedDir + "/b.txt"); CHECK(f2.open(QIODevice::WriteOnly)); f2.write("2");
            }

            ScriptEngine pe(createDryRunPlatform(mockScreen));
            auto ps = script({
                act(A::ReverseFindSubString, {{"value", "ab-cd-ab-ef"}, {"search", "ab"}, {"var", "rfind"}}),
                act(A::StringGetChar, {{"value", "Привет"}, {"index", "1"}, {"var", "ch1"}}),
                act(A::StringSetChar, {{"value", "Hello"}, {"index", "0"}, {"char", "J"}, {"var", "jello"}}),
                act(A::StringToNumber, {{"value", "0x2A"}, {"fallback", "0"}, {"var", "numHex"}}),
                act(A::StringToNumber, {{"value", "oops"}, {"fallback", "99"}, {"var", "numDef"}}),
                act(A::NamedData_Create, {{"name", "nd"}}),
                act(A::NamedData_Set, {{"name", "nd"}, {"key", "b"}, {"value", "2"}}),
                act(A::NamedData_Set, {{"name", "nd"}, {"key", "a"}, {"value", "1"}}),
                act(A::NamedData_Print, {{"name", "nd"}, {"var", "ndOut"}}),
                act(A::CreateLog, {{"path", tmp.path() + "/logs/run.log"}, {"value", "hello log"}}),
                act(A::IsDir, {{"path", tmp.path() + "/logs"}, {"var", "isDirMock"}}),
                act(A::ShutdownComputer, {{"immediate", false}, {"timeoutSec", "10"}}),
                act(A::RebootComputer, {{"immediate", true}, {"timeoutSec", "0"}}),
                act(A::LogoffComputer, {{"immediate", false}, {"timeoutSec", "0"}}),
                act(A::CreateDialog, {{"form", "dlg"}, {"title", "Test"}, {"width", "320"}, {"height", "240"}}),
                act(A::CreateEdit, {{"form", "dlg"}, {"id", "ed1"}, {"value", ""}, {"x", "15"}, {"y", "25"}, {"width", "120"}, {"height", "24"}, {"var", "v"}}),
                act(A::GetClientWidth, {{"form", "dlg"}, {"var", "cw"}}),
                act(A::GetClientHeight, {{"form", "dlg"}, {"var", "ch"}}),
                act(A::GetRectInParent, {{"form", "dlg"}, {"id", "ed1"}, {"name", "edRect"}}),
                act(A::Rect_GetX, {{"name", "edRect"}, {"var", "rx"}}),
                act(A::Rect_GetWidth, {{"name", "edRect"}, {"var", "rw"}}),
                act(A::EndWindow, {{"form", "dlg"}}),
                act(A::FindScreenImages, {{"name", tplPath}, {"arrayX", "xs"}, {"arrayY", "ys"}, {"similarity", "90"}, {"var", "matchCnt"}}),
                act(A::EnableScreenMonitor, {{"x", "0"}, {"y", "0"}, {"width", "40"}, {"height", "40"}, {"timeoutMs", "100"}, {"threshold", "1.0"}, {"var", "monChanged"}}),
                act(A::Alias, {{"name", "myAlias"}, {"value", "val_${numHex}"}}),
                act(A::SetScriptOptions, {{"speedPercent", "150"}, {"stopOnError", "1"}, {"moveCursorTopLeft", "0"}}),
                act(A::OpenFileOrProgram, {{"path", "notepad.exe"}, {"waitUntilClose", true}})
            });
            const auto pres = pe.executeSync(ps);
            CHECK(pres.success);
            CHECK(pres.finalVariables.value("rfind") == "6");
            CHECK(pres.finalVariables.value("ch1") == QString::fromUtf8("р"));
            CHECK(pres.finalVariables.value("jello") == "Jello");
            CHECK(pres.finalVariables.value("numHex") == "42");
            CHECK(pres.finalVariables.value("numDef") == "99");
            CHECK(pres.finalVariables.value("ndOut") == "a=1\nb=2");
            CHECK(pres.finalVariables.value("isDirMock") == "1");
            CHECK(pres.finalVariables.value("cw") == "320");
            CHECK(pres.finalVariables.value("ch") == "240");
            CHECK(pres.finalVariables.value("rx") == "15");
            CHECK(pres.finalVariables.value("rw") == "120");
            CHECK(pres.finalVariables.value("matchCnt") == "2");
            CHECK(pres.finalArrays.value("xs").size() == 2);
            CHECK(pres.finalVariables.value("monChanged") == "0");
            CHECK(pres.finalVariables.value("myAlias") == "val_42");

            // Live filesystem recursive FindFiles + IsDir + CreateLog
            auto liveFs = createDryRunPlatform();
            liveFs.isDryRun = false;
            ScriptEngine liveE(liveFs);
            const auto fsRes = liveE.executeSync(script({
                act(A::FindFiles, {{"path", tmp.path() + "/scan_root"}, {"mask", "*.txt"}, {"name", "flat"}, {"recursive", false}}),
                act(A::FindFiles, {{"path", tmp.path() + "/scan_root"}, {"mask", "*.txt"}, {"name", "deep"}, {"recursive", true}}),
                act(A::IsDir, {{"path", nestedDir}, {"var", "dirReal"}}),
                act(A::CreateLog, {{"path", tmp.path() + "/real_log/out.log"}, {"value", "entry-1"}})
            }));
            CHECK(fsRes.success);
            CHECK(fsRes.finalArrays.value("flat").size() == 1);
            CHECK(fsRes.finalArrays.value("deep").size() == 2);
            CHECK(fsRes.finalVariables.value("dirReal") == "1");
            CHECK(QFileInfo::exists(tmp.path() + "/real_log/out.log"));

            // Debugger Step Into vs Step Over on CallScript
            const QString childPath = tmp.path() + "/dbg_child.oamk";
            CHECK(ScriptIO::saveToFile(childPath, script({
                act(A::SetVariable, {{"var", "c1"}, {"value", "10"}}),
                act(A::ExitScript, {{"value", "77"}})
            })));
            const Script parentScr = script({
                act(A::CallScript, {{"path", childPath}, {"var", "ret"}}),
                act(A::SetVariable, {{"var", "after"}, {"value", "done"}})
            });
            ScriptEngine dbg(createDryRunPlatform());
            dbg.prepare(parentScr, PlayOptions{}, true);
            CHECK(dbg.stepOnce(true, true));  // Step Into CallScript -> enters child
            CHECK(dbg.isInSubscript());
            CHECK(dbg.stepOnce(true, true));  // Child step 1: c1=10
            CHECK(dbg.variables().value("c1") == "10");
            CHECK(dbg.stepOnce(true, true));  // Child step 2: ExitScript(77) -> returns to parent
            CHECK(!dbg.isInSubscript());
            CHECK(dbg.variables().value("ret") == "77");
            CHECK(!dbg.stepOnce(true, true)); // Parent step 2: after=done -> completes
            CHECK(dbg.variables().value("after") == "done");

            // Step Over executes entire sub-script in one step
            dbg.prepare(parentScr, PlayOptions{}, true);
            CHECK(dbg.stepOnce(true, false));
            CHECK(!dbg.isInSubscript());
            CHECK(dbg.variables().value("ret") == "77");
            CHECK(!dbg.stepOnce(true, false));
            CHECK(dbg.variables().value("after") == "done");

            // Packager macOS bundle metadata copyright check
            const QString dummyStub = tmp.path() + "/dummy_stub";
            { QFile sf(dummyStub); CHECK(sf.open(QIODevice::WriteOnly)); sf.write("STUBBIN"); }
            const QString appOut = tmp.path() + "/MetaTest.app";
            CompileMetadata meta;
            meta.copyright = QStringLiteral("Copyright 2026 Juri Warfolomejew");
            QString pkgErr;
            CHECK(Packager::compileToMacAppBundle(dummyStub, parentScr, PlayOptions{}, appOut, &pkgErr, meta));
            QFile plistF(appOut + "/Contents/Info.plist");
            CHECK(plistF.open(QIODevice::ReadOnly));
            CHECK(QString::fromUtf8(plistF.readAll()).contains(QStringLiteral("Juri Warfolomejew")));

            // Packager macOS CFBundleIdentifier sanitization for spaces & Cyrillic names
            const QString cyrAppOut = tmp.path() + QStringLiteral("/Мой скрипт 1.app");
            CHECK(Packager::compileToMacAppBundle(dummyStub, parentScr, PlayOptions{}, cyrAppOut, &pkgErr, meta));
            QFile cyrPlistF(cyrAppOut + QStringLiteral("/Contents/Info.plist"));
            CHECK(cyrPlistF.open(QIODevice::ReadOnly));
            const QString cyrPlist = QString::fromUtf8(cyrPlistF.readAll());
            static const QRegularExpression idRe(QStringLiteral("<key>CFBundleIdentifier</key><string>([^<]+)</string>"));
            const auto idMatch = idRe.match(cyrPlist);
            CHECK(idMatch.hasMatch());
            static const QRegularExpression validBundleId(QStringLiteral("^[A-Za-z0-9.-]+$"));
            CHECK(validBundleId.match(idMatch.captured(1)).hasMatch());
            CHECK(idMatch.captured(1).startsWith(QStringLiteral("org.openamk.script.")));

            // Code-review 2.2: small-number division & overflow handling in ExpressionEvaluator
            QString exprErr;
            const auto smallDiv = ExpressionEvaluator::evaluate(QStringLiteral("1e-18 / 1e-18"), &exprErr);
            CHECK(smallDiv.has_value() && std::abs(*smallDiv - 1.0) < 1e-12);
            exprErr.clear();
            CHECK(!ExpressionEvaluator::evaluate(QStringLiteral("1 / 0"), &exprErr).has_value());
            CHECK(exprErr.contains(QStringLiteral("Division by zero")));
            exprErr.clear();
            CHECK(!ExpressionEvaluator::evaluate(QStringLiteral("1e308 / 1e-10"), &exprErr).has_value());
            CHECK(exprErr.contains(QStringLiteral("Numeric overflow")));

            // v1.4.6 swarm bug-fix regression tests
            {
                // H1 & H2: Updater uint64 overflow guard + safe batch cleanup & arg validation
                const QString badPort = tmp.path() + "/overflow_portable.exe";
                {
                    QFile bf(badPort);
                    CHECK(bf.open(QIODevice::WriteOnly));
                    bf.write(QByteArray(64, 'A'));
                    struct { quint64 comp; quint64 raw; quint64 hash; char magic[8]; } tr{
                        0xFFFFFFFFFFFFFFF0ULL, 32, 1, {'O','A','M','K','P','O','R','T'}};
                    bf.write(reinterpret_cast<const char*>(&tr), sizeof(tr));
                }
                CHECK(!isValidPortablePackage(badPort));

                const QString ampStage = tmp.path() + "/R&D_stage";
                const QString ampExt = ampStage + "/extracted";
                CHECK(QDir().mkpath(ampExt + "/OpenAMK-1.4.6-win64/bin"));
                {
                    QFile fe(ampExt + "/OpenAMK-1.4.6-win64/bin/OpenAMK.exe");
                    CHECK(fe.open(QIODevice::WriteOnly));
                    fe.write("MZ");
                }
                QString ampScript, ampInstall, ampErr;
                CHECK(stageDirectoryUpdateScript(ampExt, tmp.path() + "/app/bin/OpenAMK.exe", 999, {},
                                                 &ampScript, &ampInstall, &ampErr));
                {
                    QFile sf(ampScript);
                    CHECK(sf.open(QIODevice::ReadOnly));
                    const QString body = QString::fromUtf8(sf.readAll());
                    CHECK(body.contains(QStringLiteral("cmd /v:on /c")));
                    CHECK(body.contains(QStringLiteral("^\"!STAGE!^\"")));
                }
                // Reject newline / quote injection in relaunchArgs
                CHECK(!stageDirectoryUpdateScript(ampExt, tmp.path() + "/app/bin/OpenAMK.exe", 999,
                                                  {QStringLiteral("ok\r\ncalc.exe")}, &ampScript, &ampInstall, &ampErr));
                CHECK(!stageDirectoryUpdateScript(ampExt, tmp.path() + "/app/bin/OpenAMK.exe", 999,
                                                  {QStringLiteral("bad\"arg")}, &ampScript, &ampInstall, &ampErr));

                // H7: Debug Step-Into sub-script StopScript halts parent cleanly
                const QString stopChild = tmp.path() + "/dbg_stop_child.oamk";
                CHECK(ScriptIO::saveToFile(stopChild, script({
                    act(A::SetVariable, {{"var", "c1"}, {"value", "1"}}),
                    act(A::StopScript, {})
                })));
                const Script stopParent = script({
                    act(A::SetVariable, {{"var", "ret"}, {"value", "initial"}}),
                    act(A::CallScript, {{"path", stopChild}, {"var", "ret"}}),
                    act(A::SetVariable, {{"var", "after"}, {"value", "should_not_run"}})
                });
                ScriptEngine sdbg(createDryRunPlatform());
                sdbg.prepare(stopParent, PlayOptions{}, true);
                CHECK(sdbg.stepOnce(true, true));  // ret=initial
                CHECK(sdbg.stepOnce(true, true));  // Step Into CallScript
                CHECK(sdbg.isInSubscript());
                CHECK(sdbg.stepOnce(true, true));  // child c1=1
                CHECK(!sdbg.stepOnce(true, true)); // child StopScript -> stops parent too
                CHECK(!sdbg.isInSubscript());
                CHECK(sdbg.state() == EngineState::Stopped);
                CHECK(sdbg.variables().value("ret") == "initial");
                CHECK(!sdbg.variables().contains("after"));

                // H9: WhileLoop condition error on iteration 2 pops its LoopFrame cleanly
                ScriptEngine weng(createDryRunPlatform());
                PlayOptions contOpts;
                contOpts.stopOnError = false;
                const Script nestedWhile = script({
                    act(A::SetVariable, {{"var", "outerRuns"}, {"value", "0"}}),
                    act(A::ForLoop, {{"var", "i"}, {"start", "1"}, {"end", "3"}, {"step", "1"}}),
                    act(A::AddVariable, {{"var", "outerRuns"}, {"value", "1"}}),
                    act(A::SetVariable, {{"var", "pat"}, {"value", "a"}}),
                    act(A::SetVariable, {{"var", "val"}, {"value", "a"}}),
                    act(A::WhileLoop, {{"var", "val"}, {"op", "regex"}, {"value", "${pat}"}}),
                    act(A::SetVariable, {{"var", "pat"}, {"value", "["}}), // invalid regex on iter 2
                    act(A::EndWhile, {}),
                    act(A::EndFor, {})
                });
                const auto wres = weng.executeSync(nestedWhile, contOpts);
                CHECK(wres.finalVariables.value("outerRuns") == "3");

                // M1, M2, M3, M5, M6, M7, L1, L2: Data & Engine regressions
                ScriptEngine deng(createDryRunPlatform());
                const QString argChild = tmp.path() + "/arg_child.oamk";
                CHECK(ScriptIO::saveToFile(argChild, script({
                    act(A::GetScriptArgument, {{"var", "gotArg"}})
                })));
                const Script dataReg = script({
                    act(A::Array_Create, {{"name", "arr"}}),
                    act(A::Array_Push, {{"name", "arr"}, {"value", "first"}}),
                    act(A::Array_Push, {{"name", "arr"}, {"value", "second"}}),
                    act(A::Array_Pop, {{"name", "arr"}, {"var", "popped"}}),
                    act(A::NamedData_FromJSON, {{"name", "nd"}, {"value", "{\"n\":42,\"ok\":true,\"arr\":[1,2],\"s\":\"hi\"}"}}),
                    act(A::NamedData_Print, {{"name", "nd"}, {"var", "ndOut"}}),
                    act(A::StringFormat, {{"format", "{0}"}, {"params", "[[1,2,3]]"}, {"var", "fmtArr"}}),
                    act(A::XLS_Create, {{"book", "b"}, {"sheet", "Data"}}),
                    act(A::XLS_AddSheet, {{"book", "b"}, {"sheet", "Summary"}}),
                    act(A::XLS_DelSheet, {{"book", "b"}, {"sheet", ""}}), // deletes Data
                    act(A::SetVariable, {{"var", "secret"}, {"value", "LEAK"}}),
                    act(A::SetVariable, {{"var", "untrusted"}, {"value", "%secret%"}, {"literalText", true}}),
                    act(A::PlayRandomScript, {{"paths", argChild}, {"argument", "${untrusted}"}})
                });
                const auto dres = deng.executeSync(dataReg);
                CHECK(dres.success);
                CHECK(dres.finalVariables.value("popped") == "second");
                CHECK(dres.finalVariables.value("arr_len") == "1");
                CHECK(dres.finalVariables.value("ndOut") == "arr=[1,2]\nn=42\nok=true\ns=hi");
                CHECK(dres.finalVariables.value("fmtArr") == "[1,2,3]");
                CHECK(dres.finalVariables.value("gotArg") == "%secret%");

                // M6: Solve rejects vertical asymptote 1/(x - 0.3) = 0
                ScriptEngine poleEng(createDryRunPlatform());
                const auto poleRes = poleEng.executeSync(script({
                    act(A::CreateSolver, {{"name", "p"}, {"equation", "1/(x - 0.3) = 0"}}),
                    act(A::Solve, {{"name", "p"}, {"var", "r"}})
                }));
                CHECK(!poleRes.success);

                // M7: WaitClipboardText & EnableScreenMonitor reject non-numeric timeoutMs
                ScriptEngine clipEng(createDryRunPlatform());
                CHECK(!clipEng.executeSync(script({
                    act(A::WaitClipboardText, {{"var", "c"}, {"timeoutMs", "abc"}})
                })).success);
                CHECK(!clipEng.executeSync(script({
                    act(A::EnableScreenMonitor, {{"var", "m"}, {"timeoutMs", "abc"}})
                })).success);

                // L1: CSV UTF-8 BOM & trailing empty quoted row
                const QString csvBomPath = QStringLiteral("bom_empty.csv");
                ScriptEngine csvEng(createDryRunPlatform());
                const auto csvRes = csvEng.executeSync(script({
                    act(A::WriteFile, {{"path", csvBomPath}, {"text", QString(QChar(0xFEFF)) + QStringLiteral("\"Name\",Age\n\"\"")}}),
                    act(A::CsvReadCell, {{"path", csvBomPath}, {"row", "0"}, {"col", "0"}, {"var", "c00"}}),
                    act(A::CsvReadCell, {{"path", csvBomPath}, {"row", "1"}, {"col", "0"}, {"var", "c10"}})
                }));
                CHECK(csvRes.success);
                CHECK(csvRes.finalVariables.value("c00") == "Name");
                CHECK(csvRes.finalVariables.value("c10") == "");

                // M16: record::expand relative mode does not emit absolute MouseMove on first event
                Action recAct;
                recAct.type = A::PlayRecord;
                recAct.delayMs = 250;
                recAct.params = {{"mode", "relative"}, {"speedPercent", 100}};
                RecordedEvent ev1; ev1.type = RecordedEventType::MouseMove; ev1.x = 500; ev1.y = 400; ev1.delayMs = 0;
                RecordedEvent ev2; ev2.type = RecordedEventType::MouseDown; ev2.x = 500; ev2.y = 400; ev2.button = MouseButton::Left; ev2.delayMs = 0;
                RecordedEvent ev3; ev3.type = RecordedEventType::MouseMove; ev3.x = 520; ev3.y = 410; ev3.delayMs = 10;
                recAct.recordedEvents = {ev1, ev2, ev3};
                const auto expanded = record::expand(recAct);
                CHECK(!expanded.isEmpty());
                for (const auto& st : expanded) CHECK(st.type != A::MouseMove);
                CHECK(expanded.last().type == A::MouseMoveRelative);
                CHECK(expanded.last().params.value("dx").toInt() == 20);
                CHECK(expanded.last().params.value("dy").toInt() == 10);
                CHECK(expanded.last().delayMs == 250);

                // M17 & M18: AMK 109 export rejects unsupported overwrite/waitUntilClose/var and negative timeoutMs
                QString legErr;
                CHECK(!ScriptIO::writeLegacy(tmp.path() + "/bad1.amk", script({
                    act(A::OpenFileOrProgram, {{"path", "notepad.exe"}, {"waitUntilClose", true}})
                }), &legErr));
                CHECK(!ScriptIO::writeLegacy(tmp.path() + "/bad2.amk", script({
                    act(A::CallScript, {{"path", "a.oamk"}, {"var", "ret"}})
                }), &legErr));
                CHECK(!ScriptIO::writeLegacy(tmp.path() + "/bad3.amk", script({
                    act(A::SaveImage, {{"name", "img"}, {"path", "a.png"}, {"overwrite", true}})
                }), &legErr));

                // L8: Packager::hasEmbeddedPayload supports macOS .app sidecar
                CHECK(Packager::hasEmbeddedPayload(appOut + "/Contents/MacOS/MetaTest"));

                // L12: New Updater.cpp strings translated in all non-English languages
                for (const auto lang : allLanguages()) {
                    if (lang == Language::En) continue;
                    Localization::instance().setLanguage(lang, false);
                    CHECK(T("Extracting update...", "Распаковка обновления…", "Update wird entpackt...") != QStringLiteral("Extracting update..."));
                    CHECK(T("Cannot create temporary update directory.", "Не удалось создать временную папку обновления.", "Temporärer Update-Ordner konnte nicht erstellt werden.") != QStringLiteral("Cannot create temporary update directory."));
                }
                Localization::instance().setFollowSystemLanguage(false);

                // --- v1.5.0 Feature Suite Unit Tests ---
                // 1. .oamk PlayOptions persistence & backward compatibility
                {
                    Script poScr = script({act(A::SetVariable, {{"var", "x"}, {"value", "1"}})});
                    poScr.hasPlayOptions = true;
                    poScr.playOptions.repeatMode = 2;
                    poScr.playOptions.repeatCount = 0;
                    poScr.playOptions.repeatTimeValue = 5;
                    poScr.playOptions.repeatTimeUnit = 1;
                    poScr.playOptions.repeatSeconds = 300;
                    poScr.playOptions.repeatMinutes = 5;
                    poScr.playOptions.speedPercent = 180;
                    poScr.playOptions.stopOnError = false;
                    poScr.playOptions.returnFocus = false;
                    poScr.playOptions.shutdownAfter = true;
                    poScr.playOptions.humanizeMouse = true;
                    poScr.playOptions.clickJitterPx = 6;
                    poScr.playOptions.delayJitterPercent = 20;

                    const QByteArray bytes = ScriptIO::serializeToJson(poScr);
                    CHECK(bytes.contains("\"playOptions\""));
                    Script loadedPo;
                    QString poErr;
                    CHECK(ScriptIO::deserializeFromJson(bytes, loadedPo, &poErr));
                    CHECK(loadedPo.hasPlayOptions);
                    CHECK(loadedPo.playOptions.repeatMode == 2);
                    CHECK(loadedPo.playOptions.repeatTimeValue == 5);
                    CHECK(loadedPo.playOptions.repeatTimeUnit == 1);
                    CHECK(loadedPo.playOptions.repeatSeconds == 300);
                    CHECK(loadedPo.playOptions.speedPercent == 180);
                    CHECK(!loadedPo.playOptions.stopOnError);
                    CHECK(!loadedPo.playOptions.returnFocus);
                    CHECK(loadedPo.playOptions.shutdownAfter);
                    CHECK(loadedPo.playOptions.humanizeMouse);
                    CHECK(loadedPo.playOptions.clickJitterPx == 6);
                    CHECK(loadedPo.playOptions.delayJitterPercent == 20);

                    // Backward compatibility: scripts without playOptions load cleanly with hasPlayOptions=false
                    Script legacyPo = script({act(A::Delay, {{"ms", 5}})});
                    const QByteArray legacyBytes = ScriptIO::serializeToJson(legacyPo);
                    CHECK(!legacyBytes.contains("\"playOptions\""));
                    Script legacyLoaded;
                    CHECK(ScriptIO::deserializeFromJson(legacyBytes, legacyLoaded));
                    CHECK(!legacyLoaded.hasPlayOptions);
                }

                // 2. Try / Catch / EndTry (error caught + inner loop unwound + no-error skips Catch + validation)
                {
                    ScriptEngine tcEng(createDryRunPlatform());
                    const Script tcScr = script({
                        act(A::SetVariable, {{"var", "reached"}, {"value", "start"}}),
                        act(A::Try),
                        act(A::ForLoop, {{"var", "k"}, {"start", "1"}, {"end", "5"}, {"step", "1"}}),
                        act(A::DivVariable, {{"var", "k"}, {"value", "0"}}), // triggers error inside loop
                        act(A::EndFor),
                        act(A::SetVariable, {{"var", "reached"}, {"value", "bad"}}),
                        act(A::Catch, {{"var", "myErr"}}),
                        act(A::SetVariable, {{"var", "reached"}, {"value", "caught"}}),
                        act(A::EndTry),
                        act(A::SetVariable, {{"var", "after"}, {"value", "ok"}})
                    });
                    const auto tcRes = tcEng.executeSync(tcScr);
                    CHECK(tcRes.success);
                    CHECK(tcRes.finalVariables.value("reached") == "caught");
                    CHECK(tcRes.finalVariables.value("myErr").contains("Division by zero"));
                    CHECK(tcRes.finalVariables.value("after") == "ok");

                    // No error path skips Catch
                    const Script okTry = script({
                        act(A::Try),
                        act(A::SetVariable, {{"var", "v"}, {"value", "good"}}),
                        act(A::Catch, {{"var", "e"}}),
                        act(A::SetVariable, {{"var", "v"}, {"value", "wrong"}}),
                        act(A::EndTry)
                    });
                    const auto okRes = tcEng.executeSync(okTry);
                    CHECK(okRes.success && okRes.finalVariables.value("v") == "good" && !okRes.finalVariables.contains("e"));

                    // Unclosed Try and stray Catch rejected
                    CHECK(!tcEng.executeSync(script({act(A::Try), act(A::Delay, {{"ms", 1}})})).success);
                    CHECK(!tcEng.executeSync(script({act(A::Catch, {{"var", "e"}})})).success);
                }

                // 3. Per-step retryCount / retryDelayMs (JSON round-trip + succeeds on retry + fails after exhaustion)
                {
                    class FlakyScreen final : public IScreenCapturer {
                    public:
                        int calls = 0;
                        QRect virtualScreenGeometry() const override { return QRect(0, 0, 10, 10); }
                        double devicePixelRatio() const override { return 1.0; }
                        QImage capture(const QRect& = QRect()) override {
                            ++calls;
                            QImage img(10, 10, QImage::Format_ARGB32);
                            img.fill(calls >= 2 ? QColor("#00FF00") : QColor("#000000"));
                            return img;
                        }
                    };
                    auto flakyPlat = createDryRunPlatform();
                    auto flakyScr = std::make_shared<FlakyScreen>();
                    flakyPlat.screen = flakyScr;
                    ScriptEngine rEng(flakyPlat);

                    Action searchGreen = act(A::SearchPixelColor, {{"color", "#00FF00"}, {"colorTolerance", 2},
                                                                   {"timeoutMs", 0}, {"onNotFound", "stop"},
                                                                   {"varX", "gx"}, {"varY", "gy"}});
                    searchGreen.retryCount = 2;
                    searchGreen.retryDelayMs = 1;
                    Script rScript = script({searchGreen});
                    Script rLoaded;
                    CHECK(ScriptIO::deserializeFromJson(ScriptIO::serializeToJson(rScript), rLoaded));
                    CHECK(rLoaded.actions.first().retryCount == 2 && rLoaded.actions.first().retryDelayMs == 1);
                    const auto rRes = rEng.executeSync(rLoaded);
                    CHECK(rRes.success && flakyScr->calls == 2 && rRes.finalVariables.value("gx") == "0");

                    // Exhausted retries fail cleanly
                    Action alwaysBad = act(A::DivVariable, {{"var", "x"}, {"value", "0"}});
                    alwaysBad.retryCount = 2;
                    alwaysBad.retryDelayMs = 1;
                    CHECK(!rEng.executeSync(script({alwaysBad})).success);
                }

                // 4. OCR actions (dry-run mock + Windows live OcrEngine smoke check)
                {
                    auto ocrPlat = createDryRunPlatform();
                    ScriptEngine ocrEng(ocrPlat);
                    const Script ocrScr = script({
                        act(A::WriteFile, {{"path", "ocr://screen"}, {"text", "Welcome Login Submit"}}),
                        act(A::ReadScreenText, {{"var", "screenTxt"}}),
                        act(A::IfTextOnScreen, {{"search", "Login"}}),
                        act(A::SetVariable, {{"var", "sawLogin"}, {"value", "yes"}}),
                        act(A::ClickText, {{"search", "Submit"}, {"varX", "tx"}, {"varY", "ty"}}),
                        act(A::EndIf)
                    });
                    const auto ocrRes = ocrEng.executeSync(ocrScr);
                    CHECK(ocrRes.success);
                    CHECK(ocrRes.finalVariables.value("screenTxt") == "Welcome Login Submit");
                    CHECK(ocrRes.finalVariables.value("sawLogin") == "yes");
                    CHECK(!ocrRes.finalVariables.value("tx").isEmpty() && !ocrRes.finalVariables.value("ty").isEmpty());

#if defined(Q_OS_WIN)
                    // Smoke check native WinRT OCR if an OS OCR language pack is available
                    // (draw pure pixel blocks — no QFont/QPainter since core_tests uses QCoreApplication)
                    if (!OcrEngine::availableLanguages().isEmpty()) {
                        QImage banner(240, 80, QImage::Format_ARGB32);
                        banner.fill(Qt::white);
                        for (int y = 20; y < 60; ++y) {
                            for (int x = 30; x < 38; ++x) banner.setPixelColor(x, y, Qt::black);
                            for (int x = 60; x < 68; ++x) banner.setPixelColor(x, y, Qt::black);
                        }
                        for (int x = 30; x < 68; ++x) {
                            for (int y = 36; y < 44; ++y) banner.setPixelColor(x, y, Qt::black);
                        }
                        const OcrResult liveOcr = OcrEngine::recognizeImage(banner);
                        CHECK(liveOcr.ok);
                    }
#endif
                }

                // 5. UI Automation actions (dry-run mock)
                {
                    ScriptEngine uiEng(createDryRunPlatform());
                    const Script uiScr = script({
                        act(A::WriteFile, {{"path", "uia://btnSave"}, {"text", "Save Document"}}),
                        act(A::WaitUiElement, {{"automationId", "btnSave"}}),
                        act(A::GetUiElementText, {{"automationId", "btnSave"}, {"var", "btnLbl"}}),
                        act(A::ClickUiElement, {{"automationId", "btnSave"}})
                    });
                    const auto uiRes = uiEng.executeSync(uiScr);
                    CHECK(uiRes.success && uiRes.finalVariables.value("btnLbl") == "Save Document");
                }

                // 6. SearchPicture window-relative ROI + disappear mode
                {
                    class DisappearScreen final : public IScreenCapturer {
                    public:
                        int frame = 0;
                        QImage withBadge, withoutBadge;
                        DisappearScreen() {
                            withoutBadge = QImage(800, 600, QImage::Format_ARGB32);
                            withoutBadge.fill(Qt::white);
                            withBadge = withoutBadge;
                            for (int y = 20; y < 32; ++y)
                                for (int x = 20; x < 32; ++x)
                                    withBadge.setPixelColor(x, y, QColor("#e11d48"));
                        }
                        QRect virtualScreenGeometry() const override { return QRect(0, 0, 800, 600); }
                        double devicePixelRatio() const override { return 1.0; }
                        QImage capture(const QRect& region = QRect()) override {
                            const QImage& src = (++frame == 1) ? withBadge : withoutBadge;
                            return region.isEmpty() ? src : src.copy(region.intersected(src.rect()));
                        }
                    };
                    auto dispPlat = createDryRunPlatform();
                    auto dispScr = std::make_shared<DisappearScreen>();
                    dispPlat.screen = dispScr;
                    ScriptEngine dispEng(dispPlat);
                    Script dScript = script({
                        act(A::SearchPicture, {{"imageId", "badge"}, {"windowTitle", "DryRun"},
                                               {"roiX", 10}, {"roiY", 10}, {"roiW", 50}, {"roiH", 50},
                                               {"similarity", 95}, {"disappear", true}, {"timeoutMs", 2000}})
                    });
                    dScript.embeddedImages["badge"] = VisionEngine::encodePng(dispScr->withBadge.copy(20, 20, 12, 12));
                    const auto dispRes = dispEng.executeSync(dScript);
                    CHECK(dispRes.success && dispScr->frame >= 2);
                }

                // 7. HttpRequest & SendNotification (L3: dry-run suppresses system notification; live emits it)
                {
                    ScriptEngine netEng(createDryRunPlatform());
                    QString notifTitle, notifMsg;
                    QObject::connect(&netEng, &ScriptEngine::notificationRequested, [&](const QString& t, const QString& m) {
                        notifTitle = t;
                        notifMsg = m;
                    });
                    const Script netScr = script({
                        act(A::WriteFile, {{"path", "POST https://api.example.com/v1"}, {"text", "{\"ok\":true}"}}),
                        act(A::WriteFile, {{"path", "status://https://api.example.com/v1"}, {"text", "201"}}),
                        act(A::HttpRequest, {{"method", "POST"}, {"url", "https://api.example.com/v1"},
                                             {"body", "{\"hello\":1}"}, {"var", "resp"}, {"statusVar", "code"}}),
                        act(A::SendNotification, {{"channel", "system"}, {"title", "Done"}, {"text", "All set"}}),
                        act(A::SendNotification, {{"channel", "telegram"}, {"target", "12345"}, {"token", "tok"}, {"text", "Hi"}}),
                        act(A::SendNotification, {{"channel", "webhook"}, {"target", "https://hooks.example.com/1"}, {"text", "Hi"}})
                    });
                    const auto netRes = netEng.executeSync(netScr);
                    CHECK(netRes.success);
                    CHECK(netRes.finalVariables.value("resp") == "{\"ok\":true}");
                    CHECK(netRes.finalVariables.value("code") == "201");
                    CHECK(notifTitle.isEmpty() && notifMsg.isEmpty());
                    CHECK(!netEng.executeSync(script({act(A::HttpRequest, {{"method", "GET"}, {"url", "file:///etc/passwd"}})})).success);

                    auto liveNotifPlat = createDryRunPlatform();
                    liveNotifPlat.isDryRun = false;
                    ScriptEngine liveNotifEng(liveNotifPlat);
                    QObject::connect(&liveNotifEng, &ScriptEngine::notificationRequested, [&](const QString& t, const QString& m) {
                        notifTitle = t;
                        notifMsg = m;
                    });
                    const auto liveNotifRes = liveNotifEng.executeSync(script({
                        act(A::SendNotification, {{"channel", "system"}, {"title", "Done"}, {"text", "All set"}})
                    }));
                    CHECK(liveNotifRes.success && notifTitle == "Done" && notifMsg == "All set");
                }

                // 8. SecretsStore round-trip + C1 dry-run isolation & live ${SECRET:name} expansion
                {
                    const QString testKey = QStringLiteral("openamk_unit_test_secret");
                    const QString testVal = QStringLiteral("s3cr3t_val!");
                    QString secErr;
                    CHECK(SecretsStore::set(testKey, testVal, &secErr));
                    CHECK(SecretsStore::listNames().contains(testKey));
                    const auto got = SecretsStore::get(testKey);
                    CHECK(got.has_value() && *got == testVal);

                    // C1: Dry-run MUST NOT read real SecretsStore
                    ScriptEngine drySecEng(createDryRunPlatform());
                    const auto drySecRes = drySecEng.executeSync(script({
                        act(A::SetVariable, {{"var", "expanded"}, {"value", "Bearer ${SECRET:openamk_unit_test_secret}"}})
                    }));
                    CHECK(drySecRes.success &&
                          drySecRes.finalVariables.value("expanded") == "Bearer <dry-secret:openamk_unit_test_secret>");

                    // Live (isDryRun = false): resolves real secret and redacts it from logs/errors
                    auto liveSecPlat = createDryRunPlatform();
                    liveSecPlat.isDryRun = false;
                    ScriptEngine liveSecEng(liveSecPlat);
                    QStringList liveLogs;
                    QObject::connect(&liveSecEng, &ScriptEngine::logMessage, [&](const QString& m) { liveLogs.append(m); });
                    const auto liveSecRes = liveSecEng.executeSync(script({
                        act(A::SetVariable, {{"var", "expanded"}, {"value", "Bearer ${SECRET:openamk_unit_test_secret}"}}),
                        act(A::SetVariable, {{"var", "echo"}, {"value", "Token is ${expanded}"}})
                    }));
                    CHECK(liveSecRes.success && liveSecRes.finalVariables.value("expanded") == "Bearer " + testVal);
                    CHECK(liveSecEng.redactSecrets("leak=" + testVal) == "leak=***");
                    for (const auto& l : liveLogs) {
                        CHECK(!l.contains(testVal));
                    }

                    // H15/M-22: Case-sensitive secret names round-trip & cleanup
                    const QString kUpper = QStringLiteral("TestKey_CaseCheck");
                    const QString kLower = QStringLiteral("testkey_casecheck");
                    CHECK(SecretsStore::set(kUpper, QStringLiteral("UPPER_VAL"), &secErr));
                    CHECK(SecretsStore::set(kLower, QStringLiteral("lower_val"), &secErr));
                    CHECK(SecretsStore::get(kUpper).value_or(QString()) == QStringLiteral("UPPER_VAL"));
                    CHECK(SecretsStore::get(kLower).value_or(QString()) == QStringLiteral("lower_val"));
                    CHECK(SecretsStore::remove(kUpper));
                    CHECK(!SecretsStore::get(kUpper).has_value());
                    CHECK(SecretsStore::get(kLower).value_or(QString()) == QStringLiteral("lower_val"));
                    CHECK(SecretsStore::remove(kLower));
                    CHECK(!SecretsStore::get(kLower).has_value());

                    CHECK(SecretsStore::remove(testKey));
                    CHECK(!SecretsStore::get(testKey).has_value());
                }

                // 9. Run from selected step (prepare with startIndex) + reject start inside loop
                {
                    ScriptEngine fromEng(createDryRunPlatform());
                    const Script fromScr = script({
                        act(A::SetVariable, {{"var", "s0"}, {"value", "yes"}}),
                        act(A::SetVariable, {{"var", "s1"}, {"value", "yes"}}),
                        act(A::SetVariable, {{"var", "s2"}, {"value", "yes"}})
                    });
                    fromEng.prepare(fromScr, {}, false, 1);
                    while (fromEng.stepOnce()) {}
                    CHECK(fromEng.state() == EngineState::Completed);
                    CHECK(!fromEng.variables().contains("s0"));
                    CHECK(fromEng.variables().value("s1") == "yes" && fromEng.variables().value("s2") == "yes");

                    const Script loopScr = script({
                        act(A::ForLoop, {{"var", "i"}, {"start", "1"}, {"end", "2"}}),
                        act(A::Delay, {{"ms", 1}}),
                        act(A::EndFor)
                    });
                    fromEng.prepare(loopScr, {}, false, 1);
                    CHECK(fromEng.state() == EngineState::Error);
                }

                // 10. EventTrigger settings round-trip
                {
                    const auto savedTriggers = AppSettingsStore::loadEventTriggers();
                    EventTrigger tr;
                    tr.name = QStringLiteral("UnitTrigger");
                    tr.kind = QStringLiteral("clipboard");
                    tr.target = QStringLiteral("invoice");
                    tr.cooldownSec = 12;
                    tr.scriptPath = tmp.path() + QStringLiteral("/t.oamk");
                    AppSettingsStore::saveEventTriggers({tr});
                    const auto loadedTr = AppSettingsStore::loadEventTriggers();
                    CHECK(loadedTr.size() == 1 && loadedTr.first().name == "UnitTrigger" &&
                          loadedTr.first().kind == "clipboard" && loadedTr.first().cooldownSec == 12);
                    AppSettingsStore::saveEventTriggers(savedTriggers);
                }

                // 11. Humanized options execute cleanly
                {
                    ScriptEngine humEng(createDryRunPlatform());
                    PlayOptions humOpts;
                    humOpts.humanizeMouse = true;
                    humOpts.clickJitterPx = 5;
                    humOpts.delayJitterPercent = 25;
                    const auto humRes = humEng.executeSync(script({
                        act(A::MouseMoveSmooth, {{"x", "200"}, {"y", "150"}, {"durationMs", "50"}}),
                        act(A::MouseClick, {{"x", "210"}, {"y", "160"}, {"button", "left"}})
                    }), humOpts);
                    CHECK(humRes.success);
                }

                // 12. OpenAMKRunner respects saved PlayOptions and lets --repeat override it
                if (argc > 1) {
                    const QString runnerBin = app.arguments().at(1);
                    Script runPo = script({act(A::AddVariable, {{"var", "n"}, {"value", "1"}})});
                    runPo.hasPlayOptions = true;
                    runPo.playOptions.repeatMode = 1;
                    runPo.playOptions.repeatCount = 3;
                    const QString runFile = tmp.path() + QStringLiteral("/runner_po.oamk");
                    CHECK(ScriptIO::saveToFile(runFile, runPo));

                    QProcess p1;
                    p1.start(runnerBin, {QStringLiteral("--dry-run"), runFile});
                    CHECK(p1.waitForFinished(10000) && p1.exitCode() == 0);
                    CHECK(QString::fromUtf8(p1.readAllStandardOutput()).contains(QStringLiteral("Steps executed: 3")));

                    QProcess p2;
                    p2.start(runnerBin, {QStringLiteral("--dry-run"), QStringLiteral("--repeat"), QStringLiteral("2"), runFile});
                    CHECK(p2.waitForFinished(10000) && p2.exitCode() == 0);
                    CHECK(QString::fromUtf8(p2.readAllStandardOutput()).contains(QStringLiteral("Steps executed: 2")));
                }

                // 13. v1.5.0 audit regression tests:
                // 13a. Click jitter preserves non-zero offsetX/offsetY in SearchPicture & ClickText
                {
                    QImage screenImg(400, 300, QImage::Format_ARGB32);
                    screenImg.fill(Qt::white);
                    for (int y = 50; y < 66; ++y)
                        for (int x = 60; x < 76; ++x)
                            screenImg.setPixelColor(x, y, QColor("#2563eb"));
                    auto jPlat = createDryRunPlatform(screenImg);
                    ScriptEngine jEng(jPlat);
                    Script jScr = script({
                        act(A::SearchPicture, {{"imageId", "box"}, {"similarity", 95}, {"clickOnFound", true},
                                               {"offsetX", 40}, {"offsetY", 25}, {"varX", "px"}, {"varY", "py"}}),
                        act(A::WriteFile, {{"path", "ocr://screen"}, {"text", "Alpha"}}),
                        act(A::ClickText, {{"search", "Alpha"}, {"offsetX", 40}, {"offsetY", 25},
                                           {"varX", "ox"}, {"varY", "oy"}})
                    });
                    jScr.embeddedImages["box"] = VisionEngine::encodePng(screenImg.copy(60, 50, 16, 16));
                    PlayOptions jOpts;
                    jOpts.clickJitterPx = 3;
                    const auto jRes = jEng.executeSync(jScr, jOpts);
                    CHECK(jRes.success);
                    // SearchPicture center is around (68, 58) + offset (40, 25) = (108, 83) ± 3
                    const int px = jRes.finalVariables.value("px").toInt();
                    const int py = jRes.finalVariables.value("py").toInt();
                    CHECK(px >= 104 && px <= 112 && py >= 79 && py <= 87);
                    // Mock ClickText word rect is QRect(10, 10, 40, 16) -> center (29, 17) + (40, 25) = (69, 42) ± 3
                    const int ox = jRes.finalVariables.value("ox").toInt();
                    const int oy = jRes.finalVariables.value("oy").toInt();
                    CHECK(ox >= 65 && ox <= 74 && oy >= 38 && oy <= 47);
                }

                // 13b. Dry-run ReadScreenText without ocr://screen mock succeeds cleanly without OS OCR
                {
                    ScriptEngine dryOcrEng(createDryRunPlatform());
                    const auto dryOcrRes = dryOcrEng.executeSync(script({
                        act(A::ReadScreenText, {{"var", "ocrOut"}})
                    }));
                    CHECK(dryOcrRes.success && dryOcrRes.finalVariables.contains("ocrOut") && dryOcrRes.finalVariables.value("ocrOut").isEmpty());
                }

                // 13c. Dry-run static SearchPicture disappear + neverTimeout terminates cleanly
                {
                    QImage staticImg(200, 200, QImage::Format_ARGB32);
                    staticImg.fill(Qt::white);
                    for (int y = 20; y < 32; ++y)
                        for (int x = 20; x < 32; ++x)
                            staticImg.setPixelColor(x, y, QColor("#10b981"));
                    ScriptEngine statEng(createDryRunPlatform(staticImg));
                    Script sCont = script({
                        act(A::SearchPicture, {{"imageId", "dot"}, {"similarity", 95}, {"disappear", true},
                                               {"neverTimeout", true}, {"onNotFound", "continue"}})
                    });
                    sCont.embeddedImages["dot"] = VisionEngine::encodePng(staticImg.copy(20, 20, 12, 12));
                    CHECK(statEng.executeSync(sCont).success);
                    sCont.actions[0].params["onNotFound"] = "stop";
                    CHECK(!statEng.executeSync(sCont).success);
                }

                // 13d. SecretsStore empty value & Unicode round-trip
                {
                    const QString kEmpty = QStringLiteral("openamk_unit_empty_secret");
                    const QString kUni = QStringLiteral("openamk_unit_unicode_secret");
                    const QString uniVal = QString::fromUtf8("секрет🔑\nline2");
                    QString err;
                    CHECK(SecretsStore::set(kEmpty, QString(), &err));
                    const auto gotEmpty = SecretsStore::get(kEmpty);
                    CHECK(gotEmpty.has_value() && gotEmpty->isEmpty());
                    CHECK(SecretsStore::remove(kEmpty));

                    CHECK(SecretsStore::set(kUni, uniVal, &err));
                    const auto gotUni = SecretsStore::get(kUni);
                    CHECK(gotUni.has_value() && *gotUni == uniVal);
                    CHECK(SecretsStore::remove(kUni));
                }

                // 13e. HttpRequest redacts ${SECRET:...} from network error messages
                {
                    const QString kRedact = QStringLiteral("openamk_unit_redact_secret");
                    const QString secretToken = QStringLiteral("TopSecretToken987654");
                    CHECK(SecretsStore::set(kRedact, secretToken));
                    auto liveNetPlat = createDryRunPlatform();
                    liveNetPlat.isDryRun = false;
                    ScriptEngine netRedEng(liveNetPlat);
                    const auto redRes = netRedEng.executeSync(script({
                        act(A::HttpRequest, {{"method", "GET"},
                                             {"url", "http://127.0.0.1:1/${SECRET:openamk_unit_redact_secret}"},
                                             {"timeoutMs", "1500"}, {"var", "out"}})
                    }));
                    CHECK(!redRes.success);
                    CHECK(!redRes.errorMessage.contains(secretToken));
                    CHECK(SecretsStore::remove(kRedact));
                }

                // 14. Windows 11 Audit (10-bug batch) regression tests
                // 14a. Bug #2: ContinueLoop inside Try unwinds inner Try but preserves outer Try
                {
                    ScriptEngine clEng(createDryRunPlatform());
                    const auto clRes = clEng.executeSync(script({
                        act(A::SetVariable, {{"var", "hits"}, {"value", "0"}}),
                        act(A::ForLoop, {{"var", "i"}, {"start", "1"}, {"end", "2"}, {"step", "1"}}),
                        act(A::Try),
                        act(A::ContinueLoop),
                        act(A::Catch, {{"var", "e"}}),
                        act(A::SetVariable, {{"var", "caught"}, {"value", "bad"}}),
                        act(A::EndTry),
                        act(A::EndFor),
                        act(A::AddVariable, {{"var", "hits"}, {"value", "1"}}),
                        act(A::DivVariable, {{"var", "hits"}, {"value", "0"}})
                    }));
                    CHECK(!clRes.success);
                    CHECK(clRes.finalVariables.value("hits") == "1");
                    CHECK(!clRes.finalVariables.contains("caught"));

                    // Outer Try surrounding the loop must still catch after ContinueLoop
                    const auto outerRes = clEng.executeSync(script({
                        act(A::Try),
                        act(A::ForLoop, {{"var", "i"}, {"start", "1"}, {"end", "2"}, {"step", "1"}}),
                        act(A::Try),
                        act(A::ContinueLoop),
                        act(A::Catch, {{"var", "innerErr"}}),
                        act(A::EndTry),
                        act(A::EndFor),
                        act(A::DivVariable, {{"var", "x"}, {"value", "0"}}),
                        act(A::Catch, {{"var", "outerErr"}}),
                        act(A::SetVariable, {{"var", "handled"}, {"value", "outer"}}),
                        act(A::EndTry)
                    }));
                    CHECK(outerRes.success && outerRes.finalVariables.value("handled") == "outer" &&
                          !outerRes.finalVariables.contains("innerErr"));
                }

                // 14b. Bug #3: PlayOptions normalization on load (repeatMode=0+repeatCount=3 and repeatSeconds=1)
                {
                    Script onceLoaded;
                    CHECK(ScriptIO::deserializeFromJson(
                        R"({"format":"openamk","version":1,"actions":[{"type":"Delay","params":{"ms":1}}],"playOptions":{"repeatMode":0,"repeatCount":3}})",
                        onceLoaded));
                    CHECK(onceLoaded.hasPlayOptions && onceLoaded.playOptions.repeatMode == 0 &&
                          onceLoaded.playOptions.repeatCount == 1 && onceLoaded.playOptions.repeatSeconds == 0);

                    Script secLoaded;
                    CHECK(ScriptIO::deserializeFromJson(
                        R"({"format":"openamk","version":1,"actions":[{"type":"Delay","params":{"ms":1}}],"playOptions":{"repeatSeconds":1}})",
                        secLoaded));
                    CHECK(secLoaded.hasPlayOptions && secLoaded.playOptions.repeatMode == 2 &&
                          secLoaded.playOptions.repeatCount == 0 && secLoaded.playOptions.repeatSeconds == 1 &&
                          secLoaded.playOptions.repeatTimeValue == 1 && secLoaded.playOptions.repeatTimeUnit == 0);

                    // Stale UI fields must not turn a one-second run into five minutes.
                    Script mixed;
                    CHECK(ScriptIO::deserializeFromJson(
                        R"({"format":"openamk","version":1,"actions":[],"playOptions":{"repeatSeconds":1,"repeatTimeValue":5,"repeatTimeUnit":1}})",
                        mixed));
                    CHECK(mixed.playOptions.repeatSeconds == 1 && mixed.playOptions.repeatTimeValue == 1 &&
                          mixed.playOptions.repeatTimeUnit == 0);

                    Script longRun, roundTrip;
                    CHECK(ScriptIO::deserializeFromJson(
                        R"({"format":"openamk","version":1,"actions":[],"playOptions":{"repeatSeconds":100001}})",
                        longRun));
                    CHECK(ScriptIO::deserializeFromJson(ScriptIO::serializeToJson(longRun), roundTrip));
                    CHECK(roundTrip.playOptions.repeatTimeValue == 100001 && roundTrip.playOptions.repeatTimeUnit == 0);
                }

                // 14c. Bug #4: File trigger continues firing after file deletion and recreation
                {
                    const QString watchedFile = tmp.path() + QStringLiteral("/recreate_watch.txt");
                    {
                        QFile f(watchedFile);
                        CHECK(f.open(QIODevice::WriteOnly));
                        f.write("v1");
                    }
                    TriggerService ts;
                    int firedCount = 0;
                    QObject::connect(&ts, &TriggerService::triggerFired, [&](const EventTrigger&) { ++firedCount; });
                    EventTrigger ft;
                    ft.kind = QStringLiteral("file");
                    ft.target = watchedFile;
                    ft.cooldownSec = 0;
                    ft.scriptPath = tmp.path() + QStringLiteral("/dummy.oamk");
                    ft.enabled = true;
                    ts.setTriggers({ft});
                    ts.start();
                    // Allow QFileSystemWatcher thread to initialize OS handle & initial file stat snapshot
                    QThread::msleep(80);
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                    auto waitFired = [&](int expected) {
                        QElapsedTimer et;
                        et.start();
                        while (firedCount < expected && et.elapsed() < 3000) {
                            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                            QThread::msleep(15);
                        }
                    };
                    // 1) Modify (distinct byte size so NTFS/mtime quantum never masks the change)
                    { QFile f(watchedFile); CHECK(f.open(QIODevice::WriteOnly)); f.write("v2_modified_payload"); }
                    waitFired(1);
                    const int afterMod1 = firedCount;
                    CHECK(afterMod1 >= 1);
                    // 2) Delete
                    QThread::msleep(50);
                    CHECK(QFile::remove(watchedFile));
                    waitFired(afterMod1 + 1);
                    const int afterDel = firedCount;
                    CHECK(afterDel > afterMod1);
                    // 3) Recreate
                    QThread::msleep(50);
                    { QFile f(watchedFile); CHECK(f.open(QIODevice::WriteOnly)); f.write("v3_recreated"); }
                    waitFired(afterDel + 1);
                    const int afterRecreate = firedCount;
                    CHECK(afterRecreate > afterDel);
                    // 4) Modify again after recreation (distinct byte size)
                    QThread::msleep(50);
                    { QFile f(watchedFile); CHECK(f.open(QIODevice::WriteOnly)); f.write("v4_modified_after_recreate_payload"); }
                    waitFired(afterRecreate + 1);
                    CHECK(firedCount > afterRecreate);
                    ts.stop();
                }

                // 14d. Bug #5: While finishes cleanly when condition becomes false on maxIterations boundary
                {
                    ScriptEngine wEng(createDryRunPlatform());
                    const auto wRes = wEng.executeSync(script({
                        act(A::SetVariable, {{"var", "x"}, {"value", "0"}}),
                        act(A::WhileLoop, {{"var", "x"}, {"op", "=="}, {"value", "0"}, {"maxIterations", 1}}),
                        act(A::SetVariable, {{"var", "x"}, {"value", "1"}}),
                        act(A::EndWhile),
                        act(A::SetVariable, {{"var", "done"}, {"value", "yes"}})
                    }));
                    CHECK(wRes.success && wRes.finalVariables.value("x") == "1" && wRes.finalVariables.value("done") == "yes");
                }

                // 14e. Bug #6: CSV preserves trailing single empty cell row (dry-run & disk)
                {
                    ScriptEngine cDry(createDryRunPlatform());
                    const auto cDryRes = cDry.executeSync(script({
                        act(A::CsvWriteCell, {{"path", "empty_last.csv"}, {"row", "0"}, {"col", "0"}, {"value", "A"}}),
                        act(A::CsvWriteCell, {{"path", "empty_last.csv"}, {"row", "1"}, {"col", "0"}, {"value", ""}}),
                        act(A::CsvReadCell, {{"path", "empty_last.csv"}, {"row", "1"}, {"col", "0"}, {"var", "cell"}})
                    }));
                    CHECK(cDryRes.success && cDryRes.finalVariables.contains("cell") && cDryRes.finalVariables.value("cell").isEmpty());

                    const QString diskCsv = tmp.path() + QStringLiteral("/empty_last_disk.csv");
                    auto diskPlat = createDryRunPlatform();
                    diskPlat.isDryRun = false;
                    ScriptEngine cDisk(diskPlat);
                    const auto cDiskRes = cDisk.executeSync(script({
                        act(A::CsvWriteCell, {{"path", diskCsv}, {"row", "0"}, {"col", "0"}, {"value", "A"}}),
                        act(A::CsvWriteCell, {{"path", diskCsv}, {"row", "1"}, {"col", "0"}, {"value", ""}}),
                        act(A::CsvReadCell, {{"path", diskCsv}, {"row", "1"}, {"col", "0"}, {"var", "cell"}})
                    }));
                    CHECK(cDiskRes.success && cDiskRes.finalVariables.contains("cell") && cDiskRes.finalVariables.value("cell").isEmpty());
                }

                // 14f. Bug #7: Dry-run HttpRequest enforces 4xx/5xx status unless ignoreHttpStatus is true
                {
                    ScriptEngine hEng(createDryRunPlatform());
                    const auto fail404 = hEng.executeSync(script({
                        act(A::WriteFile, {{"path", "status://https://api.example.com/miss"}, {"text", "404"}}),
                        act(A::WriteFile, {{"path", "https://api.example.com/miss"}, {"text", "missing"}}),
                        act(A::HttpRequest, {{"method", "GET"}, {"url", "https://api.example.com/miss"},
                                             {"var", "body"}, {"statusVar", "code"}, {"ignoreHttpStatus", false}})
                    }));
                    CHECK(!fail404.success && fail404.errorMessage.contains("404"));

                    const auto ok404 = hEng.executeSync(script({
                        act(A::WriteFile, {{"path", "status://https://api.example.com/miss"}, {"text", "404"}}),
                        act(A::WriteFile, {{"path", "https://api.example.com/miss"}, {"text", "missing"}}),
                        act(A::HttpRequest, {{"method", "GET"}, {"url", "https://api.example.com/miss"},
                                             {"var", "body"}, {"statusVar", "code"}, {"ignoreHttpStatus", true}})
                    }));
                    CHECK(ok404.success && ok404.finalVariables.value("code") == "404" && ok404.finalVariables.value("body") == "missing");
                }

                // 14g. Bug #8: JsonGet & JsonSet preserve 64-bit integer precision
                {
                    ScriptEngine jIntEng(createDryRunPlatform());
                    const auto jIntRes = jIntEng.executeSync(script({
                        act(A::JsonGet, {{"json", "{\"id\":1234567890123456789}"}, {"path", "id"}, {"var", "gotId"}}),
                        act(A::JsonSet, {{"var", "doc"}, {"path", "big"}, {"value", "1234567890123456789"}}),
                        act(A::JsonGet, {{"json", "${doc}"}, {"path", "big"}, {"var", "rtId"}})
                    }));
                    CHECK(jIntRes.success);
                    CHECK(jIntRes.finalVariables.value("gotId") == "1234567890123456789");
                    CHECK(jIntRes.finalVariables.value("rtId") == "1234567890123456789");
                }

                // 14h. Bug #9: StringSubstring & StringLength operate on Unicode codepoints (surrogate-safe)
                {
                    const QString globe = QString::fromUtf8("\xF0\x9F\x8C\x8D"); // U+1F30D 🌍
                    ScriptEngine uniEng(createDryRunPlatform());
                    const auto uniRes = uniEng.executeSync(script({
                        act(A::StringSubstring, {{"var", "s0"}, {"value", globe + QStringLiteral("B")}, {"start", "0"}, {"length", "1"}}),
                        act(A::StringSubstring, {{"var", "s1"}, {"value", globe + QStringLiteral("B")}, {"start", "1"}, {"length", "1"}}),
                        act(A::StringLength, {{"var", "ulen"}, {"value", globe + QStringLiteral("B")}})
                    }));
                    CHECK(uniRes.success);
                    CHECK(uniRes.finalVariables.value("s0") == globe);
                    CHECK(uniRes.finalVariables.value("s1") == "B");
                    CHECK(uniRes.finalVariables.value("ulen") == "2");
                }

                // 15. Wave 1 regression tests (C1, H1-H5, H12-H14, M-8-M-10, M-22)
                {
                    // C1: Redaction of raw & URL-encoded secrets in logs, lastError, HTTP errors via intermediate ${var}, and failed ${=...}
                    {
                        const QString rawSec = QStringLiteral("my s3cr3t/val+1");
                        const QString pctSec = QString::fromLatin1(QUrl::toPercentEncoding(rawSec));
                        const QString redKey = QStringLiteral("openamk_w1_redaction_secret");
                        QString sErr;
                        CHECK(SecretsStore::set(redKey, rawSec, &sErr));

                        // Start a loopback server that immediately closes connections so HTTP fails fast with URL in errorString
                        QTcpServer dropSrv;
                        CHECK(dropSrv.listen(QHostAddress::LocalHost, 0));
                        QObject::connect(&dropSrv, &QTcpServer::newConnection, &dropSrv, [&] {
                            while (auto* sock = dropSrv.nextPendingConnection()) {
                                sock->abort();
                                sock->deleteLater();
                            }
                        });
                        const QString dropUrl = QStringLiteral("http://127.0.0.1:%1/tok/${tok}").arg(dropSrv.serverPort());

                        auto livePlat = createDryRunPlatform();
                        livePlat.isDryRun = false;
                        ScriptEngine redEng(livePlat);
                        QStringList redLogs;
                        QObject::connect(&redEng, &ScriptEngine::logMessage, [&](const QString& m) { redLogs.append(m); });
                        const auto redRes = redEng.executeSync(script({
                            act(A::SetVariable, {{"var", "tok"}, {"value", "${SECRET:openamk_w1_redaction_secret}"}}),
                            act(A::SetVariable, {{"var", "badExpr"}, {"value", "${= ${tok} + }"}}),
                            act(A::HttpRequest, {{"method", "GET"}, {"url", dropUrl}, {"timeoutMs", 2000}})
                        }));
                        CHECK(!redRes.success);
                        CHECK(!redRes.errorMessage.contains(rawSec));
                        CHECK(!redRes.errorMessage.contains(pctSec));
                        CHECK(!redEng.lastError().contains(rawSec));
                        CHECK(!redEng.lastError().contains(pctSec));
                        CHECK(!redRes.finalVariables.value("badExpr").contains(rawSec));
                        CHECK(!redEng.redactSecrets(QStringLiteral("q=") + pctSec).contains(pctSec));
                        for (const auto& l : redLogs) {
                            CHECK(!l.contains(rawSec));
                            CHECK(!l.contains(pctSec));
                        }
                        CHECK(SecretsStore::remove(redKey));
                    }

                    // H2: HttpRequest(ignoreHttpStatus=true) fails on mid-body TCP close after 200 OK
                    {
                        QTcpServer truncSrv;
                        CHECK(truncSrv.listen(QHostAddress::LocalHost, 0));
                        QObject::connect(&truncSrv, &QTcpServer::newConnection, &truncSrv, [&] {
                            while (auto* sock = truncSrv.nextPendingConnection()) {
                                QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock] {
                                    sock->readAll();
                                    sock->write("HTTP/1.1 200 OK\r\nContent-Length: 4096\r\nConnection: close\r\n\r\npartial");
                                    sock->flush();
                                    sock->disconnectFromHost();
                                });
                            }
                        });
                        auto liveHttpPlat = createDryRunPlatform();
                        liveHttpPlat.isDryRun = false;
                        ScriptEngine h2Eng(liveHttpPlat);
                        const QString truncUrl = QStringLiteral("http://127.0.0.1:%1/trunc").arg(truncSrv.serverPort());
                        const auto h2Res = h2Eng.executeSync(script({
                            act(A::HttpRequest, {{"method", "GET"}, {"url", truncUrl},
                                                 {"var", "body"}, {"statusVar", "code"},
                                                 {"ignoreHttpStatus", true}, {"timeoutMs", 3000}})
                        }));
                        CHECK(!h2Res.success);
                    }

                    // H13/H14: isTrustedUpdateUrl allowlist & stageDirectoryUpdateScript '%' + errorlevel 8
                    {
                        const QString prevOverride = qEnvironmentVariable("OPENAMK_UPDATE_API_URL");
                        qunsetenv("OPENAMK_UPDATE_API_URL");
                        CHECK(isTrustedUpdateUrl(QStringLiteral("https://api.github.com/repos/warfik/Open_AMK/releases/latest")));
                        CHECK(isTrustedUpdateUrl(QStringLiteral("https://github.com/warfik/Open_AMK/releases/download/v1.6.0/a.zip")));
                        CHECK(isTrustedUpdateUrl(QStringLiteral("https://objects.githubusercontent.com/some/path")));
                        CHECK(!isTrustedUpdateUrl(QStringLiteral("https://evil.example.com/a.zip")));
                        CHECK(!isTrustedUpdateUrl(QStringLiteral("http://github.com/warfik/Open_AMK")));
                        if (!prevOverride.isEmpty()) qputenv("OPENAMK_UPDATE_API_URL", prevOverride.toUtf8());

                        const QString w1Stage = tmp.path() + "/w1_stage";
                        const QString w1Ext = w1Stage + "/extracted";
                        CHECK(QDir().mkpath(w1Ext + "/OpenAMK-1.6.0-win64/bin"));
                        {
                            QFile fe(w1Ext + "/OpenAMK-1.6.0-win64/bin/OpenAMK.exe");
                            CHECK(fe.open(QIODevice::WriteOnly));
                            fe.write("MZ");
                        }
                        QString w1Script, w1Install, w1Err;
                        CHECK(stageDirectoryUpdateScript(w1Ext, tmp.path() + "/w1app/bin/OpenAMK.exe", 1234, {},
                                                         &w1Script, &w1Install, &w1Err));
                        {
                            QFile sf(w1Script);
                            CHECK(sf.open(QIODevice::ReadOnly));
                            const QString body = QString::fromUtf8(sf.readAll());
                            CHECK(body.contains(QStringLiteral("if errorlevel 8 goto :copy_failed")));
                        }
                        CHECK(!stageDirectoryUpdateScript(w1Ext, tmp.path() + "/w1app/bin/OpenAMK.exe", 1234,
                                                          {QStringLiteral("%PATH%")}, &w1Script, &w1Install, &w1Err));
                    }

                    // M-22: extractZipArchive rejects unsafe directory traversal entries (dir & file)
                    {
                        auto writeStoredZip = [](const QString& zipPath, const QByteArray& entryName, const QByteArray& payload) {
                            auto put16 = [](QByteArray& b, quint16 v) {
                                b.append(char(v & 0xFF));
                                b.append(char((v >> 8) & 0xFF));
                            };
                            auto put32 = [](QByteArray& b, quint32 v) {
                                b.append(char(v & 0xFF));
                                b.append(char((v >> 8) & 0xFF));
                                b.append(char((v >> 16) & 0xFF));
                                b.append(char((v >> 24) & 0xFF));
                            };
                            // Local file header
                            QByteArray zip;
                            put32(zip, 0x04034b50U);
                            put16(zip, 20); put16(zip, 0); put16(zip, 0);
                            put16(zip, 0); put16(zip, 0);
                            put32(zip, 0);
                            put32(zip, quint32(payload.size()));
                            put32(zip, quint32(payload.size()));
                            put16(zip, quint16(entryName.size()));
                            put16(zip, 0);
                            zip.append(entryName);
                            zip.append(payload);
                            const quint32 cdOff = quint32(zip.size());
                            // Central directory header
                            put32(zip, 0x02014b50U);
                            put16(zip, 20); put16(zip, 20); put16(zip, 0); put16(zip, 0);
                            put16(zip, 0); put16(zip, 0);
                            put32(zip, 0);
                            put32(zip, quint32(payload.size()));
                            put32(zip, quint32(payload.size()));
                            put16(zip, quint16(entryName.size()));
                            put16(zip, 0); put16(zip, 0); put16(zip, 0); put16(zip, 0);
                            put32(zip, entryName.endsWith('/') ? 0x10U : 0U);
                            put32(zip, 0);
                            zip.append(entryName);
                            const quint32 cdSize = quint32(zip.size()) - cdOff;
                            // End of central directory
                            put32(zip, 0x06054b50U);
                            put16(zip, 0); put16(zip, 0);
                            put16(zip, 1); put16(zip, 1);
                            put32(zip, cdSize);
                            put32(zip, cdOff);
                            put16(zip, 0);
                            QFile f(zipPath);
                            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
                            return f.write(zip) == zip.size();
                        };
                        const QString badDirZip = tmp.path() + "/traversal_dir.zip";
                        const QString badDriveDirZip = tmp.path() + "/drive_dir.zip";
                        const QString badFileZip = tmp.path() + "/traversal_file.zip";
                        CHECK(writeStoredZip(badDirZip, QByteArray("a/../../evil_dir/"), QByteArray()));
                        CHECK(writeStoredZip(badDriveDirZip, QByteArray("C:/evil_dir/"), QByteArray()));
                        CHECK(writeStoredZip(badFileZip, QByteArray("a/../../evil.txt"), QByteArray("boom")));
                        QString zipErr;
                        CHECK(!extractZipArchive(badDirZip, tmp.path() + "/zip_out_dir", &zipErr));
#if defined(OPENAMK_ZIP)
                        CHECK(zipErr.contains(QStringLiteral("Unsafe")));
#else
                        CHECK(!zipErr.isEmpty());
#endif
                        zipErr.clear();
                        CHECK(!extractZipArchive(badDriveDirZip, tmp.path() + "/zip_out_drive", &zipErr));
#if defined(OPENAMK_ZIP)
                        CHECK(zipErr.contains(QStringLiteral("Unsafe")));
#else
                        CHECK(!zipErr.isEmpty());
#endif
                        zipErr.clear();
                        CHECK(!extractZipArchive(badFileZip, tmp.path() + "/zip_out_file", &zipErr));
#if defined(OPENAMK_ZIP)
                        CHECK(zipErr.contains(QStringLiteral("Unsafe")));
#else
                        CHECK(!zipErr.isEmpty());
#endif
                        CHECK(!QFileInfo::exists(tmp.path() + "/evil.txt"));
                    }

                    // H13: UpdateManager fail-closed when checksumsUrl is empty
                    {
                        UpdateManager mgr;
                        QString failMsg;
                        QObject::connect(&mgr, &UpdateManager::installFailed, [&](const QString& m) { failMsg = m; });
                        ReleaseInfo info;
                        info.version = QStringLiteral("9.9.9");
                        info.assetName = expectedPlatformAssetName();
                        info.assetUrl = QStringLiteral("https://github.com/warfik/Open_AMK/releases/download/v9.9.9/") + info.assetName;
                        info.checksumsUrl.clear();
                        mgr.downloadAndInstallPortable(info, tmp.path() + "/dummy_portable.exe");
                        CHECK(!failMsg.isEmpty());
                    }

                    // H12: UpdateManager cancel + immediate restart race against loopback HTTP server
                    {
                        QTcpServer srv;
                        CHECK(srv.listen(QHostAddress::LocalHost, 0));
                        const QString base = QStringLiteral("http://127.0.0.1:%1").arg(srv.serverPort());
                        const QString prevOverride = qEnvironmentVariable("OPENAMK_UPDATE_API_URL");
                        qputenv("OPENAMK_UPDATE_API_URL", (base + "/api").toUtf8());

                        int reqNum = 0;
                        QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&] {
                            while (auto* sock = srv.nextPendingConnection()) {
                                ++reqNum;
                                const int thisReq = reqNum;
                                QObject::connect(sock, &QTcpSocket::readyRead, sock, [sock, thisReq] {
                                    sock->readAll();
                                    const QByteArray payload = (thisReq == 1)
                                        ? QByteArray("{\"tag_name\":\"v9.0.0\",\"assets\":[]}")
                                        : QByteArray("{\"tag_name\":\"v1.0.0\",\"assets\":[]}");
                                    const int delayMs = (thisReq == 1) ? 80 : 5;
                                    QTimer::singleShot(delayMs, sock, [sock, payload] {
                                        sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                                                    "Content-Length: " + QByteArray::number(payload.size()) + "\r\n"
                                                    "Connection: close\r\n\r\n" + payload);
                                        sock->flush();
                                        sock->disconnectFromHost();
                                    });
                                });
                            }
                        });

                        UpdateManager mgr;
                        bool sawStale = false;
                        bool sawFresh = false;
                        QObject::connect(&mgr, &UpdateManager::updateAvailable, [&](const ReleaseInfo&, bool) { sawStale = true; });
                        QObject::connect(&mgr, &UpdateManager::upToDate, [&](const QString&, bool) { sawFresh = true; });
                        QObject::connect(&mgr, &UpdateManager::checkFailed, [&](const QString&, bool) { sawFresh = true; });
                        mgr.checkForUpdates(QStringLiteral("1.6.0"), true);
                        QCoreApplication::processEvents();
                        mgr.cancel();
                        mgr.checkForUpdates(QStringLiteral("1.6.0"), true);
                        for (int i = 0; i < 60 && !sawFresh; ++i) {
                            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                            QThread::msleep(5);
                        }
                        CHECK(!sawStale && sawFresh);
                        if (prevOverride.isEmpty()) qunsetenv("OPENAMK_UPDATE_API_URL");
                        else qputenv("OPENAMK_UPDATE_API_URL", prevOverride.toUtf8());
                    }

                    // H1: WhileLoop with retryCount > 0 terminates at maxIterations
                    {
                        Action w = act(A::WhileLoop, {{"lhs", "1"}, {"op", "=="}, {"value", "1"}, {"maxIterations", 3}});
                        w.retryCount = 5;
                        w.retryDelayMs = 0;
                        ScriptEngine wEng(createDryRunPlatform());
                        const auto wRes = wEng.executeSync(script({
                            w,
                            act(A::AddVariable, {{"var", "cnt"}, {"value", "1"}}),
                            act(A::EndWhile)
                        }));
                        CHECK(!wRes.success && wRes.errorMessage.contains("maxIterations"));
                        CHECK(wRes.finalVariables.value("cnt") == "3");
                    }

                    // H3: Goto from Try into Catch pops TryFrame
                    {
                        ScriptEngine gEng(createDryRunPlatform());
                        const auto gRes = gEng.executeSync(script({
                            act(A::Try),
                            act(A::Goto, {{"name", "in_catch"}}),
                            act(A::Catch),
                            act(A::Label, {{"name", "in_catch"}}),
                            act(A::SetVariable, {{"var", "reached"}, {"value", "yes"}}),
                            act(A::EndTry)
                        }));
                        CHECK(gRes.success && gRes.finalVariables.value("reached") == "yes");
                    }

                    // H4 & H5: m_subEngine setPaused / setVariable / breakpoint / delayMs
                    {
                        Action subStep1 = act(A::SetVariable, {{"var", "s1"}, {"value", "init"}});
                        Action subStep2 = act(A::SetVariable, {{"var", "copied"}, {"value", "${injected}"}});
                        subStep2.breakpoint = true;
                        const QString subFile = tmp.path() + "/w1_sub_dbg.oamk";
                        CHECK(ScriptIO::saveToFile(subFile, script({subStep1, subStep2})));

                        Action callAct = act(A::CallScript, {{"path", subFile}}, 60);
                        auto liveSubPlat = createDryRunPlatform();
                        liveSubPlat.isDryRun = false;
                        ScriptEngine subDbg(liveSubPlat);
                        int bpHitPc = -1;
                        QObject::connect(&subDbg, &ScriptEngine::breakpointHit, [&](int pc) { bpHitPc = pc; });
                        subDbg.prepare(script({callAct, act(A::SetVariable, {{"var", "after"}, {"value", "ok"}})}),
                                       PlayOptions{}, true);

                        // Step into CallScript
                        CHECK(subDbg.stepOnce(true, true));
                        CHECK(subDbg.isInSubscript());
                        // Execute subStep1 (manual)
                        CHECK(subDbg.stepOnce(true, true));
                        CHECK(subDbg.variables().value("s1") == "init");
                        // Pause & unpause propagate cleanly to m_subEngine
                        subDbg.setPaused(true);
                        CHECK(subDbg.state() == EngineState::Paused);
                        subDbg.setVariable(QStringLiteral("injected"), QStringLiteral("live_val"));
                        subDbg.setPaused(false);
                        CHECK(subDbg.state() == EngineState::Running);
                        // Running stepOnce hits breakpoint in sub-script -> emits breakpointHit(0) and pauses parent
                        CHECK(subDbg.stepOnce(false, true));
                        CHECK(bpHitPc == 0 && subDbg.state() == EngineState::Paused);
                        // Manual step executes subStep2 using injected variable and completes sub-script with CallScript delayMs
                        QElapsedTimer delayTimer;
                        delayTimer.start();
                        CHECK(subDbg.stepOnce(true, true));
                        CHECK(!subDbg.isInSubscript());
                        CHECK(delayTimer.elapsed() >= 40);
                        CHECK(subDbg.variables().value("copied") == "live_val");
                        // Finish parent
                        while (subDbg.stepOnce(true, true)) {}
                        CHECK(subDbg.state() == EngineState::Completed);
                        CHECK(subDbg.variables().value("after") == "ok");
                    }

                    // M-8: backgroundMode allows read-only IfPictureExists
                    {
                        QImage bgScene(64, 64, QImage::Format_ARGB32);
                        bgScene.fill(Qt::white);
                        QImage tile(8, 8, QImage::Format_ARGB32);
                        tile.fill(Qt::black);
                        Script bgScr = script({
                            act(A::IfPictureExists, {{"imageId", "tile"}, {"timeoutMs", 0}}),
                            act(A::EndIf)
                        });
                        bgScr.embeddedImages[QStringLiteral("tile")] = VisionEngine::encodePng(tile);
                        ScriptEngine bgEng(createDryRunPlatform(bgScene));
                        PlayOptions bgOpts;
                        bgOpts.backgroundMode = true;
                        const auto bgRes = bgEng.executeSync(bgScr, bgOpts);
                        CHECK(bgRes.success);
                    }

                    // M-9: Disabled step inside loop inherits m_parentLoop (prepare startIndex rejection)
                    {
                        Action disStep = act(A::Delay, {{"ms", 1}});
                        disStep.enabled = false;
                        ScriptEngine m9Eng(createDryRunPlatform());
                        m9Eng.prepare(script({
                            act(A::ForLoop, {{"var", "i"}, {"start", "1"}, {"end", "2"}}),
                            disStep,
                            act(A::EndFor)
                        }), PlayOptions{}, false, 1);
                        CHECK(m9Eng.state() == EngineState::Error);
                    }

                    // M-10: %20%tok% expands %tok%
                    {
                        ScriptEngine m10Eng(createDryRunPlatform());
                        m10Eng.setVariable(QStringLiteral("tok"), QStringLiteral("abc"));
                        CHECK(m10Eng.expandVariables(QStringLiteral("%20%tok%")) == QStringLiteral("%20abc"));
                    }
                }

                // 16. Wave 2 regression tests (M-12, H7, H6/M-19, H11/M-2)
                {
                    // M-12: normalizeHotkeyTokens across Num+ / Ctrl+Num+ / Num+1 / Ctrl++
                    {
                        QStringList mods;
                        QString key;
                        CHECK(normalizeHotkeyTokens(QStringLiteral("Num+"), mods, key));
                        CHECK(mods.isEmpty() && key == QStringLiteral("NUMPLUS"));

                        CHECK(normalizeHotkeyTokens(QStringLiteral("Num++"), mods, key));
                        CHECK(mods.isEmpty() && key == QStringLiteral("NUMPLUS"));

                        CHECK(normalizeHotkeyTokens(QStringLiteral("Ctrl+Num+"), mods, key));
                        CHECK(mods == QStringList({QStringLiteral("CTRL")}) && key == QStringLiteral("NUMPLUS"));

                        CHECK(normalizeHotkeyTokens(QStringLiteral("Num+1"), mods, key));
                        CHECK(mods.isEmpty() && key == QStringLiteral("NUM1"));

                        CHECK(normalizeHotkeyTokens(QStringLiteral("Ctrl+Shift+Num+2"), mods, key));
                        CHECK(mods == QStringList({QStringLiteral("CTRL"), QStringLiteral("SHIFT")}) &&
                              key == QStringLiteral("NUM2"));

                        CHECK(normalizeHotkeyTokens(QStringLiteral("Ctrl++"), mods, key));
                        CHECK(mods == QStringList({QStringLiteral("CTRL")}) && key == QStringLiteral("+"));

                        CHECK(normalizeHotkeyTokens(QStringLiteral("+"), mods, key));
                        CHECK(mods.isEmpty() && key == QStringLiteral("+"));
                    }

                    // H7: OcrEngine::computeOcrScaledSize + Windows >2600px WinRT OCR downscale & word bound remap
                    {
                        const QSize s4k = OcrEngine::computeOcrScaledSize(QSize(3840, 2160), 2600);
                        CHECK(s4k.width() == 2600 && s4k.height() == 1463);

                        const QSize sUltra = OcrEngine::computeOcrScaledSize(QSize(5120, 1440), 2600);
                        CHECK(sUltra.width() == 2600 && sUltra.height() == 731);

                        const QSize sTall = OcrEngine::computeOcrScaledSize(QSize(1440, 3840), 2600);
                        CHECK(sTall.height() == 2600 && sTall.width() == 975);

                        const QSize sSmall = OcrEngine::computeOcrScaledSize(QSize(1920, 1080), 2600);
                        CHECK(sSmall == QSize(1920, 1080));

#if defined(Q_OS_WIN)
                        if (!OcrEngine::availableLanguages().isEmpty()) {
                            // Render crisp GDI text onto a 3000x360 (>2600px) image without needing QGuiApplication
                            const int imgW = 3000;
                            const int imgH = 360;
                            BITMAPINFO bmi{};
                            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                            bmi.bmiHeader.biWidth = imgW;
                            bmi.bmiHeader.biHeight = -imgH; // top-down
                            bmi.bmiHeader.biPlanes = 1;
                            bmi.bmiHeader.biBitCount = 32;
                            bmi.bmiHeader.biCompression = BI_RGB;
                            void* bits = nullptr;
                            HDC hdc = CreateCompatibleDC(nullptr);
                            HBITMAP hbmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
                            CHECK(hdc != nullptr && hbmp != nullptr && bits != nullptr);
                            HGDIOBJ oldBmp = SelectObject(hdc, hbmp);
                            RECT rc{0, 0, imgW, imgH};
                            FillRect(hdc, &rc, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
                            HFONT hfont = CreateFontW(120, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                                                      DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                                      ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Arial");
                            HGDIOBJ oldFont = SelectObject(hdc, hfont);
                            SetTextColor(hdc, RGB(0, 0, 0));
                            SetBkMode(hdc, TRANSPARENT);
                            RECT textRc{200, 100, imgW - 200, imgH - 60};
                            DrawTextW(hdc, L"HELLO WORLD 2026", -1, &textRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                            GdiFlush();
                            QImage bigImg(imgW, imgH, QImage::Format_ARGB32);
                            for (int y = 0; y < imgH; ++y) {
                                const auto* srcRow = static_cast<const quint32*>(bits) + static_cast<size_t>(y) * imgW;
                                auto* dstRow = reinterpret_cast<quint32*>(bigImg.scanLine(y));
                                for (int x = 0; x < imgW; ++x) dstRow[x] = srcRow[x] | 0xFF000000u;
                            }
                            SelectObject(hdc, oldFont);
                            DeleteObject(hfont);
                            SelectObject(hdc, oldBmp);
                            DeleteObject(hbmp);
                            DeleteDC(hdc);

                            int ocrPumps = 0;
                            const auto ocrRes = OcrEngine::recognizeImage(bigImg, {}, [&] {
                                ++ocrPumps;
                                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
                                return true;
                            });
                            CHECK(ocrRes.ok);
                            CHECK(!ocrRes.fullText.trimmed().isEmpty());
                            CHECK(!ocrRes.words.isEmpty());
                            for (const auto& w : ocrRes.words) {
                                CHECK(w.bounds.isValid());
                                CHECK(bigImg.rect().contains(w.bounds.center()));
                            }
                        }
#endif
                    }

                    // H6 & M-19: UiAutomation::controlTypeIdFromName + MTA findElement with pumpEvents
                    {
                        CHECK(UiAutomation::controlTypeIdFromName(QStringLiteral("Button")) == 50000);
                        CHECK(UiAutomation::controlTypeIdFromName(QStringLiteral("50000")) == 50000);
                        CHECK(UiAutomation::controlTypeIdFromName(QStringLiteral("ControlType_50000")) == 50000);
                        CHECK(UiAutomation::controlTypeIdFromName(QStringLiteral("NotARealControlType")) == 0);
#if defined(Q_OS_WIN)
                        QString uiaErr;
                        int uiaPumps = 0;
                        const auto el = UiAutomation::findElement(
                            QStringLiteral("__openamk_nonexistent_window_title__"),
                            QStringLiteral("__no_such_btn__"),
                            {},
                            QStringLiteral("50000"),
                            &uiaErr,
                            [&] {
                                ++uiaPumps;
                                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
                                return true;
                            });
                        CHECK(!el.valid);
#endif
                    }

                    // H11 / M-2: MouseClickerWorker concurrent start/stop stress test on dry-run backend
                    {
                        MouseClickerWorker worker(createDryRunPlatform());
                        MouseClickerConfig cfg;
                        cfg.intervalMs = 5;
                        cfg.clickCount = 0;
                        cfg.startDelaySeconds = 0;
                        for (int cycle = 0; cycle < 10; ++cycle) {
                            worker.start(cfg);
                            QThread::msleep(12);
                            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
                            worker.stop();
                            CHECK(!worker.isRunning());
                        }
                    }
                }

                // 17. Wave 3 regression tests (H17, H18, M-22)
                {
                    // H17: SchedulerService setTasks preserves runCount & lastRun, 5-min catch-up, launchHandler confirmation
                    {
                        const QDateTime now = QDateTime::currentDateTime();
                        ScheduledTask catchup;
                        catchup.id = QStringLiteral("sch-catchup");
                        catchup.scriptPath = QStringLiteral("demo.oamk");
                        catchup.recurrence = QStringLiteral("once");
                        catchup.startDate = now.addSecs(-120).date();
                        catchup.triggerTime = now.addSecs(-120).time();
                        CHECK(SchedulerService::isDue(catchup, now));
                        catchup.startDate = now.addSecs(-600).date();
                        catchup.triggerTime = now.addSecs(-600).time();
                        CHECK(!SchedulerService::isDue(catchup, now));

                        SchedulerService sched;
                        ScheduledTask t;
                        t.id = QStringLiteral("sch-launch");
                        t.scriptPath = QStringLiteral("run.oamk");
                        t.recurrence = QStringLiteral("once");
                        t.startDate = now.addSecs(-60).date();
                        t.triggerTime = now.addSecs(-60).time();
                        bool allowLaunch = false;
                        int triggeredCount = 0;
                        sched.launchHandler = [&](const ScheduledTask&) { return allowLaunch; };
                        QObject::connect(&sched, &SchedulerService::taskTriggered, [&](const ScheduledTask&) {
                            ++triggeredCount;
                        });
                        sched.setTasks({t});
                        QMetaObject::invokeMethod(&sched, "checkTasks", Qt::DirectConnection);
                        CHECK(triggeredCount == 0);
                        CHECK(sched.tasks().first().runCount == 0);
                        CHECK(!sched.tasks().first().lastRun.isValid());

                        allowLaunch = true;
                        QMetaObject::invokeMethod(&sched, "checkTasks", Qt::DirectConnection);
                        CHECK(triggeredCount == 1);
                        CHECK(sched.tasks().first().runCount == 1);
                        CHECK(sched.tasks().first().lastRun.isValid());

                        // setTasks with fresh copy (runCount=0, invalid lastRun) preserves tracked runCount & lastRun
                        ScheduledTask refreshed = t;
                        refreshed.runCount = 0;
                        refreshed.lastRun = QDateTime();
                        sched.setTasks({refreshed});
                        CHECK(sched.tasks().first().runCount == 1);
                        CHECK(sched.tasks().first().lastRun.isValid());
                    }

                    // H18: TriggerService dynamic window title transition + newly-created watched directory
                    {
                        TriggerService ts;
                        QVector<WindowInfo> mockWindows;
                        WindowInfo win;
                        win.handle = 0x1234;
                        win.title = QStringLiteral("Loading...");
                        mockWindows.append(win);
                        ts.listWindows = [&] { return mockWindows; };

                        EventTrigger wt;
                        wt.id = QStringLiteral("tr-win");
                        wt.kind = QStringLiteral("window");
                        wt.target = QStringLiteral("Invoice Ready");
                        wt.cooldownSec = 0;
                        wt.scriptPath = QStringLiteral("win.oamk");

                        int winFired = 0;
                        QObject::connect(&ts, &TriggerService::triggerFired, [&](const EventTrigger& tr) {
                            if (tr.id == wt.id) ++winFired;
                        });
                        ts.setTriggers({wt});
                        ts.start();
                        QMetaObject::invokeMethod(&ts, "pollTriggers", Qt::DirectConnection);
                        CHECK(winFired == 0);
                        // Same window handle changes title from non-matching to matching -> must fire
                        mockWindows[0].title = QStringLiteral("App - Invoice Ready");
                        QMetaObject::invokeMethod(&ts, "pollTriggers", Qt::DirectConnection);
                        CHECK(winFired == 1);
                        // Repeated poll with same matching title must not re-fire
                        QMetaObject::invokeMethod(&ts, "pollTriggers", Qt::DirectConnection);
                        CHECK(winFired == 1);
                        ts.stop();

                        // Newly-created watched directory gets added to QFileSystemWatcher in onFileOrDirChanged
                        const QString watchParent = tmp.path() + QStringLiteral("/tr_parent");
                        const QString watchSub = watchParent + QStringLiteral("/new_dir");
                        CHECK(QDir().mkpath(watchParent));
                        EventTrigger dt;
                        dt.id = QStringLiteral("tr-dir");
                        dt.kind = QStringLiteral("file");
                        dt.target = watchSub;
                        dt.cooldownSec = 0;
                        dt.scriptPath = QStringLiteral("dir.oamk");
                        int dirFired = 0;
                        TriggerService dts;
                        QObject::connect(&dts, &TriggerService::triggerFired, [&](const EventTrigger& tr) {
                            if (tr.id == dt.id) ++dirFired;
                        });
                        dts.setTriggers({dt});
                        dts.start();
                        CHECK(QDir().mkpath(watchSub));
                        QMetaObject::invokeMethod(&dts, "onFileOrDirChanged", Qt::DirectConnection, Q_ARG(QString, watchParent));
                        CHECK(dirFired == 1);
                        // Now create a file inside newly-created watchSub and verify watcher notifies
                        {
                            QFile nf(watchSub + QStringLiteral("/added.txt"));
                            CHECK(nf.open(QIODevice::WriteOnly));
                            nf.write("hi");
                        }
                        for (int i = 0; i < 40 && dirFired < 2; ++i) {
                            QCoreApplication::processEvents(QEventLoop::AllEvents, 15);
                            QThread::msleep(10);
                        }
                        CHECK(dirFired >= 2);
                        dts.stop();
                    }

                    // M-22: escapeDesktopExecArg & ScriptIO::renameVariable on ActionType::Alias
                    {
                        const QString esc = escapeDesktopExecArg(QStringLiteral("/opt/$APP/100% \"a\" `b` \\c"));
                        CHECK(esc.contains(QStringLiteral("\\\\$APP")));
                        CHECK(esc.contains(QStringLiteral("100%%")));
                        CHECK(esc.contains(QStringLiteral("\\\\\"a\\\\\"")));
                        CHECK(esc.contains(QStringLiteral("\\\\`b\\\\`")));
                        CHECK(esc.contains(QStringLiteral("\\\\\\\\c")));

                        Script aliasScript = script({
                            act(A::Alias, {{"name", "oldVar"}, {"value", "42"}}),
                            act(A::SetVariable, {{"var", "out"}, {"value", "${oldVar}"}})
                        });
                        const int renamed = ScriptIO::renameVariable(aliasScript, QStringLiteral("oldVar"), QStringLiteral("newVar"));
                        CHECK(renamed >= 2);
                        CHECK(aliasScript.actions.at(0).params.value("name").toString() == QStringLiteral("newVar"));
                        CHECK(aliasScript.actions.at(1).params.value("value").toString() == QStringLiteral("${newVar}"));
                    }
                }

                // 18. Wave 4 regression tests (M-7 9-language T() coverage, PlayOptions::normalize, L3, L4)
                {
                    // PlayOptions::normalize() & effectiveDurationSeconds()
                    {
                        PlayOptions po;
                        po.repeatMode = 0;
                        po.repeatCount = 5;
                        po.repeatMinutes = 10;
                        po.normalize();
                        CHECK(po.repeatCount == 1 && po.effectiveDurationSeconds() == 0);

                        PlayOptions poTime;
                        poTime.repeatMode = 2;
                        poTime.repeatTimeValue = 2;
                        poTime.repeatTimeUnit = 1; // min
                        poTime.normalize();
                        CHECK(poTime.effectiveDurationSeconds() == 120);

                        PlayOptions poSec;
                        poSec.repeatMode = 2;
                        poSec.repeatSeconds = 45;
                        poSec.repeatTimeValue = 45;
                        poSec.repeatTimeUnit = 0; // sec
                        poSec.normalize();
                        CHECK(poSec.effectiveDurationSeconds() == 45);
                    }

                    // L3: ArrayGet & Array_GetSize do not auto-vivify missing arrays
                    {
                        ScriptEngine arrEng(createDryRunPlatform());
                        const auto r1 = arrEng.executeSync(script({
                            act(A::ArrayGet, {{"name", "ghostArr"}, {"index", "0"}, {"var", "v"}})
                        }));
                        CHECK(!r1.success && !arrEng.arrays().contains(QStringLiteral("ghostArr")));

                        const auto r2 = arrEng.executeSync(script({
                            act(A::Array_GetSize, {{"name", "ghostArr2"}, {"var", "sz"}})
                        }));
                        CHECK(r2.success && r2.finalVariables.value("sz") == "0");
                        CHECK(!arrEng.arrays().contains(QStringLiteral("ghostArr2")));
                    }

                    // L4: Meaningful ActionCategory & parameter summaries for DataActions.inc
                    {
                        CHECK(actionCategoryFor(A::Database_Execute) == ActionCategory::Variables);
                        CHECK(actionCategoryFor(A::LoadImage) == ActionCategory::File);
                        CHECK(actionCategoryFor(A::TaskKill) == ActionCategory::Window);
                        const Action dbAct = act(A::Database_Execute, {{"sql", "SELECT 1"}, {"var", "out"}});
                        const QString desc = dbAct.formatDescription();
                        CHECK(desc.contains(QStringLiteral("SELECT 1")));
                    }

                    // M-7: Automated 100% 9-language T("...") coverage check across src/
#ifdef OPENAMK_SOURCE_DIR
                    {
                        const QString srcRoot = QStringLiteral(OPENAMK_SOURCE_DIR) + QStringLiteral("/src");
                        if (QDir(srcRoot).exists()) {
                            QSet<QString> enKeys;
                            QDirIterator it(srcRoot, {QStringLiteral("*.cpp"), QStringLiteral("*.hpp"), QStringLiteral("*.mm")},
                                            QDir::Files, QDirIterator::Subdirectories);
                            while (it.hasNext()) {
                                const QString filePath = it.next();
                                if (filePath.endsWith(QStringLiteral("LocalizationExtra.cpp"))) continue;
                                QFile f(filePath);
                                if (!f.open(QIODevice::ReadOnly)) continue;
                                const QString src = QString::fromUtf8(f.readAll());
                                const qsizetype n = src.size();
                                for (qsizetype i = 0; i + 3 < n; ++i) {
                                    if (src.at(i) != QLatin1Char('T') || src.at(i + 1) != QLatin1Char('(')) continue;
                                    if (i > 0 && (src.at(i - 1).isLetterOrNumber() || src.at(i - 1) == QLatin1Char('_'))) continue;
                                    qsizetype p = i + 2;
                                    while (p < n && src.at(p).isSpace()) ++p;
                                    if (p >= n || src.at(p) != QLatin1Char('"')) continue;
                                    QString decoded;
                                    bool ok = false;
                                    while (p < n && src.at(p) == QLatin1Char('"')) {
                                        ++p;
                                        while (p < n && src.at(p) != QLatin1Char('"')) {
                                            if (src.at(p) == QLatin1Char('\\') && p + 1 < n) {
                                                const QChar esc = src.at(++p);
                                                if (esc == QLatin1Char('n')) decoded.append(QLatin1Char('\n'));
                                                else if (esc == QLatin1Char('t')) decoded.append(QLatin1Char('\t'));
                                                else if (esc == QLatin1Char('r')) decoded.append(QLatin1Char('\r'));
                                                else if (esc == QLatin1Char('\\')) decoded.append(QLatin1Char('\\'));
                                                else if (esc == QLatin1Char('"')) decoded.append(QLatin1Char('"'));
                                                else { decoded.append(QLatin1Char('\\')); decoded.append(esc); }
                                            } else {
                                                decoded.append(src.at(p));
                                            }
                                            ++p;
                                        }
                                        if (p < n && src.at(p) == QLatin1Char('"')) {
                                            ok = true;
                                            ++p;
                                        } else {
                                            ok = false;
                                            break;
                                        }
                                        while (p < n && src.at(p).isSpace()) ++p;
                                    }
                                    if (ok && p < n && src.at(p) == QLatin1Char(',') && !decoded.isEmpty()) {
                                        enKeys.insert(decoded);
                                    }
                                }
                            }
                            CHECK(enKeys.size() > 500);
                            const Language extraLangs[] = {
                                Language::Fr, Language::Es, Language::It,
                                Language::Hi, Language::Ja, Language::Zh
                            };
                            int missingCount = 0;
                            for (const QString& en : std::as_const(enKeys)) {
                                const QByteArray utf8 = en.toUtf8();
                                for (const Language lang : extraLangs) {
                                    if (!detail::lookupExtraInline(utf8.constData(), lang)) {
                                        ++missingCount;
                                        if (missingCount <= 10) {
                                            std::cerr << "Missing T() localization for lang=" << int(lang)
                                                      << " key=\"" << utf8.constData() << "\"\n";
                                        }
                                    }
                                }
                            }
                            CHECK(missingCount == 0);
                        }
                    }
#endif
                }
            }
        }
    }
    std::cout << checks << " checks, " << failed << " failures." << std::endl;
    if (failed) return 1;
    return 0;
}

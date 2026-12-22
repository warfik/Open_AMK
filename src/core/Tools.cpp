#include "core/Tools.hpp"
#include "core/Localization.hpp"

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QThread>
#include <algorithm>
#include <limits>
#include <utility>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace openamk {

namespace {
constexpr int kMaxRecentFiles = 10;
}

AppOptions AppSettingsStore::load() {
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    AppOptions o;
    o.shortIndex = s.value("general/shortIndex",false).toBool();
    o.showStatusWindow = s.value(QStringLiteral("general/showStatusWindow"), true).toBool();
    o.enableLog = s.value(QStringLiteral("general/enableLog"), true).toBool();
    o.defaultDelayMs = s.value(QStringLiteral("general/defaultDelayMs"), 1000).toInt();
    o.autoLoadLastFile = s.value(QStringLiteral("general/autoLoadLastFile"), false).toBool();
    o.checkUpdatesOnStartup = s.value(QStringLiteral("general/checkUpdatesOnStartup"), true).toBool();
    o.lastFilePath = s.value(QStringLiteral("general/lastFilePath")).toString();
    const QString langRaw = s.value(QStringLiteral("general/language")).toString().trimmed().toLower();
    o.language = (langRaw.isEmpty() || langRaw == QStringLiteral("system") || langRaw == QStringLiteral("auto"))
        ? Localization::detectSystemLanguage()
        : languageFromCode(langRaw);
    o.recentFiles = s.value(QStringLiteral("general/recentFiles")).toStringList();

    o.hotkeys.startPlay = s.value(QStringLiteral("hotkeys/startPlay"), QStringLiteral("Num+1")).toString();
    o.hotkeys.stopPlay = s.value(QStringLiteral("hotkeys/stopPlay"), QStringLiteral("Num+2")).toString();
    o.hotkeys.pausePlay = s.value(QStringLiteral("hotkeys/pausePlay"), QStringLiteral("Num+3")).toString();
    o.hotkeys.recordToggle = s.value(QStringLiteral("hotkeys/recordToggle"), QStringLiteral("Alt+F1")).toString();
    o.hotkeys.cutPicture = s.value(QStringLiteral("hotkeys/cutPicture"), QStringLiteral("Shift+F11")).toString();
    o.hotkeys.emergencyStop = s.value(QStringLiteral("hotkeys/emergencyStop"), QStringLiteral("Esc")).toString();

    o.record.spyMode = s.value(QStringLiteral("record/spyMode"), false).toBool();
    o.record.recordMouseMove = s.value(QStringLiteral("record/recordMouseMove"), true).toBool();
    o.record.recordMouseClick = s.value(QStringLiteral("record/recordMouseClick"), true).toBool();
    o.record.recordKeyboard = s.value(QStringLiteral("record/recordKeyboard"), true).toBool();
    o.record.startDelaySeconds = s.value(QStringLiteral("record/startDelaySeconds"), 0).toInt();
    o.record.optimizeDistancePx = s.value(QStringLiteral("record/optimizeDistancePx"), 5).toInt();
    o.record.optimizeMinDelayMs = s.value(QStringLiteral("record/optimizeMinDelayMs"), 15).toInt();
    o.record.mergeConsecutiveMoves = s.value(QStringLiteral("record/mergeConsecutiveMoves"), true).toBool();
    o.record.spyAutoSave = s.value(QStringLiteral("record/spyAutoSave"), false).toBool();
    return o;
}

void AppSettingsStore::save(const AppOptions& o) {
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    s.setValue("general/shortIndex",o.shortIndex);
    s.setValue(QStringLiteral("general/showStatusWindow"), o.showStatusWindow);
    s.setValue(QStringLiteral("general/enableLog"), o.enableLog);
    s.setValue(QStringLiteral("general/defaultDelayMs"), o.defaultDelayMs);
    s.setValue(QStringLiteral("general/autoLoadLastFile"), o.autoLoadLastFile);
    s.setValue(QStringLiteral("general/checkUpdatesOnStartup"), o.checkUpdatesOnStartup);
    s.setValue(QStringLiteral("general/lastFilePath"), o.lastFilePath);
    s.setValue(QStringLiteral("general/language"),
               Localization::instance().usesSystemLanguage() ? QStringLiteral("system") : languageCode(o.language));
    s.setValue(QStringLiteral("general/recentFiles"), o.recentFiles);

    s.setValue(QStringLiteral("hotkeys/startPlay"), o.hotkeys.startPlay);
    s.setValue(QStringLiteral("hotkeys/stopPlay"), o.hotkeys.stopPlay);
    s.setValue(QStringLiteral("hotkeys/pausePlay"), o.hotkeys.pausePlay);
    s.setValue(QStringLiteral("hotkeys/recordToggle"), o.hotkeys.recordToggle);
    s.setValue(QStringLiteral("hotkeys/cutPicture"), o.hotkeys.cutPicture);
    s.setValue(QStringLiteral("hotkeys/emergencyStop"), o.hotkeys.emergencyStop);

    s.setValue(QStringLiteral("record/spyMode"), o.record.spyMode);
    s.setValue(QStringLiteral("record/recordMouseMove"), o.record.recordMouseMove);
    s.setValue(QStringLiteral("record/recordMouseClick"), o.record.recordMouseClick);
    s.setValue(QStringLiteral("record/recordKeyboard"), o.record.recordKeyboard);
    s.setValue(QStringLiteral("record/startDelaySeconds"), o.record.startDelaySeconds);
    s.setValue(QStringLiteral("record/optimizeDistancePx"), o.record.optimizeDistancePx);
    s.setValue(QStringLiteral("record/optimizeMinDelayMs"), o.record.optimizeMinDelayMs);
    s.setValue(QStringLiteral("record/mergeConsecutiveMoves"), o.record.mergeConsecutiveMoves);
    s.setValue(QStringLiteral("record/spyAutoSave"), o.record.spyAutoSave);
    s.sync();
}

void AppSettingsStore::addRecentFile(const QString& path) {
    if (path.trimmed().isEmpty()) return;
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    QStringList list = s.value(QStringLiteral("general/recentFiles")).toStringList();
    list.removeAll(path);
    list.prepend(path);
    while (list.size() > kMaxRecentFiles) list.removeLast();
    s.setValue(QStringLiteral("general/recentFiles"), list);
    s.setValue(QStringLiteral("general/lastFilePath"), path);
    s.sync();
}

QVector<HotkeyBinding> AppSettingsStore::loadHotkeyBindings() {
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    const QByteArray raw = s.value(QStringLiteral("tools/autoHotkeys")).toByteArray();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    QVector<HotkeyBinding> out;
    if (!doc.isArray()) return out;
    for (const auto& v : doc.array()) {
        if (!v.isObject()) continue;
        const auto o = v.toObject();
        HotkeyBinding b;
        b.id = o.value("id").toString(b.id);
        b.hotkey = o.value("hotkey").toString();
        b.scriptPath = o.value("scriptPath").toString();
        b.enabled = o.value("enabled").toBool(true);
        b.description = o.value("description").toString();
        out.append(b);
    }
    return out;
}

void AppSettingsStore::saveHotkeyBindings(const QVector<HotkeyBinding>& list) {
    QJsonArray arr;
    for (const auto& b : list) {
        QJsonObject o;
        o.insert("id", b.id);
        o.insert("hotkey", b.hotkey);
        o.insert("scriptPath", b.scriptPath);
        o.insert("enabled", b.enabled);
        o.insert("description", b.description);
        arr.append(o);
    }
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    s.setValue(QStringLiteral("tools/autoHotkeys"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
    s.sync();
}

QVector<ScheduledTask> AppSettingsStore::loadScheduledTasks() {
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    const QByteArray raw = s.value(QStringLiteral("tools/scheduledTasks")).toByteArray();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    QVector<ScheduledTask> out;
    if (!doc.isArray()) return out;
    for (const auto& v : doc.array()) {
        if (!v.isObject()) continue;
        const auto o = v.toObject();
        ScheduledTask t;
        t.id = o.value("id").toString(t.id);
        t.name = o.value("name").toString();
        t.scriptPath = o.value("scriptPath").toString();
        t.triggerTime = QTime::fromString(o.value("time").toString(QStringLiteral("09:00")), QStringLiteral("HH:mm"));
        t.daysMask = o.value("daysMask").toInt(0x7F);
        t.startDate=QDate::fromString(o.value("startDate").toString(),Qt::ISODate);
        t.recurrence=o.value("recurrence").toString("weekdays");
        t.runLimit=qMax(0,o.value("runLimit").toInt());
        t.runCount=qMax(0,o.value("runCount").toInt());
        t.repeatMinutes = o.value("repeatMinutes").toInt(0);
        t.enabled = o.value("enabled").toBool(true);
        t.lastRun = QDateTime::fromString(o.value("lastRun").toString(), Qt::ISODate);
        out.append(t);
    }
    return out;
}

void AppSettingsStore::saveScheduledTasks(const QVector<ScheduledTask>& list) {
    QJsonArray arr;
    for (const auto& t : list) {
        QJsonObject o;
        o.insert("id", t.id);
        o.insert("name", t.name);
        o.insert("scriptPath", t.scriptPath);
        o.insert("time", t.triggerTime.toString(QStringLiteral("HH:mm")));
        o.insert("daysMask", t.daysMask);
        o.insert("repeatMinutes", t.repeatMinutes);
        o.insert("startDate",t.startDate.toString(Qt::ISODate));
        o.insert("recurrence",t.recurrence);
        o.insert("runLimit",t.runLimit);
        o.insert("runCount",t.runCount);
        o.insert("enabled", t.enabled);
        if (t.lastRun.isValid()) o.insert("lastRun", t.lastRun.toString(Qt::ISODate));
        arr.append(o);
    }
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    s.setValue(QStringLiteral("tools/scheduledTasks"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
    s.sync();
}

namespace {

// Build labels on the GUI thread. Background workers only use immutable copies.
struct RunText {
    QString countdown = T("Starting in %1 s", "Старт через %1 с", "Start in %1 s");
    QString count = T("Actions performed: %1", "Выполнено действий: %1", "Ausgeführte Aktionen: %1");
    QString holding = T("Holding %1", "Удерживается %1", "%1 wird gehalten");
    QString failed = T("Input failed. Completed: %1", "Ошибка ввода. Выполнено: %1", "Eingabe fehlgeschlagen. Ausgeführt: %1");
    QString done = T("Stopped. Completed: %1", "Остановлено. Выполнено: %1", "Gestoppt. Ausgeführt: %1");
};

// Poll stop within 20 ms, even during long countdowns and intervals.
void waitForStop(const std::atomic<bool>& stop, const QElapsedTimer& clock, qint64 deadline) {
    while (!stop.load()) {
        const auto remaining = deadline - clock.elapsed();
        if (remaining <= 0) break;
        QThread::msleep(static_cast<unsigned long>(std::min<qint64>(20, remaining)));
    }
}

template<class Notify, class Act>
int repeatInput(const std::atomic<bool>& stop, const RunText& text,
                 int delaySeconds, int durationSeconds, int count, int intervalMs,
                 Notify notify, Act act) {
    QElapsedTimer clock;
    clock.start();
    for (int sec = 0; sec < delaySeconds && !stop.load(); ++sec) {
        notify(text.countdown.arg(delaySeconds - sec));
        waitForStop(stop, clock, 1000LL * (sec + 1));
    }

    clock.restart();
    const qint64 deadline = durationSeconds > 0 ? 1000LL * durationSeconds
                                                : std::numeric_limits<qint64>::max();
    int done = 0;
    while (!stop.load() && clock.elapsed() < deadline) {
        const qint64 next = clock.elapsed() + intervalMs;
        if (!act(clock, deadline)) {
            notify(text.failed.arg(done));
            return done;
        }
        ++done;
        if ((count > 0 && done >= count) || done == std::numeric_limits<int>::max()) break;
        if (done == 1 || done % 5 == 0) notify(text.count.arg(done));
        waitForStop(stop, clock, std::min(next, deadline));
    }
    notify(text.done.arg(done));
    return done;
}
} // namespace

MouseClickerWorker::MouseClickerWorker(PlatformBackend platform, QObject* parent)
    : QObject(parent), m_platform(std::move(platform)) {}

MouseClickerWorker::~MouseClickerWorker() {
    stop();
}

void MouseClickerWorker::start(const MouseClickerConfig& cfg) {
    stop();
    m_stop.store(false);
    m_running.store(true);
    m_thread = std::thread([this, cfg, text = RunText{}]() {
        const int clicks = repeatInput(m_stop, text, cfg.startDelaySeconds, cfg.durationSeconds, cfg.clickCount,
                    std::max(5, cfg.intervalMs),
                    [this](const QString& s) { emit statusUpdated(s); },
                    [&](const QElapsedTimer&, qint64) {
            auto& in = m_platform.input;
            if (!in) return false;
            if (cfg.useFixedPosition && !in->moveMouse(cfg.fixedPos.x(), cfg.fixedPos.y())) return false;
            return in->mouseClick(cfg.button, cfg.doubleClick);
        });
        m_running.store(false);
        emit finished(clicks);
    });
}

void MouseClickerWorker::stop() {
    m_stop.store(true);
    if (m_thread.joinable()) m_thread.join();
    m_running.store(false);
}

KeyPresserWorker::KeyPresserWorker(PlatformBackend platform, QObject* parent)
    : QObject(parent), m_platform(std::move(platform)) {}

KeyPresserWorker::~KeyPresserWorker() {
    stop();
}

void KeyPresserWorker::start(const KeyPresserConfig& cfg) {
    stop();
    m_stop.store(false);
    m_running.store(true);
    m_thread = std::thread([this, cfg, text = RunText{}]() {
        const int presses = repeatInput(m_stop, text, cfg.startDelaySeconds, cfg.durationSeconds,
                    cfg.holdDown ? 1 : cfg.pressCount, std::max(10, cfg.intervalMs),
                    [this](const QString& s) { emit statusUpdated(s); },
                    [&](const QElapsedTimer& clock, qint64 deadline) {
            auto& in = m_platform.input;
            if (!in) return false;
            if (!cfg.holdDown) {
                return in->keyPress(cfg.keyName, cfg.alt, cfg.ctrl, cfg.shift);
            }

            // Always release the keys we pressed, including partial chords on failure.
            QStringList keys;
            if (cfg.ctrl) keys << QStringLiteral("Ctrl");
            if (cfg.alt) keys << QStringLiteral("Alt");
            if (cfg.shift) keys << QStringLiteral("Shift");
            keys << cfg.keyName;
            qsizetype held = 0;
            while (held < keys.size() && in->keyDown(keys.at(held))) ++held;
            bool ok = held == keys.size();
            if (ok) {
                emit statusUpdated(text.holding.arg(keys.join(QLatin1Char('+'))));
                waitForStop(m_stop, clock, deadline);
            }
            while (held > 0) ok = in->keyUp(keys.at(--held)) && ok;
            return ok;
        });
        m_running.store(false);
        emit finished(presses);
    });
}

void KeyPresserWorker::stop() {
    m_stop.store(true);
    if (m_thread.joinable()) m_thread.join();
    m_running.store(false);
}

SchedulerService::SchedulerService(QObject* parent) : QObject(parent) {
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &SchedulerService::checkTasks);
}

void SchedulerService::setTasks(const QVector<ScheduledTask>& tasks) {
    QHash<QString, QDateTime> previousRuns;
    for (const auto& task : std::as_const(m_tasks)) previousRuns.insert(task.id, task.lastRun);
    m_tasks = tasks;
    for (auto& task : m_tasks) {
        const auto previous = previousRuns.value(task.id);
        if (previous.isValid() && (!task.lastRun.isValid() || previous > task.lastRun)) {
            task.lastRun = previous;
        }
    }
}

void SchedulerService::start() {
    m_timer.start();
}

void SchedulerService::stop() {
    m_timer.stop();
}

bool SchedulerService::isDue(const ScheduledTask& task,const QDateTime& now,qint64 idleMs){
    if(!task.enabled || !task.triggerTime.isValid() || task.scriptPath.isEmpty() || !now.isValid())return false;
    if(task.runLimit>0 && task.runCount>=task.runLimit)return false;
    const auto start=task.startDate,today=now.date();
    const auto mode=task.recurrence;
    if((!start.isValid() && mode!="weekdays") || (start.isValid() && today<start))return false;
    const auto minutes=[](QTime time){return time.hour()*60+time.minute();};
    const int offset=minutes(now.time())-minutes(task.triggerTime);
    if(task.lastRun.date()==today && minutes(task.lastRun.time())==minutes(now.time()))return false;
    if(mode=="weekdays"){
        if(!(task.daysMask & (1<<(today.dayOfWeek()-1))))return false;
        return offset==0 || (offset>0 && task.repeatMinutes>0 && offset%task.repeatMinutes==0);
    }
    const auto days=start.daysTo(today);
    const qint64 elapsed=days*1440+offset;
    if(elapsed<0)return false;
    if(mode=="custom")return task.repeatMinutes>0 && elapsed%task.repeatMinutes==0;
    if(mode=="idle"){
        if(task.repeatMinutes<1 || idleMs<qint64(task.repeatMinutes)*60000)return false;
        return !task.lastRun.isValid() || task.lastRun<now.addMSecs(-idleMs);
    }
    if(offset)return false;
    if(mode=="once")return days==0 && task.runCount==0;
    if(mode=="day")return true;
    if(mode=="week")return days%7==0;
    if(mode=="month")return today.day()==qMin(start.day(),today.daysInMonth());
    return false;
}
void SchedulerService::checkTasks() {
    if(canStart && !canStart())return;
    const auto now=QDateTime::currentDateTime();
    qint64 idleMs=-1;
#ifdef Q_OS_WIN
    LASTINPUTINFO info{sizeof(LASTINPUTINFO),0};
    if(GetLastInputInfo(&info))idleMs=DWORD(GetTickCount()-info.dwTime);
#endif
    QVector<ScheduledTask> due;
    for(auto& task:m_tasks){
        if(!isDue(task,now,idleMs))continue;
        task.lastRun=now;
        if(task.runCount<INT_MAX)++task.runCount;
        due.append(task);
        if(canStart)break; // Single-player GUI. Re-evaluate the others on the next timer tick.
    }
    // A connected slot can replace the task list, so finish the scan first.
    for (const auto& task : std::as_const(due)) emit taskTriggered(task);
}

} // namespace openamk

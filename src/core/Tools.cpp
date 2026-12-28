#include "core/Tools.hpp"
#include "core/Localization.hpp"
#include "core/Updater.hpp"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>
#include <algorithm>
#include <limits>
#include <utility>
#ifdef Q_OS_WIN
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <CoreGraphics/CoreGraphics.h>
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
    const int themeInt = std::clamp(s.value(QStringLiteral("general/theme"), 0).toInt(), 0, 2);
    o.theme = static_cast<UiTheme>(themeInt);
    o.minimizeToTray = s.value(QStringLiteral("general/minimizeToTray"), false).toBool();
    o.autoStart = s.value(QStringLiteral("general/autoStart"), false).toBool();
    o.showVisualOverlay = s.value(QStringLiteral("general/showVisualOverlay"), false).toBool();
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
    s.setValue(QStringLiteral("general/theme"), static_cast<int>(o.theme));
    s.setValue(QStringLiteral("general/minimizeToTray"), o.minimizeToTray);
    s.setValue(QStringLiteral("general/autoStart"), o.autoStart);
    s.setValue(QStringLiteral("general/showVisualOverlay"), o.showVisualOverlay);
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

bool AppSettingsStore::setAutoStart(bool enabled, QString* errorOut) {
    QString exePath = portableLauncherPath();
    if (exePath.isEmpty()) exePath = QCoreApplication::applicationFilePath();
    exePath = QDir::toNativeSeparators(exePath);
#if defined(Q_OS_WIN)
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                  QSettings::NativeFormat);
    if (enabled) {
        reg.setValue(QStringLiteral("OpenAMK"), QStringLiteral("\"%1\" --minimized").arg(exePath));
    } else {
        reg.remove(QStringLiteral("OpenAMK"));
    }
    reg.sync();
    if (reg.status() != QSettings::NoError) {
        if (errorOut) *errorOut = QStringLiteral("Failed to update Windows startup registry key");
        return false;
    }
    return true;
#elif defined(Q_OS_MACOS)
    const QString agentsDir = QDir::homePath() + QStringLiteral("/Library/LaunchAgents");
    const QString plistPath = agentsDir + QStringLiteral("/org.openamk.automation.plist");
    if (!enabled) {
        if (QFile::exists(plistPath) && !QFile::remove(plistPath)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to remove LaunchAgent plist");
            return false;
        }
        return true;
    }
    if (!QDir().mkpath(agentsDir)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot create LaunchAgents directory");
        return false;
    }
    const QString plist = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<dict>\n"
        "  <key>Label</key><string>org.openamk.automation</string>\n"
        "  <key>ProgramArguments</key>\n"
        "  <array>\n"
        "    <string>%1</string>\n"
        "    <string>--minimized</string>\n"
        "  </array>\n"
        "  <key>RunAtLoad</key><true/>\n"
        "</dict>\n"
        "</plist>\n").arg(exePath.toHtmlEscaped());
    QSaveFile f(plistPath);
    const QByteArray bytes = plist.toUtf8();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    return true;
#else
    const QString autoDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/autostart");
    const QString desktopPath = autoDir + QStringLiteral("/openamk.desktop");
    if (!enabled) {
        if (QFile::exists(desktopPath) && !QFile::remove(desktopPath)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to remove autostart .desktop file");
            return false;
        }
        return true;
    }
    if (!QDir().mkpath(autoDir)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot create autostart directory");
        return false;
    }
    const QString desktop = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=OpenAMK\n"
        "Exec=\"%1\" --minimized\n"
        "X-GNOME-Autostart-enabled=true\n").arg(exePath);
    QSaveFile f(desktopPath);
    const QByteArray bytes = desktop.toUtf8();
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    return true;
#endif
}

QVector<EventTrigger> AppSettingsStore::loadEventTriggers() {
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    const QByteArray raw = s.value(QStringLiteral("tools/eventTriggers")).toByteArray();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    QVector<EventTrigger> out;
    if (!doc.isArray()) return out;
    for (const auto& v : doc.array()) {
        if (!v.isObject()) continue;
        const auto o = v.toObject();
        EventTrigger tr;
        tr.id = o.value(QStringLiteral("id")).toString(tr.id);
        tr.name = o.value(QStringLiteral("name")).toString();
        tr.kind = o.value(QStringLiteral("kind")).toString(QStringLiteral("window"));
        tr.target = o.value(QStringLiteral("target")).toString();
        tr.idleSeconds = std::clamp(o.value(QStringLiteral("idleSeconds")).toInt(60), 1, 86400);
        tr.cooldownSec = std::clamp(o.value(QStringLiteral("cooldownSec")).toInt(5), 0, 86400);
        tr.useRegex = o.value(QStringLiteral("useRegex")).toBool(false);
        tr.scriptPath = o.value(QStringLiteral("scriptPath")).toString();
        tr.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        tr.lastRun = QDateTime::fromString(o.value(QStringLiteral("lastRun")).toString(), Qt::ISODate);
        out.append(tr);
    }
    return out;
}

void AppSettingsStore::saveEventTriggers(const QVector<EventTrigger>& list) {
    QJsonArray arr;
    for (const auto& tr : list) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), tr.id);
        o.insert(QStringLiteral("name"), tr.name);
        o.insert(QStringLiteral("kind"), tr.kind);
        o.insert(QStringLiteral("target"), tr.target);
        o.insert(QStringLiteral("idleSeconds"), tr.idleSeconds);
        o.insert(QStringLiteral("cooldownSec"), tr.cooldownSec);
        o.insert(QStringLiteral("useRegex"), tr.useRegex);
        o.insert(QStringLiteral("scriptPath"), tr.scriptPath);
        o.insert(QStringLiteral("enabled"), tr.enabled);
        if (tr.lastRun.isValid()) o.insert(QStringLiteral("lastRun"), tr.lastRun.toString(Qt::ISODate));
        arr.append(o);
    }
    QSettings s(QStringLiteral("OpenAMK"), QStringLiteral("OpenAMK"));
    s.setValue(QStringLiteral("tools/eventTriggers"), QJsonDocument(arr).toJson(QJsonDocument::Compact));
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

namespace {
qint64 systemIdleMs() {
#if defined(Q_OS_WIN)
    LASTINPUTINFO info{sizeof(LASTINPUTINFO), 0};
    if (GetLastInputInfo(&info)) return static_cast<qint64>(static_cast<DWORD>(GetTickCount() - info.dwTime));
    return -1;
#elif defined(Q_OS_MACOS)
    const double secs = CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType);
    return secs >= 0.0 ? static_cast<qint64>(secs * 1000.0) : -1;
#else
    return -1;
#endif
}
} // namespace

TriggerService::TriggerService(QObject* parent) : QObject(parent) {
    m_timer.setInterval(1000);
    connect(&m_timer, &QTimer::timeout, this, &TriggerService::pollTriggers);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &TriggerService::onFileOrDirChanged);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &TriggerService::onFileOrDirChanged);
}

void TriggerService::setTriggers(const QVector<EventTrigger>& triggers) {
    QHash<QString, QDateTime> previous;
    for (const auto& t : std::as_const(m_triggers)) previous.insert(t.id, t.lastRun);
    m_triggers = triggers;
    for (auto& t : m_triggers) {
        const auto prev = previous.value(t.id);
        if (prev.isValid() && (!t.lastRun.isValid() || prev > t.lastRun)) t.lastRun = prev;
    }
    if (m_running) rebuildFileWatches();
}

void TriggerService::start() {
    m_running = true;
    m_windowsInitialized = false;
    m_seenWindows.clear();
    m_idleFired.clear();
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        if (auto* cb = QGuiApplication::clipboard()) {
            m_lastClipboardText = cb->text();
            if (!m_clipboardConnected) {
                connect(cb, &QClipboard::dataChanged, this, &TriggerService::onClipboardChanged);
                m_clipboardConnected = true;
            }
        }
    }
    rebuildFileWatches();
    m_timer.start();
}

void TriggerService::stop() {
    m_running = false;
    m_timer.stop();
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
}

namespace {
QString normalizeWatchPath(const QString& p) {
    return QDir::cleanPath(QDir::fromNativeSeparators(p));
}

bool isPathWatched(const QFileSystemWatcher& watcher, const QString& normPath) {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    constexpr Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    for (const QString& f : watcher.files()) {
        if (normalizeWatchPath(f).compare(normPath, cs) == 0) return true;
    }
    for (const QString& d : watcher.directories()) {
        if (normalizeWatchPath(d).compare(normPath, cs) == 0) return true;
    }
    return false;
}
} // namespace

void TriggerService::rebuildFileWatches() {
    if (!m_watcher.files().isEmpty()) m_watcher.removePaths(m_watcher.files());
    if (!m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
    for (const auto& tr : std::as_const(m_triggers)) {
        if (!tr.enabled || tr.kind != QLatin1String("file") || tr.target.trimmed().isEmpty()) continue;
        const QFileInfo fi(tr.target.trimmed());
        if (fi.exists()) m_watcher.addPath(fi.absoluteFilePath());
        if ((!fi.exists() || !fi.isDir()) && fi.dir().exists()) {
            m_watcher.addPath(fi.dir().absolutePath());
        }
    }
}

bool TriggerService::matchesTarget(const EventTrigger& tr, const QString& text) const {
    const QString pat = tr.target.trimmed();
    if (pat.isEmpty()) return true;
    if (tr.useRegex) {
        const QRegularExpression re(pat, QRegularExpression::CaseInsensitiveOption);
        return re.isValid() && re.match(text).hasMatch();
    }
    return text.contains(pat, Qt::CaseInsensitive);
}

bool TriggerService::canFireTrigger(const EventTrigger& tr, const QDateTime& now) const {
    if (!tr.enabled || tr.scriptPath.trimmed().isEmpty()) return false;
    if (canStart && !canStart()) return false;
    if (tr.lastRun.isValid() && tr.cooldownSec > 0 && tr.lastRun.secsTo(now) < tr.cooldownSec) return false;
    return true;
}

void TriggerService::fire(int index, const QDateTime& now) {
    if (index < 0 || index >= m_triggers.size()) return;
    m_triggers[index].lastRun = now;
    const EventTrigger copy = m_triggers.at(index);
    emit triggerFired(copy);
}

void TriggerService::pollTriggers() {
    if (!m_running || m_triggers.isEmpty()) return;
    const QDateTime now = QDateTime::currentDateTime();

    // 1) Window appeared triggers
    if (listWindows) {
        const QVector<WindowInfo> wins = listWindows();
        QSet<uint64_t> currentHandles;
        QVector<WindowInfo> newlyAppeared;
        for (const auto& w : wins) {
            if (!w.visible || w.title.trimmed().isEmpty()) continue;
            currentHandles.insert(w.handle);
            if (m_windowsInitialized && !m_seenWindows.contains(w.handle)) {
                newlyAppeared.append(w);
            }
        }
        m_seenWindows = std::move(currentHandles);
        if (!m_windowsInitialized) {
            m_windowsInitialized = true;
        } else if (!newlyAppeared.isEmpty()) {
            for (int i = 0; i < m_triggers.size(); ++i) {
                const auto& tr = m_triggers.at(i);
                if (tr.kind != QLatin1String("window") || !canFireTrigger(tr, now)) continue;
                for (const auto& nw : newlyAppeared) {
                    if (matchesTarget(tr, nw.title)) {
                        fire(i, now);
                        return;
                    }
                }
            }
        }
    }

    // 2) System idle triggers
    const qint64 idleMs = systemIdleMs();
    if (idleMs >= 0) {
        for (int i = 0; i < m_triggers.size(); ++i) {
            const auto& tr = m_triggers.at(i);
            if (tr.kind != QLatin1String("idle") || !tr.enabled) continue;
            const qint64 thresholdMs = qint64(std::max(1, tr.idleSeconds)) * 1000LL;
            if (idleMs < thresholdMs) {
                m_idleFired[tr.id] = false;
                continue;
            }
            if (m_idleFired.value(tr.id, false)) continue;
            if (canFireTrigger(tr, now)) {
                m_idleFired[tr.id] = true;
                fire(i, now);
                return;
            }
        }
    }
}

void TriggerService::onFileOrDirChanged(const QString& path) {
    if (!m_running) return;
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    constexpr Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    const QDateTime now = QDateTime::currentDateTime();
    const QString normPath = normalizeWatchPath(path);
    int toFire = -1;

    // Maintain watches across delete/recreate/atomic-save even when a trigger is in cooldown.
    for (int i = 0; i < m_triggers.size(); ++i) {
        const auto& tr = m_triggers.at(i);
        if (!tr.enabled || tr.kind != QLatin1String("file") || tr.target.trimmed().isEmpty()) continue;
        const QFileInfo targetInfo(tr.target.trimmed());
        const QString absTarget = targetInfo.absoluteFilePath();
        const QString normTarget = normalizeWatchPath(absTarget);
        const QString absParent = targetInfo.dir().absolutePath();
        const QString normParent = normalizeWatchPath(absParent);

        if (normTarget.compare(normPath, cs) == 0) {
            if (targetInfo.exists()) {
                if (!isPathWatched(m_watcher, normTarget)) m_watcher.addPath(absTarget);
            } else if (targetInfo.dir().exists()) {
                if (!isPathWatched(m_watcher, normParent)) m_watcher.addPath(absParent);
            }
            if (toFire < 0 && canFireTrigger(tr, now)) toFire = i;
        } else if (normParent.compare(normPath, cs) == 0 && (!targetInfo.exists() || !targetInfo.isDir())) {
            if (!isPathWatched(m_watcher, normTarget) && targetInfo.exists()) {
                m_watcher.addPath(absTarget);
                if (toFire < 0 && canFireTrigger(tr, now)) toFire = i;
            }
        }
    }
    if (toFire >= 0) fire(toFire, now);
}

void TriggerService::onClipboardChanged() {
    if (!m_running || !qobject_cast<QGuiApplication*>(QCoreApplication::instance())) return;
    auto* cb = QGuiApplication::clipboard();
    if (!cb) return;
    const QString txt = cb->text();
    if (txt == m_lastClipboardText) return;
    m_lastClipboardText = txt;
    const QDateTime now = QDateTime::currentDateTime();
    for (int i = 0; i < m_triggers.size(); ++i) {
        const auto& tr = m_triggers.at(i);
        if (tr.kind != QLatin1String("clipboard") || !canFireTrigger(tr, now)) continue;
        if (matchesTarget(tr, txt)) {
            fire(i, now);
            return;
        }
    }
}

} // namespace openamk

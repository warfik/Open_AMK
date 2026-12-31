#pragma once
#include <functional>

#include "core/Platform.hpp"
#include "core/Types.hpp"
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVector>
#include <atomic>
#include <thread>

namespace openamk {

class AppSettingsStore {
public:
    static AppOptions load();
    static void save(const AppOptions& opts);
    static void addRecentFile(const QString& path);
    static bool setAutoStart(bool enabled, QString* errorOut = nullptr);

    static QVector<HotkeyBinding> loadHotkeyBindings();
    static void saveHotkeyBindings(const QVector<HotkeyBinding>& list);

    static QVector<ScheduledTask> loadScheduledTasks();
    static void saveScheduledTasks(const QVector<ScheduledTask>& list);

    static QVector<EventTrigger> loadEventTriggers();
    static void saveEventTriggers(const QVector<EventTrigger>& list);
};

class MouseClickerWorker : public QObject {
    Q_OBJECT
public:
    explicit MouseClickerWorker(PlatformBackend platform, QObject* parent = nullptr);
    ~MouseClickerWorker() override;

    void start(const MouseClickerConfig& cfg);
    void stop();
    bool isRunning() const { return m_running.load(); }

signals:
    void finished(int clicksPerformed);
    void statusUpdated(const QString& text);

private:
    PlatformBackend m_platform;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_running{false};
    std::thread m_thread;
};

class KeyPresserWorker : public QObject {
    Q_OBJECT
public:
    explicit KeyPresserWorker(PlatformBackend platform, QObject* parent = nullptr);
    ~KeyPresserWorker() override;

    void start(const KeyPresserConfig& cfg);
    void stop();
    bool isRunning() const { return m_running.load(); }

signals:
    void finished(int pressesPerformed);
    void statusUpdated(const QString& text);

private:
    PlatformBackend m_platform;
    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_running{false};
    std::thread m_thread;
};

class SchedulerService : public QObject {
    Q_OBJECT
public:
    explicit SchedulerService(QObject* parent = nullptr);

    void setTasks(const QVector<ScheduledTask>& tasks);
    std::function<bool()> canStart;
    std::function<bool(const ScheduledTask&)> launchHandler;
    static bool isDue(const ScheduledTask& task,const QDateTime& now,qint64 idleMs=-1);
    const QVector<ScheduledTask>& tasks() const { return m_tasks; }
    void start();
    void stop();

signals:
    void taskTriggered(const openamk::ScheduledTask& task);

private slots:
    void checkTasks();

private:
    QTimer m_timer;
    QVector<ScheduledTask> m_tasks;
    QVector<QString> m_pendingTaskIds;
};

class TriggerService : public QObject {
    Q_OBJECT
public:
    explicit TriggerService(QObject* parent = nullptr);

    void setTriggers(const QVector<EventTrigger>& triggers);
    const QVector<EventTrigger>& triggers() const { return m_triggers; }
    std::function<bool()> canStart;
    std::function<bool(const EventTrigger&)> launchHandler;
    std::function<QVector<WindowInfo>()> listWindows;

    void start();
    void stop();

signals:
    void triggerFired(const openamk::EventTrigger& trigger);

private slots:
    void pollTriggers();
    void onFileOrDirChanged(const QString& path);
    void onClipboardChanged();

private:
    void rebuildFileWatches();
    bool matchesTarget(const EventTrigger& tr, const QString& text) const;
    bool isEligible(const EventTrigger& tr, const QDateTime& now) const;
    bool canFireTrigger(const EventTrigger& tr, const QDateTime& now) const;
    void enqueueOrFire(int index, const QDateTime& now);
    void drainPending(const QDateTime& now);
    bool fire(int index, const QDateTime& now);

    QTimer m_timer;
    QFileSystemWatcher m_watcher;
    QVector<EventTrigger> m_triggers;
    QHash<uint64_t, QString> m_seenWindowTitles;
    bool m_windowsInitialized = false;
    QHash<QString, bool> m_idleFired;
    QVector<QString> m_pendingTriggerIds;
    QString m_lastClipboardText;
    bool m_running = false;
    bool m_clipboardConnected = false;
};

qint64 systemIdleMs();
QString escapeDesktopExecArg(const QString& arg);

} // namespace openamk

#pragma once
#include <functional>

#include "core/Platform.hpp"
#include "core/Types.hpp"
#include <QObject>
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

    static QVector<HotkeyBinding> loadHotkeyBindings();
    static void saveHotkeyBindings(const QVector<HotkeyBinding>& list);

    static QVector<ScheduledTask> loadScheduledTasks();
    static void saveScheduledTasks(const QVector<ScheduledTask>& list);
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
};

} // namespace openamk

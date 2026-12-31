#pragma once

#include "core/Platform.hpp"
#include "core/Types.hpp"
#include <QElapsedTimer>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <optional>
#include <memory>
#include <functional>

namespace openamk {

QString formatRemainingClock(qint64 remainingMs);

enum class EngineState {
    Idle = 0,
    Running,
    Paused,
    Stepping,
    Stopped,
    Completed,
    Error
};

struct LoopFrame {
    int startIndex = 0;   // Index of the loop header
    int endIndex = 0;     // Index of matching EndFor or EndWhile action
    bool isWhile = false;
    int maxIterations = 100000;
    int iterationsDone = 0;
    QStringList items;    // ForEach snapshots its input before entering the body.
    QString indexVar;
    QString varName;
    double current = 0.0;
    double target = 0.0;
    double step = 1.0;
    qint64 durationMs = 0; // 0 selects the ordinary numeric range.
    qint64 startedMs = 0;
};

struct TryFrame {
    int tryIndex = 0;
    int catchIndex = -1;
    int endIndex = 0;
    int loopDepth = 0;
};

struct ExecutionResult {
    bool success = true;
    int stepsExecuted = 0;
    QString errorMessage;
    QString returnValue;
    QMap<QString, QString> finalVariables;
    QMap<QString, QStringList> finalArrays;
};

class ScriptEngine : public QObject {
    Q_OBJECT
public:
    explicit ScriptEngine(PlatformBackend platform, QObject* parent = nullptr);
    ~ScriptEngine() override;

    void setPlatform(PlatformBackend platform);
    PlatformBackend& platform() { return m_platform; }

    using FormHandler=std::function<std::optional<QVariantMap>(const QVariantMap&,const FormDispatch&)>;
    void setFormHandler(FormHandler handler){m_formHandler=std::move(handler);}
    using InputHandler=std::function<std::optional<QString>(QString,QString)>;
    void setInputHandler(InputHandler handler) { m_inputHandler=std::move(handler); }
    void setMessageHandler(std::function<void(const QString&,int)> handler) { m_messageHandler = std::move(handler); }
    void setScriptArgument(const QString& arg){m_scriptArgument=arg;}
    void setBaseDirectory(const QString& dir) { m_baseDir = dir; }

    // Synchronous execution (ideal for headless runner & automated tests)
    ExecutionResult executeSync(const Script& script, const PlayOptions& options = PlayOptions{});

    // Interactive step-by-step control (used by GUI debugger and live execution)
    void prepare(const Script& script, const PlayOptions& options = PlayOptions{},
                 bool debugMode = false, int startIndex = 0);
    // Execute a single instruction. Manual step bypasses a paused breakpoint.
    // stepInto=true steps line-by-line into CallScript sub-scripts during debug mode.
    // While busy, a nested event may stop or pause the engine but cannot replace the script.
    bool stepOnce(bool manual = false, bool stepInto = false);
    bool isInSubscript() const { return m_subEngine != nullptr; }
    bool isBusy() const { return m_busy; }
    void stop();
    void setPaused(bool paused);

    EngineState state() const { return m_state; }
    int currentStepIndex() const { return m_pc; }
    int iteration() const { return m_iteration; }
    const PlayOptions& playOptions() const { return m_options; }
    qint64 elapsedActiveMs() const;
    qint64 remainingTimeMs() const;
    int remainingIterations() const;
    int stepsExecuted() const { return m_stepsExecuted; }
    QString lastError() const { return m_lastError; }
    const QMap<QString, QString>& variables() const { return m_vars; }
    const QMap<QString, QStringList>& arrays() const { return m_arrays; }
    void setVariable(const QString& name, const QString& value);

    // Expands ${var}, %var%, dynamic runtime tokens, and inline ${= expr } math
    QString expandVariables(const QString& input) const;
    // Scrubs all resolved secret values from text (replacing with "***")
    QString redactSecrets(const QString& text) const;

    // Sleep respecting stop/pause/speed flags (ms is unscaled)
    bool waitScaled(int baseMs);

signals:
    void beepRequested();
    void logMessage(const QString& msg);
    void stepStarted(int index, const QString& description);
    void stepFinished(int index, bool ok, const QString& detail);
    void variablesChanged(const QMap<QString, QString>& vars);
    void breakpointHit(int index);
    void stateChanged(openamk::EngineState newState);
    void visualHighlight(const QRect& rect, const QString& label);
    void notificationRequested(const QString& title, const QString& message);

private:
    void setState(EngineState st);
    qint64 activeTimeMs() const;
    bool playbackExpired() const;
    bool serviceEvents();
    bool waitInterval(int ms);
    void releaseInputs();
    bool mouseButton(MouseButton button, bool down);
    bool key(const QString& name, bool down);
    bool buildJumpMaps(QString* errorOut);
    uint64_t windowTarget(const Action& act,const QString& title) const;
    bool waitWindow(const Action& act,bool& matched,QString* error);
    bool evaluateCondition(const Action& act, bool& outResult, QString* errorDetail = nullptr);
    bool evaluateComparison(const QString& lhs, const QString& op, const QString& rhs,
                            bool caseSensitive, bool& outResult, QString* errorDetail = nullptr) const;
    bool executeAction(const Action& act, QString& outDetail, int& nextPcOverride);
    bool runSubscript(const QString& rawPath, const QString& argument, const QString& returnVar,
                      bool allowStepInto, QString& outDetail);
    bool executeSearchPicture(const Action& act, bool clickIfFound, bool& outFound, QString& outDetail);
    bool executeSearchPixelColor(const Action& act, QString& outDetail);
    bool executePlayRecord(const Action& act, QString& outDetail);
    bool executeOcrAction(const Action& act, bool& outCondResult, QString& outDetail);
    bool executeUiAutomationAction(const Action& act, QString& outDetail);
    bool executeHttpRequest(const Action& act, QString& outDetail);
    bool executeSendNotification(const Action& act, QString& outDetail);
    bool moveMouseHumanized(QPoint target, int durationMs = 0);
    QPoint applyClickJitter(QPoint pt, const QRect& clampRect = {}) const;
    QRect resolveCaptureBounds(const Action& act, QString* errorOut = nullptr) const;
    bool tryCatchFailure(const QString& errText);
    double toDoubleOrZero(const QString& val) const;
    void emitLog(const QString& msg);
    void rememberSecret(const QString& value) const;
    void clearSecrets();
    void mergeSecretsFrom(const ScriptEngine& other);

    PlatformBackend m_platform;
    Script m_script;
    PlayOptions m_options;
    QString m_baseDir;
    QRect m_lastBmpRegion;
    QString m_scriptArgument;
    QString m_returnValue;
    bool m_debugMode = false;
    bool m_stepIntoRequested = false;
    bool m_preserveStateOnPrepare = false;
    int m_callDepth = 0;
    ScriptEngine* m_caller = nullptr; // Caller outlives synchronous CallScript.
    std::unique_ptr<ScriptEngine> m_subEngine;
    QString m_subReturnVar;
    QString m_subScriptName;
    int m_subCallPc = -1;

    EngineState m_state = EngineState::Idle;
    int m_pc = 0;
    int m_startPc = 0;
    int m_iteration = 0;
    int m_stepsExecuted = 0;
    QString m_lastError;
    QElapsedTimer m_runTimer;
    qint64 m_pauseStartMs = -1;
    qint64 m_pausedMs = 0;
    quint64 m_pauseEpoch = 0;

    QMap<QString, QString> m_vars;
    QMap<QString, QStringList> m_arrays;
    QHash<int, int> m_ifToElse;
    QHash<int, int> m_ifToEndIf;
    QHash<int, int> m_elseToEndIf;
    QHash<int, QVector<int>> m_switchBranches;
    QHash<int, int> m_switchEnd; // Switch and each branch marker to EndSwitch
    QHash<int, int> m_forToEndFor;
    QHash<int, int> m_endForToFor;
    QHash<int, int> m_tryToCatch;
    QHash<int, int> m_tryToEndTry;
    QHash<int, int> m_catchToEndTry;
    QHash<QString, int> m_labels;
    QVector<LoopFrame> m_loopStack;
    QVector<TryFrame> m_tryStack;
    QVector<int> m_parentLoop;
    int m_breakpointPc = -1;
    bool m_busy = false;
    bool m_skipStepDelay = false;
    QSet<QString> m_heldKeys,m_scanKeys;
    QSet<MouseButton> m_heldButtons;
    QMap<QString, QString> m_mockFiles;
    QString m_mockClipboard;
    mutable QMap<QString, QString> m_secretCache;
    mutable QSet<QString> m_secretMissing;
    mutable QStringList m_secretValues;
    FormHandler m_formHandler;
    InputHandler m_inputHandler;
    std::shared_ptr<struct DataContext> m_data;
    QString resolveScriptPath(const QString& rawPath) const;
    bool executeData(const Action&,QString&);
    bool executeDataSqlXlsx(const Action&,QString&);

    std::atomic<bool> m_stopRequested{false};
    std::atomic<bool> m_pauseRequested{false};
    std::function<void(const QString&,int)> m_messageHandler;
};

} // namespace openamk

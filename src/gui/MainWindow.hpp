#pragma once
#include "core/Engine.hpp"
#include "core/ScriptIO.hpp"
#include "core/Tools.hpp"
#include "core/Updater.hpp"
#include <QMainWindow>
#include <QSet>
#include <QElapsedTimer>
#include <QPointer>
#include <QRect>
#include <QSystemTrayIcon>
#include <memory>

class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QRadioButton;
class QSpinBox;
class QTabBar;
class QTableWidget;
class QTabWidget;
class QToolButton;

namespace openamk {
class DebugOverlay;
Script buildExampleScript();
bool isProtectedReplaceParamKey(const QString& key);
int replaceInAction(Action& action, const QString& needle, const QString& replacement, Qt::CaseSensitivity cs);
bool actionMatchesBatchFilter(const Action& action, const QString& needle);
bool sameScriptFilePath(const QString& a, const QString& b);
class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(const QString& path = {}, bool renderOnly = false);
    ~MainWindow() override;
    bool load(const QString& file);
    void startMinimized();
protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
private:
    struct TabDocument {
        Script script;
        CommandStack history{200};
        QString filename;
        QByteArray saved;
        bool dirty = false;
        QSet<QString> collapsed;
        int currentRow = -1;
    };

    void buildUi();
    void setupPlayback();
    void setupTray();
    void rebuildTrayMenu();
    void resetDocument(Script next, const QString& file);
    void saveCurrentTabState();
    void loadTabState(int index);
    void updateTabBar();
    void newTab();
    void closeTab(int index);
    void rememberFile();
    void insert(ActionType type, bool snip = false);
    void insertWithParams(ActionType type, const QVariantMap& initialParams);
    bool editDraft(Action& action, Script& draft, bool snip = false);
    void quickSmartClick(ActionType type, bool fromScreen);
    bool insertRecording(QVector<RecordedEvent> events);
    void edit();
    void commit(Script next, int row);
    void refresh(int focusRow = -1);
    void showStep(int row);
    void updateFolds();
    QSet<QString> collapsed;
    void syncState();
    QList<int> selected() const;
    void copy(bool cut);
    void paste();
    void erase();
    void move(int direction);
    void moveRowsTo(const QList<int>& rows, int insertBeforeRow);
    void find(bool next);
    void findReplace();
    void batchDelay();
    void batchSteps();
    void dumpLog();
    void exportPicture();
    void batchImport();
    void quickInput();
    void rename();
    void importText();
    void exportText();
    void expandSelectedRecord();
    void example();
    bool canReplace();
    bool confirmCloseAllTabs();
    bool save(bool choose);
    void compile();
    void showError(const QString& message);
    void showLog(bool debug = false);
    PlayOptions playOptions() const;
    void applyPlayOptionsToUi(const PlayOptions& o);
    void syncPlayOptionsToScript();
    void refreshVariablesTable(const QMap<QString, QString>& vars, const QMap<QString, QStringList>& arrays);
    bool start(bool debug = false, const QString& externalFile = {}, int startIndex = 0);
    void runSelectedSteps();
    bool startScript(Script target, bool debug, const QString& baseFile, int startIndex, bool isExternal, bool useCurrentTabOptions);
    void pause();
    void runStep(bool manual = false, bool stepInto = false);
    void updatePlayback();
    void stop();
    void clearDebugHighlight();
    void updateDebugHighlight();
    void record();
    void beginRecordingNow();
    void appendEvent(RecordedEvent event);
    void endRecording(bool discard = false);
    void showFloatingStopPill(const QString& labelText, bool forRecording);
    void hideFloatingStopPill();
    void updatePillDodge();
    QString playbackRemainingText() const;
    void refreshPlaybackProgressUi(bool force = false);
    void updateTickInterval();
    void bindShortcuts();
    void handleHotkey(int id);
    void tool(bool mouse);
    void triggerShutdownCountdown();
    void setupUpdater();
    void checkForUpdates(bool manual);
    void promptForUpdate(const ReleaseInfo& info);
    bool active() const;
    bool busy() const;
    bool capturing() const;

    AppOptions options = AppSettingsStore::load();
    QVector<HotkeyBinding> bindings = AppSettingsStore::loadHotkeyBindings();
    SchedulerService scheduler;
    TriggerService triggers;
    UpdateManager updater;
    PlatformBackend native;
    ScriptEngine engine;
    std::unique_ptr<DebugOverlay> overlay;
    QSystemTrayIcon* tray = nullptr;
    QTimer tick;
    QTimer recordCountdownTimer;
    int recordCountdownLeft = 0;
    QVector<TabDocument> tabs;
    int activeTab = 0;
    Script script, copied;
    CommandStack history{200};
    QString filename, search;
    bool caseSensitive=false,stepNamesOnly=false,searchUp=false;
    QByteArray saved;
    bool dirty = false, external = false, playing = false, utility = false;
    bool recording = false, editing = false, syncingPlayOptions = false;
    bool showRepeatRemaining = false, debugPlayback = false, simulatePlayback = false, pendingClose = false;
    int debugHighlightRow = -1;
    QSet<QString> watchVars;
    QMap<QString, QString> lastVars;
    QMap<QString, QStringList> lastArrays;
    QElapsedTimer recordingClock;
    QElapsedTimer progressUiClock;
    qint64 lastEventMs = 0;
    bool pillAtLeft = false;
    QRect lastPillGeometry;
    QPointer<QWidget> panel;
    QPointer<QLabel> recordStatus;
    QVector<RecordedEvent> buffer;

    QToolBar* bar = nullptr;
    QToolButton *recBtn = nullptr, *smartBtn = nullptr, *newTabBtn = nullptr;
    QTabBar* tabBar = nullptr;
    QTableWidget *table = nullptr, *varTable = nullptr;
    QTabWidget* details = nullptr;
    QPlainTextEdit* log = nullptr;
    QCheckBox* watchOnlyCheck = nullptr;
    QWidget *empty = nullptr, *rail = nullptr, *playPanel = nullptr;
    QRadioButton *once = nullptr, *countMode = nullptr, *timeMode = nullptr;
    QSpinBox *count = nullptr, *minutes = nullptr, *speed = nullptr,
             *clickJitter = nullptr, *delayJitter = nullptr;
    QComboBox* timeUnit = nullptr;
    QCheckBox *dry = nullptr, *stopOnError = nullptr, *background = nullptr,
              *returnFocus = nullptr, *shutdownAfter = nullptr, *humanizeMouse = nullptr;
    QLabel *stats = nullptr, *status = nullptr, *stopRemainLabel = nullptr;
    QAction *exportRecord = nullptr, *exportPicAct = nullptr, *expandRecord = nullptr, *undo = nullptr, *redo = nullptr, *pasteAction = nullptr, *playAction = nullptr,
            *recAction = nullptr, *smartAction = nullptr, *stopAction = nullptr, *stopRemainAction = nullptr, *pauseAction = nullptr, *stepAction = nullptr, *stepIntoAction = nullptr;
    QList<QAction*> mutating, selectionOnly, context;
};
}

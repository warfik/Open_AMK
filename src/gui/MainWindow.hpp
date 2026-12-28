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

class QCheckBox;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QRadioButton;
class QSpinBox;
class QTableWidget;
class QTabWidget;
class QToolButton;

namespace openamk {
Script buildExampleScript();
class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(const QString& path = {}, bool renderOnly = false);
    ~MainWindow() override;
    bool load(const QString& file);
protected:
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
private:
    void buildUi();
    void setupPlayback();
    void resetDocument(Script next, const QString& file);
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
    void find(bool next);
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
    bool save(bool choose);
    void compile();
    void showError(const QString& message);
    void showLog(bool debug = false);
    PlayOptions playOptions() const;
    void start(bool debug = false, const QString& externalFile = {});
    void pause();
    void runStep(bool manual = false, bool stepInto = false);
    void updatePlayback();
    void stop();
    void record();
    void beginRecordingNow();
    void appendEvent(RecordedEvent event);
    void endRecording(bool discard = false);
    void showFloatingStopPill(const QString& labelText, bool forRecording);
    void hideFloatingStopPill();
    void updatePillDodge();
    QString playbackRemainingText() const;
    void refreshPlaybackProgressUi();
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
    UpdateManager updater;
    PlatformBackend native;
    ScriptEngine engine;
    QTimer tick;
    QTimer recordCountdownTimer;
    int recordCountdownLeft = 0;
    Script script, copied;
    CommandStack history;
    QString filename, search;
    bool caseSensitive=false,stepNamesOnly=false,searchUp=false;
    QByteArray saved;
    bool dirty = false, external = false, playing = false, utility = false;
    bool recording = false, editing = false;
    bool showRepeatRemaining = false, debugPlayback = false, pendingClose = false;
    QElapsedTimer recordingClock;
    qint64 lastEventMs = 0;
    bool pillAtLeft = false;
    QRect lastPillGeometry;
    QPointer<QWidget> panel;
    QPointer<QLabel> recordStatus;
    QVector<RecordedEvent> buffer;

    QToolBar* bar = nullptr;
    QToolButton *recBtn = nullptr, *smartBtn = nullptr;
    QTableWidget* table = nullptr;
    QTabWidget* details = nullptr;
    QPlainTextEdit *log = nullptr, *variables = nullptr;
    QWidget *empty = nullptr, *rail = nullptr, *playPanel = nullptr;
    QRadioButton *once = nullptr, *countMode = nullptr, *timeMode = nullptr;
    QSpinBox *count = nullptr, *minutes = nullptr, *speed = nullptr;
    QComboBox* timeUnit = nullptr;
    QCheckBox *dry = nullptr, *stopOnError = nullptr, *background = nullptr,
              *returnFocus = nullptr, *shutdownAfter = nullptr;
    QLabel *stats = nullptr, *status = nullptr, *stopRemainLabel = nullptr;
    QAction *exportRecord = nullptr, *exportPicAct = nullptr, *expandRecord = nullptr, *undo = nullptr, *redo = nullptr, *pasteAction = nullptr, *playAction = nullptr,
            *recAction = nullptr, *smartAction = nullptr, *stopAction = nullptr, *stopRemainAction = nullptr, *pauseAction = nullptr, *stepAction = nullptr, *stepIntoAction = nullptr;
    QList<QAction*> mutating, selectionOnly, context;
};
}

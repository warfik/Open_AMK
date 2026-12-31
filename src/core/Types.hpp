#pragma once

#include <QByteArray>
#include <QColor>
#include <QDateTime>
#include <QMap>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QTime>
#include <QUuid>
#include <QVariantMap>
#include <QVector>
#include <cstdint>
#include <functional>
#include <optional>

namespace openamk {
using FormDispatch=std::function<QVariantMap(const QString&,const QString&,const QVariantMap&,const QString&)>;

enum class UiTheme {
    Light = 0,
    Dark = 1,
    System = 2
};

// ----------------------------------------------------------------------------
// Localization
// ----------------------------------------------------------------------------
enum class Language {
    En = 0,
    Ru = 1,
    De = 2,
    Fr = 3,
    Es = 4,
    It = 5,
    Hi = 6,
    Ja = 7,
    Zh = 8
};

inline const QVector<Language>& allLanguages() {
    static const QVector<Language> list = {
        Language::En, Language::Ru, Language::De,
        Language::Fr, Language::Es, Language::It,
        Language::Hi, Language::Ja, Language::Zh
    };
    return list;
}

inline QString languageCode(Language lang) {
    switch (lang) {
        case Language::Ru: return QStringLiteral("ru");
        case Language::De: return QStringLiteral("de");
        case Language::Fr: return QStringLiteral("fr");
        case Language::Es: return QStringLiteral("es");
        case Language::It: return QStringLiteral("it");
        case Language::Hi: return QStringLiteral("hi");
        case Language::Ja: return QStringLiteral("ja");
        case Language::Zh: return QStringLiteral("zh");
        case Language::En:
        default:           return QStringLiteral("en");
    }
}

inline QString languageNativeName(Language lang) {
    switch (lang) {
        case Language::Ru: return QStringLiteral("Русский");
        case Language::De: return QStringLiteral("Deutsch");
        case Language::Fr: return QStringLiteral("Français");
        case Language::Es: return QStringLiteral("Español");
        case Language::It: return QStringLiteral("Italiano");
        case Language::Hi: return QStringLiteral("हिन्दी");
        case Language::Ja: return QStringLiteral("日本語");
        case Language::Zh: return QStringLiteral("中文 (简体)");
        case Language::En:
        default:           return QStringLiteral("English");
    }
}

inline std::optional<Language> tryLanguageFromCode(const QString& code) {
    const QString lower = code.trimmed().toLower();
    if (lower.startsWith(QStringLiteral("ru"))) return Language::Ru;
    if (lower.startsWith(QStringLiteral("de"))) return Language::De;
    if (lower.startsWith(QStringLiteral("fr"))) return Language::Fr;
    if (lower.startsWith(QStringLiteral("es"))) return Language::Es;
    if (lower.startsWith(QStringLiteral("it"))) return Language::It;
    if (lower.startsWith(QStringLiteral("hi"))) return Language::Hi;
    if (lower.startsWith(QStringLiteral("ja")) || lower.startsWith(QStringLiteral("jp"))) return Language::Ja;
    if (lower.startsWith(QStringLiteral("zh")) || lower.startsWith(QStringLiteral("cn"))) return Language::Zh;
    if (lower.startsWith(QStringLiteral("en"))) return Language::En;
    return std::nullopt;
}

inline Language languageFromCode(const QString& code) {
    return tryLanguageFromCode(code).value_or(Language::En);
}

// ----------------------------------------------------------------------------
// Mouse & Keyboard Primitives
// ----------------------------------------------------------------------------
enum class MouseButton {
    Left = 0,
    Right = 1,
    Middle = 2
};

inline QString mouseButtonToString(MouseButton btn) {
    switch (btn) {
        case MouseButton::Right:  return QStringLiteral("right");
        case MouseButton::Middle: return QStringLiteral("middle");
        case MouseButton::Left:
        default:                  return QStringLiteral("left");
    }
}

inline MouseButton mouseButtonFromString(const QString& s) {
    const QString l = s.trimmed().toLower();
    if (l == QStringLiteral("right"))  return MouseButton::Right;
    if (l == QStringLiteral("middle")) return MouseButton::Middle;
    return MouseButton::Left;
}

enum class RecordMode {
    Fixed = 0,
    Relative = 1
};

enum class RecordedEventType {
    MouseMove = 0,
    MouseDown,
    MouseUp,
    MouseWheel,
    KeyDown,
    KeyUp
};

struct RecordedEvent {
    RecordedEventType type = RecordedEventType::MouseMove;
    int x = 0;
    int y = 0;
    MouseButton button = MouseButton::Left;
    int wheelDelta = 0;
    int keyCode = 0;          // Canonical portable key code (Qt::Key-compatible or VK)
    QString keyName;          // Human-readable key name ("A", "Enter", "Ctrl", etc.)
    qint64 delayMs = 0;       // Delay before this event
};

// ----------------------------------------------------------------------------
// Action Categories & Types (all 10 AMK categories)
// ----------------------------------------------------------------------------
enum class ActionCategory {
    Mouse = 0,
    Keyboard,
    Picture,
    Text,
    ControlFlow,
    Variables,
    Window,
    File,
    System,
    PlayRecord
};

enum class ActionType {
    // Mouse
    MouseMove = 0,
    MouseMoveRelative,
    MouseMoveRandom,
    MouseClick,
    MouseDoubleClick,
    MouseDown,
    MouseUp,
    MouseScroll,
    MouseDrag,

    // Keyboard
    KeyPress,
    KeyDown,
    KeyUp,
    TypeText,
    PasteText,

    // Picture / Smart Click
    SearchPicture,

    // Text / String functions
    StringUppercase,
    StringLowercase,
    StringRandom,
    StringReplace,
    StringSubstring,
    StringLength,

    // Control Flow
    IfVariableEquals,
    IfVariableNotEquals,
    IfVariableGreater,
    IfVariableLess,
    IfFileExists,
    IfWindowExists,
    IfPictureExists,
    Else,
    EndIf,
    ForLoop,
    EndFor,
    ExitLoop,
    ContinueLoop,
    Label,
    Goto,
    Comment,

    // Variables & Math
    SetVariable,
    AddVariable,
    SubVariable,
    MulVariable,
    DivVariable,
    RandomNumber,
    RemoveVariable,

    // Window
    SwitchToWindow,
    WaitForWindow,
    CloseWindow,
    MinimizeWindow,
    MaximizeWindow,
    MoveResizeWindow,

    // File & Web
    OpenFileOrProgram,
    OpenWebsite,
    CopyFile,
    DeleteFile,
    WriteFile,
    ReadFileToVar,

    // System & Misc
    Delay,
    MessageBox,
    Beep,
    RunCommand,
    SetClipboard,
    GetClipboard,
    StopScript,

    // Extended Mouse & Pixel Vision
    MouseMoveSmooth,
    GetCursorPos,
    GetPixelColor,
    SearchPixelColor,

    // Extended Control Flow & Conditions
    IfStringContains,
    IfPixelColor,
    WhileLoop,
    EndWhile,

    // Expressions, Arrays, JSON, CSV Tables & Sub-scripts
    EvalExpression,
    ArraySplit,
    ArrayJoin,
    ArrayGet,
    ArraySet,
    JsonGet,
    JsonSet,
    CsvReadCell,
    CsvWriteCell,
    CallScript,

    Switch,
    Case,
    Default,
    EndSwitch,
    SaveScreenshot,
    StringRegexMatch,
    FindFiles,

    // v1.5.0 Error Handling, OCR, UI Automation, HTTP & Notifications
    Try,
    Catch,
    EndTry,
    ReadScreenText,
    IfTextOnScreen,
    ClickText,
    ClickUiElement,
    GetUiElementText,
    WaitUiElement,
    HttpRequest,
    SendNotification,
    // v1.5.1
    ForEach,
    WaitForFile,
    GetFileInfo,
    CsvReadColumn,

#define AMK_ACTION(id, schema) id,
#include "core/DataActions.inc"
#undef AMK_ACTION
    // Recorded Sequence (keep last for contiguous enum iteration)
    PlayRecord
};

inline bool isIfAction(ActionType t) {
    return (t >= ActionType::IfVariableEquals && t <= ActionType::IfPictureExists) ||
           t == ActionType::IfStringContains || t == ActionType::IfPixelColor ||
           t == ActionType::IfTextOnScreen;
}

inline bool isLoopOpenAction(ActionType t) {
    return t == ActionType::ForLoop || t == ActionType::ForEach || t == ActionType::WhileLoop;
}

inline bool isBlockOpenAction(ActionType t) {
    return isIfAction(t) || isLoopOpenAction(t) || t == ActionType::Switch ||
           t == ActionType::Try;
}

inline bool isBlockCloseAction(ActionType t) {
    return t == ActionType::EndIf || t == ActionType::EndFor || t == ActionType::EndWhile ||
           t == ActionType::EndSwitch || t == ActionType::EndTry;
}

inline bool isTryBranch(ActionType t) {
    return t == ActionType::Catch;
}

inline bool isSwitchBranch(ActionType t) {
    return t == ActionType::Case || t == ActionType::Default;
}

QString actionTypeToString(ActionType type);
ActionType actionTypeFromString(const QString& name);
ActionCategory actionCategoryFor(ActionType type);

struct Action {
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    ActionType type = ActionType::Delay;
    bool enabled = true;
    bool breakpoint = false;
    int delayMs = 1000;
    int retryCount = 0;
    int retryDelayMs = 500;
    QString comment;
    QVariantMap params;
    QVector<RecordedEvent> recordedEvents;

    QString formatDescription() const;
};

// ----------------------------------------------------------------------------
// Options, Playback, Hotkeys, Scheduling, Utilities
// ----------------------------------------------------------------------------
struct PlayOptions {
    static constexpr int maxRepeatSeconds = 86400 * 30;
    static constexpr int maxRepeatCount = 99999999;
    static constexpr int maxTimeValue(int unit) {
        return maxRepeatSeconds / (unit == 2 ? 3600 : (unit == 1 ? 60 : 1));
    }

    int effectiveDurationSeconds() const;
    void normalize();

    int repeatMode = 0;               // 0 = once, 1 = count, 2 = time
    int repeatCount = 1;              // 0 = infinite
    int repeatMinutes = 0;            // 0 = no time limit
    int repeatSeconds = 0;            // 0 = use repeatMinutes; >0 = exact duration in seconds
    int repeatTimeValue = 1;          // UI spinbox value in repeatTimeUnit
    int repeatTimeUnit = 1;           // 0 = sec, 1 = min, 2 = hr
    int speedPercent = 100;           // 10 .. 1000
    bool backgroundMode = false;
    bool stopOnError = true;
    bool returnFocus = true;
    bool shutdownAfter = false;
    bool moveCursorTopLeftOnSearch = true;
    bool showStatusWindow = true;
    bool logExecution = true;
    int defaultDelayMs = 1000;
    bool humanizeMouse = false;
    int clickJitterPx = 0;            // 0 .. 50
    int delayJitterPercent = 0;       // 0 .. 80
};

struct Script {
    QString name = QStringLiteral("Untitled");
    int version = 1;
    QVector<Action> actions;
    // Key: imageId (e.g. "img_1"), Value: PNG-encoded bytes
    QMap<QString, QByteArray> embeddedImages;
    bool hasPlayOptions = false;
    PlayOptions playOptions;

    void clear() {
        name = QStringLiteral("Untitled");
        actions.clear();
        embeddedImages.clear();
        hasPlayOptions = false;
        playOptions = PlayOptions{};
    }
};

struct RecordOptions {
    bool spyMode = false;
    bool recordMouseMove = true;
    bool recordMouseClick = true;
    bool recordKeyboard = true;
    int startDelaySeconds = 0;
    int optimizeDistancePx = 5;
    int optimizeMinDelayMs = 15;
    bool mergeConsecutiveMoves = true;
    bool spyAutoSave = false;
};

struct HotkeyOptions {
    QString startPlay = QStringLiteral("Num+1");
    QString stopPlay = QStringLiteral("Num+2");
    QString pausePlay = QStringLiteral("Num+3");
    QString recordToggle = QStringLiteral("Alt+F1");
    QString cutPicture = QStringLiteral("Shift+F11");
    QString emergencyStop = QStringLiteral("Esc");
};

struct AppOptions {
    bool shortIndex = false;
    bool showStatusWindow = true;
    bool enableLog = true;
    int defaultDelayMs = 1000;
    bool autoLoadLastFile = false;
    bool checkUpdatesOnStartup = true;
    UiTheme theme = UiTheme::Light;
    bool minimizeToTray = false;
    bool autoStart = false;
    bool showVisualOverlay = false;
    QString lastFilePath;
    Language language = Language::En;
    QStringList recentFiles;
    HotkeyOptions hotkeys;
    RecordOptions record;
};

struct EventTrigger {
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString name;
    QString kind = QStringLiteral("window"); // "window", "file", "clipboard", "idle"
    QString target;
    int idleSeconds = 60;
    int cooldownSec = 5;
    bool useRegex = false;
    QString scriptPath;
    bool enabled = true;
    QDateTime lastRun;
};

struct HotkeyBinding {
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString hotkey;
    QString scriptPath;
    bool enabled = true;
    QString description;
};

struct ScheduledTask {
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString name;
    QString scriptPath;
    QTime triggerTime = QTime(9, 0);
    int daysMask = 0x7F;              // bit 0 = Mon .. bit 6 = Sun
    int repeatMinutes = 0;            // 0 = once per scheduled day
    bool enabled = true;
    QDateTime lastRun;
    QDate startDate;
    QString recurrence="weekdays";
    int runLimit=0;
    int runCount=0;
};

struct MouseClickerConfig {
    MouseButton button = MouseButton::Left;
    bool doubleClick = false;
    int intervalMs = 100;
    int clickCount = 0;               // 0 = until stopped
    int durationSeconds = 0;          // 0 = unlimited
    bool useFixedPosition = false;
    QPoint fixedPos = QPoint(0, 0);
    int startDelaySeconds = 2;
};

struct KeyPresserConfig {
    QString keyName = QStringLiteral("Space");
    bool alt = false;
    bool ctrl = false;
    bool shift = false;
    bool holdDown = false;            // true = hold key continuously until stopped
    int intervalMs = 100;
    int pressCount = 0;               // 0 = until stopped
    int durationSeconds = 0;          // 0 = unlimited
    int startDelaySeconds = 2;
};

// ----------------------------------------------------------------------------
// Window & Vision Types
// ----------------------------------------------------------------------------
struct WindowInfo {
    uint64_t handle = 0;
    QString title;
    QString processName;
    QRect geometry;
    bool visible = true;
};

struct TemplateSearchParams {
    double minSimilarity = 0.90;      // 0.0 .. 1.0
    bool useAlphaMask = true;
    bool useTransparentColor = false;
    QColor transparentColor = QColor(255, 0, 255);
    int colorTolerance = 10;          // 0 .. 255 per channel
    QRect roi;                        // Empty = full captured image
    bool enablePyramid = true;
    bool multiScaleHiDpi = false;
    QVector<double> scaleFactors = {1.0};
    bool rotation360 = false;
    bool circularMask = false;
    bool legacyPixelMatch = false;    // AMK-compatible per-pixel color-tolerance match fraction
    int legacyPixelTolerance = 16;    // Per-channel RGB tolerance when legacyPixelMatch is true (0 at 100%)
};

struct TemplateMatch {
    bool found = false;
    QPoint topLeft;
    QPoint center;
    QSize matchSize;
    double similarity = 0.0;          // 0.0 .. 1.0
    double scale = 1.0;
    int angle = 0;                    // Clockwise degrees in screen coordinates
};

} // namespace openamk

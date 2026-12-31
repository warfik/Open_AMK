#pragma once

#include "core/Types.hpp"
#include <QImage>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>
#include <memory>

namespace openamk {

class IInputInjector {
public:
    virtual ~IInputInjector() = default;

    virtual bool moveMouse(int x, int y) = 0;
    virtual bool moveMouseRelative(int dx, int dy) = 0;
    virtual bool mouseDown(MouseButton btn) = 0;
    virtual bool mouseUp(MouseButton btn) = 0;
    virtual bool mouseClick(MouseButton btn, bool doubleClick = false) = 0;
    virtual bool mouseScroll(int delta) = 0;

    virtual bool keyDown(const QString& keyName) = 0;
    virtual bool keyUp(const QString& keyName) = 0;
    virtual bool keyPress(const QString& keyName, bool alt = false, bool ctrl = false, bool shift = false) = 0;
    virtual bool typeText(const QString& text) = 0;

    virtual QPoint cursorPos() const = 0;

    virtual void releaseHeldInputs() {}

    virtual uint64_t childTarget(uint64_t parent,const QString& path) {
        return path.isEmpty()?parent:0;
    }
    virtual bool postBackgroundText(uint64_t,const QString&) { return false; }
    virtual bool scanKey(const QString&,bool){return false;}
    virtual bool scanPress(const QString&,bool,bool,bool,bool) { return false; }

    // Best-effort background input to a window handle (Windows PostMessage; stub elsewhere)
    virtual bool postBackgroundClick(uint64_t hwnd, int clientX, int clientY, MouseButton btn) {
        Q_UNUSED(hwnd);
        Q_UNUSED(clientX);
        Q_UNUSED(clientY);
        Q_UNUSED(btn);
        return false;
    }
    virtual bool postBackgroundKey(uint64_t hwnd, const QString& keyName) {
        Q_UNUSED(hwnd);
        Q_UNUSED(keyName);
        return false;
    }
};

struct CapturedFrame {
    QImage image;
    QRect screenBounds;
    double scaleX = 1.0;
    double scaleY = 1.0;
};

class IScreenCapturer {
public:
    virtual ~IScreenCapturer() = default;

    virtual QRect virtualScreenGeometry() const = 0;
    virtual double devicePixelRatio() const = 0;
    // Empty rect captures full primary/virtual screen
    virtual QImage capture(const QRect& region = QRect()) = 0;

    virtual CapturedFrame captureFrame(const QRect& region = QRect()) {
        CapturedFrame frame;
        const QRect full = virtualScreenGeometry();
        frame.screenBounds = region.isEmpty() ? full : region.intersected(full);
        const double dpr = devicePixelRatio();
        const double fallbackScale = dpr > 0.0 ? dpr : 1.0;
        frame.scaleX = fallbackScale;
        frame.scaleY = fallbackScale;
        if (frame.screenBounds.isEmpty()) return frame;
        frame.image = capture(region.isEmpty() ? QRect() : frame.screenBounds);
        if (!frame.image.isNull() && frame.screenBounds.width() > 0 && frame.screenBounds.height() > 0) {
            frame.scaleX = static_cast<double>(frame.image.width()) / static_cast<double>(frame.screenBounds.width());
            frame.scaleY = static_cast<double>(frame.image.height()) / static_cast<double>(frame.screenBounds.height());
        }
        return frame;
    }
};

class IWindowManager {
public:
    virtual ~IWindowManager() = default;

    virtual QVector<WindowInfo> listWindows() const = 0;
    virtual uint64_t findWindowByTitle(const QString& titleSubstring) const = 0;
    virtual bool activateWindow(uint64_t handle) = 0;
    virtual bool closeWindow(uint64_t handle) = 0;
    virtual bool minimizeWindow(uint64_t handle) = 0;
    virtual bool maximizeWindow(uint64_t handle) = 0;
    virtual bool moveResizeWindow(uint64_t handle, const QRect& rect) = 0;
    virtual QString foregroundWindowTitle() const = 0;
};

class IInputRecorder {
public:
    virtual ~IInputRecorder() = default;

    using EventCallback = std::function<void(const RecordedEvent&)>;

    virtual bool start(const RecordOptions& opts, EventCallback onEvent) = 0;
    virtual QVector<RecordedEvent> stop() = 0;
    virtual bool isRecording() const = 0;
};

class IGlobalHotkeyService {
public:
    virtual ~IGlobalHotkeyService() = default;

    using HotkeyCallback = std::function<void(int id)>;

    virtual void setCallback(HotkeyCallback cb) = 0;
    virtual bool registerHotkey(int id, const QString& shortcut) = 0;
    virtual void unregisterHotkey(int id) = 0;
    virtual void unregisterAll() = 0;
    virtual void poll() {}
};

struct PlatformBackend {
    std::shared_ptr<IInputInjector> input;
    std::shared_ptr<IScreenCapturer> screen;
    std::shared_ptr<IWindowManager> windows;
    std::shared_ptr<IInputRecorder> recorder;
    std::shared_ptr<IGlobalHotkeyService> hotkeys;
    QString backendName;
    bool isWayland = false;
    bool isDryRun = false;
    // Optional OS permission check (macOS Accessibility/Screen Recording, Linux pure-Wayland notice)
    std::function<bool(bool promptUser, QString* diagnosticOut)> ensurePermissions;
};

PlatformBackend createNativePlatform();
PlatformBackend createDryRunPlatform(const QImage& mockScreen = QImage());

// Shared ActionType helpers implemented in ScriptIO.cpp or Types helper
QString formatShortcutReadable(const QString& shortcut);

// Normalizes a shortcut string into uppercase modifier tokens and a single uppercase key token.
// Distinguishes trailing "Num+" / "Num++" (numpad plus -> "NUMPLUS") from Qt's KeypadModifier
// prefix "Num+<key>" (e.g. "Ctrl+Num+1" -> mods={"CTRL"}, key="NUM1").
inline bool normalizeHotkeyTokens(const QString& shortcut, QStringList& outMods, QString& outKey) {
    outMods.clear();
    outKey.clear();
    QString s = shortcut.trimmed();
    if (s.isEmpty()) return false;

    auto hasTokenBoundaryBefore = [&](qsizetype pos) {
        return pos == 0 || s.at(pos - 1) == QLatin1Char('+') || s.at(pos - 1).isSpace();
    };
    if (s.endsWith(QStringLiteral("Num++"), Qt::CaseInsensitive) &&
        hasTokenBoundaryBefore(s.size() - 5)) {
        s.replace(s.size() - 5, 5, QStringLiteral("NUMPLUS"));
    } else if (s.endsWith(QStringLiteral("Num+"), Qt::CaseInsensitive) &&
               hasTokenBoundaryBefore(s.size() - 4)) {
        s.replace(s.size() - 4, 4, QStringLiteral("NUMPLUS"));
    }

    qsizetype searchFrom = 0;
    while (true) {
        const qsizetype idx = s.indexOf(QStringLiteral("Num+"), searchFrom, Qt::CaseInsensitive);
        if (idx < 0) break;
        if (hasTokenBoundaryBefore(idx) && idx + 4 < s.size()) {
            s.replace(idx, 4, QStringLiteral("NUM"));
            searchFrom = idx + 3;
        } else {
            searchFrom = idx + 4;
        }
    }

    QStringList mods;
    QString keyTok;
    if (s == QStringLiteral("+")) {
        keyTok = QStringLiteral("+");
    } else if (s.endsWith(QStringLiteral("++"))) {
        const QString prefix = s.left(s.size() - 2);
        if (!prefix.isEmpty()) mods = prefix.split(QLatin1Char('+'), Qt::KeepEmptyParts);
        keyTok = QStringLiteral("+");
    } else {
        QStringList parts = s.split(QLatin1Char('+'), Qt::KeepEmptyParts);
        if (parts.isEmpty()) return false;
        keyTok = parts.takeLast();
        mods = std::move(parts);
    }

    for (QString& m : mods) {
        m = m.trimmed().toUpper();
        if (m.isEmpty()) return false;
    }
    keyTok = keyTok.trimmed().toUpper();
    if (keyTok.isEmpty()) return false;
    outMods = std::move(mods);
    outKey = std::move(keyTok);
    return true;
}

} // namespace openamk

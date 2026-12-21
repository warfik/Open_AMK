#pragma once

#include "core/Types.hpp"
#include <QImage>
#include <QPoint>
#include <QRect>
#include <QString>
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

class IScreenCapturer {
public:
    virtual ~IScreenCapturer() = default;

    virtual QRect virtualScreenGeometry() const = 0;
    virtual double devicePixelRatio() const = 0;
    // Empty rect captures full primary/virtual screen
    virtual QImage capture(const QRect& region = QRect()) = 0;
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

} // namespace openamk

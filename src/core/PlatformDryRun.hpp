#pragma once

#include "core/Platform.hpp"
#include <QMutex>
#include <QStringList>

namespace openamk {

class DryRunInputInjector final : public IInputInjector {
public:
    bool moveMouse(int x, int y) override {
        QMutexLocker lock(&m_mutex);
        m_cursor = QPoint(x, y);
        m_log.append(QStringLiteral("moveMouse(%1,%2)").arg(x).arg(y));
        return true;
    }
    bool moveMouseRelative(int dx, int dy) override {
        QMutexLocker lock(&m_mutex);
        m_cursor += QPoint(dx, dy);
        m_log.append(QStringLiteral("moveMouseRel(%1,%2)").arg(dx).arg(dy));
        return true;
    }
    bool mouseDown(MouseButton btn) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("mouseDown(%1)").arg(mouseButtonToString(btn)));
        return true;
    }
    bool mouseUp(MouseButton btn) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("mouseUp(%1)").arg(mouseButtonToString(btn)));
        return true;
    }
    bool mouseClick(MouseButton btn, bool doubleClick = false) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("%1(%2)@(%3,%4)")
                         .arg(doubleClick ? QStringLiteral("mouseDblClick") : QStringLiteral("mouseClick"))
                         .arg(mouseButtonToString(btn))
                         .arg(m_cursor.x())
                         .arg(m_cursor.y()));
        return true;
    }
    bool mouseScroll(int delta) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("mouseScroll(%1)").arg(delta));
        return true;
    }
    bool keyDown(const QString& keyName) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("keyDown(%1)").arg(keyName));
        return true;
    }
    bool keyUp(const QString& keyName) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("keyUp(%1)").arg(keyName));
        return true;
    }
    bool keyPress(const QString& keyName, bool alt = false, bool ctrl = false, bool shift = false) override {
        QMutexLocker lock(&m_mutex);
        QStringList mods;
        if (ctrl) mods << QStringLiteral("Ctrl");
        if (alt) mods << QStringLiteral("Alt");
        if (shift) mods << QStringLiteral("Shift");
        mods << keyName;
        m_log.append(QStringLiteral("keyPress(%1)").arg(mods.join(QLatin1Char('+'))));
        return true;
    }
    bool typeText(const QString& text) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("typeText(\"%1\")").arg(text));
        return true;
    }
    QPoint cursorPos() const override {
        QMutexLocker lock(&m_mutex);
        return m_cursor;
    }
    bool postBackgroundClick(uint64_t hwnd, int clientX, int clientY, MouseButton btn) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("bgClick(hwnd=%1,%2,%3,%4)")
                         .arg(hwnd)
                         .arg(clientX)
                         .arg(clientY)
                         .arg(mouseButtonToString(btn)));
        return true;
    }
    bool postBackgroundText(uint64_t hwnd,const QString& text) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("bgText(hwnd=%1,%2)").arg(hwnd).arg(text));
        return true;
    }
    bool scanKey(const QString& name,bool down) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QString(down?"scanDown(%1)":"scanUp(%1)").arg(name));
        return true;
    }
    bool scanPress(const QString& name,bool alt,bool ctrl,bool shift,bool win) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QString("scan(%1,%2%3%4%5)").arg(name).arg(alt).arg(ctrl).arg(shift).arg(win));
        return true;
    }
    bool postBackgroundKey(uint64_t hwnd, const QString& keyName) override {
        QMutexLocker lock(&m_mutex);
        m_log.append(QStringLiteral("bgKey(hwnd=%1,%2)").arg(hwnd).arg(keyName));
        return true;
    }

    QStringList takeLog() {
        QMutexLocker lock(&m_mutex);
        QStringList copy = m_log;
        m_log.clear();
        return copy;
    }

private:
    mutable QMutex m_mutex;
    QPoint m_cursor{0, 0};
    QStringList m_log;
};

class DryRunScreenCapturer final : public IScreenCapturer {
public:
    explicit DryRunScreenCapturer(QImage mockScreen = QImage())
        : m_mock(std::move(mockScreen)) {
        if (m_mock.isNull()) {
            m_mock = QImage(1280, 720, QImage::Format_ARGB32);
            m_mock.fill(Qt::white);
        }
    }

    void setMockScreen(const QImage& img) {
        QMutexLocker lock(&m_mutex);
        m_mock = img;
    }

    QRect virtualScreenGeometry() const override {
        QMutexLocker lock(&m_mutex);
        return QRect(0, 0, m_mock.width(), m_mock.height());
    }

    double devicePixelRatio() const override { return 1.0; }

    QImage capture(const QRect& region = QRect()) override {
        QMutexLocker lock(&m_mutex);
        if (region.isEmpty()) return m_mock;
        const QRect clamped = region.intersected(m_mock.rect());
        return clamped.isEmpty() ? QImage() : m_mock.copy(clamped);
    }

private:
    mutable QMutex m_mutex;
    QImage m_mock;
};

class DryRunWindowManager final : public IWindowManager {
public:
    QVector<WindowInfo> listWindows() const override {
        return {WindowInfo{1001, QStringLiteral("DryRun Mock Window"), QStringLiteral("mock.exe"), QRect(0, 0, 800, 600), true}};
    }
    uint64_t findWindowByTitle(const QString& titleSubstring) const override {
        for (const auto& w : listWindows()) {
            if (w.title.contains(titleSubstring, Qt::CaseInsensitive)) return w.handle;
        }
        return 0;
    }
    bool activateWindow(uint64_t handle) override { return handle != 0; }
    bool closeWindow(uint64_t handle) override { return handle != 0; }
    bool minimizeWindow(uint64_t handle) override { return handle != 0; }
    bool maximizeWindow(uint64_t handle) override { return handle != 0; }
    bool moveResizeWindow(uint64_t handle, const QRect&) override { return handle != 0; }
    QString foregroundWindowTitle() const override { return QStringLiteral("DryRun Mock Window"); }
};

class DryRunRecorder final : public IInputRecorder {
public:
    bool start(const RecordOptions&, EventCallback cb) override {
        m_active = true;
        m_cb = std::move(cb);
        return true;
    }
    QVector<RecordedEvent> stop() override {
        m_active = false;
        return {};
    }
    bool isRecording() const override { return m_active; }

private:
    bool m_active = false;
    EventCallback m_cb;
};

class DryRunHotkeyService final : public IGlobalHotkeyService {
public:
    void setCallback(HotkeyCallback cb) override { m_cb = std::move(cb); }
    bool registerHotkey(int, const QString&) override { return true; }
    void unregisterHotkey(int) override {}
    void unregisterAll() override {}

private:
    HotkeyCallback m_cb;
};

inline PlatformBackend createDryRunPlatform(const QImage& mockScreen) {
    PlatformBackend b;
    b.input = std::make_shared<DryRunInputInjector>();
    b.screen = std::make_shared<DryRunScreenCapturer>(mockScreen);
    b.windows = std::make_shared<DryRunWindowManager>();
    b.recorder = std::make_shared<DryRunRecorder>();
    b.hotkeys = std::make_shared<DryRunHotkeyService>();
    b.backendName = QStringLiteral("DryRun");
    b.isDryRun = true;
    return b;
}

} // namespace openamk

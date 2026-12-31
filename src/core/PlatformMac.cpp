#if defined(__APPLE__)

#include "core/Platform.hpp"
#include "core/PollingMouseRecorder.hpp"
#include <QGuiApplication>
#include <QHash>
#include <QKeySequence>
#include <QObject>
#include <QPainter>
#include <QPixmap>
#include <QScreen>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <utility>
#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>

namespace openamk {
namespace {

int keyCodeFor(QString name) {
    name = name.trimmed().toUpper();
    if (name.size() == 1) {
        static constexpr int letters[] = {
            kVK_ANSI_A, kVK_ANSI_B, kVK_ANSI_C, kVK_ANSI_D, kVK_ANSI_E, kVK_ANSI_F,
            kVK_ANSI_G, kVK_ANSI_H, kVK_ANSI_I, kVK_ANSI_J, kVK_ANSI_K, kVK_ANSI_L,
            kVK_ANSI_M, kVK_ANSI_N, kVK_ANSI_O, kVK_ANSI_P, kVK_ANSI_Q, kVK_ANSI_R,
            kVK_ANSI_S, kVK_ANSI_T, kVK_ANSI_U, kVK_ANSI_V, kVK_ANSI_W, kVK_ANSI_X,
            kVK_ANSI_Y, kVK_ANSI_Z
        };
        static constexpr int digits[] = {
            kVK_ANSI_0, kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4,
            kVK_ANSI_5, kVK_ANSI_6, kVK_ANSI_7, kVK_ANSI_8, kVK_ANSI_9
        };
        const auto c = name.at(0).unicode();
        if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
        if (c >= '0' && c <= '9') return digits[c - '0'];
    }
    if (name.startsWith("NUM") && name.size() >= 4 && name.size() <= 5 && name.back().isDigit()) {
        static constexpr int pad[] = {
            kVK_ANSI_Keypad0, kVK_ANSI_Keypad1, kVK_ANSI_Keypad2, kVK_ANSI_Keypad3, kVK_ANSI_Keypad4,
            kVK_ANSI_Keypad5, kVK_ANSI_Keypad6, kVK_ANSI_Keypad7, kVK_ANSI_Keypad8, kVK_ANSI_Keypad9
        };
        return pad[name.back().digitValue()];
    }
    if (name.startsWith("F")) {
        static constexpr int functions[] = {
            kVK_F1, kVK_F2, kVK_F3, kVK_F4, kVK_F5, kVK_F6, kVK_F7, kVK_F8, kVK_F9, kVK_F10,
            kVK_F11, kVK_F12, kVK_F13, kVK_F14, kVK_F15, kVK_F16, kVK_F17, kVK_F18, kVK_F19, kVK_F20
        };
        const int n = name.mid(1).toInt();
        if (n >= 1 && n <= 20) return functions[n - 1];
    }
    static const QHash<QString, int> named = {
        {"ENTER", kVK_Return}, {"RETURN", kVK_Return}, {"SPACE", kVK_Space}, {"TAB", kVK_Tab},
        {"ESC", kVK_Escape}, {"ESCAPE", kVK_Escape}, {"BACKSPACE", kVK_Delete}, {"BS", kVK_Delete},
        {"DEL", kVK_ForwardDelete}, {"DELETE", kVK_ForwardDelete}, {"INSERT", kVK_Help}, {"INS", kVK_Help},
        {"HOME", kVK_Home}, {"END", kVK_End}, {"PGUP", kVK_PageUp}, {"PAGEUP", kVK_PageUp},
        {"PGDOWN", kVK_PageDown}, {"PGDN", kVK_PageDown}, {"PAGEDOWN", kVK_PageDown},
        {"LEFT", kVK_LeftArrow}, {"RIGHT", kVK_RightArrow}, {"UP", kVK_UpArrow}, {"DOWN", kVK_DownArrow},
        {"CTRL", kVK_Control}, {"CONTROL", kVK_Control}, {"LCTRL", kVK_Control}, {"RCTRL", kVK_RightControl},
        {"SHIFT", kVK_Shift}, {"LSHIFT", kVK_Shift}, {"RSHIFT", kVK_RightShift},
        {"ALT", kVK_Option}, {"OPTION", kVK_Option}, {"LALT", kVK_Option}, {"RALT", kVK_RightOption},
        {"CMD", kVK_Command}, {"COMMAND", kVK_Command}, {"LCMD", kVK_Command}, {"LCOMMAND", kVK_Command},
        {"RCMD", kVK_RightCommand}, {"RCOMMAND", kVK_RightCommand},
        {"META", kVK_Command}, {"LMETA", kVK_Command}, {"RMETA", kVK_RightCommand},
        {"WIN", kVK_Command}, {"LWIN", kVK_Command}, {"RWIN", kVK_RightCommand},
        {"CAPSLOCK", kVK_CapsLock},
        {"NUM+", kVK_ANSI_KeypadPlus}, {"NUMPLUS", kVK_ANSI_KeypadPlus},
        {"NUM-", kVK_ANSI_KeypadMinus}, {"NUM*", kVK_ANSI_KeypadMultiply},
        {"NUM/", kVK_ANSI_KeypadDivide}, {"NUM.", kVK_ANSI_KeypadDecimal},
        {"NUMENTER", kVK_ANSI_KeypadEnter},
        {"+", kVK_ANSI_Equal}, {"-", kVK_ANSI_Minus}, {"=", kVK_ANSI_Equal},
        {",", kVK_ANSI_Comma}, {".", kVK_ANSI_Period}, {"/", kVK_ANSI_Slash},
        {";", kVK_ANSI_Semicolon}, {"'", kVK_ANSI_Quote},
        {"[", kVK_ANSI_LeftBracket}, {"]", kVK_ANSI_RightBracket},
        {"\\", kVK_ANSI_Backslash}, {"`", kVK_ANSI_Grave}
    };
    return named.value(name, -1);
}

bool readPointer(QPoint& position) {
    auto event = CGEventCreate(nullptr);
    if (!event) return false;
    const auto pt = CGEventGetLocation(event);
    CFRelease(event);
    position = QPoint(qRound(pt.x), qRound(pt.y));
    return true;
}

bool sampleMouse(PollingMouseRecorder::Sample& s, bool readKeys) {
    if (!readPointer(s.position)) return false;
    s.down = {
        bool(CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft)),
        bool(CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonRight)),
        bool(CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonCenter))
    };
    if (readKeys) {
        struct KeyEntry { int code; const char* name; };
        static constexpr KeyEntry kPollKeys[] = {
            {kVK_ANSI_A, "A"}, {kVK_ANSI_B, "B"}, {kVK_ANSI_C, "C"}, {kVK_ANSI_D, "D"},
            {kVK_ANSI_E, "E"}, {kVK_ANSI_F, "F"}, {kVK_ANSI_G, "G"}, {kVK_ANSI_H, "H"},
            {kVK_ANSI_I, "I"}, {kVK_ANSI_J, "J"}, {kVK_ANSI_K, "K"}, {kVK_ANSI_L, "L"},
            {kVK_ANSI_M, "M"}, {kVK_ANSI_N, "N"}, {kVK_ANSI_O, "O"}, {kVK_ANSI_P, "P"},
            {kVK_ANSI_Q, "Q"}, {kVK_ANSI_R, "R"}, {kVK_ANSI_S, "S"}, {kVK_ANSI_T, "T"},
            {kVK_ANSI_U, "U"}, {kVK_ANSI_V, "V"}, {kVK_ANSI_W, "W"}, {kVK_ANSI_X, "X"},
            {kVK_ANSI_Y, "Y"}, {kVK_ANSI_Z, "Z"},
            {kVK_ANSI_0, "0"}, {kVK_ANSI_1, "1"}, {kVK_ANSI_2, "2"}, {kVK_ANSI_3, "3"},
            {kVK_ANSI_4, "4"}, {kVK_ANSI_5, "5"}, {kVK_ANSI_6, "6"}, {kVK_ANSI_7, "7"},
            {kVK_ANSI_8, "8"}, {kVK_ANSI_9, "9"},
            {kVK_Return, "Enter"}, {kVK_Space, "Space"}, {kVK_Tab, "Tab"},
            {kVK_Delete, "Backspace"}, {kVK_ForwardDelete, "Delete"},
            {kVK_Home, "Home"}, {kVK_End, "End"}, {kVK_PageUp, "PageUp"}, {kVK_PageDown, "PageDown"},
            {kVK_LeftArrow, "Left"}, {kVK_RightArrow, "Right"}, {kVK_UpArrow, "Up"}, {kVK_DownArrow, "Down"},
            {kVK_F1, "F1"}, {kVK_F2, "F2"}, {kVK_F3, "F3"}, {kVK_F4, "F4"},
            {kVK_F5, "F5"}, {kVK_F6, "F6"}, {kVK_F7, "F7"}, {kVK_F8, "F8"},
            {kVK_F9, "F9"}, {kVK_F10, "F10"}, {kVK_F11, "F11"}, {kVK_F12, "F12"},
            {kVK_Control, "Ctrl"}, {kVK_RightControl, "Ctrl"},
            {kVK_Shift, "Shift"}, {kVK_RightShift, "Shift"},
            {kVK_Option, "Alt"}, {kVK_RightOption, "Alt"},
            {kVK_Command, "Cmd"}, {kVK_RightCommand, "Cmd"},
            {kVK_CapsLock, "CapsLock"},
            {kVK_ANSI_Minus, "-"}, {kVK_ANSI_Equal, "="},
            {kVK_ANSI_Comma, ","}, {kVK_ANSI_Period, "."}, {kVK_ANSI_Slash, "/"},
            {kVK_ANSI_Semicolon, ";"}, {kVK_ANSI_Quote, "'"},
            {kVK_ANSI_LeftBracket, "["}, {kVK_ANSI_RightBracket, "]"},
            {kVK_ANSI_Backslash, "\\"}, {kVK_ANSI_Grave, "`"},
            {kVK_ANSI_Keypad0, "Num0"}, {kVK_ANSI_Keypad1, "Num1"}, {kVK_ANSI_Keypad2, "Num2"},
            {kVK_ANSI_Keypad3, "Num3"}, {kVK_ANSI_Keypad4, "Num4"}, {kVK_ANSI_Keypad5, "Num5"},
            {kVK_ANSI_Keypad6, "Num6"}, {kVK_ANSI_Keypad7, "Num7"}, {kVK_ANSI_Keypad8, "Num8"},
            {kVK_ANSI_Keypad9, "Num9"}, {kVK_ANSI_KeypadPlus, "Num+"}, {kVK_ANSI_KeypadMinus, "Num-"},
            {kVK_ANSI_KeypadMultiply, "Num*"}, {kVK_ANSI_KeypadDivide, "Num/"},
            {kVK_ANSI_KeypadDecimal, "Num."}, {kVK_ANSI_KeypadEnter, "Enter"},
        };
        for (const auto& e : kPollKeys) {
            if (CGEventSourceKeyState(kCGEventSourceStateCombinedSessionState, static_cast<CGKeyCode>(e.code))) {
                s.keysDown.insert(QString::fromLatin1(e.name));
            }
        }
    }
    return true;
}

bool isPureModifierToken(const QString& p) {
    return p == QStringLiteral("CTRL") || p == QStringLiteral("CONTROL") ||
           p == QStringLiteral("LCTRL") || p == QStringLiteral("RCTRL") ||
           p == QStringLiteral("ALT") || p == QStringLiteral("OPTION") ||
           p == QStringLiteral("LALT") || p == QStringLiteral("RALT") ||
           p == QStringLiteral("SHIFT") || p == QStringLiteral("LSHIFT") || p == QStringLiteral("RSHIFT") ||
           p == QStringLiteral("CMD") || p == QStringLiteral("COMMAND") ||
           p == QStringLiteral("META") || p == QStringLiteral("WIN") || p == QStringLiteral("SUPER");
}

bool parseMacShortcut(const QString& shortcut, UInt32& outMask, int& outCode) {
    outMask = 0;
    outCode = -1;
    QStringList mods;
    QString keyUpper;
    if (normalizeHotkeyTokens(shortcut, mods, keyUpper)) {
        UInt32 m = 0;
        bool modsOk = true;
        for (const QString& mod : mods) {
            if (mod == QStringLiteral("CMD") || mod == QStringLiteral("COMMAND") || mod == QStringLiteral("CTRL") || mod == QStringLiteral("CONTROL"))
                m |= cmdKey;
            else if (mod == QStringLiteral("META")) m |= controlKey;
            else if (mod == QStringLiteral("ALT") || mod == QStringLiteral("OPTION")) m |= optionKey;
            else if (mod == QStringLiteral("SHIFT")) m |= shiftKey;
            else { modsOk = false; break; }
        }
        if (modsOk && !isPureModifierToken(keyUpper)) {
            const int kc = keyCodeFor(keyUpper);
            if (kc >= 0) {
                outMask = m;
                outCode = kc;
                return true;
            }
        }
    }
    const auto seq = QKeySequence::fromString(shortcut, QKeySequence::PortableText);
    if (seq.count() != 1) return false;
    const auto combo = seq[0];
    const auto qmods = combo.keyboardModifiers();
    QString name = QKeySequence(combo.key()).toString(QKeySequence::PortableText);
    if (name.isEmpty() || isPureModifierToken(name.trimmed().toUpper())) return false;
    if (qmods.testFlag(Qt::KeypadModifier)) {
        name = (name == QStringLiteral("+")) ? QStringLiteral("NUMPLUS") : (QStringLiteral("NUM") + name);
    }
    outCode = keyCodeFor(name);
    if (outCode < 0) return false;
    if (qmods.testFlag(Qt::ControlModifier)) outMask |= cmdKey;
    if (qmods.testFlag(Qt::MetaModifier)) outMask |= controlKey;
    if (qmods.testFlag(Qt::AltModifier)) outMask |= optionKey;
    if (qmods.testFlag(Qt::ShiftModifier)) outMask |= shiftKey;
    return true;
}

class MacInputInjector final : public IInputInjector {
    std::array<bool, 3> pressed{};
    static constexpr std::array<int, 8> kModCodes = {
        kVK_Control, kVK_RightControl,
        kVK_Shift, kVK_RightShift,
        kVK_Option, kVK_RightOption,
        kVK_Command, kVK_RightCommand
    };
    std::array<bool, 8> modKeysDown{};
    uint64_t modifiers = 0;
    static constexpr CGMouseButton buttons[] = {kCGMouseButtonLeft, kCGMouseButtonRight, kCGMouseButtonCenter};

    static int modIndexFor(int code) {
        for (std::size_t i = 0; i < kModCodes.size(); ++i) {
            if (kModCodes[i] == code) return static_cast<int>(i);
        }
        return -1;
    }

    void recomputeModifiers() {
        uint64_t m = 0;
        if (modKeysDown[0] || modKeysDown[1]) m |= kCGEventFlagMaskControl;
        if (modKeysDown[2] || modKeysDown[3]) m |= kCGEventFlagMaskShift;
        if (modKeysDown[4] || modKeysDown[5]) m |= kCGEventFlagMaskAlternate;
        if (modKeysDown[6] || modKeysDown[7]) m |= kCGEventFlagMaskCommand;
        modifiers = m;
    }

    bool mouseButton(MouseButton button, bool down, int clicks = 1) {
        static constexpr CGEventType types[][2] = {
            {kCGEventLeftMouseUp, kCGEventLeftMouseDown},
            {kCGEventRightMouseUp, kCGEventRightMouseDown},
            {kCGEventOtherMouseUp, kCGEventOtherMouseDown}
        };
        QPoint cursor;
        if (!AXIsProcessTrusted() || !readPointer(cursor)) return false;
        const auto i = static_cast<unsigned>(button);
        auto ev = CGEventCreateMouseEvent(nullptr, types[i][down],
                                           CGPointMake(cursor.x(), cursor.y()), buttons[i]);
        if (!ev) return false;
        CGEventSetIntegerValueField(ev, kCGMouseEventClickState, clicks);
        CGEventPost(kCGHIDEventTap, ev);
        CFRelease(ev);
        pressed[i] = down;
        return true;
    }

    bool sendKey(int code, bool down) {
        if (code < 0 || !AXIsProcessTrusted()) return false;
        auto event = CGEventCreateKeyboardEvent(nullptr, CGKeyCode(code), down);
        if (!event) return false;
        const int mIdx = modIndexFor(code);
        if (mIdx >= 0) {
            modKeysDown[static_cast<std::size_t>(mIdx)] = down;
            recomputeModifiers();
        }
        CGEventSetFlags(event, static_cast<CGEventFlags>(modifiers));
        CGEventPost(kCGHIDEventTap, event);
        CFRelease(event);
        return true;
    }

public:
    void releaseHeldInputs() override {
        for (std::size_t i = 0; i < pressed.size(); ++i) {
            if (pressed[i]) {
                mouseButton(static_cast<MouseButton>(i), false);
            }
        }
        for (std::size_t i = 0; i < modKeysDown.size(); ++i) {
            if (modKeysDown[i]) {
                sendKey(kModCodes[i], false);
            }
        }
        pressed.fill(false);
        modKeysDown.fill(false);
        modifiers = 0;
    }

    bool moveMouse(int x, int y) override {
        if (!AXIsProcessTrusted()) return false;
        static constexpr CGEventType drag[] = {kCGEventLeftMouseDragged, kCGEventRightMouseDragged, kCGEventOtherMouseDragged};
        auto type = kCGEventMouseMoved;
        auto button = kCGMouseButtonLeft;
        for (std::size_t i = 0; i < pressed.size(); ++i) {
            if (pressed[i]) { type = drag[i]; button = buttons[i]; break; }
        }
        auto event = CGEventCreateMouseEvent(nullptr, type, CGPointMake(x, y), button);
        if (!event) return false;
        CGEventPost(kCGHIDEventTap, event);
        CFRelease(event);
        return true;
    }
    bool moveMouseRelative(int dx, int dy) override {
        QPoint cur;
        return readPointer(cur) && moveMouse(cur.x() + dx, cur.y() + dy);
    }
    bool mouseDown(MouseButton button) override { return mouseButton(button, true); }
    bool mouseUp(MouseButton button) override { return mouseButton(button, false); }
    bool mouseClick(MouseButton button, bool twice = false) override {
        for (int i = 1; i <= (twice ? 2 : 1); ++i) {
            if (!mouseButton(button, true, i)) return false;
            QThread::msleep(12);
            if (!mouseButton(button, false, i)) return false;
            if (twice && i == 1) QThread::msleep(40);
        }
        return true;
    }
    bool mouseScroll(int delta) override {
        if (!AXIsProcessTrusted()) return false;
        if (delta == 0) return true;
        int lines = delta / 120;
        if (lines == 0) lines = (delta > 0) ? 1 : -1;
        auto event = CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, lines);
        if (!event) return false;
        CGEventPost(kCGHIDEventTap, event);
        CFRelease(event);
        return true;
    }
    bool keyDown(const QString& name) override { return sendKey(keyCodeFor(name), true); }
    bool keyUp(const QString& name) override { return sendKey(keyCodeFor(name), false); }
    bool keyPress(const QString& name, bool alt, bool ctrl, bool shift) override {
        const int code = keyCodeFor(name);
        if (code < 0) return false;
        QVector<int> chord;
        if (ctrl && !(modifiers & kCGEventFlagMaskControl)) chord << kVK_Control;
        if (alt && !(modifiers & kCGEventFlagMaskAlternate)) chord << kVK_Option;
        if (shift && !(modifiers & kCGEventFlagMaskShift)) chord << kVK_Shift;
        chord << code;
        qsizetype i = 0;
        while (i < chord.size() && sendKey(chord.at(i), true)) ++i;
        bool ok = i == chord.size();
        if (ok) QThread::msleep(15);
        while (i > 0) ok = sendKey(chord.at(--i), false) && ok;
        return ok;
    }
    bool typeText(const QString& text) override {
        if (!AXIsProcessTrusted()) return false;
        QString normalized = text;
        normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        const UniChar* chars = reinterpret_cast<const UniChar*>(normalized.utf16());
        for (qsizetype i = 0; i < normalized.size();) {
            const QChar ch = normalized.at(i);
            if (ch == QLatin1Char('\n') || ch == QLatin1Char('\t')) {
                const CGKeyCode kc = (ch == QLatin1Char('\n')) ? kVK_Return : kVK_Tab;
                for (bool down : {true, false}) {
                    auto event = CGEventCreateKeyboardEvent(nullptr, kc, down);
                    if (!event) return false;
                    CGEventSetFlags(event, 0);
                    CGEventPost(kCGHIDEventTap, event);
                    CFRelease(event);
                }
                ++i;
                continue;
            }
            const int length = ch.isHighSurrogate() && i + 1 < normalized.size() &&
                               normalized.at(i + 1).isLowSurrogate() ? 2 : 1;
            for (bool down : {true, false}) {
                auto event = CGEventCreateKeyboardEvent(nullptr, 0, down);
                if (!event) return false;
                CGEventSetFlags(event, 0);
                CGEventKeyboardSetUnicodeString(event, length, chars + i);
                CGEventPost(kCGHIDEventTap, event);
                CFRelease(event);
            }
            i += length;
        }
        return true;
    }
    QPoint cursorPos() const override {
        QPoint cur;
        readPointer(cur);
        return cur;
    }
};

class MacScreenCapturer final : public IScreenCapturer {
public:
    QRect virtualScreenGeometry() const override {
        QRect bounds;
        for (auto* screen : QGuiApplication::screens()) bounds |= screen->geometry();
        return bounds;
    }
    double devicePixelRatio() const override {
        auto* screen = QGuiApplication::primaryScreen();
        return screen ? screen->devicePixelRatio() : 1.;
    }
    QImage capture(const QRect& region = {}) override {
        if (!qGuiApp || QThread::currentThread() != qGuiApp->thread()) return {};
        const auto geometry = virtualScreenGeometry();
        const auto rect = region.isEmpty() ? geometry : region.intersected(geometry);
        if (rect.isEmpty()) return {};

        QVector<QScreen*> intersected;
        for (auto* screen : QGuiApplication::screens()) {
            if (!rect.intersected(screen->geometry()).isEmpty()) {
                intersected.append(screen);
            }
        }
        if (intersected.isEmpty()) return {};

        // Single-display capture: return native DPR directly (no rescaling to primary DPR).
        if (intersected.size() == 1) {
            QScreen* screen = intersected.first();
            const QRect part = rect.intersected(screen->geometry());
            const auto local = part.topLeft() - screen->geometry().topLeft();
            const auto pixels = screen->grabWindow(0, local.x(), local.y(), part.width(), part.height());
            if (pixels.isNull()) return {};
            if (part == rect) {
                return pixels.toImage().convertToFormat(QImage::Format_ARGB32);
            }
            const qreal nativeScale = screen->devicePixelRatio() > 0.0 ? screen->devicePixelRatio() : 1.0;
            QImage canvas(QSize(std::max(1, qRound(rect.width() * nativeScale)),
                                std::max(1, qRound(rect.height() * nativeScale))),
                          QImage::Format_ARGB32);
            if (canvas.isNull()) return {};
            canvas.fill(Qt::black);
            QPainter painter(&canvas);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            const QRectF target((part.topLeft() - rect.topLeft()) * nativeScale, part.size() * nativeScale);
            painter.drawPixmap(target, pixels, QRectF(pixels.rect()));
            painter.end();
            return canvas;
        }

        // Multi-display span: use max DPR among intersected displays.
        qreal scale = 1.0;
        for (auto* screen : intersected) {
            scale = std::max(scale, screen->devicePixelRatio());
        }
        QImage canvas(QSize(std::max(1, qRound(rect.width() * scale)),
                            std::max(1, qRound(rect.height() * scale))),
                      QImage::Format_ARGB32);
        if (canvas.isNull()) return {};
        canvas.fill(Qt::black);
        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        bool read = false;
        for (auto* screen : intersected) {
            const QRect part = rect.intersected(screen->geometry());
            if (part.isEmpty()) continue;
            const auto local = part.topLeft() - screen->geometry().topLeft();
            const auto pixels = screen->grabWindow(0, local.x(), local.y(), part.width(), part.height());
            if (pixels.isNull()) continue;
            const QRectF target((part.topLeft() - rect.topLeft()) * scale, part.size() * scale);
            painter.drawPixmap(target, pixels, QRectF(pixels.rect()));
            read = true;
        }
        painter.end();
        return read ? canvas : QImage();
    }
};

// Pair an on-screen window ID with its owner PID. Resolve the matching
// Accessibility window just before acting, and reject ambiguous title matches.
using OwnedCF = std::unique_ptr<const void, decltype(&CFRelease)>;

OwnedCF axAttribute(AXUIElementRef element, CFStringRef attribute) {
    CFTypeRef value = nullptr;
    if (element) AXUIElementCopyAttributeValue(element, attribute, &value);
    return OwnedCF(value, &CFRelease);
}

AXUIElementRef asElement(CFTypeRef ref) {
    if (!ref || CFGetTypeID(ref) != AXUIElementGetTypeID()) return nullptr;
    return static_cast<AXUIElementRef>(const_cast<void*>(ref));
}

QString asString(CFTypeRef value) {
    return value && CFGetTypeID(value) == CFStringGetTypeID()
        ? QString::fromCFString(static_cast<CFStringRef>(value)) : QString();
}

int asInteger(CFTypeRef value) {
    int result = 0;
    if (value && CFGetTypeID(value) == CFNumberGetTypeID())
        CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberIntType, &result);
    return result;
}

QRect axWindowGeometry(AXUIElementRef w) {
    if (!w) return {};
    const auto posVal = axAttribute(w, kAXPositionAttribute);
    const auto sizeVal = axAttribute(w, kAXSizeAttribute);
    CGPoint pt{};
    CGSize sz{};
    if (!posVal || !sizeVal) return {};
    if (CFGetTypeID(posVal.get()) != AXValueGetTypeID() || CFGetTypeID(sizeVal.get()) != AXValueGetTypeID()) return {};
    if (!AXValueGetValue(static_cast<AXValueRef>(posVal.get()), static_cast<AXValueType>(kAXValueCGPointType), &pt)) return {};
    if (!AXValueGetValue(static_cast<AXValueRef>(sizeVal.get()), static_cast<AXValueType>(kAXValueCGSizeType), &sz)) return {};
    return QRect(qRound(pt.x), qRound(pt.y), std::max(0, qRound(sz.width)), std::max(0, qRound(sz.height)));
}

int rectDistance(const QRect& a, const QRect& b) {
    return std::abs(a.x() - b.x()) + std::abs(a.y() - b.y()) +
           std::abs(a.width() - b.width()) + std::abs(a.height() - b.height());
}

class MacWindowManager final : public IWindowManager {
    static QVector<WindowInfo> windows(CGWindowID selected = kCGNullWindowID) {
        const auto mode = selected ? kCGWindowListOptionIncludingWindow : kCGWindowListOptionAll;
        const OwnedCF array(CGWindowListCopyWindowInfo(mode, selected), &CFRelease);
        const auto entries = static_cast<CFArrayRef>(array.get());
        QVector<WindowInfo> result;
        if (!entries) return result;

        struct AxWinEntry {
            QString title;
            QRect bounds;
        };
        const bool axTrusted = AXIsProcessTrusted();
        QHash<int, QVector<AxWinEntry>> axCache;
        auto resolveAxTitle = [&](int pid, const QRect& geom) -> QString {
            if (!axTrusted || pid <= 0 || geom.isEmpty()) return {};
            if (!axCache.contains(pid)) {
                QVector<AxWinEntry> list;
                const OwnedCF owner(AXUIElementCreateApplication(pid_t(pid)), &CFRelease);
                const auto children = axAttribute(asElement(owner.get()), kAXWindowsAttribute);
                if (children && CFGetTypeID(children.get()) == CFArrayGetTypeID()) {
                    const auto arr = static_cast<CFArrayRef>(children.get());
                    for (CFIndex j = 0; j < CFArrayGetCount(arr); ++j) {
                        const auto w = asElement(CFArrayGetValueAtIndex(arr, j));
                        if (!w) continue;
                        list.append({asString(axAttribute(w, kAXTitleAttribute).get()), axWindowGeometry(w)});
                    }
                }
                axCache.insert(pid, std::move(list));
            }
            QString bestTitle;
            int bestDist = 17; // <= ~4px per edge
            for (const auto& entry : axCache.value(pid)) {
                if (entry.title.isEmpty() || entry.bounds.isEmpty()) continue;
                const int d = rectDistance(entry.bounds, geom);
                if (d < bestDist) {
                    bestDist = d;
                    bestTitle = entry.title;
                }
            }
            return bestTitle;
        };

        for (CFIndex i = 0; i < CFArrayGetCount(entries); ++i) {
            const auto entry = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(entries, i));
            auto get = [entry](CFStringRef key) { return CFDictionaryGetValue(entry, key); };
            if (asInteger(get(kCGWindowLayer)) != 0) continue;
            const auto pid = asInteger(get(kCGWindowOwnerPID));
            const auto id = asInteger(get(kCGWindowNumber));
            if (pid <= 0 || !id) continue;
            WindowInfo info;
            CGRect frame{};
            const auto bounds = static_cast<CFDictionaryRef>(get(kCGWindowBounds));
            if (bounds && CGRectMakeWithDictionaryRepresentation(bounds, &frame))
                info.geometry = QRect(qRound(frame.origin.x), qRound(frame.origin.y),
                                      qRound(frame.size.width), qRound(frame.size.height));
            info.title = asString(get(kCGWindowName));
            if (info.title.isEmpty()) {
                info.title = resolveAxTitle(pid, info.geometry);
            }
            if (info.title.isEmpty()) continue;
            info.processName = asString(get(kCGWindowOwnerName));
            info.handle = (uint64_t(pid) << 32) | uint32_t(id);
            info.visible = get(kCGWindowIsOnscreen) == kCFBooleanTrue;
            result.append(info);
        }
        return result;
    }

    template<class Operation>
    static bool apply(uint64_t handle, Operation operation) {
        if (!handle || !AXIsProcessTrusted()) return false;
        const auto targets = windows(CGWindowID(handle));
        if (targets.size() != 1 || targets.first().handle != handle) return false;
        const WindowInfo& target = targets.first();
        const OwnedCF owner(AXUIElementCreateApplication(pid_t(handle >> 32)), &CFRelease);
        auto app = asElement(owner.get());
        const auto children = axAttribute(app, kAXWindowsAttribute);
        if (!children || CFGetTypeID(children.get()) != CFArrayGetTypeID()) return false;
        const auto array = static_cast<CFArrayRef>(children.get());

        AXUIElementRef bestTitleBounds = nullptr;
        int bestTitleBoundsDist = 17;
        AXUIElementRef bestBoundsOnly = nullptr;
        int bestBoundsOnlyDist = 17;
        AXUIElementRef uniqueTitleMatch = nullptr;
        int titleMatchCount = 0;

        for (CFIndex i = 0; i < CFArrayGetCount(array); ++i) {
            const auto w = asElement(CFArrayGetValueAtIndex(array, i));
            if (!w) continue;
            const QString wt = asString(axAttribute(w, kAXTitleAttribute).get());
            const bool titleEq = (!target.title.isEmpty() && wt == target.title);
            if (titleEq) {
                ++titleMatchCount;
                uniqueTitleMatch = w;
            }
            if (!target.geometry.isEmpty()) {
                const QRect wg = axWindowGeometry(w);
                if (!wg.isEmpty()) {
                    const int d = rectDistance(wg, target.geometry);
                    if (titleEq && d < bestTitleBoundsDist) {
                        bestTitleBoundsDist = d;
                        bestTitleBounds = w;
                    }
                    if (d < bestBoundsOnlyDist) {
                        bestBoundsOnlyDist = d;
                        bestBoundsOnly = w;
                    }
                }
            }
        }

        AXUIElementRef match = bestTitleBounds;
        if (!match && bestBoundsOnly) match = bestBoundsOnly;
        if (!match && titleMatchCount == 1) match = uniqueTitleMatch;
        return match && operation(app, match);
    }
public:
    QVector<WindowInfo> listWindows() const override { return windows(); }
    uint64_t findWindowByTitle(const QString& target) const override {
        if (target.trimmed().isEmpty()) return 0;
        for (const auto& w : windows()) if (w.title.contains(target, Qt::CaseInsensitive)) return w.handle;
        return 0;
    }
    bool activateWindow(uint64_t handle) override {
        return apply(handle, [](AXUIElementRef app, AXUIElementRef window) {
            AXUIElementSetAttributeValue(window, kAXMinimizedAttribute, kCFBooleanFalse);
            AXUIElementSetAttributeValue(app, kAXFrontmostAttribute, kCFBooleanTrue);
            return AXUIElementPerformAction(window, kAXRaiseAction) == kAXErrorSuccess;
        });
    }
    bool closeWindow(uint64_t handle) override {
        return apply(handle, [](AXUIElementRef, AXUIElementRef window) {
            const auto button = axAttribute(window, kAXCloseButtonAttribute);
            auto element = asElement(button.get());
            return element && AXUIElementPerformAction(element, kAXPressAction) == kAXErrorSuccess;
        });
    }
    bool minimizeWindow(uint64_t handle) override {
        return apply(handle, [](AXUIElementRef, AXUIElementRef window) {
            return AXUIElementSetAttributeValue(window, kAXMinimizedAttribute, kCFBooleanTrue) == kAXErrorSuccess;
        });
    }
    bool maximizeWindow(uint64_t handle) override {
        if (!handle) return false;
        const auto targets = windows(CGWindowID(handle));
        if (targets.isEmpty()) return false;
        auto* screen = QGuiApplication::screenAt(targets.first().geometry.center());
        return screen && moveResizeWindow(handle, screen->availableGeometry());
    }
    bool moveResizeWindow(uint64_t handle, const QRect& rect) override {
        if (rect.isEmpty()) return false;
        return apply(handle, [rect](AXUIElementRef, AXUIElementRef window) {
            const CGPoint pos = CGPointMake(rect.x(), rect.y());
            const CGSize size = CGSizeMake(rect.width(), rect.height());
            const OwnedCF origin(AXValueCreate(static_cast<AXValueType>(kAXValueCGPointType), &pos), &CFRelease);
            const OwnedCF extent(AXValueCreate(static_cast<AXValueType>(kAXValueCGSizeType), &size), &CFRelease);
            return origin && extent &&
                AXUIElementSetAttributeValue(window, kAXPositionAttribute, origin.get()) == kAXErrorSuccess &&
                AXUIElementSetAttributeValue(window, kAXSizeAttribute, extent.get()) == kAXErrorSuccess;
        });
    }
    QString foregroundWindowTitle() const override {
        if (!AXIsProcessTrusted()) return {};
        const OwnedCF system(AXUIElementCreateSystemWide(), &CFRelease);
        const auto app = axAttribute(asElement(system.get()), kAXFocusedApplicationAttribute);
        const auto window = axAttribute(asElement(app.get()), kAXFocusedWindowAttribute);
        return asString(axAttribute(asElement(window.get()), kAXTitleAttribute).get());
    }
};

class MacHotkeyService final : public QObject, public IGlobalHotkeyService {
    static constexpr OSType signature = 0x4f414d4b; // OAMK
    EventHandlerRef handler = nullptr;
    QHash<int, EventHotKeyRef> keys;
    HotkeyCallback callback;

    static OSStatus onHotkey(EventHandlerCallRef, EventRef event, void* context) {
        auto* service = static_cast<MacHotkeyService*>(context);
        EventHotKeyID info{};
        if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, nullptr,
                              sizeof(info), nullptr, &info) != noErr || info.signature != signature)
            return eventNotHandledErr;
        const int id = static_cast<int>(info.id);
        QTimer::singleShot(0, service, [service, id] {
            if (service->callback && service->keys.contains(id)) service->callback(id);
        });
        return noErr;
    }

public:
    MacHotkeyService() {
        const EventTypeSpec events[] = {{kEventClassKeyboard, kEventHotKeyPressed}};
        InstallEventHandler(GetApplicationEventTarget(), &onHotkey, 1, events, this, &handler);
    }
    ~MacHotkeyService() override {
        unregisterAll();
        if (handler) RemoveEventHandler(handler);
    }
    void setCallback(HotkeyCallback cb) override { callback = std::move(cb); }
    bool registerHotkey(int id, const QString& shortcut) override {
        if (!handler) return false;
        UInt32 mask = 0;
        int code = -1;
        if (!parseMacShortcut(shortcut, mask, code)) return false;
        unregisterHotkey(id);
        EventHotKeyRef ref = nullptr;
        const EventHotKeyID key{ signature, static_cast<UInt32>(id) };
        if (RegisterEventHotKey(code, mask, key, GetApplicationEventTarget(), 0, &ref) != noErr)
            return false;
        keys.insert(id, ref);
        return true;
    }
    void unregisterHotkey(int id) override {
        if (auto ref = keys.take(id)) UnregisterEventHotKey(ref);
    }
    void unregisterAll() override {
        for (auto ref : std::as_const(keys)) UnregisterEventHotKey(ref);
        keys.clear();
    }
};

} // namespace

PlatformBackend createNativePlatform() {
    PlatformBackend b;
    b.input = std::make_shared<MacInputInjector>();
    b.screen = std::make_shared<MacScreenCapturer>();
    b.windows = std::make_shared<MacWindowManager>();
    b.recorder = std::make_shared<PollingMouseRecorder>(&sampleMouse);
    b.hotkeys = std::make_shared<MacHotkeyService>();
    b.backendName = QStringLiteral("CoreGraphics (macOS)");
    b.ensurePermissions = [](bool promptUser, QString* diag) {
        const void* keys[] = { kAXTrustedCheckOptionPrompt };
        const void* values[] = { promptUser ? kCFBooleanTrue : kCFBooleanFalse };
        CFDictionaryRef opts = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 1,
                                                  &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        const bool axTrusted = AXIsProcessTrustedWithOptions(opts);
        if (opts) CFRelease(opts);
        bool screenTrusted = CGPreflightScreenCaptureAccess();
        if (!screenTrusted && promptUser) screenTrusted = CGRequestScreenCaptureAccess();
        if (axTrusted && screenTrusted) return true;
        if (diag) {
            *diag = QStringLiteral("macOS requires Accessibility and Screen Recording permissions for OpenAMK in System Settings → Privacy & Security.");
        }
        return false;
    };
    return b;
}

} // namespace openamk

#endif // __APPLE__

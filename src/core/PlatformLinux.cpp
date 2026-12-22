#if defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)

#include "core/Platform.hpp"
#include "core/PollingMouseRecorder.hpp"

#include <QGuiApplication>
#include <QHash>
#include <QKeySequence>
#include <QProcessEnvironment>
#include <QScreen>
#include <QPixmap>
#include <QStringList>
#include <QThread>
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <memory>
#include <utility>

// Keep Xlib's KeyPress, None, Bool and Status macros out of Qt headers.
#include <xcb/xcb.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>

namespace openamk {

namespace {

bool detectWayland() {
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    return env.value(QStringLiteral("XDG_SESSION_TYPE")).compare(QStringLiteral("wayland"), Qt::CaseInsensitive) == 0 ||
           !env.value(QStringLiteral("WAYLAND_DISPLAY")).isEmpty();
}

unsigned int buttonToX11(MouseButton btn) {
    switch (btn) {
        case MouseButton::Right:  return 3;
        case MouseButton::Middle: return 2;
        case MouseButton::Left:
        default:                  return 1;
    }
}

KeySym keyNameToKeySym(const QString& keyName) {
    const QString k = keyName.trimmed().toUpper();
    if (k == QStringLiteral("ENTER") || k == QStringLiteral("RETURN")) return XK_Return;
    if (k == QStringLiteral("ESC") || k == QStringLiteral("ESCAPE")) return XK_Escape;
    if (k == QStringLiteral("SPACE")) return XK_space;
    if (k == QStringLiteral("TAB")) return XK_Tab;
    if (k == QStringLiteral("BACKSPACE") || k == QStringLiteral("BS")) return XK_BackSpace;
    if (k == QStringLiteral("DELETE") || k == QStringLiteral("DEL")) return XK_Delete;
    if (k == QStringLiteral("INSERT") || k == QStringLiteral("INS")) return XK_Insert;
    if (k == QStringLiteral("HOME")) return XK_Home;
    if (k == QStringLiteral("END")) return XK_End;
    if (k == QStringLiteral("PAGEUP") || k == QStringLiteral("PGUP")) return XK_Page_Up;
    if (k == QStringLiteral("PAGEDOWN") || k == QStringLiteral("PGDN")) return XK_Page_Down;
    if (k == QStringLiteral("UP")) return XK_Up;
    if (k == QStringLiteral("DOWN")) return XK_Down;
    if (k == QStringLiteral("LEFT")) return XK_Left;
    if (k == QStringLiteral("RIGHT")) return XK_Right;
    if (k == QStringLiteral("CTRL") || k == QStringLiteral("CONTROL")) return XK_Control_L;
    if (k == QStringLiteral("ALT")) return XK_Alt_L;
    if (k == QStringLiteral("SHIFT")) return XK_Shift_L;
    if (k == QStringLiteral("WIN") || k == QStringLiteral("META")) return XK_Super_L;
    if (k.startsWith("NUM") && k.size() >= 4 && k.size() <= 5 && k.back().isDigit())
        return XK_KP_0 + k.back().digitValue();
    if (k.startsWith(QLatin1Char('F')) && k.size() <= 3) {
        bool ok = false;
        const int n = k.mid(1).toInt(&ok);
        if (ok && n >= 1 && n <= 24) return static_cast<KeySym>(XK_F1 + n - 1);
    }
    if (k.size() == 1 && k.at(0).unicode() < 128) return k.at(0).unicode();
    const QByteArray utf8 = keyName.toUtf8();
    return XStringToKeysym(utf8.constData());
}


bool parseLinuxShortcut(const QString& shortcut, uint16_t& outMask, KeySym& outSym) {
    outMask = 0;
    outSym = NoSymbol;
    QString norm = shortcut.trimmed();
    norm.replace(QStringLiteral("Num+"), QStringLiteral("NUM"), Qt::CaseInsensitive);
    const QStringList parts = norm.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    if (!parts.isEmpty()) {
        uint16_t m = 0;
        for (int i = 0; i + 1 < parts.size(); ++i) {
            const QString mod = parts.at(i).trimmed().toUpper();
            if (mod == QStringLiteral("CTRL") || mod == QStringLiteral("CONTROL")) m |= ControlMask;
            else if (mod == QStringLiteral("ALT")) m |= Mod1Mask;
            else if (mod == QStringLiteral("SHIFT")) m |= ShiftMask;
            else if (mod == QStringLiteral("WIN") || mod == QStringLiteral("META") || mod == QStringLiteral("SUPER")) m |= Mod4Mask;
            else return false;
        }
        const KeySym sym = keyNameToKeySym(parts.last());
        if (sym != NoSymbol) {
            outMask = m;
            outSym = sym;
            return true;
        }
    }
    const auto seq = QKeySequence::fromString(shortcut, QKeySequence::PortableText);
    if (seq.count() != 1) return false;
    const auto combo = seq[0];
    const auto mods = combo.keyboardModifiers();
    if (mods.testFlag(Qt::ShiftModifier)) outMask |= ShiftMask;
    if (mods.testFlag(Qt::ControlModifier)) outMask |= ControlMask;
    if (mods.testFlag(Qt::AltModifier)) outMask |= Mod1Mask;
    if (mods.testFlag(Qt::MetaModifier)) outMask |= Mod4Mask;
    QString name = QKeySequence(combo.key()).toString(QKeySequence::PortableText);
    if (mods.testFlag(Qt::KeypadModifier)) name.prepend(QStringLiteral("Num+"));
    outSym = keyNameToKeySym(name);
    return outSym != NoSymbol;
}

class X11DisplayHolder {
public:
    X11DisplayHolder() : dpy(XOpenDisplay(nullptr)) {}
    X11DisplayHolder(const X11DisplayHolder&) = delete;
    X11DisplayHolder& operator=(const X11DisplayHolder&) = delete;
    ~X11DisplayHolder() { if (dpy) XCloseDisplay(dpy); }
    Display* dpy = nullptr;
};

class LinuxInputInjector final : public IInputInjector {
public:
    bool moveMouse(int x, int y) override {
        if (!m_x.dpy) return false;
        XTestFakeMotionEvent(m_x.dpy, -1, x, y, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool moveMouseRelative(int dx, int dy) override {
        if (!m_x.dpy) return false;
        XTestFakeRelativeMotionEvent(m_x.dpy, dx, dy, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool mouseDown(MouseButton btn) override {
        if (!m_x.dpy) return false;
        XTestFakeButtonEvent(m_x.dpy, buttonToX11(btn), True, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool mouseUp(MouseButton btn) override {
        if (!m_x.dpy) return false;
        XTestFakeButtonEvent(m_x.dpy, buttonToX11(btn), False, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool mouseClick(MouseButton btn, bool doubleClick = false) override {
        const int count = doubleClick ? 2 : 1;
        bool ok = true;
        for (int i = 0; i < count; ++i) {
            ok = mouseDown(btn) && ok;
            QThread::msleep(12);
            ok = mouseUp(btn) && ok;
            if (i + 1 < count) QThread::msleep(40);
        }
        return ok;
    }
    bool mouseScroll(int delta) override {
        if (!m_x.dpy) return false;
        if (!delta) return true;
        const unsigned int btn = (delta >= 0) ? 4 : 5;
        const qint64 steps = std::max<qint64>(1, std::abs(qint64(delta)) / 120);
        if (steps > 1000) return false;
        for (qint64 i = 0; i < steps; ++i) {
            XTestFakeButtonEvent(m_x.dpy, btn, True, CurrentTime);
            XTestFakeButtonEvent(m_x.dpy, btn, False, CurrentTime);
        }
        XFlush(m_x.dpy);
        return true;
    }
    bool keyDown(const QString& keyName) override {
        if (!m_x.dpy) return false;
        const KeySym sym = keyNameToKeySym(keyName);
        if (sym == NoSymbol) return false;
        const KeyCode kc = XKeysymToKeycode(m_x.dpy, sym);
        if (kc == 0) return false;
        XTestFakeKeyEvent(m_x.dpy, kc, True, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool keyUp(const QString& keyName) override {
        if (!m_x.dpy) return false;
        const KeySym sym = keyNameToKeySym(keyName);
        if (sym == NoSymbol) return false;
        const KeyCode kc = XKeysymToKeycode(m_x.dpy, sym);
        if (kc == 0) return false;
        XTestFakeKeyEvent(m_x.dpy, kc, False, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool keyPress(const QString& keyName, bool alt = false, bool ctrl = false, bool shift = false) override {
        if (ctrl) keyDown(QStringLiteral("Ctrl"));
        if (alt) keyDown(QStringLiteral("Alt"));
        if (shift) keyDown(QStringLiteral("Shift"));
        const bool ok = keyDown(keyName) && (QThread::msleep(15), keyUp(keyName));
        if (shift) keyUp(QStringLiteral("Shift"));
        if (alt) keyUp(QStringLiteral("Alt"));
        if (ctrl) keyUp(QStringLiteral("Ctrl"));
        return ok;
    }
    bool typeText(const QString& text) override {
        if (!m_x.dpy) return false;
        // Resolve the complete string against the current layout before typing.
        // A missing glyph should be reported, not silently dropped.
        XkbStateRec state{};
        if (XkbGetState(m_x.dpy, XkbUseCoreKbd, &state) != Success) return false;
        struct Stroke { KeyCode code; bool shifted; };
        QVector<Stroke> sequence;
        const auto shiftCode = XKeysymToKeycode(m_x.dpy, XK_Shift_L);
        for (const auto ch : text.toUcs4()) {
            const KeySym sym = ch == '\n' || ch == '\r' ? XK_Return : ch == '\t' ? XK_Tab :
                               ch <= 255 ? ch : (0x01000000u | ch);
            const auto code = XKeysymToKeycode(m_x.dpy, sym);
            if (!code) return false;
            const auto match = [&](unsigned int mods) {
                unsigned int used = 0;
                KeySym result = NoSymbol;
                return XkbLookupKeySym(m_x.dpy, code, XkbBuildCoreState(mods, state.group),
                                       &used, &result) && result == sym;
            };
            const bool shifted = !match(state.mods);
            if (shifted && (!shiftCode || !match(state.mods | ShiftMask))) return false;
            sequence.append(Stroke{code, shifted});
        }
        for (const auto& stroke : std::as_const(sequence)) {
            if (stroke.shifted) XTestFakeKeyEvent(m_x.dpy, shiftCode, True, CurrentTime);
            XTestFakeKeyEvent(m_x.dpy, stroke.code, True, CurrentTime);
            XTestFakeKeyEvent(m_x.dpy, stroke.code, False, CurrentTime);
            if (stroke.shifted) XTestFakeKeyEvent(m_x.dpy, shiftCode, False, CurrentTime);
        }
        XFlush(m_x.dpy);
        return true;
    }
    QPoint cursorPos() const override {
        if (!m_x.dpy) return {};
        Window root = DefaultRootWindow(m_x.dpy);
        Window retRoot, retChild;
        int rx = 0, ry = 0, wx = 0, wy = 0;
        unsigned int mask = 0;
        XQueryPointer(m_x.dpy, root, &retRoot, &retChild, &rx, &ry, &wx, &wy, &mask);
        return QPoint(rx, ry);
    }

private:
    X11DisplayHolder m_x;
};

class LinuxScreenCapturer final : public IScreenCapturer {
public:
    QRect virtualScreenGeometry() const override {
        if (!m_x.dpy) {
            if (QScreen* scr = QGuiApplication::primaryScreen()) return scr->virtualGeometry();
            return QRect(0, 0, 1920, 1080);
        }
        const int scr = DefaultScreen(m_x.dpy);
        return QRect(0, 0, DisplayWidth(m_x.dpy, scr), DisplayHeight(m_x.dpy, scr));
    }
    double devicePixelRatio() const override {
        if (QScreen* scr = QGuiApplication::primaryScreen()) return scr->devicePixelRatio();
        return 1.0;
    }
    QImage capture(const QRect& region = QRect()) override {
        const QRect full = virtualScreenGeometry();
        const QRect bounds = region.isEmpty() ? full : region.intersected(full);
        if (bounds.isEmpty()) return {};
        if (!m_x.dpy) {
            if (QScreen* scr = QGuiApplication::primaryScreen()) {
                return scr->grabWindow(0, bounds.x(), bounds.y(), bounds.width(), bounds.height()).toImage();
            }
            return {};
        }
        Window root = DefaultRootWindow(m_x.dpy);
        XImage* xi = XGetImage(m_x.dpy, root, bounds.x(), bounds.y(),
                               static_cast<unsigned int>(bounds.width()),
                               static_cast<unsigned int>(bounds.height()),
                               AllPlanes, ZPixmap);
        if (!xi) return {};
        const unsigned rShift = xi->red_mask   ? static_cast<unsigned>(std::countr_zero(xi->red_mask))   : 16u;
        const unsigned gShift = xi->green_mask ? static_cast<unsigned>(std::countr_zero(xi->green_mask)) : 8u;
        const unsigned bShift = xi->blue_mask  ? static_cast<unsigned>(std::countr_zero(xi->blue_mask))  : 0u;
        QImage img(bounds.width(), bounds.height(), QImage::Format_ARGB32);
        for (int y = 0; y < bounds.height(); ++y) {
            QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < bounds.width(); ++x) {
                const unsigned long px = XGetPixel(xi, x, y);
                row[x] = qRgba(int((px & xi->red_mask) >> rShift) & 0xff,
                               int((px & xi->green_mask) >> gShift) & 0xff,
                               int((px & xi->blue_mask) >> bShift) & 0xff,
                               255);
            }
        }
        XDestroyImage(xi);
        return img;
    }

private:
    X11DisplayHolder m_x;
};

// A private XCB connection keeps errors (stale window IDs, shortcut conflicts)
// local to the operation instead of temporarily replacing the global Xlib handler.
template<class T>
using XReply = std::unique_ptr<T, decltype(&std::free)>;

template<class T>
XReply<T> reply(T* ptr) { return XReply<T>(ptr, &std::free); }

class XcbConnection {
public:
    xcb_connection_t* conn = nullptr;
    xcb_window_t root = XCB_WINDOW_NONE;

    XcbConnection() {
        int screen = 0;
        conn = xcb_connect(nullptr, &screen);
        if (!conn || xcb_connection_has_error(conn)) return;
        auto screens = xcb_setup_roots_iterator(xcb_get_setup(conn));
        while (screen-- > 0 && screens.rem) xcb_screen_next(&screens);
        if (screens.rem) root = screens.data->root;
    }
    XcbConnection(const XcbConnection&) = delete;
    XcbConnection& operator=(const XcbConnection&) = delete;
    ~XcbConnection() { if (conn) xcb_disconnect(conn); }

    bool ok(xcb_void_cookie_t cookie) const {
        auto error = reply(xcb_request_check(conn, cookie));
        return !error && !xcb_connection_has_error(conn);
    }

    xcb_atom_t atom(const char* name) const {
        auto result = reply(xcb_intern_atom_reply(conn,
            xcb_intern_atom(conn, 0, static_cast<uint16_t>(qstrlen(name)), name), nullptr));
        return result ? result->atom : 0;
    }

    XReply<xcb_get_property_reply_t> property(xcb_window_t w, const char* name, xcb_atom_t type) const {
        return reply(xcb_get_property_reply(conn,
            xcb_get_property(conn, false, w, atom(name), type, 0, 16384), nullptr));
    }
};

class LinuxWindowManager final : public IWindowManager {
    XcbConnection x;
    QString title(xcb_window_t w) const {
        auto value = x.property(w, "_NET_WM_NAME", XCB_GET_PROPERTY_TYPE_ANY);
        if (!value || !value->value_len) value = x.property(w, "WM_NAME", XCB_GET_PROPERTY_TYPE_ANY);
        if (!value || value->format != 8) return {};
        const auto* bytes = static_cast<const char*>(xcb_get_property_value(value.get()));
        return value->type == XCB_ATOM_STRING ? QString::fromLatin1(bytes, value->value_len)
                                               : QString::fromUtf8(bytes, value->value_len);
    }

    bool message(uint64_t handle, const char* name, uint32_t first,
                 uint32_t second = 0, uint32_t third = 0) {
        if (!x.root || !handle) return false;
        xcb_client_message_event_t event{};
        event.response_type = XCB_CLIENT_MESSAGE;
        event.window = static_cast<xcb_window_t>(handle);
        event.type = x.atom(name);
        event.format = 32;
        event.data.data32[0] = first;
        event.data.data32[1] = second;
        event.data.data32[2] = third;
        event.data.data32[3] = 2;
        return x.ok(xcb_send_event_checked(x.conn, false, x.root,
            XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
            reinterpret_cast<const char*>(&event)));
    }

public:
    QVector<WindowInfo> listWindows() const override {
        QVector<WindowInfo> out;
        if (!x.root) return out;
        auto add = [&](xcb_window_t handle) {
            WindowInfo info;
            info.title = title(handle);
            if (info.title.isEmpty()) return;
            info.handle = handle;
            out.append(info);
        };
        auto clients = x.property(x.root, "_NET_CLIENT_LIST_STACKING", XCB_ATOM_WINDOW);
        if (clients && clients->format == 32) {
            const auto* windows = static_cast<const xcb_window_t*>(xcb_get_property_value(clients.get()));
            for (uint32_t i = clients->value_len; i > 0; --i) add(windows[i - 1]);
        } else {
            auto tree = reply(xcb_query_tree_reply(x.conn, xcb_query_tree(x.conn, x.root), nullptr));
            if (tree) {
                auto* children = xcb_query_tree_children(tree.get());
                for (int i = xcb_query_tree_children_length(tree.get()); i > 0; --i) add(children[i - 1]);
            }
        }
        return out;
    }
    uint64_t findWindowByTitle(const QString& target) const override {
        if (target.trimmed().isEmpty()) return 0;
        for (const auto& w : listWindows()) if (w.title.contains(target, Qt::CaseInsensitive)) return w.handle;
        return 0;
    }
    bool activateWindow(uint64_t handle) override {
        return message(handle, "_NET_ACTIVE_WINDOW", 2, XCB_CURRENT_TIME);
    }
    bool closeWindow(uint64_t handle) override {
        return message(handle, "_NET_CLOSE_WINDOW", XCB_CURRENT_TIME, 2);
    }
    bool minimizeWindow(uint64_t handle) override {
        return message(handle, "WM_CHANGE_STATE", IconicState);
    }
    bool maximizeWindow(uint64_t handle) override {
        return x.root && message(handle, "_NET_WM_STATE", 1,
                                 x.atom("_NET_WM_STATE_MAXIMIZED_HORZ"), x.atom("_NET_WM_STATE_MAXIMIZED_VERT"));
    }
    bool moveResizeWindow(uint64_t handle, const QRect& rect) override {
        if (!x.root || !handle || rect.isEmpty()) return false;
        const uint32_t coords[] = { uint32_t(rect.x()), uint32_t(rect.y()), uint32_t(rect.width()), uint32_t(rect.height()) };
        return x.ok(xcb_configure_window_checked(x.conn, static_cast<xcb_window_t>(handle),
            XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y | XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, coords));
    }
    QString foregroundWindowTitle() const override {
        if (!x.root) return {};
        auto active = x.property(x.root, "_NET_ACTIVE_WINDOW", XCB_ATOM_WINDOW);
        if (!active || active->format != 32 || !active->value_len) return {};
        return title(*static_cast<const xcb_window_t*>(xcb_get_property_value(active.get())));
    }
};

class LinuxHotkeyService final : public IGlobalHotkeyService {
    struct Grab {
        xcb_keycode_t code;
        uint16_t mods;
        xcb_timestamp_t released = 0;
    };
    static constexpr uint16_t locks[] = {0, LockMask, Mod2Mask, LockMask | Mod2Mask};
    XcbConnection x;
    X11DisplayHolder display;
    QHash<int, Grab> registrations;
    HotkeyCallback callback;
    QTimer timer;

    void release(const Grab& grab) {
        for (auto mask : locks) xcb_ungrab_key(x.conn, grab.code, x.root, grab.mods | mask);
        xcb_flush(x.conn);
    }

public:
    LinuxHotkeyService() {
        timer.setInterval(20);
        QObject::connect(&timer, &QTimer::timeout, &timer, [this] { poll(); });
    }
    ~LinuxHotkeyService() override { unregisterAll(); }
    void setCallback(HotkeyCallback cb) override { callback = std::move(cb); }
    bool registerHotkey(int id, const QString& shortcut) override {
        if (!x.root || !display.dpy) return false;
        uint16_t mask = 0;
        KeySym sym = NoSymbol;
        if (!parseLinuxShortcut(shortcut, mask, sym)) return false;
        Grab grab{XKeysymToKeycode(display.dpy, sym), mask};
        if (!grab.code) return false;
        unregisterHotkey(id);
        for (const auto& existing : std::as_const(registrations)) {
            if (existing.code == grab.code && existing.mods == grab.mods) return false;
        }
        for (auto lock : locks) {
            if (!x.ok(xcb_grab_key_checked(x.conn, false, x.root, mask | lock, grab.code,
                                            XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC))) {
                release(grab);
                return false;
            }
        }
        registrations.insert(id, grab);
        if (!timer.isActive()) timer.start();
        return true;
    }
    void unregisterHotkey(int id) override {
        if (registrations.contains(id)) release(registrations.take(id));
        if (registrations.isEmpty()) timer.stop();
    }
    void unregisterAll() override {
        timer.stop();
        for (const auto& grab : std::as_const(registrations)) release(grab);
        registrations.clear();
    }
    void poll() override {
        if (!x.root || registrations.isEmpty()) return;
        while (auto event = reply(xcb_poll_for_event(x.conn))) {
            const auto type = event->response_type & 0x7f;
            if (type != XCB_KEY_PRESS && type != XCB_KEY_RELEASE) continue;
            const auto* key = reinterpret_cast<const xcb_key_press_event_t*>(event.get());
            const auto mods = key->state & (ControlMask | Mod1Mask | ShiftMask | Mod4Mask);
            for (auto it = registrations.begin(); it != registrations.end(); ++it) {
                if (key->detail != it->code || mods != it->mods) continue;
                if (type == XCB_KEY_RELEASE) it->released = key->time;
                else if (callback && key->time != it->released) {
                    const int id = it.key();
                    QTimer::singleShot(0, &timer, [this, id] {
                        if (callback && registrations.contains(id)) callback(id);
                    });
                }
                break;
            }
        }
    }
};

QString keySymToName(KeySym sym) {
    if (sym == NoSymbol || sym == XK_Escape) return {};
    if (sym >= XK_a && sym <= XK_z) return QString(QChar(static_cast<ushort>('A' + (sym - XK_a))));
    if (sym >= XK_A && sym <= XK_Z) return QString(QChar(static_cast<ushort>(sym)));
    if (sym >= XK_0 && sym <= XK_9) return QString(QChar(static_cast<ushort>(sym)));
    if (sym >= XK_F1 && sym <= XK_F24) return QStringLiteral("F%1").arg(static_cast<int>(sym - XK_F1 + 1));
    if (sym >= XK_KP_0 && sym <= XK_KP_9) return QStringLiteral("Num%1").arg(static_cast<int>(sym - XK_KP_0));
    switch (sym) {
        case XK_Return: case XK_KP_Enter: return QStringLiteral("Enter");
        case XK_space: return QStringLiteral("Space");
        case XK_Tab: return QStringLiteral("Tab");
        case XK_BackSpace: return QStringLiteral("Backspace");
        case XK_Delete: return QStringLiteral("Delete");
        case XK_Insert: return QStringLiteral("Insert");
        case XK_Home: return QStringLiteral("Home");
        case XK_End: return QStringLiteral("End");
        case XK_Page_Up: return QStringLiteral("PageUp");
        case XK_Page_Down: return QStringLiteral("PageDown");
        case XK_Up: return QStringLiteral("Up");
        case XK_Down: return QStringLiteral("Down");
        case XK_Left: return QStringLiteral("Left");
        case XK_Right: return QStringLiteral("Right");
        case XK_Control_L: case XK_Control_R: return QStringLiteral("Ctrl");
        case XK_Alt_L: case XK_Alt_R: return QStringLiteral("Alt");
        case XK_Shift_L: case XK_Shift_R: return QStringLiteral("Shift");
        case XK_Super_L: case XK_Super_R: return QStringLiteral("Win");
        default: return {};
    }
}

std::shared_ptr<IInputRecorder> createMouseRecorder() {
    auto x = std::make_shared<X11DisplayHolder>();
    return std::make_shared<PollingMouseRecorder>([x](PollingMouseRecorder::Sample& s, bool readKeys) {
        if (!x->dpy) return false;
        Window root, child;
        int rx, ry, wx, wy;
        unsigned int mask;
        if (!XQueryPointer(x->dpy, DefaultRootWindow(x->dpy), &root, &child, &rx, &ry, &wx, &wy, &mask))
            return false;
        s.position = QPoint(rx, ry);
        s.down = { (mask & Button1Mask) != 0, (mask & Button3Mask) != 0, (mask & Button2Mask) != 0 };
        if (readKeys) {
            char map[32]{};
            XQueryKeymap(x->dpy, map);
            for (int kc = 8; kc < 256; ++kc) {
                if (!(map[kc / 8] & (1 << (kc % 8)))) continue;
                const KeySym sym = XkbKeycodeToKeysym(x->dpy, static_cast<KeyCode>(kc), 0, 0);
                const QString name = keySymToName(sym);
                if (!name.isEmpty()) s.keysDown.insert(name);
            }
        }
        return true;
    });
}

} // namespace

PlatformBackend createNativePlatform() {
    PlatformBackend b;
    b.input = std::make_shared<LinuxInputInjector>();
    b.screen = std::make_shared<LinuxScreenCapturer>();
    b.windows = std::make_shared<LinuxWindowManager>();
    b.recorder = createMouseRecorder();
    b.hotkeys = std::make_shared<LinuxHotkeyService>();
    b.isWayland = detectWayland();
    b.backendName = b.isWayland ? QStringLiteral("X11 (Wayland detected)") : QStringLiteral("X11/XTest");
    b.isDryRun = false;
    b.ensurePermissions = [](bool, QString* diag) {
        X11DisplayHolder probe;
        if (probe.dpy) return true;
        if (diag) {
            *diag = QStringLiteral("X11/XWayland display is unavailable. Enable XWayland or launch in an X11 session for live OS input.");
        }
        return false;
    };
    return b;
}

} // namespace openamk

#endif // Linux / BSD X11

#if defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)

#include "core/Platform.hpp"
#include "core/PollingMouseRecorder.hpp"

#include <QFile>
#include <QGuiApplication>
#include <QHash>
#include <QKeySequence>
#include <QProcessEnvironment>
#include <QScreen>
#include <QPixmap>
#include <QSocketNotifier>
#include <QStringList>
#include <QThread>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>

// Keep Xlib's KeyPress, None, Bool and Status macros out of Qt headers.
#include <xcb/xcb.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#define XK_CURRENCY
#define XK_PUBLISHING
#define XK_CYRILLIC
#include <X11/keysym.h>
#include <X11/keysymdef.h>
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
    if (k == QStringLiteral("CTRL") || k == QStringLiteral("CONTROL") || k == QStringLiteral("LCTRL") || k == QStringLiteral("LCONTROL")) return XK_Control_L;
    if (k == QStringLiteral("RCTRL") || k == QStringLiteral("RCONTROL")) return XK_Control_R;
    if (k == QStringLiteral("ALT") || k == QStringLiteral("LALT")) return XK_Alt_L;
    if (k == QStringLiteral("RALT")) return XK_Alt_R;
    if (k == QStringLiteral("SHIFT") || k == QStringLiteral("LSHIFT")) return XK_Shift_L;
    if (k == QStringLiteral("RSHIFT")) return XK_Shift_R;
    if (k == QStringLiteral("WIN") || k == QStringLiteral("META") || k == QStringLiteral("LWIN")) return XK_Super_L;
    if (k == QStringLiteral("RWIN")) return XK_Super_R;
    if (k == QStringLiteral("CAPSLOCK")) return XK_Caps_Lock;
    if (k == QStringLiteral("NUMLOCK")) return XK_Num_Lock;
    if (k == QStringLiteral("SCROLLLOCK")) return XK_Scroll_Lock;
    if (k == QStringLiteral("PRINTSCREEN") || k == QStringLiteral("PRTSC")) return XK_Print;
    if (k == QStringLiteral("PAUSE")) return XK_Pause;
    if (k == QStringLiteral("NUM-") || k == QStringLiteral("NUMSUB") || k == QStringLiteral("NUM_SUBTRACT")) return XK_KP_Subtract;
    if (k == QStringLiteral("NUM+") || k == QStringLiteral("NUMPLUS") || k == QStringLiteral("NUMADD") || k == QStringLiteral("NUM_ADD")) return XK_KP_Add;
    if (k == QStringLiteral("NUM*") || k == QStringLiteral("NUMMUL") || k == QStringLiteral("NUM_MULTIPLY")) return XK_KP_Multiply;
    if (k == QStringLiteral("NUM/") || k == QStringLiteral("NUMDIV") || k == QStringLiteral("NUM_DIVIDE")) return XK_KP_Divide;
    if (k == QStringLiteral("NUM.") || k == QStringLiteral("NUMDEC")) return XK_KP_Decimal;
    if (k == QStringLiteral("NUMENTER")) return XK_KP_Enter;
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


bool isPureModifierToken(const QString& p) {
    return p == QStringLiteral("CTRL") || p == QStringLiteral("CONTROL") ||
           p == QStringLiteral("LCTRL") || p == QStringLiteral("RCTRL") ||
           p == QStringLiteral("LCONTROL") || p == QStringLiteral("RCONTROL") ||
           p == QStringLiteral("ALT") || p == QStringLiteral("LALT") || p == QStringLiteral("RALT") ||
           p == QStringLiteral("SHIFT") || p == QStringLiteral("LSHIFT") || p == QStringLiteral("RSHIFT") ||
           p == QStringLiteral("WIN") || p == QStringLiteral("LWIN") || p == QStringLiteral("RWIN") ||
           p == QStringLiteral("META") || p == QStringLiteral("SUPER") ||
           p == QStringLiteral("CMD") || p == QStringLiteral("COMMAND");
}

KeySym unicodeToLegacyX11KeySym(char32_t ch) {
    switch (ch) {
        // Cyrillic uppercase (U+0401..U+042F, U+0404, U+0406, U+0407, U+040E, U+0490)
        case 0x0401: return XK_Cyrillic_IO;
        case 0x0404: return XK_Ukrainian_IE;
        case 0x0406: return XK_Ukrainian_I;
        case 0x0407: return XK_Ukrainian_YI;
        case 0x040E: return XK_Byelorussian_SHORTU;
        case 0x0410: return XK_Cyrillic_A;
        case 0x0411: return XK_Cyrillic_BE;
        case 0x0412: return XK_Cyrillic_VE;
        case 0x0413: return XK_Cyrillic_GHE;
        case 0x0414: return XK_Cyrillic_DE;
        case 0x0415: return XK_Cyrillic_IE;
        case 0x0416: return XK_Cyrillic_ZHE;
        case 0x0417: return XK_Cyrillic_ZE;
        case 0x0418: return XK_Cyrillic_I;
        case 0x0419: return XK_Cyrillic_SHORTI;
        case 0x041A: return XK_Cyrillic_KA;
        case 0x041B: return XK_Cyrillic_EL;
        case 0x041C: return XK_Cyrillic_EM;
        case 0x041D: return XK_Cyrillic_EN;
        case 0x041E: return XK_Cyrillic_O;
        case 0x041F: return XK_Cyrillic_PE;
        case 0x0420: return XK_Cyrillic_ER;
        case 0x0421: return XK_Cyrillic_ES;
        case 0x0422: return XK_Cyrillic_TE;
        case 0x0423: return XK_Cyrillic_U;
        case 0x0424: return XK_Cyrillic_EF;
        case 0x0425: return XK_Cyrillic_HA;
        case 0x0426: return XK_Cyrillic_TSE;
        case 0x0427: return XK_Cyrillic_CHE;
        case 0x0428: return XK_Cyrillic_SHA;
        case 0x0429: return XK_Cyrillic_SHCHA;
        case 0x042A: return XK_Cyrillic_HARDSIGN;
        case 0x042B: return XK_Cyrillic_YERU;
        case 0x042C: return XK_Cyrillic_SOFTSIGN;
        case 0x042D: return XK_Cyrillic_E;
        case 0x042E: return XK_Cyrillic_YU;
        case 0x042F: return XK_Cyrillic_YA;
        // Cyrillic lowercase (U+0430..U+045F, U+0451, U+0454, U+0456, U+0457, U+045E, U+0491)
        case 0x0430: return XK_Cyrillic_a;
        case 0x0431: return XK_Cyrillic_be;
        case 0x0432: return XK_Cyrillic_ve;
        case 0x0433: return XK_Cyrillic_ghe;
        case 0x0434: return XK_Cyrillic_de;
        case 0x0435: return XK_Cyrillic_ie;
        case 0x0436: return XK_Cyrillic_zhe;
        case 0x0437: return XK_Cyrillic_ze;
        case 0x0438: return XK_Cyrillic_i;
        case 0x0439: return XK_Cyrillic_shorti;
        case 0x043A: return XK_Cyrillic_ka;
        case 0x043B: return XK_Cyrillic_el;
        case 0x043C: return XK_Cyrillic_em;
        case 0x043D: return XK_Cyrillic_en;
        case 0x043E: return XK_Cyrillic_o;
        case 0x043F: return XK_Cyrillic_pe;
        case 0x0440: return XK_Cyrillic_er;
        case 0x0441: return XK_Cyrillic_es;
        case 0x0442: return XK_Cyrillic_te;
        case 0x0443: return XK_Cyrillic_u;
        case 0x0444: return XK_Cyrillic_ef;
        case 0x0445: return XK_Cyrillic_ha;
        case 0x0446: return XK_Cyrillic_tse;
        case 0x0447: return XK_Cyrillic_che;
        case 0x0448: return XK_Cyrillic_sha;
        case 0x0449: return XK_Cyrillic_shcha;
        case 0x044A: return XK_Cyrillic_hardsign;
        case 0x044B: return XK_Cyrillic_yeru;
        case 0x044C: return XK_Cyrillic_softsign;
        case 0x044D: return XK_Cyrillic_e;
        case 0x044E: return XK_Cyrillic_yu;
        case 0x044F: return XK_Cyrillic_ya;
        case 0x0451: return XK_Cyrillic_io;
        case 0x0454: return XK_Ukrainian_ie;
        case 0x0456: return XK_Ukrainian_i;
        case 0x0457: return XK_Ukrainian_yi;
        case 0x045E: return XK_Byelorussian_shortu;
#ifdef XK_Ukrainian_GHE_WITH_UPTURN
        case 0x0490: return XK_Ukrainian_GHE_WITH_UPTURN;
#else
        case 0x0490: return 0x06AD;
#endif
#ifdef XK_Ukrainian_ghe_with_upturn
        case 0x0491: return XK_Ukrainian_ghe_with_upturn;
#else
        case 0x0491: return 0x06BD;
#endif
        // Common symbols
#ifdef XK_EuroSign
        case 0x20AC: return XK_EuroSign;
#else
        case 0x20AC: return 0x20AC;
#endif
#ifdef XK_numerosign
        case 0x2116: return XK_numerosign;
#else
        case 0x2116: return 0x06B0;
#endif
#ifdef XK_emdash
        case 0x2014: return XK_emdash;
#else
        case 0x2014: return 0x0AA9;
#endif
#ifdef XK_endash
        case 0x2013: return XK_endash;
#else
        case 0x2013: return 0x0AAA;
#endif
        default: return NoSymbol;
    }
}

bool parseLinuxShortcut(const QString& shortcut, uint16_t& outMask, KeySym& outSym) {
    outMask = 0;
    outSym = NoSymbol;
    QStringList mods;
    QString keyUpper;
    if (normalizeHotkeyTokens(shortcut, mods, keyUpper)) {
        uint16_t m = 0;
        bool modsOk = true;
        for (const QString& mod : mods) {
            if (mod == QStringLiteral("CTRL") || mod == QStringLiteral("CONTROL")) m |= ControlMask;
            else if (mod == QStringLiteral("ALT")) m |= Mod1Mask;
            else if (mod == QStringLiteral("SHIFT")) m |= ShiftMask;
            else if (mod == QStringLiteral("WIN") || mod == QStringLiteral("META") || mod == QStringLiteral("SUPER")) m |= Mod4Mask;
            else { modsOk = false; break; }
        }
        if (modsOk && !isPureModifierToken(keyUpper)) {
            const KeySym sym = keyNameToKeySym(keyUpper);
            if (sym != NoSymbol) {
                outMask = m;
                outSym = sym;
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
    outSym = keyNameToKeySym(name);
    if (outSym == NoSymbol) return false;
    if (qmods.testFlag(Qt::ShiftModifier)) outMask |= ShiftMask;
    if (qmods.testFlag(Qt::ControlModifier)) outMask |= ControlMask;
    if (qmods.testFlag(Qt::AltModifier)) outMask |= Mod1Mask;
    if (qmods.testFlag(Qt::MetaModifier)) outMask |= Mod4Mask;
    return true;
}

void ensureX11Threads() {
    static std::once_flag once;
    std::call_once(once, [] { XInitThreads(); });
}

unsigned int findModifierMask(Display* dpy, KeyCode kc) {
    if (!dpy || !kc) return 0;
    XModifierKeymap* modmap = XGetModifierMapping(dpy);
    if (!modmap) return 0;
    unsigned int mask = 0;
    const int maxPerMod = modmap->max_keypermod;
    for (int mod = 0; mod < 8 && !mask; ++mod) {
        for (int k = 0; k < maxPerMod; ++k) {
            if (modmap->modifiermap[mod * maxPerMod + k] == kc) {
                mask = 1u << mod;
                break;
            }
        }
    }
    XFreeModifiermap(modmap);
    return mask;
}

class X11DisplayHolder {
public:
    X11DisplayHolder() {
        ensureX11Threads();
        dpy = XOpenDisplay(nullptr);
    }
    X11DisplayHolder(const X11DisplayHolder&) = delete;
    X11DisplayHolder& operator=(const X11DisplayHolder&) = delete;
    ~X11DisplayHolder() { if (dpy) XCloseDisplay(dpy); }
    Display* dpy = nullptr;
};

class LinuxInputInjector final : public IInputInjector {
public:
    bool moveMouse(int x, int y) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_x.dpy) return false;
        XTestFakeMotionEvent(m_x.dpy, -1, x, y, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool moveMouseRelative(int dx, int dy) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_x.dpy) return false;
        XTestFakeRelativeMotionEvent(m_x.dpy, dx, dy, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool mouseDown(MouseButton btn) override {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_x.dpy) return false;
        XTestFakeButtonEvent(m_x.dpy, buttonToX11(btn), True, CurrentTime);
        XFlush(m_x.dpy);
        return true;
    }
    bool mouseUp(MouseButton btn) override {
        std::lock_guard<std::mutex> lock(m_mutex);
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
        std::lock_guard<std::mutex> lock(m_mutex);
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
        std::lock_guard<std::mutex> lock(m_mutex);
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
        std::lock_guard<std::mutex> lock(m_mutex);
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
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_x.dpy) return false;
        QString normalized = text;
        normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        // Resolve the complete string against available XKB groups (including AltGr / Level-3)
        // before typing so a missing glyph is reported rather than silently dropped.
        XkbStateRec state{};
        if (XkbGetState(m_x.dpy, XkbUseCoreKbd, &state) != Success) return false;
        struct Stroke {
            KeyCode code;
            bool shifted;
            bool altGr;
            unsigned char group;
        };
        QVector<Stroke> sequence;
        const KeyCode shiftCode = XKeysymToKeycode(m_x.dpy, XK_Shift_L);
        KeyCode altGrCode = XKeysymToKeycode(m_x.dpy, XK_ISO_Level3_Shift);
        if (!altGrCode) altGrCode = XKeysymToKeycode(m_x.dpy, XK_Mode_switch);
        unsigned int altGrMask = findModifierMask(m_x.dpy, altGrCode);
        if (altGrCode && !altGrMask) altGrMask = Mod5Mask;

        int minKc = 8, maxKc = 255;
        XDisplayKeycodes(m_x.dpy, &minKc, &maxKc);

        for (const auto ch : normalized.toUcs4()) {
            QVector<KeySym> candidates;
            if (ch == '\n') candidates.append(XK_Return);
            else if (ch == '\t') candidates.append(XK_Tab);
            else if (ch <= 255) candidates.append(static_cast<KeySym>(ch));
            else {
                if (const KeySym leg = unicodeToLegacyX11KeySym(ch); leg != NoSymbol) candidates.append(leg);
                candidates.append(static_cast<KeySym>(0x01000000u | ch));
            }
            bool found = false;
            KeyCode chosenCode = 0;
            unsigned char chosenGroup = state.group;
            bool chosenShift = false;
            bool chosenAltGr = false;

            auto probeCode = [&](KeyCode code, KeySym sym) -> bool {
                if (!code) return false;
                const auto matchInGroup = [&](unsigned int mods, unsigned char grp) {
                    unsigned int used = 0;
                    KeySym result = NoSymbol;
                    return XkbLookupKeySym(m_x.dpy, code, XkbBuildCoreState(mods, grp),
                                           &used, &result) && result == sym;
                };
                for (unsigned int offset = 0; offset < XkbNumKbdGroups; ++offset) {
                    const unsigned char grp = static_cast<unsigned char>((state.group + offset) % XkbNumKbdGroups);
                    if (matchInGroup(state.mods, grp)) {
                        chosenCode = code; chosenGroup = grp; chosenShift = false; chosenAltGr = false;
                        return true;
                    }
                    if (shiftCode && matchInGroup(state.mods | ShiftMask, grp)) {
                        chosenCode = code; chosenGroup = grp; chosenShift = true; chosenAltGr = false;
                        return true;
                    }
                    if (altGrCode && altGrMask && matchInGroup(state.mods | altGrMask, grp)) {
                        chosenCode = code; chosenGroup = grp; chosenShift = false; chosenAltGr = true;
                        return true;
                    }
                    if (altGrCode && altGrMask && shiftCode && matchInGroup(state.mods | altGrMask | ShiftMask, grp)) {
                        chosenCode = code; chosenGroup = grp; chosenShift = true; chosenAltGr = true;
                        return true;
                    }
                }
                return false;
            };

            for (const KeySym sym : candidates) {
                if (probeCode(XKeysymToKeycode(m_x.dpy, sym), sym)) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                // Fallback scan for XKB Level-3/Level-4 keysyms not mirrored in core columns.
                for (const KeySym sym : candidates) {
                    for (int kc = minKc; kc <= maxKc; ++kc) {
                        if (probeCode(static_cast<KeyCode>(kc), sym)) {
                            found = true;
                            break;
                        }
                    }
                    if (found) break;
                }
            }
            if (!found) return false;
            sequence.append(Stroke{chosenCode, chosenShift, chosenAltGr, chosenGroup});
        }
        unsigned char activeGroup = state.group;
        for (const auto& stroke : std::as_const(sequence)) {
            if (stroke.group != activeGroup) {
                XkbLockGroup(m_x.dpy, XkbUseCoreKbd, stroke.group);
                XSync(m_x.dpy, False);
                activeGroup = stroke.group;
            }
            if (stroke.altGr) XTestFakeKeyEvent(m_x.dpy, altGrCode, True, CurrentTime);
            if (stroke.shifted) XTestFakeKeyEvent(m_x.dpy, shiftCode, True, CurrentTime);
            XTestFakeKeyEvent(m_x.dpy, stroke.code, True, CurrentTime);
            XTestFakeKeyEvent(m_x.dpy, stroke.code, False, CurrentTime);
            if (stroke.shifted) XTestFakeKeyEvent(m_x.dpy, shiftCode, False, CurrentTime);
            if (stroke.altGr) XTestFakeKeyEvent(m_x.dpy, altGrCode, False, CurrentTime);
        }
        if (activeGroup != state.group) {
            XkbLockGroup(m_x.dpy, XkbUseCoreKbd, state.group);
        }
        XFlush(m_x.dpy);
        return true;
    }
    QPoint cursorPos() const override {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_x.dpy) return {};
        Window root = DefaultRootWindow(m_x.dpy);
        Window retRoot, retChild;
        int rx = 0, ry = 0, wx = 0, wy = 0;
        unsigned int mask = 0;
        XQueryPointer(m_x.dpy, root, &retRoot, &retChild, &rx, &ry, &wx, &wy, &mask);
        return QPoint(rx, ry);
    }

private:
    mutable std::mutex m_mutex;
    X11DisplayHolder m_x;
};

// A private XCB connection keeps errors (stale window IDs, RandR races, shortcut conflicts)
// local to the operation instead of temporarily replacing the global Xlib handler.
template<class T>
using XReply = std::unique_ptr<T, decltype(&std::free)>;

template<class T>
XReply<T> reply(T* ptr) { return XReply<T>(ptr, &std::free); }

class XcbConnection {
public:
    xcb_connection_t* conn = nullptr;
    xcb_window_t root = XCB_WINDOW_NONE;
    uint32_t redMask = 0x00FF0000u;
    uint32_t greenMask = 0x0000FF00u;
    uint32_t blueMask = 0x000000FFu;
    uint8_t byteOrder = XCB_IMAGE_ORDER_LSB_FIRST;
    QHash<uint8_t, int> depthBpp;

    XcbConnection() {
        int screen = 0;
        conn = xcb_connect(nullptr, &screen);
        if (!conn || xcb_connection_has_error(conn)) return;
        const xcb_setup_t* setup = xcb_get_setup(conn);
        if (!setup) return;
        byteOrder = setup->image_byte_order;
        for (auto fmtIt = xcb_setup_pixmap_formats_iterator(setup); fmtIt.rem; xcb_format_next(&fmtIt)) {
            if (fmtIt.data->bits_per_pixel > 0 && (fmtIt.data->bits_per_pixel % 8) == 0) {
                depthBpp.insert(fmtIt.data->depth, fmtIt.data->bits_per_pixel / 8);
            }
        }
        auto screens = xcb_setup_roots_iterator(setup);
        while (screen-- > 0 && screens.rem) xcb_screen_next(&screens);
        if (!screens.rem) return;
        root = screens.data->root;
        const xcb_visualid_t rootVisual = screens.data->root_visual;
        for (auto depthIt = xcb_screen_allowed_depths_iterator(screens.data); depthIt.rem; xcb_depth_next(&depthIt)) {
            for (auto visIt = xcb_depth_visuals_iterator(depthIt.data); visIt.rem; xcb_visualtype_next(&visIt)) {
                if (visIt.data->visual_id == rootVisual) {
                    redMask = visIt.data->red_mask;
                    greenMask = visIt.data->green_mask;
                    blueMask = visIt.data->blue_mask;
                    return;
                }
            }
        }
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

class LinuxScreenCapturer final : public IScreenCapturer {
public:
    QRect virtualScreenGeometry() const override {
        if (m_x.root) {
            if (auto geom = reply(xcb_get_geometry_reply(m_x.conn, xcb_get_geometry(m_x.conn, m_x.root), nullptr))) {
                return QRect(0, 0, geom->width, geom->height);
            }
        }
        if (QScreen* scr = QGuiApplication::primaryScreen()) return scr->virtualGeometry();
        return QRect(0, 0, 1920, 1080);
    }
    double devicePixelRatio() const override {
        if (QScreen* scr = QGuiApplication::primaryScreen()) return scr->devicePixelRatio();
        return 1.0;
    }
    QImage capture(const QRect& region = QRect()) override {
        const QRect full = virtualScreenGeometry();
        const QRect bounds = region.isEmpty() ? full : region.intersected(full);
        if (bounds.isEmpty()) return {};
        if (!m_x.root) {
            if (QScreen* scr = QGuiApplication::primaryScreen()) {
                return scr->grabWindow(0, bounds.x(), bounds.y(), bounds.width(), bounds.height()).toImage();
            }
            return {};
        }
        auto imgReply = reply(xcb_get_image_reply(
            m_x.conn,
            xcb_get_image(m_x.conn, XCB_IMAGE_FORMAT_Z_PIXMAP, m_x.root,
                          static_cast<int16_t>(bounds.x()), static_cast<int16_t>(bounds.y()),
                          static_cast<uint16_t>(bounds.width()), static_cast<uint16_t>(bounds.height()),
                          ~0u),
            nullptr));
        if (!imgReply) return {};
        const uint8_t* raw = xcb_get_image_data(imgReply.get());
        const int rawLen = xcb_get_image_data_length(imgReply.get());
        const int w = bounds.width();
        const int h = bounds.height();
        if (!raw || rawLen <= 0 || h <= 0 || w <= 0) return {};

        const int bytesPerLine = rawLen / h;
        const int bpp = m_x.depthBpp.value(imgReply->depth, bytesPerLine / w);
        if ((bpp != 4 && bpp != 3 && bpp != 2) || bpp * w > bytesPerLine) return {};

        QImage img(w, h, QImage::Format_ARGB32);
        const bool fastBgrx = (bpp == 4 && m_x.byteOrder == XCB_IMAGE_ORDER_LSB_FIRST &&
                               m_x.redMask == 0x00FF0000u && m_x.greenMask == 0x0000FF00u && m_x.blueMask == 0x000000FFu);
        if (fastBgrx) {
            for (int y = 0; y < h; ++y) {
                const auto* src = reinterpret_cast<const uint32_t*>(raw + qsizetype(y) * bytesPerLine);
                auto* dst = reinterpret_cast<QRgb*>(img.scanLine(y));
                for (int x = 0; x < w; ++x) {
                    dst[x] = src[x] | 0xFF000000u;
                }
            }
            return img;
        }

        const unsigned rShift = m_x.redMask   ? static_cast<unsigned>(std::countr_zero(m_x.redMask))   : 16u;
        const unsigned gShift = m_x.greenMask ? static_cast<unsigned>(std::countr_zero(m_x.greenMask)) : 8u;
        const unsigned bShift = m_x.blueMask  ? static_cast<unsigned>(std::countr_zero(m_x.blueMask))  : 0u;
        const unsigned rBits = static_cast<unsigned>(std::popcount(m_x.redMask));
        const unsigned gBits = static_cast<unsigned>(std::popcount(m_x.greenMask));
        const unsigned bBits = static_cast<unsigned>(std::popcount(m_x.blueMask));
        auto scaleChan = [](uint32_t px, uint32_t mask, unsigned shift, unsigned bits) -> int {
            if (!mask || !bits) return 0;
            const uint32_t v = (px & mask) >> shift;
            if (bits == 8) return static_cast<int>(v);
            if (bits > 8) return static_cast<int>(v >> (bits - 8));
            const uint32_t maxV = (1u << bits) - 1u;
            return static_cast<int>((v * 255u + maxV / 2u) / maxV);
        };
        for (int y = 0; y < h; ++y) {
            const uint8_t* srcRow = raw + qsizetype(y) * bytesPerLine;
            auto* dst = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const uint8_t* p = srcRow + qsizetype(x) * bpp;
                uint32_t px = 0;
                if (m_x.byteOrder == XCB_IMAGE_ORDER_MSB_FIRST) {
                    for (int b = 0; b < bpp; ++b) px = (px << 8) | p[b];
                } else {
                    for (int b = 0; b < bpp; ++b) px |= (uint32_t(p[b]) << (8 * b));
                }
                dst[x] = qRgba(scaleChan(px, m_x.redMask, rShift, rBits),
                               scaleChan(px, m_x.greenMask, gShift, gBits),
                               scaleChan(px, m_x.blueMask, bShift, bBits),
                               255);
            }
        }
        return img;
    }

private:
    XcbConnection m_x;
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
                 uint32_t second = 0, uint32_t third = 0, uint32_t fourth = 0) {
        if (!x.root || !handle) return false;
        xcb_client_message_event_t event{};
        event.response_type = XCB_CLIENT_MESSAGE;
        event.window = static_cast<xcb_window_t>(handle);
        event.type = x.atom(name);
        event.format = 32;
        event.data.data32[0] = first;
        event.data.data32[1] = second;
        event.data.data32[2] = third;
        event.data.data32[3] = fourth;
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
#if defined(__linux__)
            if (auto pidProp = x.property(handle, "_NET_WM_PID", XCB_ATOM_CARDINAL);
                pidProp && pidProp->format == 32 && pidProp->value_len >= 1) {
                const uint32_t pid = *static_cast<const uint32_t*>(xcb_get_property_value(pidProp.get()));
                if (pid > 0) {
                    QFile commFile(QStringLiteral("/proc/%1/comm").arg(pid));
                    if (commFile.open(QIODevice::ReadOnly)) {
                        info.processName = QString::fromUtf8(commFile.readLine()).trimmed();
                    }
                }
            }
#endif
            auto attrs = reply(xcb_get_window_attributes_reply(
                x.conn, xcb_get_window_attributes(x.conn, handle), nullptr));
            info.visible = attrs && attrs->map_state == XCB_MAP_STATE_VIEWABLE;
            auto geom = reply(xcb_get_geometry_reply(
                x.conn, xcb_get_geometry(x.conn, handle), nullptr));
            if (geom && geom->width > 0 && geom->height > 0) {
                auto trans = reply(xcb_translate_coordinates_reply(
                    x.conn, xcb_translate_coordinates(x.conn, handle, x.root, 0, 0), nullptr));
                const int wx = trans ? trans->dst_x : geom->x;
                const int wy = trans ? trans->dst_y : geom->y;
                info.geometry = QRect(wx, wy, geom->width, geom->height);
            }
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
        // EWMH _NET_ACTIVE_WINDOW: data32[0]=source(1=application), data32[1]=timestamp, data32[2]=0, data32[3]=0.
        return message(handle, "_NET_ACTIVE_WINDOW", 1, XCB_CURRENT_TIME, 0, 0);
    }
    bool closeWindow(uint64_t handle) override {
        return message(handle, "_NET_CLOSE_WINDOW", XCB_CURRENT_TIME, 2, 0, 0);
    }
    bool minimizeWindow(uint64_t handle) override {
        return message(handle, "WM_CHANGE_STATE", IconicState, 0, 0, 0);
    }
    bool maximizeWindow(uint64_t handle) override {
        return x.root && message(handle, "_NET_WM_STATE", 1,
                                 x.atom("_NET_WM_STATE_MAXIMIZED_HORZ"), x.atom("_NET_WM_STATE_MAXIMIZED_VERT"), 2);
    }
    bool moveResizeWindow(uint64_t handle, const QRect& rect) override {
        if (!x.root || !handle || rect.isEmpty()) return false;
        // Clear maximized state first so EWMH window managers accept configure requests.
        message(handle, "_NET_WM_STATE", 0,
                x.atom("_NET_WM_STATE_MAXIMIZED_HORZ"), x.atom("_NET_WM_STATE_MAXIMIZED_VERT"), 2);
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
    QObject dispatchAnchor;
    std::unique_ptr<QSocketNotifier> notifier;

    void release(const Grab& grab) {
        for (auto mask : locks) xcb_ungrab_key(x.conn, grab.code, x.root, grab.mods | mask);
        xcb_flush(x.conn);
    }

public:
    LinuxHotkeyService() {
        if (x.conn && !xcb_connection_has_error(x.conn)) {
            const int fd = xcb_get_file_descriptor(x.conn);
            if (fd >= 0) {
                notifier = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
                notifier->setEnabled(false);
                QObject::connect(notifier.get(), &QSocketNotifier::activated, &dispatchAnchor, [this] { poll(); });
            }
        }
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
        if (notifier) notifier->setEnabled(true);
        return true;
    }
    void unregisterHotkey(int id) override {
        if (registrations.contains(id)) release(registrations.take(id));
        if (registrations.isEmpty() && notifier) notifier->setEnabled(false);
    }
    void unregisterAll() override {
        if (notifier) notifier->setEnabled(false);
        for (const auto& grab : std::as_const(registrations)) release(grab);
        registrations.clear();
    }
    void poll() override {
        if (!x.conn || xcb_connection_has_error(x.conn)) {
            if (notifier) notifier->setEnabled(false);
            return;
        }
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
                    QTimer::singleShot(0, &dispatchAnchor, [this, id] {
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
        case XK_Alt_L: case XK_Alt_R: case XK_ISO_Level3_Shift: return QStringLiteral("Alt");
        case XK_Shift_L: case XK_Shift_R: return QStringLiteral("Shift");
        case XK_Super_L: case XK_Super_R: return QStringLiteral("Win");
        case XK_Caps_Lock: return QStringLiteral("CapsLock");
        case XK_Num_Lock: return QStringLiteral("NumLock");
        case XK_Scroll_Lock: return QStringLiteral("ScrollLock");
        case XK_Print: return QStringLiteral("PrintScreen");
        case XK_Pause: return QStringLiteral("Pause");
        case XK_KP_Add: return QStringLiteral("Num+");
        case XK_KP_Subtract: return QStringLiteral("Num-");
        case XK_KP_Multiply: return QStringLiteral("Num*");
        case XK_KP_Divide: return QStringLiteral("Num/");
        case XK_KP_Decimal: return QStringLiteral("Num.");
        case XK_minus: return QStringLiteral("-");
        case XK_equal: return QStringLiteral("=");
        case XK_comma: return QStringLiteral(",");
        case XK_period: return QStringLiteral(".");
        case XK_slash: return QStringLiteral("/");
        case XK_semicolon: return QStringLiteral(";");
        case XK_apostrophe: return QStringLiteral("'");
        case XK_bracketleft: return QStringLiteral("[");
        case XK_bracketright: return QStringLiteral("]");
        case XK_backslash: return QStringLiteral("\\");
        case XK_grave: return QStringLiteral("`");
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

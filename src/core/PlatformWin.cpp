#ifdef _WIN32

#include "core/Platform.hpp"

#include <windows.h>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QHash>
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QTimer>
#include <QScreen>
#include <QThread>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>


namespace openamk {

namespace {

WORD keyNameToVk(const QString& keyName) {
    const QString k = keyName.trimmed().toUpper();
    if (k.size() == 1) {
        const wchar_t ch = k[0].unicode();
        if ((ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9')) {
            return static_cast<WORD>(ch);
        }
        const SHORT scan = VkKeyScanW(ch);
        if (scan != -1) return static_cast<WORD>(LOBYTE(scan));
    }

    static const QHash<QString, WORD> map = {
        {QStringLiteral("ENTER"), VK_RETURN},
        {QStringLiteral("RETURN"), VK_RETURN},
        {QStringLiteral("ESC"), VK_ESCAPE},
        {QStringLiteral("ESCAPE"), VK_ESCAPE},
        {QStringLiteral("SPACE"), VK_SPACE},
        {QStringLiteral("TAB"), VK_TAB},
        {QStringLiteral("BACKSPACE"), VK_BACK},
        {QStringLiteral("BS"), VK_BACK},
        {QStringLiteral("DELETE"), VK_DELETE},
        {QStringLiteral("DEL"), VK_DELETE},
        {QStringLiteral("INSERT"), VK_INSERT},
        {QStringLiteral("INS"), VK_INSERT},
        {QStringLiteral("HOME"), VK_HOME},
        {QStringLiteral("END"), VK_END},
        {QStringLiteral("PGUP"), VK_PRIOR},
        {QStringLiteral("PAGEUP"), VK_PRIOR},
        {QStringLiteral("PGDN"), VK_NEXT},
        {QStringLiteral("PGDOWN"), VK_NEXT},
        {QStringLiteral("PAGEDOWN"), VK_NEXT},
        {QStringLiteral("UP"), VK_UP},
        {QStringLiteral("DOWN"), VK_DOWN},
        {QStringLiteral("LEFT"), VK_LEFT},
        {QStringLiteral("RIGHT"), VK_RIGHT},
        {QStringLiteral("CTRL"), VK_CONTROL},
        {QStringLiteral("CONTROL"), VK_CONTROL},
        {QStringLiteral("LCTRL"), VK_LCONTROL},
        {QStringLiteral("RCTRL"), VK_RCONTROL},
        {QStringLiteral("ALT"), VK_MENU},
        {QStringLiteral("LALT"), VK_LMENU},
        {QStringLiteral("RALT"), VK_RMENU},
        {QStringLiteral("SHIFT"), VK_SHIFT},
        {QStringLiteral("LSHIFT"), VK_LSHIFT},
        {QStringLiteral("RSHIFT"), VK_RSHIFT},
        {QStringLiteral("WIN"), VK_LWIN},
        {QStringLiteral("LWIN"), VK_LWIN},
        {QStringLiteral("RWIN"), VK_RWIN},
        {QStringLiteral("META"), VK_LWIN},
        {QStringLiteral("LMETA"), VK_LWIN},
        {QStringLiteral("RMETA"), VK_RWIN},
        {QStringLiteral("SUPER"), VK_LWIN},
        {QStringLiteral("LSUPER"), VK_LWIN},
        {QStringLiteral("RSUPER"), VK_RWIN},
        {QStringLiteral("CMD"), VK_LWIN},
        {QStringLiteral("COMMAND"), VK_LWIN},
        {QStringLiteral("LCMD"), VK_LWIN},
        {QStringLiteral("RCMD"), VK_RWIN},
        {QStringLiteral("CAPSLOCK"), VK_CAPITAL},
        {QStringLiteral("NUMLOCK"), VK_NUMLOCK},
        {QStringLiteral("SCROLLLOCK"), VK_SCROLL},
        {QStringLiteral("PAUSE"), VK_PAUSE},
        {QStringLiteral("PRINT"), VK_SNAPSHOT},
        {QStringLiteral("PRINTSCREEN"), VK_SNAPSHOT},
        {QStringLiteral("NUM0"), VK_NUMPAD0},
        {QStringLiteral("NUM1"), VK_NUMPAD1},
        {QStringLiteral("NUM2"), VK_NUMPAD2},
        {QStringLiteral("NUM3"), VK_NUMPAD3},
        {QStringLiteral("NUM4"), VK_NUMPAD4},
        {QStringLiteral("NUM5"), VK_NUMPAD5},
        {QStringLiteral("NUM6"), VK_NUMPAD6},
        {QStringLiteral("NUM7"), VK_NUMPAD7},
        {QStringLiteral("NUM8"), VK_NUMPAD8},
        {QStringLiteral("NUM9"), VK_NUMPAD9},
        {QStringLiteral("NUM*"), VK_MULTIPLY},
        {QStringLiteral("NUM/"), VK_DIVIDE},
        {QStringLiteral("NUM-"), VK_SUBTRACT},
        {QStringLiteral("NUM+"), VK_ADD},
        {QStringLiteral("NUMPLUS"), VK_ADD},
        {QStringLiteral("NUM."), VK_DECIMAL},
        {QStringLiteral("NUMENTER"), VK_RETURN},
    };
    if (map.contains(k)) return map.value(k);

    if (k.startsWith(QLatin1Char('F')) && k.size() <= 3) {
        bool ok = false;
        const int fNum = k.mid(1).toInt(&ok);
        if (ok && fNum >= 1 && fNum <= 24) {
            return static_cast<WORD>(VK_F1 + (fNum - 1));
        }
    }
    if (k.startsWith(QStringLiteral("NUM+")) && k.size() == 5) {
        const QChar d = k[4];
        if (d >= QLatin1Char('0') && d <= QLatin1Char('9')) {
            return static_cast<WORD>(VK_NUMPAD0 + (d.unicode() - L'0'));
        }
    }
    return 0;
}

bool isPureModifierToken(const QString& p) {
    return p == QStringLiteral("CTRL") || p == QStringLiteral("CONTROL") ||
           p == QStringLiteral("LCTRL") || p == QStringLiteral("RCTRL") ||
           p == QStringLiteral("ALT") || p == QStringLiteral("LALT") || p == QStringLiteral("RALT") ||
           p == QStringLiteral("SHIFT") || p == QStringLiteral("LSHIFT") || p == QStringLiteral("RSHIFT") ||
           p == QStringLiteral("WIN") || p == QStringLiteral("META") || p == QStringLiteral("SUPER") ||
           p == QStringLiteral("CMD") || p == QStringLiteral("COMMAND");
}

bool parseShortcut(const QString& shortcut, UINT& outMods, UINT& outVk) {
    outMods = 0;
    outVk = 0;
    QStringList mods;
    QString keyUpper;
    if (!normalizeHotkeyTokens(shortcut, mods, keyUpper)) return false;

    for (const QString& p : mods) {
        if (p == QStringLiteral("CTRL") || p == QStringLiteral("CONTROL")) outMods |= MOD_CONTROL;
        else if (p == QStringLiteral("ALT")) outMods |= MOD_ALT;
        else if (p == QStringLiteral("SHIFT")) outMods |= MOD_SHIFT;
        else if (p == QStringLiteral("WIN") || p == QStringLiteral("META")) outMods |= MOD_WIN;
        else return false;
    }
    if (isPureModifierToken(keyUpper)) return false;
    outVk = keyNameToVk(keyUpper);
    return outVk != 0;
}

class WinInputInjector final : public IInputInjector {
public:
    bool moveMouse(int x, int y) override {
        return SetCursorPos(x, y) != FALSE;
    }

    bool moveMouseRelative(int dx, int dy) override {
        INPUT inp{};
        inp.type = INPUT_MOUSE;
        inp.mi.dx = dx;
        inp.mi.dy = dy;
        inp.mi.dwFlags = MOUSEEVENTF_MOVE;
        return SendInput(1, &inp, sizeof(INPUT)) == 1;
    }

    bool mouseDown(MouseButton btn) override {
        INPUT inp{};
        inp.type = INPUT_MOUSE;
        switch (btn) {
            case MouseButton::Right:  inp.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN; break;
            case MouseButton::Middle: inp.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN; break;
            case MouseButton::Left:
            default:                  inp.mi.dwFlags = MOUSEEVENTF_LEFTDOWN; break;
        }
        return SendInput(1, &inp, sizeof(INPUT)) == 1;
    }

    bool mouseUp(MouseButton btn) override {
        INPUT inp{};
        inp.type = INPUT_MOUSE;
        switch (btn) {
            case MouseButton::Right:  inp.mi.dwFlags = MOUSEEVENTF_RIGHTUP; break;
            case MouseButton::Middle: inp.mi.dwFlags = MOUSEEVENTF_MIDDLEUP; break;
            case MouseButton::Left:
            default:                  inp.mi.dwFlags = MOUSEEVENTF_LEFTUP; break;
        }
        return SendInput(1, &inp, sizeof(INPUT)) == 1;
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
        INPUT inp{};
        inp.type = INPUT_MOUSE;
        inp.mi.dwFlags = MOUSEEVENTF_WHEEL;
        inp.mi.mouseData = static_cast<DWORD>(delta);
        return SendInput(1, &inp, sizeof(INPUT)) == 1;
    }

    bool keyDown(const QString& keyName) override {
        const WORD vk = keyNameToVk(keyName);
        if (vk == 0) return false;
        const UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
        INPUT inp{};
        inp.type = INPUT_KEYBOARD;
        inp.ki.wVk = vk;
        inp.ki.wScan = static_cast<WORD>(sc & 0xFF);
        if ((sc >> 8) == 0xE0 || (sc >> 8) == 0xE1) inp.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        return SendInput(1, &inp, sizeof(INPUT)) == 1;
    }

    bool keyUp(const QString& keyName) override {
        const WORD vk = keyNameToVk(keyName);
        if (vk == 0) return false;
        const UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC_EX);
        INPUT inp{};
        inp.type = INPUT_KEYBOARD;
        inp.ki.wVk = vk;
        inp.ki.wScan = static_cast<WORD>(sc & 0xFF);
        inp.ki.dwFlags = KEYEVENTF_KEYUP;
        if ((sc >> 8) == 0xE0 || (sc >> 8) == 0xE1) inp.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        return SendInput(1, &inp, sizeof(INPUT)) == 1;
    }

    bool keyPress(const QString& keyName, bool alt = false, bool ctrl = false, bool shift = false) override {
        bool effAlt = alt;
        bool effCtrl = ctrl;
        bool effShift = shift;
        WORD vk = 0;
        const QString trimmed = keyName.trimmed();
        if (trimmed.size() == 1) {
            const wchar_t ch = trimmed.at(0).unicode();
            if (!((ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9'))) {
                const SHORT scan = VkKeyScanW(ch);
                if (scan != -1 && LOBYTE(scan) != 0) {
                    vk = static_cast<WORD>(LOBYTE(scan));
                    const BYTE state = HIBYTE(scan);
                    if (state != 0xFF) {
                        if (state & 1) effShift = true;
                        if (state & 2) effCtrl = true;
                        if (state & 4) effAlt = true;
                    }
                }
            }
        }
        if (vk == 0) vk = keyNameToVk(keyName);
        if (vk == 0) return false;

        auto sendVk = [](WORD code, bool up) -> bool {
            const UINT sc = MapVirtualKeyW(code, MAPVK_VK_TO_VSC_EX);
            INPUT inp{};
            inp.type = INPUT_KEYBOARD;
            inp.ki.wVk = code;
            inp.ki.wScan = static_cast<WORD>(sc & 0xFF);
            if (up) inp.ki.dwFlags |= KEYEVENTF_KEYUP;
            if ((sc >> 8) == 0xE0 || (sc >> 8) == 0xE1) inp.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
            return SendInput(1, &inp, sizeof(INPUT)) == 1;
        };

        if (effCtrl)  keyDown(QStringLiteral("Ctrl"));
        if (effAlt)   keyDown(QStringLiteral("Alt"));
        if (effShift) keyDown(QStringLiteral("Shift"));
        const bool ok = sendVk(vk, false) && (QThread::msleep(15), sendVk(vk, true));
        if (effShift) keyUp(QStringLiteral("Shift"));
        if (effAlt)   keyUp(QStringLiteral("Alt"));
        if (effCtrl)  keyUp(QStringLiteral("Ctrl"));
        return ok;
    }

    bool typeText(const QString& text) override {
        if (text.isEmpty()) return true;
        QString normalized = text;
        normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        QVector<INPUT> inputs;
        inputs.reserve(normalized.size() * 2);
        for (const QChar ch : normalized) {
            if (ch == QLatin1Char('\n')) {
                INPUT down{};
                down.type = INPUT_KEYBOARD;
                down.ki.wVk = VK_RETURN;
                INPUT up = down;
                up.ki.dwFlags = KEYEVENTF_KEYUP;
                inputs.append(down);
                inputs.append(up);
                continue;
            }
            INPUT down{};
            down.type = INPUT_KEYBOARD;
            down.ki.wScan = ch.unicode();
            down.ki.dwFlags = KEYEVENTF_UNICODE;
            INPUT up = down;
            up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
            inputs.append(down);
            inputs.append(up);
        }
        constexpr qsizetype kBatchSize = 256;
        for (qsizetype offset = 0; offset < inputs.size(); offset += kBatchSize) {
            const UINT count = static_cast<UINT>(std::min<qsizetype>(kBatchSize, inputs.size() - offset));
            if (SendInput(count, inputs.data() + offset, sizeof(INPUT)) != count) {
                return false;
            }
        }
        return true;
    }

    QPoint cursorPos() const override {
        POINT pt{};
        if (GetCursorPos(&pt)) {
            return QPoint(pt.x, pt.y);
        }
        return QPoint(0, 0);
    }

    uint64_t childTarget(uint64_t parent,const QString& path) override {
        HWND h=reinterpret_cast<HWND>(static_cast<uintptr_t>(parent));
        if(!IsWindow(h))return 0;
        if(path.isEmpty())return parent;
        // A path is a series of direct child classes or numeric control IDs.
        for(auto part:path.split('/')){
            part=part.trimmed();
            if(part.isEmpty())return 0;
            HWND next=nullptr;
            if(part.startsWith('#')){
                bool ok=false;
                int id=part.mid(1).toInt(&ok);
                if(!ok || id<=0)return 0;
                next=GetDlgItem(h,id);
            }else{
                auto cls=part.toStdWString();
                next=FindWindowExW(h,nullptr,cls.c_str(),nullptr);
                if(next && FindWindowExW(h,next,cls.c_str(),nullptr))return 0;
            }
            if(!next || GetParent(next)!=h || !IsWindowEnabled(next))return 0;
            h=next;
        }
        return reinterpret_cast<uintptr_t>(h);
    }
    bool postBackgroundText(uint64_t handle,const QString& text) override {
        auto hwnd=reinterpret_cast<HWND>(static_cast<uintptr_t>(handle));
        if(!IsWindow(hwnd) || !IsWindowUnicode(hwnd))return false;
        QString normalized=text;
        normalized.replace("\r\n","\r").replace('\n','\r');
        for(QChar c:normalized)
            if(!PostMessageW(hwnd,WM_CHAR,c.unicode(),1))return false;
        return true;
    }
    bool scanKey(const QString& name,bool down) override {
        const auto vk=keyNameToVk(name);
        if(!vk)return false;
        const auto sc=MapVirtualKeyW(vk,MAPVK_VK_TO_VSC_EX);
        if(!sc || (sc>>8)==0xe1)return false;
        INPUT ev{};
        ev.type=INPUT_KEYBOARD;
        ev.ki.wScan=WORD(sc&255);
        ev.ki.dwFlags=KEYEVENTF_SCANCODE | ((sc>>8)==0xe0?KEYEVENTF_EXTENDEDKEY:0) | (down?0:KEYEVENTF_KEYUP);
        return SendInput(1,&ev,sizeof(INPUT))==1;
    }
    bool scanPress(const QString& name,bool alt,bool ctrl,bool shift,bool win) override {
        const WORD vk=keyNameToVk(name);
        if(!vk)return false;
        QVector<WORD> keys;
        if(ctrl)keys<<VK_CONTROL;
        if(alt)keys<<VK_MENU;
        if(shift)keys<<VK_SHIFT;
        if(win)keys<<VK_LWIN;
        if(!keys.contains(vk))keys<<vk;
        QVector<INPUT> events;
        for(auto code:keys){
            UINT sc=MapVirtualKeyW(code,MAPVK_VK_TO_VSC_EX);
            if(!sc || (sc>>8)==0xe1)return false;
            INPUT ev{};
            ev.type=INPUT_KEYBOARD;
            ev.ki.wScan=WORD(sc&255);
            ev.ki.dwFlags=KEYEVENTF_SCANCODE | ((sc>>8)==0xe0?KEYEVENTF_EXTENDEDKEY:0);
            events.append(ev);
        }
        for(int i=int(keys.size())-1;i>=0;--i){
            auto ev=events[i];ev.ki.dwFlags|=KEYEVENTF_KEYUP;events.append(ev);
        }
        UINT len=UINT(events.size());
        UINT sent=SendInput(len,events.data(),sizeof(INPUT));
        if(sent && sent<len){
            UINT first=qMax(sent,len-sent);
            SendInput(len-first,events.data()+first,sizeof(INPUT));
        }
        return sent==len;
    }

    bool postBackgroundClick(uint64_t hwndVal, int clientX, int clientY, MouseButton btn) override {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(hwndVal));
        if (!hwnd || !IsWindow(hwnd)) return false;
        const LPARAM lp = MAKELPARAM(clientX, clientY);
        UINT downMsg = WM_LBUTTONDOWN;
        UINT upMsg = WM_LBUTTONUP;
        WPARAM wp = MK_LBUTTON;
        if (btn == MouseButton::Right) {
            downMsg = WM_RBUTTONDOWN; upMsg = WM_RBUTTONUP; wp = MK_RBUTTON;
        } else if (btn == MouseButton::Middle) {
            downMsg = WM_MBUTTONDOWN; upMsg = WM_MBUTTONUP; wp = MK_MBUTTON;
        }
        const bool ok1 = PostMessageW(hwnd, downMsg, wp, lp) != FALSE;
        QThread::msleep(10);
        const bool ok2 = PostMessageW(hwnd, upMsg, 0, lp) != FALSE;
        return ok1 && ok2;
    }

    bool postBackgroundKey(uint64_t hwndVal, const QString& keyName) override {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(hwndVal));
        if (!hwnd || !IsWindow(hwnd)) return false;
        const WORD vk = keyNameToVk(keyName);
        if (vk == 0) return false;
        const auto scan=MapVirtualKeyW(vk,MAPVK_VK_TO_VSC_EX);
        const LPARAM info=1 | ((scan&255)<<16) | ((scan>>8)==0xe0?1<<24:0);
        const bool ok1 = PostMessageW(hwnd, WM_KEYDOWN, vk, info) != FALSE;
        QThread::msleep(10);
        const bool ok2 = PostMessageW(hwnd, WM_KEYUP, vk, info | 0xc0000000u) != FALSE;
        return ok1 && ok2;
    }
};

class WinScreenCapturer final : public IScreenCapturer {
public:
    QRect virtualScreenGeometry() const override {
        const int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        return QRect(x, y, w, h);
    }

    double devicePixelRatio() const override {
        if (QScreen* scr = QGuiApplication::primaryScreen()) {
            return scr->devicePixelRatio();
        }
        return 1.0;
    }

    QImage capture(const QRect& region = QRect()) override {
        const QRect bounds = region.isEmpty() ? virtualScreenGeometry() : region;
        if (bounds.width() <= 0 || bounds.height() <= 0) return {};

        HDC screenDC = GetDC(nullptr);
        if (!screenDC) return {};
        HDC memDC = CreateCompatibleDC(screenDC);
        if (!memDC) {
            ReleaseDC(nullptr, screenDC);
            return {};
        }

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = bounds.width();
        bmi.bmiHeader.biHeight = -bounds.height(); // top-down DIB
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        void* bits = nullptr;
        HBITMAP hBmp = CreateDIBSection(memDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!hBmp || !bits) {
            if (hBmp) DeleteObject(hBmp);
            DeleteDC(memDC);
            ReleaseDC(nullptr, screenDC);
            return {};
        }

        HGDIOBJ oldObj = SelectObject(memDC, hBmp);
        const BOOL captured = BitBlt(memDC, 0, 0, bounds.width(), bounds.height(), screenDC, bounds.x(), bounds.y(), SRCCOPY | CAPTUREBLT);

        GdiFlush();
        QImage img;
        if (captured) img = QImage(bounds.size(), QImage::Format_ARGB32);
        const int rowBytes = bounds.width() * 4;
        const auto* srcBytes = static_cast<const uint8_t*>(bits);
        for (int y = 0; y < img.height(); ++y) {
            uint8_t* dst = img.scanLine(y);
            memcpy(dst, srcBytes + static_cast<size_t>(y) * static_cast<size_t>(rowBytes), static_cast<size_t>(rowBytes));
            // Ensure alpha channel is opaque (GDI leaves alpha undefined/0)
            for (int x = 0; x < bounds.width(); ++x) {
                dst[x * 4 + 3] = 255;
            }
        }

        SelectObject(memDC, oldObj);
        DeleteObject(hBmp);
        DeleteDC(memDC);
        ReleaseDC(nullptr, screenDC);
        return img;
    }
};

class WinWindowManager final : public IWindowManager {
public:
    QVector<WindowInfo> listWindows() const override {
        QVector<WindowInfo> list;
        EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
            if (!IsWindowVisible(hwnd)) return TRUE;
            const int len = GetWindowTextLengthW(hwnd);
            if (len <= 0) return TRUE;
            std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
            GetWindowTextW(hwnd, buf.data(), len + 1);
            RECT r{};
            GetWindowRect(hwnd, &r);
            auto* out = reinterpret_cast<QVector<WindowInfo>*>(lParam);
            WindowInfo info;
            info.handle = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hwnd));
            info.title = QString::fromWCharArray(buf.c_str());
            info.geometry = QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
            info.visible = true;
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid != 0) {
                HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
                if (proc) {
                    wchar_t pathBuf[MAX_PATH * 2]{};
                    DWORD pathLen = static_cast<DWORD>(std::size(pathBuf));
                    if (QueryFullProcessImageNameW(proc, 0, pathBuf, &pathLen) && pathLen > 0) {
                        const QString fullPath = QString::fromWCharArray(pathBuf, static_cast<qsizetype>(pathLen));
                        const qsizetype slash = std::max(fullPath.lastIndexOf(QLatin1Char('\\')),
                                                         fullPath.lastIndexOf(QLatin1Char('/')));
                        info.processName = (slash >= 0) ? fullPath.mid(slash + 1) : fullPath;
                    }
                    CloseHandle(proc);
                }
            }
            out->append(info);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&list));
        return list;
    }

    uint64_t findWindowByTitle(const QString& titleSubstring) const override {
        if (titleSubstring.isEmpty()) return 0;
        const auto windows = listWindows();
        for (const auto& w : windows) {
            if (w.title.contains(titleSubstring, Qt::CaseInsensitive)) {
                return w.handle;
            }
        }
        return 0;
    }

    bool activateWindow(uint64_t handle) override {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(handle));
        if (!hwnd || !IsWindow(hwnd)) return false;
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        HWND fg = GetForegroundWindow();
        if (fg == hwnd) return true;

        const DWORD curTid = GetCurrentThreadId();
        const DWORD fgTid = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        const DWORD targetTid = GetWindowThreadProcessId(hwnd, nullptr);
        bool attachedFg = false;
        bool attachedTarget = false;
        if (fgTid != 0 && fgTid != curTid) {
            attachedFg = AttachThreadInput(curTid, fgTid, TRUE) != FALSE;
        }
        if (targetTid != 0 && targetTid != curTid && targetTid != fgTid) {
            attachedTarget = AttachThreadInput(curTid, targetTid, TRUE) != FALSE;
        }
        BringWindowToTop(hwnd);
        const BOOL ok = SetForegroundWindow(hwnd);
        if (attachedTarget) AttachThreadInput(curTid, targetTid, FALSE);
        if (attachedFg) AttachThreadInput(curTid, fgTid, FALSE);
        return ok != FALSE || GetForegroundWindow() == hwnd;
    }

    bool closeWindow(uint64_t handle) override {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(handle));
        if (!hwnd || !IsWindow(hwnd)) return false;
        return PostMessageW(hwnd, WM_CLOSE, 0, 0) != FALSE;
    }

    bool minimizeWindow(uint64_t handle) override {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(handle));
        if (!hwnd || !IsWindow(hwnd)) return false;
        return ShowWindowAsync(hwnd, SW_MINIMIZE) != FALSE;
    }

    bool maximizeWindow(uint64_t handle) override {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(handle));
        if (!hwnd || !IsWindow(hwnd)) return false;
        return ShowWindowAsync(hwnd, SW_MAXIMIZE) != FALSE;
    }

    bool moveResizeWindow(uint64_t handle, const QRect& rect) override {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(handle));
        if (!hwnd || !IsWindow(hwnd)) return false;
        return MoveWindow(hwnd, rect.x(), rect.y(), rect.width(), rect.height(), TRUE) != FALSE;
    }

    QString foregroundWindowTitle() const override {
        HWND hwnd = GetForegroundWindow();
        if (!hwnd) return {};
        const int len = GetWindowTextLengthW(hwnd);
        if (len <= 0) return {};
        std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
        GetWindowTextW(hwnd, buf.data(), len + 1);
        return QString::fromWCharArray(buf.c_str());
    }
};

QString vkToKeyName(DWORD vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        return QString(QChar(static_cast<ushort>(vk)));
    }
    if (vk >= VK_F1 && vk <= VK_F24) {
        return QStringLiteral("F%1").arg(vk - VK_F1 + 1);
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) {
        return QStringLiteral("Num%1").arg(vk - VK_NUMPAD0);
    }
    switch (vk) {
        case VK_RETURN: return QStringLiteral("Enter");
        case VK_SPACE: return QStringLiteral("Space");
        case VK_TAB: return QStringLiteral("Tab");
        case VK_BACK: return QStringLiteral("Backspace");
        case VK_DELETE: return QStringLiteral("Delete");
        case VK_INSERT: return QStringLiteral("Insert");
        case VK_HOME: return QStringLiteral("Home");
        case VK_END: return QStringLiteral("End");
        case VK_PRIOR: return QStringLiteral("PageUp");
        case VK_NEXT: return QStringLiteral("PageDown");
        case VK_UP: return QStringLiteral("Up");
        case VK_DOWN: return QStringLiteral("Down");
        case VK_LEFT: return QStringLiteral("Left");
        case VK_RIGHT: return QStringLiteral("Right");
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL: return QStringLiteral("Ctrl");
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU: return QStringLiteral("Alt");
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT: return QStringLiteral("Shift");
        case VK_LWIN:
        case VK_RWIN: return QStringLiteral("Win");
        case VK_CAPITAL: return QStringLiteral("CapsLock");
        case VK_NUMLOCK: return QStringLiteral("NumLock");
        case VK_SCROLL: return QStringLiteral("ScrollLock");
        case VK_SNAPSHOT: return QStringLiteral("PrintScreen");
        case VK_PAUSE: return QStringLiteral("Pause");
        case VK_OEM_MINUS: return QStringLiteral("-");
        case VK_OEM_PLUS: return QStringLiteral("=");
        case VK_OEM_COMMA: return QStringLiteral(",");
        case VK_OEM_PERIOD: return QStringLiteral(".");
        case VK_OEM_1: return QStringLiteral(";");
        case VK_OEM_2: return QStringLiteral("/");
        case VK_OEM_3: return QStringLiteral("`");
        case VK_OEM_4: return QStringLiteral("[");
        case VK_OEM_5: return QStringLiteral("\\");
        case VK_OEM_6: return QStringLiteral("]");
        case VK_OEM_7: return QStringLiteral("'");
        default: break;
    }
    const UINT ch = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0xFFFFu;
    if (ch >= 33 && ch <= 126) return QString(QChar(static_cast<ushort>(ch)));
    return {};
}

// Mouse & keyboard events are observed only for the lifetime of an explicit user recording.
// Low-level hooks run on a dedicated Win32 message-pump thread so GUI stalls never trigger
// LowLevelHooksTimeout, and queued events are drained safely onto the Qt thread.
class WinInputRecorder final : public QObject, public IInputRecorder {
    inline static std::atomic<WinInputRecorder*> current{nullptr};
    RecordOptions options;
    std::array<bool, 256> keyState{};
    EventCallback callback;
    QVector<RecordedEvent> events;
    QTimer drainTimer;

    std::atomic<bool> active{false};
    std::thread hookThread;
    DWORD hookThreadId = 0;

    std::mutex pendingMutex;
    std::vector<RecordedEvent> pending;
    qsizetype totalHookEvents = 0;
    std::chrono::steady_clock::time_point startTime;
    qint64 previousMs = 0;

    static LRESULT CALLBACK receiveMouse(int code, WPARAM msg, LPARAM data) {
        if (code == HC_ACTION) {
            WinInputRecorder* rec = current.load(std::memory_order_acquire);
            if (rec && rec->active.load(std::memory_order_relaxed)) {
                const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
                if (ms && !(ms->flags & LLMHF_INJECTED)) rec->handleMouse(msg, *ms);
            }
        }
        return CallNextHookEx(nullptr, code, msg, data);
    }

    static LRESULT CALLBACK receiveKey(int code, WPARAM msg, LPARAM data) {
        if (code == HC_ACTION) {
            WinInputRecorder* rec = current.load(std::memory_order_acquire);
            if (rec && rec->active.load(std::memory_order_relaxed)) {
                const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
                if (kb && !(kb->flags & LLKHF_INJECTED)) rec->handleKey(msg, *kb);
            }
        }
        return CallNextHookEx(nullptr, code, msg, data);
    }

    void enqueueFromHook(RecordedEvent&& ev) {
        const auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startTime).count();
        ev.delayMs = nowMs - previousMs;
        previousMs = nowMs;
        std::lock_guard<std::mutex> lock(pendingMutex);
        if (totalHookEvents >= 500000) return;
        pending.push_back(std::move(ev));
        ++totalHookEvents;
    }

    void handleMouse(WPARAM msg, const MSLLHOOKSTRUCT& ms) {
        RecordedEvent ev;
        ev.x = ms.pt.x;
        ev.y = ms.pt.y;
        if (msg == WM_MOUSEMOVE) {
            if (!options.recordMouseMove) return;
            ev.type = RecordedEventType::MouseMove;
        } else {
            if (!options.recordMouseClick) return;
            switch (msg) {
            case WM_LBUTTONDOWN: case WM_LBUTTONUP: ev.button = MouseButton::Left; break;
            case WM_RBUTTONDOWN: case WM_RBUTTONUP: ev.button = MouseButton::Right; break;
            case WM_MBUTTONDOWN: case WM_MBUTTONUP: ev.button = MouseButton::Middle; break;
            case WM_MOUSEWHEEL:
                ev.wheelDelta = GET_WHEEL_DELTA_WPARAM(ms.mouseData);
                break;
            default: return;
            }
            ev.type = msg == WM_MOUSEWHEEL ? RecordedEventType::MouseWheel :
                (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN) ?
                    RecordedEventType::MouseDown : RecordedEventType::MouseUp;
        }
        enqueueFromHook(std::move(ev));
    }

    void handleKey(WPARAM msg, const KBDLLHOOKSTRUCT& kb) {
        if (!options.recordKeyboard) return;
        if (kb.vkCode == VK_ESCAPE || kb.vkCode >= 256) return;
        const bool down = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
        const bool up = (msg == WM_KEYUP || msg == WM_SYSKEYUP);
        if (!down && !up) return;
        if (down && keyState[kb.vkCode]) return; // Ignore auto-repeat while held
        if (up && !keyState[kb.vkCode]) return;
        const QString name = vkToKeyName(kb.vkCode);
        if (name.isEmpty()) return;
        keyState[kb.vkCode] = down;

        RecordedEvent ev;
        ev.type = down ? RecordedEventType::KeyDown : RecordedEventType::KeyUp;
        ev.keyCode = static_cast<int>(kb.vkCode);
        ev.keyName = name;
        enqueueFromHook(std::move(ev));
    }

    void drainPending(bool invokeCallback) {
        std::vector<RecordedEvent> batch;
        {
            std::lock_guard<std::mutex> lock(pendingMutex);
            if (pending.empty()) return;
            batch.swap(pending);
        }
        events.reserve(events.size() + static_cast<qsizetype>(batch.size()));
        for (auto& ev : batch) {
            events.append(ev);
            if (invokeCallback && callback) callback(ev);
        }
    }

public:
    WinInputRecorder() {
        drainTimer.setInterval(16);
        QObject::connect(&drainTimer, &QTimer::timeout, this, [this] { drainPending(true); });
    }
    ~WinInputRecorder() override { stop(); }

    bool start(const RecordOptions& opts, EventCallback cb) override {
        if (!opts.recordMouseMove && !opts.recordMouseClick && !opts.recordKeyboard) return false;
        WinInputRecorder* expected = nullptr;
        if (!current.compare_exchange_strong(expected, this, std::memory_order_acq_rel)) {
            return false;
        }
        options = opts;
        callback = std::move(cb);
        events.clear();
        keyState.fill(false);
        {
            std::lock_guard<std::mutex> lock(pendingMutex);
            pending.clear();
            pending.reserve(1024);
            totalHookEvents = 0;
        }
        startTime = std::chrono::steady_clock::now();
        previousMs = 0;
        hookThreadId = 0;

        std::mutex initMutex;
        std::condition_variable initCv;
        bool initDone = false;
        bool initOk = false;

        active.store(true, std::memory_order_release);
        hookThread = std::thread([this, &initMutex, &initCv, &initDone, &initOk] {
            MSG msg{};
            // Force message queue creation before signaling thread ID.
            PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

            HINSTANCE mod = GetModuleHandleW(nullptr);
            HHOOK mHook = nullptr;
            HHOOK kHook = nullptr;
            bool ok = true;
            if (options.recordMouseMove || options.recordMouseClick) {
                mHook = SetWindowsHookExW(WH_MOUSE_LL, receiveMouse, mod, 0);
                if (!mHook) ok = false;
            }
            if (ok && options.recordKeyboard) {
                kHook = SetWindowsHookExW(WH_KEYBOARD_LL, receiveKey, mod, 0);
                if (!kHook) ok = false;
            }
            if (!ok) {
                if (mHook) UnhookWindowsHookEx(mHook);
                if (kHook) UnhookWindowsHookEx(kHook);
            }
            {
                std::lock_guard<std::mutex> lock(initMutex);
                hookThreadId = ok ? GetCurrentThreadId() : 0;
                initOk = ok;
                initDone = true;
            }
            initCv.notify_one();
            if (!ok) return;

            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (mHook) UnhookWindowsHookEx(mHook);
            if (kHook) UnhookWindowsHookEx(kHook);
        });

        {
            std::unique_lock<std::mutex> lock(initMutex);
            initCv.wait(lock, [&] { return initDone; });
        }
        if (!initOk) {
            active.store(false, std::memory_order_release);
            if (hookThread.joinable()) hookThread.join();
            current.store(nullptr, std::memory_order_release);
            callback = {};
            return false;
        }
        if (QCoreApplication::instance()) drainTimer.start();
        return true;
    }

    QVector<RecordedEvent> stop() override {
        drainTimer.stop();
        active.store(false, std::memory_order_release);
        if (hookThreadId != 0) {
            PostThreadMessageW(hookThreadId, WM_QUIT, 0, 0);
        }
        if (hookThread.joinable()) {
            hookThread.join();
        }
        hookThreadId = 0;
        WinInputRecorder* expected = this;
        current.compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
        drainPending(false);
        keyState.fill(false);
        callback = {};
        return std::exchange(events, {});
    }

    bool isRecording() const override { return active.load(std::memory_order_acquire); }
};

class WinHotkeyService final : public QObject, public IGlobalHotkeyService, public QAbstractNativeEventFilter {
public:
    WinHotkeyService() {
        createMessageWindow();
        if (!m_hwnd && qApp) {
            qApp->installNativeEventFilter(this);
            m_filterInstalled = true;
        }
    }
    ~WinHotkeyService() override {
        unregisterAll();
        if (m_hwnd) {
            DestroyWindow(m_hwnd);
            m_hwnd = nullptr;
        }
        if (m_filterInstalled && qApp) {
            qApp->removeNativeEventFilter(this);
            m_filterInstalled = false;
        }
    }

    bool nativeEventFilter(const QByteArray&, void* payload, qintptr*) override {
        if (!payload) return false;
        const auto* message = static_cast<MSG*>(payload);
        if (message->message != WM_HOTKEY || !m_registeredIds.contains(static_cast<int>(message->wParam))) {
            return false;
        }
        dispatchHotkey(static_cast<int>(message->wParam));
        return true;
    }

    void setCallback(HotkeyCallback cb) override { m_cb = std::move(cb); }

    bool registerHotkey(int id, const QString& shortcut) override {
        UINT mods = 0, vk = 0;
        if (!parseShortcut(shortcut, mods, vk)) return false;
        unregisterHotkey(id);
        if (RegisterHotKey(m_hwnd, id, mods | MOD_NOREPEAT, vk)) {
            m_registeredIds.append(id);
            return true;
        }
        return false;
    }

    void unregisterHotkey(int id) override {
        if (m_registeredIds.removeAll(id)) UnregisterHotKey(m_hwnd, id);
    }

    void unregisterAll() override {
        for (int id : m_registeredIds) {
            UnregisterHotKey(m_hwnd, id);
        }
        m_registeredIds.clear();
    }

private:
    static constexpr const wchar_t* kWindowClassName = L"OpenAMK_HotkeyMessageWindow";

    void dispatchHotkey(int id) {
        QTimer::singleShot(0, this, [this, id] {
            if (m_cb && m_registeredIds.contains(id)) m_cb(id);
        });
    }

    static LRESULT CALLBACK hotkeyWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == WM_NCCREATE) {
            const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            if (cs) {
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        if (msg == WM_HOTKEY) {
            auto* self = reinterpret_cast<WinHotkeyService*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            const int id = static_cast<int>(wParam);
            if (self && self->m_registeredIds.contains(id)) {
                self->dispatchHotkey(id);
                return 0;
            }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    void createMessageWindow() {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.lpfnWndProc = hotkeyWndProc;
        wc.hInstance = hInst;
        wc.lpszClassName = kWindowClassName;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return;
        }
        m_hwnd = CreateWindowExW(0, kWindowClassName, L"", 0, 0, 0, 0, 0,
                                 HWND_MESSAGE, nullptr, hInst, this);
    }

    HWND m_hwnd = nullptr;
    bool m_filterInstalled = false;
    HotkeyCallback m_cb;
    QVector<int> m_registeredIds;
};

} // namespace

PlatformBackend createNativePlatform() {
    PlatformBackend b;
    b.input = std::make_shared<WinInputInjector>();
    b.screen = std::make_shared<WinScreenCapturer>();
    b.windows = std::make_shared<WinWindowManager>();
    b.recorder = std::make_shared<WinInputRecorder>();
    b.hotkeys = std::make_shared<WinHotkeyService>();
    b.backendName = QStringLiteral("Win32");
    b.isWayland = false;
    b.isDryRun = false;
    return b;
}

} // namespace openamk

#endif // _WIN32

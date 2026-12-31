#include "core/WinExtras.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QSysInfo>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <vector>

#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
#include <intrin.h>
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__))
#include <cpuid.h>
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <tlhelp32.h>
#elif defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <dlfcn.h>
#include <fcntl.h>
#include <fstream>
#include <string>
#include <unistd.h>
#if defined(__linux__)
#include <sys/uio.h>
#elif defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/sysctl.h>
#include <sys/user.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <libutil.h>
#endif
// Include X11 headers last so Xlib macros (None, Bool, Status, KeyPress) do not collide with Qt.
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#elif defined(__APPLE__)
#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <ApplicationServices/ApplicationServices.h>
#include <Carbon/Carbon.h>
#include <CoreGraphics/CoreGraphics.h>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <unistd.h>
#endif

namespace openamk::winextras {

QString getCpuId() {
#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
    int regs[4]{};
    __cpuid(regs, 0);
    char vendor[13]{};
    std::memcpy(vendor + 0, &regs[1], 4);
    std::memcpy(vendor + 4, &regs[3], 4);
    std::memcpy(vendor + 8, &regs[2], 4);
    __cpuid(regs, 1);
    return QStringLiteral("%1-%2-%3")
        .arg(QString::fromLatin1(vendor))
        .arg(static_cast<quint32>(regs[0]), 8, 16, QChar('0'))
        .arg(static_cast<quint32>(regs[3]), 8, 16, QChar('0'))
        .toUpper();
#elif (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__))
    unsigned int eax = 0, ebx = 0, ecx = 0, edx = 0;
    if (__get_cpuid(0, &eax, &ebx, &ecx, &edx)) {
        char vendor[13]{};
        std::memcpy(vendor + 0, &ebx, 4);
        std::memcpy(vendor + 4, &edx, 4);
        std::memcpy(vendor + 8, &ecx, 4);
        __get_cpuid(1, &eax, &ebx, &ecx, &edx);
        return QStringLiteral("%1-%2-%3")
            .arg(QString::fromLatin1(vendor))
            .arg(static_cast<quint32>(eax), 8, 16, QChar('0'))
            .arg(static_cast<quint32>(edx), 8, 16, QChar('0'))
            .toUpper();
    }
#elif defined(__e2k__)
    QString e2kModel;
#if defined(__iset__)
    e2kModel = QStringLiteral("E2K-V%1").arg(__iset__);
#else
    e2kModel = QStringLiteral("E2K");
#endif
#if defined(__linux__)
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const QString key = QString::fromUtf8(line.substr(0, colon).c_str()).trimmed().toLower();
        const QString val = QString::fromUtf8(line.substr(colon + 1).c_str()).trimmed();
        if ((key == QStringLiteral("model name") || key == QStringLiteral("cpu_arch")) && !val.isEmpty()) {
            e2kModel = val.simplified().replace(QLatin1Char(' '), QLatin1Char('_')).toUpper();
            break;
        }
    }
#endif
    const QByteArray e2kId = QSysInfo::machineUniqueId();
    return QStringLiteral("%1-%2").arg(
        e2kModel,
        e2kId.isEmpty() ? QStringLiteral("ELBRUS00") : QString::fromLatin1(e2kId.left(16)).toUpper());
#endif
    const QByteArray id = QSysInfo::machineUniqueId();
    return QStringLiteral("%1-%2")
        .arg(QSysInfo::currentCpuArchitecture().toUpper(),
             id.isEmpty() ? QStringLiteral("00000000") : QString::fromLatin1(id.left(16)).toUpper());
}

#if defined(_WIN32)

uint64_t openProcessByNameOrPid(const QString& nameOrPid, QString* errorOut) {
    bool isPid = false;
    const qulonglong pidRaw = nameOrPid.trimmed().toULongLong(&isPid, 0);
    DWORD pid = (isPid && pidRaw > 0 && pidRaw <= static_cast<qulonglong>(std::numeric_limits<DWORD>::max()))
        ? static_cast<DWORD>(pidRaw) : 0;
    if (pid == 0) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) {
            if (errorOut) *errorOut = QStringLiteral("Failed to enumerate processes");
            return 0;
        }
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        const QString target = nameOrPid.trimmed();
        pid = 0;
        if (Process32FirstW(snap, &pe)) {
            do {
                const QString exe = QString::fromWCharArray(pe.szExeFile);
                if (exe.compare(target, Qt::CaseInsensitive) == 0) {
                    pid = pe.th32ProcessID;
                    break;
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
        if (pid == 0) {
            if (errorOut) *errorOut = QStringLiteral("Process not found: %1").arg(target);
            return 0;
        }
    }
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!h) {
        // Fallback to read/query access when write access is denied
        h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    }
    if (!h) {
        if (errorOut) *errorOut = QStringLiteral("OpenProcess failed (error %1)").arg(GetLastError());
        return 0;
    }
    return reinterpret_cast<uint64_t>(h);
}

void closeProcessHandle(uint64_t handle) {
    if (handle) CloseHandle(reinterpret_cast<HANDLE>(handle));
}

std::optional<uint64_t> getModuleBaseAddress(uint64_t handle, const QString& moduleName, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    const DWORD pid = GetProcessId(reinterpret_cast<HANDLE>(handle));
    if (!pid) {
        if (errorOut) *errorOut = QStringLiteral("Cannot resolve process ID");
        return std::nullopt;
    }
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) {
        if (errorOut) *errorOut = QStringLiteral("Module snapshot failed (error %1)").arg(GetLastError());
        return std::nullopt;
    }
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    const QString target = moduleName.trimmed();
    std::optional<uint64_t> base;
    if (Module32FirstW(snap, &me)) {
        do {
            const QString mod = QString::fromWCharArray(me.szModule);
            if (target.isEmpty() || mod.compare(target, Qt::CaseInsensitive) == 0) {
                base = reinterpret_cast<uint64_t>(me.modBaseAddr);
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    if (!base && errorOut) *errorOut = QStringLiteral("Module not found: %1").arg(target);
    return base;
}

std::optional<int32_t> readProcessInt(uint64_t handle, uint64_t address, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    int32_t value = 0;
    SIZE_T read = 0;
    if (!ReadProcessMemory(reinterpret_cast<HANDLE>(handle), reinterpret_cast<LPCVOID>(address),
                           &value, sizeof(value), &read) || read != sizeof(value)) {
        if (errorOut) *errorOut = QStringLiteral("ReadProcessMemory failed (error %1)").arg(GetLastError());
        return std::nullopt;
    }
    return value;
}

std::optional<uint8_t> readProcessByte(uint64_t handle, uint64_t address, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    uint8_t value = 0;
    SIZE_T read = 0;
    if (!ReadProcessMemory(reinterpret_cast<HANDLE>(handle), reinterpret_cast<LPCVOID>(address),
                           &value, sizeof(value), &read) || read != sizeof(value)) {
        if (errorOut) *errorOut = QStringLiteral("ReadProcessMemory failed (error %1)").arg(GetLastError());
        return std::nullopt;
    }
    return value;
}

bool writeProcessInt(uint64_t handle, uint64_t address, int32_t value, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return false;
    }
    SIZE_T written = 0;
    if (!WriteProcessMemory(reinterpret_cast<HANDLE>(handle), reinterpret_cast<LPVOID>(address),
                            &value, sizeof(value), &written) || written != sizeof(value)) {
        if (errorOut) *errorOut = QStringLiteral("WriteProcessMemory failed (error %1)").arg(GetLastError());
        return false;
    }
    return true;
}

bool writeProcessByte(uint64_t handle, uint64_t address, uint8_t value, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return false;
    }
    SIZE_T written = 0;
    if (!WriteProcessMemory(reinterpret_cast<HANDLE>(handle), reinterpret_cast<LPVOID>(address),
                            &value, sizeof(value), &written) || written != sizeof(value)) {
        if (errorOut) *errorOut = QStringLiteral("WriteProcessMemory failed (error %1)").arg(GetLastError());
        return false;
    }
    return true;
}

std::optional<int64_t> sendWindowMessage(uint64_t hwnd, uint32_t msg, uint64_t wParam, int64_t lParam, QString* errorOut) {
    if (!hwnd || !IsWindow(reinterpret_cast<HWND>(hwnd))) {
        if (errorOut) *errorOut = QStringLiteral("Invalid window handle");
        return std::nullopt;
    }
    DWORD_PTR result = 0;
    if (!SendMessageTimeoutW(reinterpret_cast<HWND>(hwnd), static_cast<UINT>(msg),
                             static_cast<WPARAM>(wParam), static_cast<LPARAM>(lParam),
                             SMTO_ABORTIFHUNG, 5000, &result)) {
        if (errorOut) *errorOut = QStringLiteral("SendMessage failed or timed out (error %1)").arg(GetLastError());
        return std::nullopt;
    }
    return static_cast<int64_t>(result);
}

std::optional<QString> windowTitleFromPoint(int x, int y, QString* errorOut) {
    POINT pt{x, y};
    HWND hwnd = WindowFromPoint(pt);
    if (!hwnd) {
        if (errorOut) *errorOut = QStringLiteral("No window at point (%1,%2)").arg(x).arg(y);
        return std::nullopt;
    }
    HWND root = GetAncestor(hwnd, GA_ROOT);
    if (root) hwnd = root;
    wchar_t buf[512]{};
    const int len = GetWindowTextW(hwnd, buf, 511);
    if (len > 0) return QString::fromWCharArray(buf, len);
    return QString::number(reinterpret_cast<quintptr>(hwnd));
}

#elif defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)

namespace {

int ignoreX11Error(Display*, XErrorEvent*) {
    return 0;
}

std::mutex& x11GuardMutex() {
    static std::mutex m;
    return m;
}

struct XDisplayGuard {
    std::unique_lock<std::mutex> lock;
    Display* dpy = nullptr;
    XErrorHandler prev = nullptr;
    XDisplayGuard() : lock(x11GuardMutex()) {
        static std::once_flag xThreadsOnce;
        std::call_once(xThreadsOnce, [] { XInitThreads(); });
        dpy = XOpenDisplay(nullptr);
        if (dpy) prev = XSetErrorHandler(ignoreX11Error);
    }
    ~XDisplayGuard() {
        if (dpy) {
            XSync(dpy, False);
            XSetErrorHandler(prev);
            XCloseDisplay(dpy);
        }
    }
    XDisplayGuard(const XDisplayGuard&) = delete;
    XDisplayGuard& operator=(const XDisplayGuard&) = delete;
};

#if defined(__linux__)
bool readPosixMemory(pid_t pid, uint64_t address, void* dst, size_t len, QString* errorOut) {
    iovec local{dst, len};
    iovec remote{reinterpret_cast<void*>(static_cast<uintptr_t>(address)), len};
    const ssize_t n = ::process_vm_readv(pid, &local, 1, &remote, 1, 0);
    if (n == static_cast<ssize_t>(len)) return true;
    const int err = errno;
    if (err == ENOSYS || err == EPERM) {
        const QByteArray memPath = QStringLiteral("/proc/%1/mem").arg(pid).toUtf8();
        const int fd = ::open(memPath.constData(), O_RDONLY);
        if (fd >= 0) {
            const ssize_t rn = ::pread(fd, dst, len, static_cast<off_t>(address));
            const int rerr = errno;
            ::close(fd);
            if (rn == static_cast<ssize_t>(len)) return true;
            if (errorOut) *errorOut = QStringLiteral("Memory read failed: %1").arg(QString::fromLocal8Bit(std::strerror(rerr)));
            return false;
        }
    }
    if (errorOut) *errorOut = QStringLiteral("process_vm_readv failed: %1").arg(QString::fromLocal8Bit(std::strerror(err)));
    return false;
}

bool writePosixMemory(pid_t pid, uint64_t address, const void* src, size_t len, QString* errorOut) {
    iovec local{const_cast<void*>(src), len};
    iovec remote{reinterpret_cast<void*>(static_cast<uintptr_t>(address)), len};
    const ssize_t n = ::process_vm_writev(pid, &local, 1, &remote, 1, 0);
    if (n == static_cast<ssize_t>(len)) return true;
    const int err = errno;
    if (err == ENOSYS || err == EPERM) {
        const QByteArray memPath = QStringLiteral("/proc/%1/mem").arg(pid).toUtf8();
        const int fd = ::open(memPath.constData(), O_RDWR);
        if (fd >= 0) {
            const ssize_t wn = ::pwrite(fd, src, len, static_cast<off_t>(address));
            const int werr = errno;
            ::close(fd);
            if (wn == static_cast<ssize_t>(len)) return true;
            if (errorOut) *errorOut = QStringLiteral("Memory write failed: %1").arg(QString::fromLocal8Bit(std::strerror(werr)));
            return false;
        }
    }
    if (errorOut) *errorOut = QStringLiteral("process_vm_writev failed: %1").arg(QString::fromLocal8Bit(std::strerror(err)));
    return false;
}
#else
bool selfMemoryViaPipe(uint64_t address, void* buf, size_t len, bool writeMode, QString* errorOut) {
    int pfd[2]{-1, -1};
    if (::pipe(pfd) != 0) {
        if (errorOut) *errorOut = QStringLiteral("pipe() failed: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    bool ok = false;
    int err = 0;
    if (!writeMode) {
        const ssize_t wn = ::write(pfd[1], reinterpret_cast<const void*>(static_cast<uintptr_t>(address)), len);
        if (wn == static_cast<ssize_t>(len)) {
            const ssize_t rn = ::read(pfd[0], buf, len);
            ok = (rn == static_cast<ssize_t>(len));
            if (!ok) err = errno;
        } else {
            err = errno;
        }
    } else {
        const ssize_t wn = ::write(pfd[1], buf, len);
        if (wn == static_cast<ssize_t>(len)) {
            const ssize_t rn = ::read(pfd[0], reinterpret_cast<void*>(static_cast<uintptr_t>(address)), len);
            ok = (rn == static_cast<ssize_t>(len));
            if (!ok) err = errno;
        } else {
            err = errno;
        }
    }
    ::close(pfd[0]);
    ::close(pfd[1]);
    if (!ok && errorOut) {
        *errorOut = QStringLiteral("Self-process memory access failed: %1").arg(QString::fromLocal8Bit(std::strerror(err)));
    }
    return ok;
}
#if defined(__FreeBSD__)
bool freebsdPtraceIo(pid_t pid, int op, uint64_t address, void* buf, size_t len, QString* errorOut) {
    if (::ptrace(PT_ATTACH, pid, nullptr, 0) != 0) {
        if (errorOut) *errorOut = QStringLiteral("ptrace(PT_ATTACH) failed: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    int status = 0;
    pid_t waited = -1;
    do {
        waited = ::waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        const int waitErr = errno;
        ::ptrace(PT_DETACH, pid, reinterpret_cast<caddr_t>(1), 0);
        if (errorOut) *errorOut = QStringLiteral("waitpid failed: %1").arg(QString::fromLocal8Bit(std::strerror(waitErr)));
        return false;
    }
    ptrace_io_desc io{};
    io.piod_op = op;
    io.piod_offs = reinterpret_cast<void*>(static_cast<uintptr_t>(address));
    io.piod_addr = buf;
    io.piod_len = len;
    const int rc = ::ptrace(PT_IO, pid, reinterpret_cast<caddr_t>(&io), 0);
    const int ioErr = errno;
    const int detachSig = (WIFSTOPPED(status) && WSTOPSIG(status) != SIGSTOP) ? WSTOPSIG(status) : 0;
    ::ptrace(PT_DETACH, pid, reinterpret_cast<caddr_t>(1), detachSig);
    if (rc != 0 || io.piod_len != len) {
        if (errorOut) *errorOut = QStringLiteral("ptrace(PT_IO) failed: %1").arg(QString::fromLocal8Bit(std::strerror(ioErr)));
        return false;
    }
    return true;
}

bool readPosixMemory(pid_t pid, uint64_t address, void* dst, size_t len, QString* errorOut) {
    if (pid == ::getpid()) {
        return selfMemoryViaPipe(address, dst, len, false, errorOut);
    }
    return freebsdPtraceIo(pid, PIOD_READ_D, address, dst, len, errorOut);
}

bool writePosixMemory(pid_t pid, uint64_t address, const void* src, size_t len, QString* errorOut) {
    if (pid == ::getpid()) {
        return selfMemoryViaPipe(address, const_cast<void*>(src), len, true, errorOut);
    }
    std::vector<uint8_t> tmp(static_cast<const uint8_t*>(src), static_cast<const uint8_t*>(src) + len);
    return freebsdPtraceIo(pid, PIOD_WRITE_D, address, tmp.data(), len, errorOut);
}
#else
bool readPosixMemory(pid_t pid, uint64_t address, void* dst, size_t len, QString* errorOut) {
    if (pid == ::getpid()) {
        return selfMemoryViaPipe(address, dst, len, false, errorOut);
    }
    if (errorOut) *errorOut = QStringLiteral("External process memory access is not supported on this BSD variant");
    return false;
}

bool writePosixMemory(pid_t pid, uint64_t address, const void* src, size_t len, QString* errorOut) {
    if (pid == ::getpid()) {
        return selfMemoryViaPipe(address, const_cast<void*>(src), len, true, errorOut);
    }
    if (errorOut) *errorOut = QStringLiteral("External process memory access is not supported on this BSD variant");
    return false;
}
#endif
#endif

QString readX11WindowTitle(Display* dpy, Window w) {
    Atom utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    Atom netWmName = XInternAtom(dpy, "_NET_WM_NAME", False);
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char* prop = nullptr;
    if (XGetWindowProperty(dpy, w, netWmName, 0, 1024, False, utf8,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &prop) == Success && prop) {
        const QString title = QString::fromUtf8(reinterpret_cast<const char*>(prop), static_cast<qsizetype>(nitems));
        XFree(prop);
        if (!title.isEmpty()) return title;
    }
    prop = nullptr;
    if (XGetWindowProperty(dpy, w, XA_WM_NAME, 0, 1024, False, AnyPropertyType,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &prop) == Success && prop) {
        const QString title = QString::fromUtf8(reinterpret_cast<const char*>(prop), static_cast<qsizetype>(nitems));
        XFree(prop);
        if (!title.isEmpty()) return title;
    }
    return QString::number(static_cast<qulonglong>(w));
}

KeySym vkToX11KeySym(uint64_t vk) {
    switch (vk) {
        case 0x08: return XK_BackSpace;
        case 0x09: return XK_Tab;
        case 0x0D: return XK_Return;
        case 0x10: return XK_Shift_L;
        case 0x11: return XK_Control_L;
        case 0x12: return XK_Alt_L;
        case 0x13: return XK_Pause;
        case 0x14: return XK_Caps_Lock;
        case 0x1B: return XK_Escape;
        case 0x20: return XK_space;
        case 0x21: return XK_Page_Up;
        case 0x22: return XK_Page_Down;
        case 0x23: return XK_End;
        case 0x24: return XK_Home;
        case 0x25: return XK_Left;
        case 0x26: return XK_Up;
        case 0x27: return XK_Right;
        case 0x28: return XK_Down;
        case 0x2C: return XK_Print;
        case 0x2D: return XK_Insert;
        case 0x2E: return XK_Delete;
        case 0x5B: return XK_Super_L;
        case 0x5C: return XK_Super_R;
        case 0x6A: return XK_KP_Multiply;
        case 0x6B: return XK_KP_Add;
        case 0x6D: return XK_KP_Subtract;
        case 0x6E: return XK_KP_Decimal;
        case 0x6F: return XK_KP_Divide;
        case 0x90: return XK_Num_Lock;
        case 0x91: return XK_Scroll_Lock;
        case 0xA0: return XK_Shift_L;
        case 0xA1: return XK_Shift_R;
        case 0xA2: return XK_Control_L;
        case 0xA3: return XK_Control_R;
        case 0xA4: return XK_Alt_L;
        case 0xA5: return XK_Alt_R;
        case 0xBA: return XK_semicolon;     // VK_OEM_1
        case 0xBB: return XK_equal;         // VK_OEM_PLUS
        case 0xBC: return XK_comma;         // VK_OEM_COMMA
        case 0xBD: return XK_minus;         // VK_OEM_MINUS
        case 0xBE: return XK_period;        // VK_OEM_PERIOD
        case 0xBF: return XK_slash;         // VK_OEM_2
        case 0xC0: return XK_grave;         // VK_OEM_3
        case 0xDB: return XK_bracketleft;   // VK_OEM_4
        case 0xDC: return XK_backslash;     // VK_OEM_5
        case 0xDD: return XK_bracketright;  // VK_OEM_6
        case 0xDE: return XK_apostrophe;    // VK_OEM_7
        default: break;
    }
    if (vk >= 0x30 && vk <= 0x39) return static_cast<KeySym>(vk);
    if (vk >= 0x41 && vk <= 0x5A) return static_cast<KeySym>(vk + 32);
    if (vk >= 0x60 && vk <= 0x69) return static_cast<KeySym>(XK_KP_0 + (vk - 0x60));
    if (vk >= 0x70 && vk <= 0x87) return static_cast<KeySym>(XK_F1 + (vk - 0x70));
    return NoSymbol;
}

void sendEwmhClientMessage(Display* dpy, Window root, Window win, const char* atomName,
                           long d0 = 0, long d1 = 0, long d2 = 0, long d3 = 0, long d4 = 0) {
    XEvent ev{};
    ev.xclient.type = ClientMessage;
    ev.xclient.window = win;
    ev.xclient.message_type = XInternAtom(dpy, atomName, False);
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = d0;
    ev.xclient.data.l[1] = d1;
    ev.xclient.data.l[2] = d2;
    ev.xclient.data.l[3] = d3;
    ev.xclient.data.l[4] = d4;
    XSendEvent(dpy, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &ev);
}

void sendX11Button(Display* dpy, Window root, Window win, unsigned int button, bool press, int x, int y) {
    int rx = x, ry = y;
    Window child = 0;
    XTranslateCoordinates(dpy, win, root, x, y, &rx, &ry, &child);
    XEvent ev{};
    ev.xbutton.type = press ? ButtonPress : ButtonRelease;
    ev.xbutton.display = dpy;
    ev.xbutton.window = win;
    ev.xbutton.root = root;
    ev.xbutton.time = CurrentTime;
    ev.xbutton.x = x;
    ev.xbutton.y = y;
    ev.xbutton.x_root = rx;
    ev.xbutton.y_root = ry;
    ev.xbutton.button = button;
    ev.xbutton.same_screen = True;
    XSendEvent(dpy, win, True, press ? ButtonPressMask : ButtonReleaseMask, &ev);
}

} // namespace

uint64_t openProcessByNameOrPid(const QString& nameOrPid, QString* errorOut) {
    const QString target = nameOrPid.trimmed();
    bool isPid = false;
    const qint64 pidVal = target.toLongLong(&isPid, 0);
    pid_t pid = 0;
    if (isPid) {
        if (pidVal <= 0 || pidVal > static_cast<qint64>(std::numeric_limits<pid_t>::max())) {
            if (errorOut) *errorOut = QStringLiteral("Invalid process ID: %1").arg(target);
            return 0;
        }
        pid = static_cast<pid_t>(pidVal);
    } else {
#if defined(__linux__)
        QDir procDir(QStringLiteral("/proc"));
        const QStringList entries = procDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString& entry : entries) {
            bool ok = false;
            const qint64 cand = entry.toLongLong(&ok);
            if (!ok || cand <= 0) continue;
            std::ifstream commFile(QStringLiteral("/proc/%1/comm").arg(entry).toStdString());
            std::string commLine;
            if (commFile && std::getline(commFile, commLine)) {
                const QString comm = QString::fromUtf8(commLine.c_str(), static_cast<qsizetype>(commLine.size())).trimmed();
                if (comm.compare(target, Qt::CaseInsensitive) == 0) {
                    pid = static_cast<pid_t>(cand);
                    break;
                }
            }
            const QString exeTarget = QFileInfo(QStringLiteral("/proc/%1/exe").arg(entry)).symLinkTarget();
            if (!exeTarget.isEmpty() && QFileInfo(exeTarget).fileName().compare(target, Qt::CaseInsensitive) == 0) {
                pid = static_cast<pid_t>(cand);
                break;
            }
        }
#elif defined(__FreeBSD__)
        int cnt = 0;
        if (kinfo_proc* procs = ::kinfo_getallproc(&cnt)) {
            for (int i = 0; i < cnt; ++i) {
                const QString comm = QString::fromUtf8(procs[i].ki_comm).trimmed();
                if (comm.compare(target, Qt::CaseInsensitive) == 0) {
                    pid = procs[i].ki_pid;
                    break;
                }
            }
            std::free(procs);
        }
#endif
        if (pid <= 0) {
            if (errorOut) *errorOut = QStringLiteral("Process not found: %1").arg(target);
            return 0;
        }
    }
    if (::kill(pid, 0) != 0 && errno == ESRCH) {
        if (errorOut) *errorOut = QStringLiteral("Process %1 does not exist").arg(pid);
        return 0;
    }
    return static_cast<uint64_t>(pid);
}

void closeProcessHandle(uint64_t) {}

std::optional<uint64_t> getModuleBaseAddress(uint64_t handle, const QString& moduleName, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    const QString target = moduleName.trimmed();
#if defined(__linux__)
    std::ifstream maps(QStringLiteral("/proc/%1/maps").arg(handle).toStdString());
    if (!maps.is_open()) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open /proc/%1/maps").arg(handle);
        return std::nullopt;
    }
    std::string rawLine;
    while (std::getline(maps, rawLine)) {
        const QString line = QString::fromUtf8(rawLine.c_str(), static_cast<qsizetype>(rawLine.size())).trimmed();
        const QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() < 6) continue;
        const qsizetype dash = parts.at(0).indexOf(QLatin1Char('-'));
        if (dash <= 0) continue;
        bool ok = false;
        const quint64 startAddr = parts.at(0).left(dash).toULongLong(&ok, 16);
        if (!ok) continue;
        QString mapPath = parts.mid(5).join(QLatin1Char(' '));
        if (mapPath.endsWith(QStringLiteral(" (deleted)"))) mapPath.chop(10);
        const QString baseName = QFileInfo(mapPath).fileName();
        if ((target.isEmpty() && !mapPath.startsWith(QLatin1Char('['))) ||
            baseName.compare(target, Qt::CaseInsensitive) == 0 ||
            mapPath.compare(target, Qt::CaseInsensitive) == 0) {
            return static_cast<uint64_t>(startAddr);
        }
    }
#elif defined(__FreeBSD__)
    int cnt = 0;
    if (kinfo_vmentry* vms = ::kinfo_getvmmap(static_cast<pid_t>(handle), &cnt)) {
        std::optional<uint64_t> found;
        for (int i = 0; i < cnt; ++i) {
            const QString mapPath = QString::fromUtf8(vms[i].kve_path).trimmed();
            const QString baseName = mapPath.isEmpty() ? QString() : QFileInfo(mapPath).fileName();
            if (target.isEmpty()) {
                if (!mapPath.isEmpty() || (vms[i].kve_protection & KVME_PROT_EXEC)) {
                    found = static_cast<uint64_t>(vms[i].kve_start);
                    break;
                }
            } else if (!mapPath.isEmpty() &&
                       (baseName.compare(target, Qt::CaseInsensitive) == 0 ||
                        mapPath.compare(target, Qt::CaseInsensitive) == 0)) {
                found = static_cast<uint64_t>(vms[i].kve_start);
                break;
            }
        }
        std::free(vms);
        if (found) return found;
    }
#endif
    if (static_cast<pid_t>(handle) == ::getpid() && target.isEmpty()) {
        Dl_info dli{};
        if (::dladdr(reinterpret_cast<const void*>(&openProcessByNameOrPid), &dli) != 0 && dli.dli_fbase) {
            return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(dli.dli_fbase));
        }
    }
    if (errorOut) *errorOut = QStringLiteral("Module not found: %1").arg(target);
    return std::nullopt;
}

std::optional<int32_t> readProcessInt(uint64_t handle, uint64_t address, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    int32_t value = 0;
    if (!readPosixMemory(static_cast<pid_t>(handle), address, &value, sizeof(value), errorOut))
        return std::nullopt;
    return value;
}

std::optional<uint8_t> readProcessByte(uint64_t handle, uint64_t address, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    uint8_t value = 0;
    if (!readPosixMemory(static_cast<pid_t>(handle), address, &value, sizeof(value), errorOut))
        return std::nullopt;
    return value;
}

bool writeProcessInt(uint64_t handle, uint64_t address, int32_t value, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return false;
    }
    return writePosixMemory(static_cast<pid_t>(handle), address, &value, sizeof(value), errorOut);
}

bool writeProcessByte(uint64_t handle, uint64_t address, uint8_t value, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return false;
    }
    return writePosixMemory(static_cast<pid_t>(handle), address, &value, sizeof(value), errorOut);
}

std::optional<int64_t> sendWindowMessage(uint64_t hwnd, uint32_t msg, uint64_t wParam, int64_t lParam, QString* errorOut) {
    if (!hwnd) {
        if (errorOut) *errorOut = QStringLiteral("Invalid window handle");
        return std::nullopt;
    }
    XDisplayGuard guard;
    if (!guard.dpy) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open X11 display");
        return std::nullopt;
    }
    Display* dpy = guard.dpy;
    const Window root = DefaultRootWindow(dpy);
    const Window win = static_cast<Window>(hwnd);
    const int mx = static_cast<int16_t>(lParam & 0xFFFF);
    const int my = static_cast<int16_t>((lParam >> 16) & 0xFFFF);

    switch (msg) {
        case 0x0010: // WM_CLOSE
        case 0x0002: // WM_DESTROY
            sendEwmhClientMessage(dpy, root, win, "_NET_CLOSE_WINDOW", CurrentTime, 2);
            XFlush(dpy);
            return int64_t{0};
        case 0x0112: { // WM_SYSCOMMAND
            const uint32_t sc = static_cast<uint32_t>(wParam & 0xFFF0);
            if (sc == 0xF060) {
                sendEwmhClientMessage(dpy, root, win, "_NET_CLOSE_WINDOW", CurrentTime, 2);
            } else if (sc == 0xF020) {
                XIconifyWindow(dpy, win, DefaultScreen(dpy));
            } else if (sc == 0xF030) {
                const Atom maxV = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
                const Atom maxH = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
                sendEwmhClientMessage(dpy, root, win, "_NET_WM_STATE", 1, static_cast<long>(maxV), static_cast<long>(maxH), 2);
            } else if (sc == 0xF120) {
                const Atom maxV = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
                const Atom maxH = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
                sendEwmhClientMessage(dpy, root, win, "_NET_WM_STATE", 0, static_cast<long>(maxV), static_cast<long>(maxH), 2);
                sendEwmhClientMessage(dpy, root, win, "_NET_ACTIVE_WINDOW", 1, CurrentTime, 0, 0, 0);
            } else {
                if (errorOut) *errorOut = QStringLiteral("Unsupported WM_SYSCOMMAND on Linux/X11: 0x%1").arg(sc, 0, 16);
                return std::nullopt;
            }
            XFlush(dpy);
            return int64_t{0};
        }
        case 0x0100: // WM_KEYDOWN
        case 0x0101: // WM_KEYUP
        case 0x0102: { // WM_CHAR
            auto charToX11KeySym = [](uint64_t cp) -> KeySym {
                switch (cp) {
                    case 0x08: return XK_BackSpace;
                    case 0x09: return XK_Tab;
                    case 0x0A:
                    case 0x0D: return XK_Return;
                    case 0x1B: return XK_Escape;
                    default: break;
                }
                if (cp >= 0x20 && cp <= 0xFF) return static_cast<KeySym>(cp);
                if (cp > 0xFF && cp <= 0x10FFFF) return static_cast<KeySym>(0x01000000u | cp);
                return NoSymbol;
            };
            const KeySym ks = (msg == 0x0102) ? charToX11KeySym(wParam) : vkToX11KeySym(wParam);
            const KeyCode kc = (ks != NoSymbol) ? XKeysymToKeycode(dpy, ks) : 0;
            if (!kc) {
                if (errorOut) *errorOut = QStringLiteral("Unmapped key code: 0x%1").arg(wParam, 0, 16);
                return std::nullopt;
            }
            unsigned int keyState = 0;
            if (msg == 0x0102) {
                int symsPerKc = 0;
                if (KeySym* map = XGetKeyboardMapping(dpy, kc, 1, &symsPerKc)) {
                    if (symsPerKc >= 2 && map[0] != ks && map[1] == ks) {
                        keyState = ShiftMask;
                    }
                    XFree(map);
                }
            }
            auto sendKey = [&](bool press) {
                XEvent ev{};
                ev.xkey.type = press ? KeyPress : KeyRelease;
                ev.xkey.display = dpy;
                ev.xkey.window = win;
                ev.xkey.root = root;
                ev.xkey.time = CurrentTime;
                ev.xkey.keycode = kc;
                ev.xkey.state = keyState;
                ev.xkey.same_screen = True;
                XSendEvent(dpy, win, True, press ? KeyPressMask : KeyReleaseMask, &ev);
            };
            if (msg == 0x0100) sendKey(true);
            else if (msg == 0x0101) sendKey(false);
            else { sendKey(true); sendKey(false); }
            XFlush(dpy);
            return int64_t{0};
        }
        case 0x0201: sendX11Button(dpy, root, win, 1, true, mx, my); XFlush(dpy); return int64_t{0};
        case 0x0202: sendX11Button(dpy, root, win, 1, false, mx, my); XFlush(dpy); return int64_t{0};
        case 0x0203:
            sendX11Button(dpy, root, win, 1, true, mx, my); sendX11Button(dpy, root, win, 1, false, mx, my);
            sendX11Button(dpy, root, win, 1, true, mx, my); sendX11Button(dpy, root, win, 1, false, mx, my);
            XFlush(dpy); return int64_t{0};
        case 0x0204: sendX11Button(dpy, root, win, 3, true, mx, my); XFlush(dpy); return int64_t{0};
        case 0x0205: sendX11Button(dpy, root, win, 3, false, mx, my); XFlush(dpy); return int64_t{0};
        case 0x0206:
            sendX11Button(dpy, root, win, 3, true, mx, my); sendX11Button(dpy, root, win, 3, false, mx, my);
            sendX11Button(dpy, root, win, 3, true, mx, my); sendX11Button(dpy, root, win, 3, false, mx, my);
            XFlush(dpy); return int64_t{0};
        case 0x0207: sendX11Button(dpy, root, win, 2, true, mx, my); XFlush(dpy); return int64_t{0};
        case 0x0208: sendX11Button(dpy, root, win, 2, false, mx, my); XFlush(dpy); return int64_t{0};
        case 0x0209:
            sendX11Button(dpy, root, win, 2, true, mx, my); sendX11Button(dpy, root, win, 2, false, mx, my);
            sendX11Button(dpy, root, win, 2, true, mx, my); sendX11Button(dpy, root, win, 2, false, mx, my);
            XFlush(dpy); return int64_t{0};
        case 0x020A: { // WM_MOUSEWHEEL
            const int16_t delta = static_cast<int16_t>((wParam >> 16) & 0xFFFF);
            if (delta == 0) return int64_t{0};
            const unsigned int btn = (delta > 0) ? 4u : 5u;
            const int notches = std::min(1000, std::max(1, std::abs(static_cast<int>(delta)) / 120));
            for (int i = 0; i < notches; ++i) {
                sendX11Button(dpy, root, win, btn, true, mx, my);
                sendX11Button(dpy, root, win, btn, false, mx, my);
            }
            XFlush(dpy);
            return int64_t{0};
        }
        case 0x0115: { // WM_VSCROLL
            const unsigned int btn = ((wParam & 0xFFFF) == 0 || (wParam & 0xFFFF) == 2) ? 4u : 5u;
            sendX11Button(dpy, root, win, btn, true, mx, my);
            sendX11Button(dpy, root, win, btn, false, mx, my);
            XFlush(dpy);
            return int64_t{0};
        }
        case 0x0114: { // WM_HSCROLL
            const unsigned int btn = ((wParam & 0xFFFF) == 0 || (wParam & 0xFFFF) == 2) ? 6u : 7u;
            sendX11Button(dpy, root, win, btn, true, mx, my);
            sendX11Button(dpy, root, win, btn, false, mx, my);
            XFlush(dpy);
            return int64_t{0};
        }
        default:
            if (errorOut) *errorOut = QStringLiteral("Unsupported window message on Linux/X11: 0x%1").arg(msg, 0, 16);
            return std::nullopt;
    }
}

std::optional<QString> windowTitleFromPoint(int x, int y, QString* errorOut) {
    XDisplayGuard guard;
    if (!guard.dpy) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open X11 display");
        return std::nullopt;
    }
    Display* dpy = guard.dpy;
    const Window root = DefaultRootWindow(dpy);

    auto testList = [&](const Window* wins, unsigned long count) -> std::optional<QString> {
        for (unsigned long i = count; i > 0; --i) {
            const Window w = wins[i - 1];
            XWindowAttributes attrs{};
            if (!XGetWindowAttributes(dpy, w, &attrs) || attrs.map_state != IsViewable) continue;
            int rx = 0, ry = 0;
            Window child = 0;
            if (!XTranslateCoordinates(dpy, w, root, 0, 0, &rx, &ry, &child)) continue;
            if (x >= rx && x < rx + attrs.width && y >= ry && y < ry + attrs.height) {
                return readX11WindowTitle(dpy, w);
            }
        }
        return std::nullopt;
    };

    Atom stackingAtom = XInternAtom(dpy, "_NET_CLIENT_LIST_STACKING", False);
    Atom actualType = 0;
    int actualFormat = 0;
    unsigned long nitems = 0, bytesAfter = 0;
    unsigned char* prop = nullptr;
    if (XGetWindowProperty(dpy, root, stackingAtom, 0, 4096, False, XA_WINDOW,
                           &actualType, &actualFormat, &nitems, &bytesAfter, &prop) == Success && prop) {
        const auto hit = testList(reinterpret_cast<const Window*>(prop), nitems);
        XFree(prop);
        if (hit) return hit;
    }

    Window rootRet = 0, parentRet = 0;
    Window* children = nullptr;
    unsigned int nchildren = 0;
    if (XQueryTree(dpy, root, &rootRet, &parentRet, &children, &nchildren) && children) {
        const auto hit = testList(children, nchildren);
        XFree(children);
        if (hit) return hit;
    }
    if (errorOut) *errorOut = QStringLiteral("No window at point (%1,%2)").arg(x).arg(y);
    return std::nullopt;
}

#elif defined(__APPLE__)

namespace {

using OwnedCF = std::unique_ptr<const void, decltype(&CFRelease)>;

qint64 cfInteger(CFTypeRef ref) {
    if (!ref || CFGetTypeID(ref) != CFNumberGetTypeID()) return 0;
    qint64 val = 0;
    CFNumberGetValue(static_cast<CFNumberRef>(ref), kCFNumberSInt64Type, &val);
    return val;
}

QString cfString(CFTypeRef ref) {
    if (!ref || CFGetTypeID(ref) != CFStringGetTypeID()) return {};
    return QString::fromCFString(static_cast<CFStringRef>(ref));
}

OwnedCF axAttr(AXUIElementRef elem, CFStringRef attr) {
    if (!elem) return OwnedCF(nullptr, &CFRelease);
    CFTypeRef raw = nullptr;
    if (AXUIElementCopyAttributeValue(elem, attr, &raw) != kAXErrorSuccess)
        return OwnedCF(nullptr, &CFRelease);
    return OwnedCF(raw, &CFRelease);
}

int vkToMacKeyCode(uint64_t vk) {
    switch (vk) {
        case 0x08: return kVK_Delete;
        case 0x09: return kVK_Tab;
        case 0x0D: return kVK_Return;
        case 0x10: return kVK_Shift;
        case 0x11: return kVK_Control;
        case 0x12: return kVK_Option;
        case 0x14: return kVK_CapsLock;
        case 0x1B: return kVK_Escape;
        case 0x20: return kVK_Space;
        case 0x21: return kVK_PageUp;
        case 0x22: return kVK_PageDown;
        case 0x23: return kVK_End;
        case 0x24: return kVK_Home;
        case 0x25: return kVK_LeftArrow;
        case 0x26: return kVK_UpArrow;
        case 0x27: return kVK_RightArrow;
        case 0x28: return kVK_DownArrow;
        case 0x2E: return kVK_ForwardDelete;
        case 0x5B: return kVK_Command;
        case 0x5C: return kVK_RightCommand;
        case 0x6A: return kVK_ANSI_KeypadMultiply;
        case 0x6B: return kVK_ANSI_KeypadPlus;
        case 0x6D: return kVK_ANSI_KeypadMinus;
        case 0x6E: return kVK_ANSI_KeypadDecimal;
        case 0x6F: return kVK_ANSI_KeypadDivide;
        case 0xA0: return kVK_Shift;
        case 0xA1: return kVK_RightShift;
        case 0xA2: return kVK_Control;
        case 0xA3: return kVK_RightControl;
        case 0xA4: return kVK_Option;
        case 0xA5: return kVK_RightOption;
        case 0xBA: return kVK_ANSI_Semicolon;    // VK_OEM_1
        case 0xBB: return kVK_ANSI_Equal;        // VK_OEM_PLUS
        case 0xBC: return kVK_ANSI_Comma;        // VK_OEM_COMMA
        case 0xBD: return kVK_ANSI_Minus;        // VK_OEM_MINUS
        case 0xBE: return kVK_ANSI_Period;       // VK_OEM_PERIOD
        case 0xBF: return kVK_ANSI_Slash;        // VK_OEM_2
        case 0xC0: return kVK_ANSI_Grave;        // VK_OEM_3
        case 0xDB: return kVK_ANSI_LeftBracket;  // VK_OEM_4
        case 0xDC: return kVK_ANSI_Backslash;    // VK_OEM_5
        case 0xDD: return kVK_ANSI_RightBracket; // VK_OEM_6
        case 0xDE: return kVK_ANSI_Quote;        // VK_OEM_7
        default: break;
    }
    if (vk >= 'A' && vk <= 'Z') {
        static constexpr int letters[] = {
            kVK_ANSI_A, kVK_ANSI_B, kVK_ANSI_C, kVK_ANSI_D, kVK_ANSI_E, kVK_ANSI_F,
            kVK_ANSI_G, kVK_ANSI_H, kVK_ANSI_I, kVK_ANSI_J, kVK_ANSI_K, kVK_ANSI_L,
            kVK_ANSI_M, kVK_ANSI_N, kVK_ANSI_O, kVK_ANSI_P, kVK_ANSI_Q, kVK_ANSI_R,
            kVK_ANSI_S, kVK_ANSI_T, kVK_ANSI_U, kVK_ANSI_V, kVK_ANSI_W, kVK_ANSI_X,
            kVK_ANSI_Y, kVK_ANSI_Z
        };
        return letters[vk - 'A'];
    }
    if (vk >= '0' && vk <= '9') {
        static constexpr int digits[] = {
            kVK_ANSI_0, kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4,
            kVK_ANSI_5, kVK_ANSI_6, kVK_ANSI_7, kVK_ANSI_8, kVK_ANSI_9
        };
        return digits[vk - '0'];
    }
    if (vk >= 0x60 && vk <= 0x69) {
        static constexpr int keypad[] = {
            kVK_ANSI_Keypad0, kVK_ANSI_Keypad1, kVK_ANSI_Keypad2, kVK_ANSI_Keypad3, kVK_ANSI_Keypad4,
            kVK_ANSI_Keypad5, kVK_ANSI_Keypad6, kVK_ANSI_Keypad7, kVK_ANSI_Keypad8, kVK_ANSI_Keypad9
        };
        return keypad[vk - 0x60];
    }
    if (vk >= 0x70 && vk <= 0x83) {
        static constexpr int fkeys[] = {
            kVK_F1, kVK_F2, kVK_F3, kVK_F4, kVK_F5, kVK_F6, kVK_F7, kVK_F8, kVK_F9, kVK_F10,
            kVK_F11, kVK_F12, kVK_F13, kVK_F14, kVK_F15, kVK_F16, kVK_F17, kVK_F18, kVK_F19, kVK_F20
        };
        return fkeys[vk - 0x70];
    }
    return -1;
}

CGPoint macWindowOrigin(uint32_t wid) {
    if (!wid) return CGPointMake(0.0, 0.0);
    OwnedCF list(CGWindowListCopyWindowInfo(kCGWindowListOptionIncludingWindow, static_cast<CGWindowID>(wid)), &CFRelease);
    if (!list) return CGPointMake(0.0, 0.0);
    auto arr = static_cast<CFArrayRef>(list.get());
    if (CFArrayGetCount(arr) <= 0) return CGPointMake(0.0, 0.0);
    auto dict = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(arr, 0));
    auto bounds = static_cast<CFDictionaryRef>(CFDictionaryGetValue(dict, kCGWindowBounds));
    CGRect rect{};
    if (bounds && CGRectMakeWithDictionaryRepresentation(bounds, &rect))
        return rect.origin;
    return CGPointMake(0.0, 0.0);
}

std::optional<QString> macWindowTitle(uint32_t wid) {
    if (!wid) return std::nullopt;
    OwnedCF list(CGWindowListCopyWindowInfo(kCGWindowListOptionIncludingWindow, static_cast<CGWindowID>(wid)), &CFRelease);
    if (!list) return std::nullopt;
    auto arr = static_cast<CFArrayRef>(list.get());
    if (CFArrayGetCount(arr) <= 0) return std::nullopt;
    auto dict = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(arr, 0));
    return cfString(CFDictionaryGetValue(dict, kCGWindowName));
}

template<class Op>
bool applyAxToWindow(pid_t pid, uint32_t wid, Op op, QString* errorOut) {
    if (!AXIsProcessTrusted()) {
        if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for window control");
        return false;
    }
    OwnedCF appRef(AXUIElementCreateApplication(pid), &CFRelease);
    auto app = static_cast<AXUIElementRef>(const_cast<void*>(appRef.get()));
    OwnedCF winsRef = axAttr(app, kAXWindowsAttribute);
    if (!winsRef || CFGetTypeID(winsRef.get()) != CFArrayGetTypeID()) {
        if (errorOut) *errorOut = QStringLiteral("Cannot access windows of PID %1").arg(pid);
        return false;
    }
    auto arr = static_cast<CFArrayRef>(winsRef.get());
    const CFIndex n = CFArrayGetCount(arr);
    if (n <= 0) {
        if (errorOut) *errorOut = QStringLiteral("Target application has no accessible windows");
        return false;
    }
    AXUIElementRef target = nullptr;
    if (wid != 0) {
        const auto wantedTitle = macWindowTitle(wid);
        if (!wantedTitle) {
            if (errorOut) *errorOut = QStringLiteral("Target window %1 no longer exists").arg(wid);
            return false;
        }
        int matches = 0;
        for (CFIndex i = 0; i < n; ++i) {
            auto w = static_cast<AXUIElementRef>(const_cast<void*>(CFArrayGetValueAtIndex(arr, i)));
            if (cfString(axAttr(w, kAXTitleAttribute).get()) == *wantedTitle) {
                target = w;
                ++matches;
            }
        }
        if (matches != 1) {
            if (errorOut) {
                *errorOut = matches == 0
                    ? QStringLiteral("Target window '%1' not found").arg(*wantedTitle)
                    : QStringLiteral("Target window '%1' is ambiguous (%2 matches)").arg(*wantedTitle).arg(matches);
            }
            return false;
        }
    } else {
        target = static_cast<AXUIElementRef>(const_cast<void*>(CFArrayGetValueAtIndex(arr, 0)));
    }
    const bool ok = op(app, target);
    if (!ok && errorOut && errorOut->isEmpty()) {
        *errorOut = QStringLiteral("macOS Accessibility window operation failed");
    }
    return ok;
}

void postMacMouse(pid_t pid, CGEventType type, CGMouseButton btn, CGPoint pt, int clickState = 1) {
    OwnedCF ev(CGEventCreateMouseEvent(nullptr, type, pt, btn), &CFRelease);
    if (!ev) return;
    auto cgEv = static_cast<CGEventRef>(const_cast<void*>(ev.get()));
    CGEventSetIntegerValueField(cgEv, kCGMouseEventClickState, clickState);
    CGEventPostToPid(pid, cgEv);
}

} // namespace

uint64_t openProcessByNameOrPid(const QString& nameOrPid, QString* errorOut) {
    const QString target = nameOrPid.trimmed();
    bool isPid = false;
    const qint64 pidVal = target.toLongLong(&isPid, 0);
    pid_t pid = 0;
    if (isPid) {
        if (pidVal <= 0 || pidVal > static_cast<qint64>(std::numeric_limits<pid_t>::max())) {
            if (errorOut) *errorOut = QStringLiteral("Invalid process ID: %1").arg(target);
            return 0;
        }
        pid = static_cast<pid_t>(pidVal);
    } else {
        int count = proc_listallpids(nullptr, 0);
        if (count <= 0) {
            if (errorOut) *errorOut = QStringLiteral("Failed to enumerate macOS processes");
            return 0;
        }
        std::vector<pid_t> pids(static_cast<size_t>(count) + 64, 0);
        count = proc_listallpids(pids.data(), static_cast<int>(pids.size() * sizeof(pid_t)));
        for (int i = 0; i < count; ++i) {
            const pid_t p = pids[static_cast<size_t>(i)];
            if (p <= 0) continue;
            char nameBuf[PROC_PIDPATHINFO_MAXSIZE]{};
            if (proc_name(p, nameBuf, static_cast<uint32_t>(sizeof(nameBuf))) > 0) {
                if (QString::fromUtf8(nameBuf).compare(target, Qt::CaseInsensitive) == 0) {
                    pid = p;
                    break;
                }
            }
            char pathBuf[PROC_PIDPATHINFO_MAXSIZE]{};
            if (proc_pidpath(p, pathBuf, static_cast<uint32_t>(sizeof(pathBuf))) > 0) {
                if (QFileInfo(QString::fromUtf8(pathBuf)).fileName().compare(target, Qt::CaseInsensitive) == 0) {
                    pid = p;
                    break;
                }
            }
        }
        if (pid <= 0) {
            if (errorOut) *errorOut = QStringLiteral("Process not found: %1").arg(target);
            return 0;
        }
    }
    if (pid == ::getpid()) {
        return static_cast<uint64_t>(mach_task_self());
    }
    mach_port_t task = MACH_PORT_NULL;
    const kern_return_t kr = task_for_pid(mach_task_self(), pid, &task);
    if (kr != KERN_SUCCESS || task == MACH_PORT_NULL) {
        if (errorOut) {
            *errorOut = QStringLiteral("task_for_pid(%1) failed (%2) — macOS requires root or debugger entitlement")
                .arg(pid).arg(QString::fromLatin1(mach_error_string(kr)));
        }
        return 0;
    }
    return static_cast<uint64_t>(task);
}

void closeProcessHandle(uint64_t handle) {
    const mach_port_t port = static_cast<mach_port_t>(handle);
    if (port != MACH_PORT_NULL && port != mach_task_self()) {
        mach_port_deallocate(mach_task_self(), port);
    }
}

std::optional<uint64_t> getModuleBaseAddress(uint64_t handle, const QString& moduleName, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    const mach_port_t task = static_cast<mach_port_t>(handle);
    pid_t pid = 0;
    if (pid_for_task(task, &pid) != KERN_SUCCESS || pid <= 0) {
        if (errorOut) *errorOut = QStringLiteral("Cannot resolve process ID from Mach task");
        return std::nullopt;
    }
    mach_vm_address_t addr = 0;
    mach_vm_size_t size = 0;
    const QString target = moduleName.trimmed();
    for (int iter = 0; iter < 16384; ++iter) {
        vm_region_basic_info_data_64_t info{};
        mach_msg_type_number_t infoCount = VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t objName = MACH_PORT_NULL;
        const kern_return_t kr = mach_vm_region(
            task, &addr, &size, VM_REGION_BASIC_INFO_64,
            reinterpret_cast<vm_region_info_t>(&info), &infoCount, &objName);
        if (objName != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), objName);
        if (kr != KERN_SUCCESS) break;
        char pathBuf[PROC_PIDPATHINFO_MAXSIZE]{};
        const int len = proc_regionfilename(static_cast<int>(pid), static_cast<uint64_t>(addr),
                                            pathBuf, static_cast<uint32_t>(sizeof(pathBuf)));
        if (len > 0) {
            const QString path = QString::fromUtf8(pathBuf, len);
            const QString baseName = QFileInfo(path).fileName();
            if (target.isEmpty() || baseName.compare(target, Qt::CaseInsensitive) == 0 ||
                path.compare(target, Qt::CaseInsensitive) == 0) {
                return static_cast<uint64_t>(addr);
            }
        }
        if (size == 0 || addr > UINT64_MAX - size) break;
        addr += size;
    }
    if (errorOut) *errorOut = QStringLiteral("Module not found: %1").arg(target);
    return std::nullopt;
}

std::optional<int32_t> readProcessInt(uint64_t handle, uint64_t address, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    int32_t value = 0;
    mach_vm_size_t outSize = 0;
    const kern_return_t kr = mach_vm_read_overwrite(
        static_cast<mach_port_t>(handle), static_cast<mach_vm_address_t>(address),
        sizeof(value), reinterpret_cast<mach_vm_address_t>(&value), &outSize);
    if (kr != KERN_SUCCESS || outSize != sizeof(value)) {
        if (errorOut) *errorOut = QStringLiteral("mach_vm_read_overwrite failed (%1)").arg(QString::fromLatin1(mach_error_string(kr)));
        return std::nullopt;
    }
    return value;
}

std::optional<uint8_t> readProcessByte(uint64_t handle, uint64_t address, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return std::nullopt;
    }
    uint8_t value = 0;
    mach_vm_size_t outSize = 0;
    const kern_return_t kr = mach_vm_read_overwrite(
        static_cast<mach_port_t>(handle), static_cast<mach_vm_address_t>(address),
        sizeof(value), reinterpret_cast<mach_vm_address_t>(&value), &outSize);
    if (kr != KERN_SUCCESS || outSize != sizeof(value)) {
        if (errorOut) *errorOut = QStringLiteral("mach_vm_read_overwrite failed (%1)").arg(QString::fromLatin1(mach_error_string(kr)));
        return std::nullopt;
    }
    return value;
}

bool writeProcessInt(uint64_t handle, uint64_t address, int32_t value, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return false;
    }
    const kern_return_t kr = mach_vm_write(
        static_cast<mach_port_t>(handle), static_cast<mach_vm_address_t>(address),
        reinterpret_cast<vm_offset_t>(&value), static_cast<mach_msg_type_number_t>(sizeof(value)));
    if (kr != KERN_SUCCESS) {
        if (errorOut) *errorOut = QStringLiteral("mach_vm_write failed (%1)").arg(QString::fromLatin1(mach_error_string(kr)));
        return false;
    }
    return true;
}

bool writeProcessByte(uint64_t handle, uint64_t address, uint8_t value, QString* errorOut) {
    if (!handle) {
        if (errorOut) *errorOut = QStringLiteral("Invalid process handle");
        return false;
    }
    const kern_return_t kr = mach_vm_write(
        static_cast<mach_port_t>(handle), static_cast<mach_vm_address_t>(address),
        reinterpret_cast<vm_offset_t>(&value), static_cast<mach_msg_type_number_t>(sizeof(value)));
    if (kr != KERN_SUCCESS) {
        if (errorOut) *errorOut = QStringLiteral("mach_vm_write failed (%1)").arg(QString::fromLatin1(mach_error_string(kr)));
        return false;
    }
    return true;
}

std::optional<int64_t> sendWindowMessage(uint64_t hwnd, uint32_t msg, uint64_t wParam, int64_t lParam, QString* errorOut) {
    if (!hwnd) {
        if (errorOut) *errorOut = QStringLiteral("Invalid window handle");
        return std::nullopt;
    }
    pid_t pid = static_cast<pid_t>(hwnd >> 32);
    uint32_t wid = static_cast<uint32_t>(hwnd & 0xFFFFFFFFu);
    if (pid <= 0 && wid > 0) {
        pid = static_cast<pid_t>(wid);
        wid = 0;
    }
    if (pid <= 0) {
        if (errorOut) *errorOut = QStringLiteral("Invalid macOS window/process handle");
        return std::nullopt;
    }
    const CGPoint origin = macWindowOrigin(wid);
    const CGPoint pt = CGPointMake(
        origin.x + static_cast<CGFloat>(static_cast<int16_t>(lParam & 0xFFFF)),
        origin.y + static_cast<CGFloat>(static_cast<int16_t>((lParam >> 16) & 0xFFFF)));

    switch (msg) {
        case 0x0010: // WM_CLOSE
        case 0x0002: // WM_DESTROY
            if (!applyAxToWindow(pid, wid, [](AXUIElementRef, AXUIElementRef w) {
                    OwnedCF btn = axAttr(w, kAXCloseButtonAttribute);
                    auto elem = static_cast<AXUIElementRef>(const_cast<void*>(btn.get()));
                    return elem && AXUIElementPerformAction(elem, kAXPressAction) == kAXErrorSuccess;
                }, errorOut)) {
                return std::nullopt;
            }
            return int64_t{0};
        case 0x0112: { // WM_SYSCOMMAND
            const uint32_t sc = static_cast<uint32_t>(wParam & 0xFFF0);
            bool ok = false;
            if (sc == 0xF060) {
                ok = applyAxToWindow(pid, wid, [](AXUIElementRef, AXUIElementRef w) {
                    OwnedCF btn = axAttr(w, kAXCloseButtonAttribute);
                    auto elem = static_cast<AXUIElementRef>(const_cast<void*>(btn.get()));
                    return elem && AXUIElementPerformAction(elem, kAXPressAction) == kAXErrorSuccess;
                }, errorOut);
            } else if (sc == 0xF020) {
                ok = applyAxToWindow(pid, wid, [](AXUIElementRef, AXUIElementRef w) {
                    return AXUIElementSetAttributeValue(w, kAXMinimizedAttribute, kCFBooleanTrue) == kAXErrorSuccess;
                }, errorOut);
            } else if (sc == 0xF030) { // SC_MAXIMIZE
                ok = applyAxToWindow(pid, wid, [wid](AXUIElementRef, AXUIElementRef w) {
                    CGRect targetRect = CGDisplayBounds(CGMainDisplayID());
                    if (qGuiApp) {
                        QScreen* scr = nullptr;
                        if (wid != 0) {
                            const CGPoint org = macWindowOrigin(wid);
                            scr = QGuiApplication::screenAt(QPoint(qRound(org.x), qRound(org.y)));
                        }
                        if (!scr) scr = QGuiApplication::primaryScreen();
                        if (scr) {
                            const QRect avail = scr->availableGeometry();
                            targetRect = CGRectMake(avail.x(), avail.y(), avail.width(), avail.height());
                        }
                    }
                    const CGPoint pos = targetRect.origin;
                    const CGSize size = targetRect.size;
                    const OwnedCF origin(AXValueCreate(static_cast<AXValueType>(kAXValueCGPointType), &pos), &CFRelease);
                    const OwnedCF extent(AXValueCreate(static_cast<AXValueType>(kAXValueCGSizeType), &size), &CFRelease);
                    if (origin && extent &&
                        AXUIElementSetAttributeValue(w, kAXPositionAttribute, origin.get()) == kAXErrorSuccess &&
                        AXUIElementSetAttributeValue(w, kAXSizeAttribute, extent.get()) == kAXErrorSuccess) {
                        return true;
                    }
                    OwnedCF zoomBtn = axAttr(w, kAXZoomButtonAttribute);
                    auto elem = static_cast<AXUIElementRef>(const_cast<void*>(zoomBtn.get()));
                    return elem && AXUIElementPerformAction(elem, kAXPressAction) == kAXErrorSuccess;
                }, errorOut);
            } else if (sc == 0xF120) {
                ok = applyAxToWindow(pid, wid, [](AXUIElementRef app, AXUIElementRef w) {
                    AXUIElementSetAttributeValue(w, kAXMinimizedAttribute, kCFBooleanFalse);
                    AXUIElementSetAttributeValue(app, kAXFrontmostAttribute, kCFBooleanTrue);
                    return AXUIElementPerformAction(w, kAXRaiseAction) == kAXErrorSuccess;
                }, errorOut);
            } else {
                if (errorOut) *errorOut = QStringLiteral("Unsupported WM_SYSCOMMAND on macOS: 0x%1").arg(sc, 0, 16);
                return std::nullopt;
            }
            return ok ? std::optional<int64_t>(0) : std::nullopt;
        }
        case 0x0100: // WM_KEYDOWN
        case 0x0101: { // WM_KEYUP
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for keyboard events");
                return std::nullopt;
            }
            const int kc = vkToMacKeyCode(wParam);
            if (kc < 0) {
                if (errorOut) *errorOut = QStringLiteral("Unmapped key code: 0x%1").arg(wParam, 0, 16);
                return std::nullopt;
            }
            OwnedCF ev(CGEventCreateKeyboardEvent(nullptr, static_cast<CGKeyCode>(kc), msg == 0x0100), &CFRelease);
            if (!ev) {
                if (errorOut) *errorOut = QStringLiteral("Failed to create CGEvent keyboard event");
                return std::nullopt;
            }
            CGEventPostToPid(pid, static_cast<CGEventRef>(const_cast<void*>(ev.get())));
            return int64_t{0};
        }
        case 0x0102: { // WM_CHAR
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for keyboard events");
                return std::nullopt;
            }
            const UniChar ch = static_cast<UniChar>(wParam & 0xFFFF);
            for (bool down : {true, false}) {
                OwnedCF ev(CGEventCreateKeyboardEvent(nullptr, 0, down), &CFRelease);
                if (!ev) continue;
                auto cgEv = static_cast<CGEventRef>(const_cast<void*>(ev.get()));
                CGEventKeyboardSetUnicodeString(cgEv, 1, &ch);
                CGEventPostToPid(pid, cgEv);
            }
            return int64_t{0};
        }
        case 0x0201:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventLeftMouseDown, kCGMouseButtonLeft, pt); return int64_t{0};
        case 0x0202:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventLeftMouseUp, kCGMouseButtonLeft, pt); return int64_t{0};
        case 0x0203:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventLeftMouseDown, kCGMouseButtonLeft, pt, 1);
            postMacMouse(pid, kCGEventLeftMouseUp, kCGMouseButtonLeft, pt, 1);
            postMacMouse(pid, kCGEventLeftMouseDown, kCGMouseButtonLeft, pt, 2);
            postMacMouse(pid, kCGEventLeftMouseUp, kCGMouseButtonLeft, pt, 2);
            return int64_t{0};
        case 0x0204:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventRightMouseDown, kCGMouseButtonRight, pt); return int64_t{0};
        case 0x0205:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventRightMouseUp, kCGMouseButtonRight, pt); return int64_t{0};
        case 0x0206:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventRightMouseDown, kCGMouseButtonRight, pt, 1);
            postMacMouse(pid, kCGEventRightMouseUp, kCGMouseButtonRight, pt, 1);
            postMacMouse(pid, kCGEventRightMouseDown, kCGMouseButtonRight, pt, 2);
            postMacMouse(pid, kCGEventRightMouseUp, kCGMouseButtonRight, pt, 2);
            return int64_t{0};
        case 0x0207:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventOtherMouseDown, kCGMouseButtonCenter, pt); return int64_t{0};
        case 0x0208:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventOtherMouseUp, kCGMouseButtonCenter, pt); return int64_t{0};
        case 0x0209:
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for mouse events");
                return std::nullopt;
            }
            postMacMouse(pid, kCGEventOtherMouseDown, kCGMouseButtonCenter, pt, 1);
            postMacMouse(pid, kCGEventOtherMouseUp, kCGMouseButtonCenter, pt, 1);
            postMacMouse(pid, kCGEventOtherMouseDown, kCGMouseButtonCenter, pt, 2);
            postMacMouse(pid, kCGEventOtherMouseUp, kCGMouseButtonCenter, pt, 2);
            return int64_t{0};
        case 0x020A: { // WM_MOUSEWHEEL
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for scroll events");
                return std::nullopt;
            }
            const int16_t delta = static_cast<int16_t>((wParam >> 16) & 0xFFFF);
            if (delta == 0) return int64_t{0};
            const int notches = std::min(1000, std::max(1, std::abs(static_cast<int>(delta)) / 120));
            const int32_t lines = (delta > 0) ? (notches * 3) : -(notches * 3);
            OwnedCF ev(CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, lines), &CFRelease);
            if (ev) CGEventPostToPid(pid, static_cast<CGEventRef>(const_cast<void*>(ev.get())));
            return int64_t{0};
        }
        case 0x0115: { // WM_VSCROLL
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for scroll events");
                return std::nullopt;
            }
            const int32_t lines = ((wParam & 0xFFFF) == 0 || (wParam & 0xFFFF) == 2) ? 3 : -3;
            OwnedCF ev(CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 1, lines), &CFRelease);
            if (ev) CGEventPostToPid(pid, static_cast<CGEventRef>(const_cast<void*>(ev.get())));
            return int64_t{0};
        }
        case 0x0114: { // WM_HSCROLL
            if (!AXIsProcessTrusted()) {
                if (errorOut) *errorOut = QStringLiteral("macOS Accessibility permission is required for scroll events");
                return std::nullopt;
            }
            const int32_t cols = ((wParam & 0xFFFF) == 0 || (wParam & 0xFFFF) == 2) ? 3 : -3;
            OwnedCF ev(CGEventCreateScrollWheelEvent(nullptr, kCGScrollEventUnitLine, 2, 0, cols), &CFRelease);
            if (ev) CGEventPostToPid(pid, static_cast<CGEventRef>(const_cast<void*>(ev.get())));
            return int64_t{0};
        }
        default:
            if (errorOut) *errorOut = QStringLiteral("Unsupported window message on macOS: 0x%1").arg(msg, 0, 16);
            return std::nullopt;
    }
}

std::optional<QString> windowTitleFromPoint(int x, int y, QString* errorOut) {
    OwnedCF list(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID), &CFRelease);
    if (!list) {
        if (errorOut) *errorOut = QStringLiteral("Failed to enumerate macOS windows");
        return std::nullopt;
    }
    auto arr = static_cast<CFArrayRef>(list.get());
    const CGPoint pt = CGPointMake(static_cast<CGFloat>(x), static_cast<CGFloat>(y));
    for (CFIndex i = 0; i < CFArrayGetCount(arr); ++i) {
        auto dict = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(arr, i));
        if (cfInteger(CFDictionaryGetValue(dict, kCGWindowLayer)) != 0) continue;
        auto bounds = static_cast<CFDictionaryRef>(CFDictionaryGetValue(dict, kCGWindowBounds));
        CGRect rect{};
        if (!bounds || !CGRectMakeWithDictionaryRepresentation(bounds, &rect)) continue;
        if (!CGRectContainsPoint(rect, pt)) continue;
        QString title = cfString(CFDictionaryGetValue(dict, kCGWindowName));
        if (title.isEmpty()) title = cfString(CFDictionaryGetValue(dict, kCGWindowOwnerName));
        if (title.isEmpty()) title = QString::number(cfInteger(CFDictionaryGetValue(dict, kCGWindowNumber)));
        return title;
    }
    if (errorOut) *errorOut = QStringLiteral("No window at point (%1,%2)").arg(x).arg(y);
    return std::nullopt;
}

#else

uint64_t openProcessByNameOrPid(const QString&, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is not supported on this platform");
    return 0;
}
void closeProcessHandle(uint64_t) {}
std::optional<uint64_t> getModuleBaseAddress(uint64_t, const QString&, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is not supported on this platform");
    return std::nullopt;
}
std::optional<int32_t> readProcessInt(uint64_t, uint64_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is not supported on this platform");
    return std::nullopt;
}
std::optional<uint8_t> readProcessByte(uint64_t, uint64_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is not supported on this platform");
    return std::nullopt;
}
bool writeProcessInt(uint64_t, uint64_t, int32_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is not supported on this platform");
    return false;
}
bool writeProcessByte(uint64_t, uint64_t, uint8_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is not supported on this platform");
    return false;
}
std::optional<int64_t> sendWindowMessage(uint64_t, uint32_t, uint64_t, int64_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("SendMessage is not supported on this platform");
    return std::nullopt;
}
std::optional<QString> windowTitleFromPoint(int, int, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("WindowFromPoint is not supported on this platform");
    return std::nullopt;
}

#endif

} // namespace openamk::winextras

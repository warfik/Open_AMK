#include "core/WinExtras.hpp"

#include <QSysInfo>
#include <cstring>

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
#endif
    const QByteArray id = QSysInfo::machineUniqueId();
    return QStringLiteral("%1-%2")
        .arg(QSysInfo::currentCpuArchitecture(),
             id.isEmpty() ? QStringLiteral("00000000") : QString::fromLatin1(id.left(16)));
}

#if defined(_WIN32)

uint64_t openProcessByNameOrPid(const QString& nameOrPid, QString* errorOut) {
    bool isPid = false;
    DWORD pid = static_cast<DWORD>(nameOrPid.trimmed().toULong(&isPid, 0));
    if (!isPid || pid == 0) {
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
    if (!hwnd) {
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

#else

uint64_t openProcessByNameOrPid(const QString&, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is only supported on Windows");
    return 0;
}
void closeProcessHandle(uint64_t) {}
std::optional<uint64_t> getModuleBaseAddress(uint64_t, const QString&, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is only supported on Windows");
    return std::nullopt;
}
std::optional<int32_t> readProcessInt(uint64_t, uint64_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is only supported on Windows");
    return std::nullopt;
}
std::optional<uint8_t> readProcessByte(uint64_t, uint64_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is only supported on Windows");
    return std::nullopt;
}
bool writeProcessInt(uint64_t, uint64_t, int32_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is only supported on Windows");
    return false;
}
bool writeProcessByte(uint64_t, uint64_t, uint8_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("Process memory access is only supported on Windows");
    return false;
}
std::optional<int64_t> sendWindowMessage(uint64_t, uint32_t, uint64_t, int64_t, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("SendMessage is only supported on Windows");
    return std::nullopt;
}
std::optional<QString> windowTitleFromPoint(int, int, QString* errorOut) {
    if (errorOut) *errorOut = QStringLiteral("WindowFromPoint is only supported on Windows");
    return std::nullopt;
}

#endif

} // namespace openamk::winextras

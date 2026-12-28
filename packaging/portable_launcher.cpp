// OpenAMK Single-File Portable Windows Launcher (Zero external dependencies)
// Decompresses embedded LZMS runtime once into %LOCALAPPDATA%\OpenAMK\runtime-<hash>\
// and launches bin\OpenAMK.exe with all forwarded command-line arguments.

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <compressapi.h>
#include <shlobj.h>
#include <shellapi.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr char kMagic[8] = {'O', 'A', 'M', 'K', 'P', 'O', 'R', 'T'};

#pragma pack(push, 1)
struct Trailer {
    uint64_t compSize;
    uint64_t rawSize;
    uint64_t hash;
    char magic[8];
};
#pragma pack(pop)
static_assert(sizeof(Trailer) == 32);

void showError(const wchar_t* msg) {
    MessageBoxW(nullptr, msg, L"OpenAMK", MB_OK | MB_ICONERROR);
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

std::string wideToUtf8(const std::wstring& s) {
    if (s.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len, nullptr, nullptr);
    return out;
}

bool isSafeRelPath(const std::string& rel) {
    if (rel.empty() || rel.size() > 512) return false;
    if (rel.front() == '/' || rel.front() == '\\' || rel.find(':') != std::string::npos) return false;
    size_t i = 0;
    while (i < rel.size()) {
        size_t j = rel.find_first_of("/\\", i);
        if (j == std::string::npos) j = rel.size();
        const std::string seg = rel.substr(i, j - i);
        if (seg.empty() || seg == "." || seg == "..") return false;
        i = j + 1;
    }
    return true;
}

std::wstring hexHash(uint64_t h) {
    wchar_t buf[20]{};
    static constexpr wchar_t digits[] = L"0123456789abcdef";
    for (int i = 15; i >= 0; --i) {
        buf[i] = digits[h & 0xFu];
        h >>= 4;
    }
    buf[16] = L'\0';
    return buf;
}

fs::path getBaseCacheDir() {
    PWSTR appData = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &appData)) && appData) {
        fs::path p(appData);
        CoTaskMemFree(appData);
        return p / L"OpenAMK";
    }
    wchar_t tmp[MAX_PATH]{};
    DWORD n = GetTempPathW(MAX_PATH, tmp);
    return fs::path(std::wstring(tmp, n)) / L"OpenAMK";
}

std::wstring extractForwardArgs() {
    const wchar_t* cmd = GetCommandLineW();
    if (!cmd) return {};
    while (*cmd == L' ' || *cmd == L'\t') ++cmd;
    // Skip executable token (quoted or unquoted)
    bool inQuote = false;
    while (*cmd) {
        if (*cmd == L'"') inQuote = !inQuote;
        else if (!inQuote && (*cmd == L' ' || *cmd == L'\t')) break;
        ++cmd;
    }
    while (*cmd == L' ' || *cmd == L'\t') ++cmd;
    return std::wstring(cmd);
}

bool extractPayload(std::ifstream& exe, const Trailer& tr, const fs::path& destDir) {
    if (tr.compSize == 0 || tr.rawSize == 0 || tr.rawSize > 512ULL * 1024ULL * 1024ULL) return false;

    std::vector<uint8_t> compressed(static_cast<size_t>(tr.compSize));
    exe.seekg(-static_cast<std::streamoff>(sizeof(Trailer) + tr.compSize), std::ios::end);
    if (!exe.read(reinterpret_cast<char*>(compressed.data()), static_cast<std::streamsize>(tr.compSize))) {
        return false;
    }

    DECOMPRESSOR_HANDLE dec = nullptr;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &dec)) return false;

    std::vector<uint8_t> raw(static_cast<size_t>(tr.rawSize));
    SIZE_T actualOut = 0;
    const BOOL ok = Decompress(dec, compressed.data(), compressed.size(), raw.data(), raw.size(), &actualOut);
    CloseDecompressor(dec);
    if (!ok || actualOut != raw.size()) return false;

    size_t pos = 0;
    auto readU32 = [&](uint32_t& v) -> bool {
        if (pos + 4 > raw.size()) return false;
        std::memcpy(&v, raw.data() + pos, 4);
        pos += 4;
        return true;
    };
    auto readU64 = [&](uint64_t& v) -> bool {
        if (pos + 8 > raw.size()) return false;
        std::memcpy(&v, raw.data() + pos, 8);
        pos += 8;
        return true;
    };

    uint32_t fileCount = 0;
    if (!readU32(fileCount) || fileCount == 0 || fileCount > 50000) return false;

    std::error_code ec;
    fs::create_directories(destDir, ec);
    if (ec) return false;

    for (uint32_t i = 0; i < fileCount; ++i) {
        uint32_t pathLen = 0;
        if (!readU32(pathLen) || pathLen == 0 || pathLen > 1024 || pathLen > raw.size() - pos) return false;
        std::string relUtf8(reinterpret_cast<const char*>(raw.data() + pos), pathLen);
        pos += pathLen;
        if (!isSafeRelPath(relUtf8)) return false;

        uint64_t dataLen = 0;
        if (!readU64(dataLen) || dataLen > raw.size() - pos) return false;

        const std::wstring relWide = utf8ToWide(relUtf8);
        if (relWide.empty()) return false;
        const fs::path outPath = destDir / fs::path(relWide);
        fs::create_directories(outPath.parent_path(), ec);
        if (ec) return false;

        std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        if (dataLen > 0) {
            out.write(reinterpret_cast<const char*>(raw.data() + pos), static_cast<std::streamsize>(dataLen));
            if (!out) return false;
        }
        pos += static_cast<size_t>(dataLen);
    }

    std::ofstream marker(destDir / L".ready", std::ios::binary | std::ios::trunc);
    if (!marker) return false;
    marker << "ok";
    return bool(marker);
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int nShowCmd) {
    wchar_t selfBuf[32768]{};
    const DWORD selfLen = GetModuleFileNameW(nullptr, selfBuf, 32767);
    if (selfLen == 0) {
        showError(L"Cannot resolve executable path.");
        return 1;
    }
    const fs::path selfPath(std::wstring(selfBuf, selfLen));

    // Clean up any previous executable renamed during a portable self-update.
    {
        const fs::path oldPath(selfPath.wstring() + L".old");
        std::error_code rmEc;
        for (int attempt = 0; attempt < 10 && fs::exists(oldPath, rmEc); ++attempt) {
            if (fs::remove(oldPath, rmEc)) break;
            Sleep(100);
        }
    }

    std::ifstream exe(selfPath, std::ios::binary);
    if (!exe) {
        showError(L"Cannot open OpenAMK executable.");
        return 1;
    }
    exe.seekg(0, std::ios::end);
    const auto fileSize = exe.tellg();
    if (fileSize < static_cast<std::streamoff>(sizeof(Trailer))) {
        showError(L"Corrupted OpenAMK package.");
        return 1;
    }
    Trailer tr{};
    exe.seekg(-static_cast<std::streamoff>(sizeof(Trailer)), std::ios::end);
    exe.read(reinterpret_cast<char*>(&tr), sizeof(Trailer));
    if (!exe || std::memcmp(tr.magic, kMagic, 8) != 0 ||
        tr.compSize == 0 || tr.compSize > static_cast<uint64_t>(fileSize) - sizeof(Trailer)) {
        showError(L"Missing embedded OpenAMK runtime payload.");
        return 1;
    }

    const std::wstring tag = hexHash(tr.hash);
    const fs::path runtimeDir = getBaseCacheDir() / (L"runtime-" + tag);
    const fs::path targetExe = runtimeDir / L"bin" / L"OpenAMK.exe";
    const fs::path readyFile = runtimeDir / L".ready";

    const std::wstring mutexName = L"Local\\OpenAMK_Extract_" + tag;
    HANDLE hMutex = CreateMutexW(nullptr, FALSE, mutexName.c_str());
    if (hMutex) WaitForSingleObject(hMutex, INFINITE);

    std::error_code ec;
    const bool alreadyExtracted = fs::exists(readyFile, ec) && fs::exists(targetExe, ec);
    bool ready = alreadyExtracted;
    if (!alreadyExtracted) {
        ready = extractPayload(exe, tr, runtimeDir);
    }

    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }
    exe.close();

    if (!ready || !fs::exists(targetExe, ec)) {
        showError(L"Failed to unpack OpenAMK runtime files. Check disk space and permissions.");
        return 2;
    }

    // Record launcher path so self-updates still work if the user pins bin\OpenAMK.exe directly.
    {
        const std::string selfUtf8 = wideToUtf8(selfPath.wstring());
        if (!selfUtf8.empty()) {
            std::ofstream m1(runtimeDir / L".launcher", std::ios::binary | std::ios::trunc);
            if (m1) m1.write(selfUtf8.data(), static_cast<std::streamsize>(selfUtf8.size()));
            std::ofstream m2(getBaseCacheDir() / L"launcher.path", std::ios::binary | std::ios::trunc);
            if (m2) m2.write(selfUtf8.data(), static_cast<std::streamsize>(selfUtf8.size()));
        }
    }

    const std::wstring forwardArgs = extractForwardArgs();
    std::wstring cmdLine = L"\"" + targetExe.wstring() + L"\"";
    if (!forwardArgs.empty()) {
        cmdLine += L" ";
        cmdLine += forwardArgs;
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = static_cast<WORD>(nShowCmd);
    PROCESS_INFORMATION pi{};

    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    // Expose the portable single-file launcher path to OpenAMK.exe for in-place self-updates.
    SetEnvironmentVariableW(L"OPENAMK_PORTABLE_EXE", selfPath.c_str());

    if (!CreateProcessW(targetExe.c_str(), mutableCmd.data(), nullptr, nullptr, FALSE,
                        0, nullptr, nullptr, &si, &pi)) {
        showError(L"Failed to launch OpenAMK.");
        return 3;
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(exitCode);
}

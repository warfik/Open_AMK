// OpenAMK Single-File Portable Packer (build-time utility)
// Usage: portable_packer.exe <stub.exe> <staging_dir> <output.exe>

#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <compressapi.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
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

uint64_t fnv1a(const uint8_t* data, size_t len) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= data[i];
        h *= 1099511628211ULL;
    }
    return h;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), len, nullptr, nullptr);
    return out;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) {
        std::wcerr << L"Usage: portable_packer.exe <stub.exe> <staging_dir> <output.exe>\n";
        return 2;
    }
    const fs::path stubPath(argv[1]);
    const fs::path stageDir(argv[2]);
    const fs::path outPath(argv[3]);

    std::vector<fs::path> files;
    for (const auto& entry : fs::recursive_directory_iterator(stageDir)) {
        if (!entry.is_regular_file()) continue;
        const std::wstring fname = entry.path().filename().wstring();
        // Skip bloated VC redistributable installer & software OpenGL/D3D compilers not needed by QWidgets
        if (_wcsicmp(fname.c_str(), L"vc_redist.x64.exe") == 0 ||
            _wcsicmp(fname.c_str(), L"opengl32sw.dll") == 0 ||
            _wcsicmp(fname.c_str(), L"d3dcompiler_47.dll") == 0 ||
            _wcsicmp(fname.c_str(), L"dxcompiler.dll") == 0 ||
            _wcsicmp(fname.c_str(), L"dxil.dll") == 0) {
            continue;
        }
        files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());

    std::vector<uint8_t> raw;
    auto pushBytes = [&](const void* ptr, size_t n) {
        const auto* b = static_cast<const uint8_t*>(ptr);
        raw.insert(raw.end(), b, b + n);
    };

    if (files.empty() || files.size() > 50000) {
        std::wcerr << L"Invalid file count in staging directory: " << files.size() << L"\n";
        return 1;
    }
    const uint32_t count = static_cast<uint32_t>(files.size());
    pushBytes(&count, 4);
    constexpr uint64_t kMaxRawPayload = 512ULL * 1024ULL * 1024ULL;
    for (const auto& f : files) {
        std::wstring relW = fs::relative(f, stageDir).generic_wstring();
        std::string relUtf8 = wideToUtf8(relW);
        if (relUtf8.empty() || relUtf8.size() > 512) {
            std::wcerr << L"Relative path too long or empty: " << relW << L"\n";
            return 1;
        }
        std::ifstream in(f, std::ios::binary);
        if (!in) {
            std::wcerr << L"Cannot read: " << f.wstring() << L"\n";
            return 1;
        }
        in.seekg(0, std::ios::end);
        const std::streamoff endPos = in.tellg();
        if (endPos < 0) {
            std::wcerr << L"Cannot determine size of: " << f.wstring() << L"\n";
            return 1;
        }
        const uint64_t fsize = static_cast<uint64_t>(endPos);
        if (fsize > kMaxRawPayload || raw.size() + 12ULL + relUtf8.size() + fsize > kMaxRawPayload) {
            std::wcerr << L"Payload exceeds 512 MB limit.\n";
            return 1;
        }
        in.seekg(0, std::ios::beg);
        std::vector<uint8_t> buf(static_cast<size_t>(fsize));
        if (fsize > 0 && !in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(fsize))) {
            std::wcerr << L"Read failed: " << f.wstring() << L"\n";
            return 1;
        }
        const uint32_t plen = static_cast<uint32_t>(relUtf8.size());
        pushBytes(&plen, 4);
        pushBytes(relUtf8.data(), plen);
        pushBytes(&fsize, 8);
        if (fsize > 0) pushBytes(buf.data(), static_cast<size_t>(fsize));
    }

    const uint64_t hash = fnv1a(raw.data(), raw.size());
    std::wcout << L"Packing " << count << L" files (" << (raw.size() / (1024 * 1024)) << L" MB raw)...\n";

    COMPRESSOR_HANDLE comp = nullptr;
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &comp)) {
        std::wcerr << L"CreateCompressor failed: " << GetLastError() << L"\n";
        return 1;
    }

    SIZE_T compCap = 0;
    Compress(comp, raw.data(), raw.size(), nullptr, 0, &compCap);
    std::vector<uint8_t> compressed(compCap);
    SIZE_T compSize = 0;
    if (!Compress(comp, raw.data(), raw.size(), compressed.data(), compressed.size(), &compSize)) {
        std::wcerr << L"Compress failed: " << GetLastError() << L"\n";
        CloseCompressor(comp);
        return 1;
    }
    CloseCompressor(comp);
    compressed.resize(compSize);

    std::ifstream stub(stubPath, std::ios::binary);
    if (!stub) {
        std::wcerr << L"Cannot open stub: " << stubPath.wstring() << L"\n";
        return 1;
    }
    std::vector<uint8_t> stubBytes((std::istreambuf_iterator<char>(stub)), std::istreambuf_iterator<char>());
    stub.close();

    Trailer tr{};
    tr.compSize = static_cast<uint64_t>(compressed.size());
    tr.rawSize = static_cast<uint64_t>(raw.size());
    tr.hash = hash;
    std::memcpy(tr.magic, kMagic, 8);

    std::error_code ec;
    fs::create_directories(outPath.parent_path(), ec);
    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::wcerr << L"Cannot create output: " << outPath.wstring() << L"\n";
        return 1;
    }
    out.write(reinterpret_cast<const char*>(stubBytes.data()), static_cast<std::streamsize>(stubBytes.size()));
    out.write(reinterpret_cast<const char*>(compressed.data()), static_cast<std::streamsize>(compressed.size()));
    out.write(reinterpret_cast<const char*>(&tr), sizeof(Trailer));
    if (!out) {
        std::wcerr << L"Write failed.\n";
        return 1;
    }
    std::wcout << L"Created single-file executable: " << outPath.wstring()
               << L" (" << ((stubBytes.size() + compressed.size() + sizeof(Trailer)) / (1024 * 1024))
               << L" MB)\n";
    return 0;
}

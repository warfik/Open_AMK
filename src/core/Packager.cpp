#include "core/Packager.hpp"
#include "core/ScriptIO.hpp"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryFile>
#include <QtEndian>
#include <cstring>
#include <filesystem>
#include <vector>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace openamk {

namespace {

constexpr quint64 maxBundleSize = 192 * 1024 * 1024;
constexpr quint64 maxCompressedSize = maxBundleSize + 1024 * 1024;

QByteArray serializeBundle(const Script& script, const PlayOptions& options) {
    QJsonObject optsObj;
    optsObj.insert(QStringLiteral("repeatMode"), options.repeatMode);
    optsObj.insert(QStringLiteral("repeatCount"), options.repeatCount);
    optsObj.insert(QStringLiteral("repeatMinutes"), options.repeatMinutes);
    optsObj.insert(QStringLiteral("repeatSeconds"), options.repeatSeconds);
    optsObj.insert(QStringLiteral("repeatTimeValue"), options.repeatTimeValue);
    optsObj.insert(QStringLiteral("repeatTimeUnit"), options.repeatTimeUnit);
    optsObj.insert(QStringLiteral("speedPercent"), options.speedPercent);
    optsObj.insert(QStringLiteral("backgroundMode"), options.backgroundMode);
    optsObj.insert(QStringLiteral("stopOnError"), options.stopOnError);
    optsObj.insert(QStringLiteral("returnFocus"), options.returnFocus);
    optsObj.insert(QStringLiteral("shutdownAfter"), options.shutdownAfter);
    optsObj.insert(QStringLiteral("moveCursorTopLeftOnSearch"), options.moveCursorTopLeftOnSearch);
    optsObj.insert(QStringLiteral("showStatusWindow"), options.showStatusWindow);
    optsObj.insert(QStringLiteral("logExecution"), options.logExecution);
    optsObj.insert(QStringLiteral("defaultDelayMs"), options.defaultDelayMs);
    optsObj.insert(QStringLiteral("humanizeMouse"), options.humanizeMouse);
    optsObj.insert(QStringLiteral("clickJitterPx"), options.clickJitterPx);
    optsObj.insert(QStringLiteral("delayJitterPercent"), options.delayJitterPercent);

    QJsonObject bundle;
    bundle.insert(QStringLiteral("script"), QString::fromUtf8(ScriptIO::serializeToJson(script)));
    bundle.insert(QStringLiteral("options"), optsObj);
    return QJsonDocument(bundle).toJson(QJsonDocument::Compact);
}

bool deserializeBundle(const QByteArray& raw, PackagedPayload& out, QString* errorOut) {
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Corrupted embedded bundle JSON.");
        return false;
    }
    const QJsonObject bundle = doc.object();
    const QByteArray scriptJson = bundle.value(QStringLiteral("script")).toString().toUtf8();
    if (!ScriptIO::deserializeFromJson(scriptJson, out.script, errorOut)) {
        return false;
    }
    const QJsonObject optsObj = bundle.value(QStringLiteral("options")).toObject();
    out.playOptions.repeatMode = optsObj.value(QStringLiteral("repeatMode")).toInt(0);
    out.playOptions.repeatCount = optsObj.value(QStringLiteral("repeatCount")).toInt(1);
    out.playOptions.repeatMinutes = optsObj.value(QStringLiteral("repeatMinutes")).toInt(0);
    out.playOptions.repeatSeconds = optsObj.value(QStringLiteral("repeatSeconds")).toInt(0);
    out.playOptions.repeatTimeValue = optsObj.value(QStringLiteral("repeatTimeValue")).toInt(1);
    out.playOptions.repeatTimeUnit = optsObj.value(QStringLiteral("repeatTimeUnit")).toInt(1);
    out.playOptions.speedPercent = optsObj.value(QStringLiteral("speedPercent")).toInt(100);
    out.playOptions.backgroundMode = optsObj.value(QStringLiteral("backgroundMode")).toBool(false);
    out.playOptions.stopOnError = optsObj.value(QStringLiteral("stopOnError")).toBool(true);
    out.playOptions.returnFocus = optsObj.value(QStringLiteral("returnFocus")).toBool(true);
    out.playOptions.shutdownAfter = optsObj.value(QStringLiteral("shutdownAfter")).toBool(false);
    out.playOptions.moveCursorTopLeftOnSearch = optsObj.value(QStringLiteral("moveCursorTopLeftOnSearch")).toBool(true);
    out.playOptions.showStatusWindow = optsObj.value(QStringLiteral("showStatusWindow")).toBool(true);
    out.playOptions.logExecution = optsObj.value(QStringLiteral("logExecution")).toBool(true);
    out.playOptions.defaultDelayMs = optsObj.value(QStringLiteral("defaultDelayMs")).toInt(out.playOptions.defaultDelayMs);
    out.playOptions.humanizeMouse = optsObj.value(QStringLiteral("humanizeMouse")).toBool(false);
    out.playOptions.clickJitterPx = optsObj.value(QStringLiteral("clickJitterPx")).toInt(0);
    out.playOptions.delayJitterPercent = optsObj.value(QStringLiteral("delayJitterPercent")).toInt(0);
    if (out.playOptions.repeatMode == 2 && out.playOptions.repeatCount == 1 &&
        (out.playOptions.repeatSeconds > 0 || out.playOptions.repeatMinutes > 0)) {
        out.playOptions.repeatCount = 0;
    }
    return true;
}

QString sanitizeBundleIdentifierSuffix(const QString& bundleName) {
    QString clean;
    clean.reserve(bundleName.size());
    bool hadStripped = false;
    for (const QChar ch : bundleName) {
        const ushort u = ch.unicode();
        const bool isAsciiAlnum = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9');
        if (isAsciiAlnum || ch == QLatin1Char('-') || ch == QLatin1Char('.')) {
            clean.append(ch);
        } else {
            hadStripped = true;
            if (!clean.isEmpty() && clean.back() != QLatin1Char('-')) clean.append(QLatin1Char('-'));
        }
    }
    while (clean.startsWith(QLatin1Char('-')) || clean.startsWith(QLatin1Char('.'))) clean.remove(0, 1);
    while (clean.endsWith(QLatin1Char('-')) || clean.endsWith(QLatin1Char('.'))) clean.chop(1);
    if (!hadStripped && !clean.isEmpty()) return clean;
    const QString hash8 = QString::fromLatin1(
        QCryptographicHash::hash(bundleName.toUtf8(), QCryptographicHash::Sha256).toHex().left(8));
    return clean.isEmpty() ? (QStringLiteral("s-") + hash8) : (clean + QLatin1Char('-') + hash8);
}

#if !defined(_WIN32) && !defined(__APPLE__)
QString sanitizeDesktopValue(QString s) {
    return s.replace(QLatin1Char('\r'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' ')).trimmed();
}

QString escapeDesktopExecArg(const QString& arg) {
    // Per Freedesktop Desktop Entry Spec, general string unescaping (\\ -> \) runs
    // before Exec quoting unescaping (\" -> "), so reserved chars inside Exec="..."
    // require double-escaped backslashes, and CR/LF must never appear.
    QString out;
    out.reserve(arg.size() + 16);
    for (const QChar ch : arg) {
        if (ch == QLatin1Char('\r') || ch == QLatin1Char('\n')) {
            out.append(QLatin1Char(' '));
        } else if (ch == QLatin1Char('\\')) {
            out.append(QStringLiteral("\\\\\\\\"));
        } else if (ch == QLatin1Char('"') || ch == QLatin1Char('$') || ch == QLatin1Char('`')) {
            out.append(QStringLiteral("\\\\"));
            out.append(ch);
        } else if (ch == QLatin1Char('%')) {
            out.append(QStringLiteral("%%"));
        } else {
            out.append(ch);
        }
    }
    return out;
}
#endif

#if defined(_WIN32)
struct ExistingWinResource {
    bool isInt = false;
    WORD intId = 0;
    std::wstring strName;
    WORD lang = 0;
};

struct EnumResContext {
    LPCWSTR resType = nullptr;
    std::vector<ExistingWinResource>* items = nullptr;
};

BOOL CALLBACK enumIconLangProc(HMODULE, LPCWSTR, LPCWSTR name, WORD lang, LONG_PTR lParam) {
    auto* ctx = reinterpret_cast<EnumResContext*>(lParam);
    ExistingWinResource item;
    if (IS_INTRESOURCE(name)) {
        item.isInt = true;
        item.intId = static_cast<WORD>(reinterpret_cast<uintptr_t>(name));
    } else {
        item.isInt = false;
        item.strName = name;
    }
    item.lang = lang;
    ctx->items->push_back(std::move(item));
    return TRUE;
}

BOOL CALLBACK enumIconNameProc(HMODULE hMod, LPCWSTR type, LPWSTR name, LONG_PTR lParam) {
    EnumResourceLanguagesW(hMod, type, name, enumIconLangProc, lParam);
    return TRUE;
}

bool embedWindowsIcon(const QString& pePath, const QString& icoPath, QString* errorOut) {
    QFile icoFile(icoPath);
    if (!icoFile.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open icon file: %1").arg(icoFile.errorString());
        return false;
    }
    const QByteArray ico = icoFile.readAll();
    if (ico.size() < 22) {
        if (errorOut) *errorOut = QStringLiteral("Invalid .ico file");
        return false;
    }
    const uint16_t reserved = qFromLittleEndian<uint16_t>(ico.constData());
    const uint16_t type = qFromLittleEndian<uint16_t>(ico.constData() + 2);
    const uint16_t count = qFromLittleEndian<uint16_t>(ico.constData() + 4);
    if (reserved != 0 || type != 1 || count == 0 || count > 64 ||
        ico.size() < 6 + qint64(count) * 16) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported or corrupted .ico header");
        return false;
    }
    const std::wstring wPath = QDir::toNativeSeparators(pePath).toStdWString();

    // Enumerate any existing RT_GROUP_ICON / RT_ICON entries so old stub icons
    // (regardless of numeric/string ID or language) are removed before writing new ones.
    std::vector<ExistingWinResource> oldGroups;
    std::vector<ExistingWinResource> oldIcons;
    if (HMODULE hMod = LoadLibraryExW(wPath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) {
        EnumResContext gCtx{RT_GROUP_ICON, &oldGroups};
        EnumResContext iCtx{RT_ICON, &oldIcons};
        EnumResourceNamesW(hMod, RT_GROUP_ICON, enumIconNameProc, reinterpret_cast<LONG_PTR>(&gCtx));
        EnumResourceNamesW(hMod, RT_ICON, enumIconNameProc, reinterpret_cast<LONG_PTR>(&iCtx));
        FreeLibrary(hMod);
    }

    HANDLE hUpdate = BeginUpdateResourceW(wPath.c_str(), FALSE);
    if (!hUpdate) {
        if (errorOut) *errorOut = QStringLiteral("BeginUpdateResource failed (error %1)").arg(GetLastError());
        return false;
    }
    for (const auto& g : oldGroups) {
        LPCWSTR resName = g.isInt ? MAKEINTRESOURCEW(g.intId) : g.strName.c_str();
        UpdateResourceW(hUpdate, RT_GROUP_ICON, resName, g.lang, nullptr, 0);
    }
    for (const auto& ic : oldIcons) {
        LPCWSTR resName = ic.isInt ? MAKEINTRESOURCEW(ic.intId) : ic.strName.c_str();
        UpdateResourceW(hUpdate, RT_ICON, resName, ic.lang, nullptr, 0);
    }
    QByteArray grpDir;
    grpDir.resize(6 + int(count) * 14);
    std::memcpy(grpDir.data(), ico.constData(), 6);
    bool ok = true;
    for (uint16_t i = 0; i < count; ++i) {
        const char* entry = ico.constData() + 6 + qint64(i) * 16;
        const uint32_t bytesInRes = qFromLittleEndian<uint32_t>(entry + 8);
        const uint32_t imgOffset = qFromLittleEndian<uint32_t>(entry + 12);
        if (bytesInRes == 0 || quint64(imgOffset) + bytesInRes > quint64(ico.size())) {
            ok = false;
            if (errorOut) *errorOut = QStringLiteral("Invalid icon entry bounds");
            break;
        }
        const uint16_t resId = static_cast<uint16_t>(i + 1);
        if (!UpdateResourceW(hUpdate, RT_ICON, MAKEINTRESOURCEW(resId),
                             MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                             const_cast<char*>(ico.constData() + imgOffset), bytesInRes)) {
            ok = false;
            if (errorOut) *errorOut = QStringLiteral("UpdateResource(RT_ICON) failed (error %1)").arg(GetLastError());
            break;
        }
        char* grpEntry = grpDir.data() + 6 + qint64(i) * 14;
        std::memcpy(grpEntry, entry, 12);
        const uint16_t idLE = qToLittleEndian(resId);
        std::memcpy(grpEntry + 12, &idLE, 2);
    }
    if (ok && !UpdateResourceW(hUpdate, RT_GROUP_ICON, MAKEINTRESOURCEW(1),
                               MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
                               grpDir.data(), static_cast<DWORD>(grpDir.size()))) {
        ok = false;
        if (errorOut) *errorOut = QStringLiteral("UpdateResource(RT_GROUP_ICON) failed (error %1)").arg(GetLastError());
    }
    if (!EndUpdateResourceW(hUpdate, ok ? FALSE : TRUE)) {
        if (ok && errorOut) *errorOut = QStringLiteral("EndUpdateResource failed (error %1)").arg(GetLastError());
        return false;
    }
    return ok;
}

QByteArray buildWinVersionBlock(const QString& key, const QByteArray& valueBytes, WORD valueLenUnits, WORD type, const QVector<QByteArray>& children = {}) {
    QByteArray buf;
    const auto appendU16 = [&](uint16_t v) {
        const uint16_t le = qToLittleEndian(v);
        buf.append(reinterpret_cast<const char*>(&le), 2);
    };
    const auto pad4 = [&]() {
        while ((buf.size() % 4) != 0) buf.append('\0');
    };
    appendU16(0); // wLength placeholder
    appendU16(valueLenUnits);
    appendU16(type);
    const std::u16string keyU16 = key.toStdU16String();
    for (char16_t ch : keyU16) appendU16(static_cast<uint16_t>(ch));
    appendU16(0); // NUL terminator
    pad4();
    if (!valueBytes.isEmpty()) {
        buf.append(valueBytes);
        pad4();
    }
    for (const QByteArray& child : children) {
        pad4();
        buf.append(child);
    }
    const uint16_t totalLen = qToLittleEndian(static_cast<uint16_t>(buf.size()));
    std::memcpy(buf.data(), &totalLen, 2);
    return buf;
}

QByteArray buildWinVersionStringEntry(const QString& key, const QString& value) {
    const std::u16string valU16 = value.toStdU16String();
    QByteArray valBytes;
    valBytes.reserve(static_cast<qsizetype>((valU16.size() + 1) * 2));
    for (char16_t ch : valU16) {
        const uint16_t le = qToLittleEndian(static_cast<uint16_t>(ch));
        valBytes.append(reinterpret_cast<const char*>(&le), 2);
    }
    const uint16_t nul = 0;
    valBytes.append(reinterpret_cast<const char*>(&nul), 2);
    return buildWinVersionBlock(key, valBytes, static_cast<WORD>(valU16.size() + 1), 1);
}

bool embedWindowsCopyright(const QString& pePath, const QString& productName, const QString& copyright, QString* errorOut) {
    const QString trimmed = copyright.trimmed();
    if (trimmed.isEmpty()) return true;

    VS_FIXEDFILEINFO ffi{};
    ffi.dwSignature = 0xFEEF04BD;
    ffi.dwStrucVersion = 0x00010000;
    ffi.dwFileVersionMS = 0x00010006;
    ffi.dwFileVersionLS = 0x00000000;
    ffi.dwProductVersionMS = 0x00010006;
    ffi.dwProductVersionLS = 0x00000000;
    ffi.dwFileFlagsMask = VS_FFI_FILEFLAGSMASK;
    ffi.dwFileFlags = 0;
    ffi.dwFileOS = VOS_NT_WINDOWS32;
    ffi.dwFileType = VFT_APP;
    ffi.dwFileSubtype = 0;

    const QVector<QByteArray> stringEntries = {
        buildWinVersionStringEntry(QStringLiteral("FileDescription"), productName.isEmpty() ? QStringLiteral("OpenAMK Compiled Script") : productName),
        buildWinVersionStringEntry(QStringLiteral("ProductName"), productName.isEmpty() ? QStringLiteral("OpenAMK") : productName),
        buildWinVersionStringEntry(QStringLiteral("ProductVersion"), QStringLiteral(OPENAMK_VERSION)),
        buildWinVersionStringEntry(QStringLiteral("FileVersion"), QStringLiteral(OPENAMK_VERSION)),
        buildWinVersionStringEntry(QStringLiteral("LegalCopyright"), trimmed)
    };
    const QByteArray stringTable = buildWinVersionBlock(QStringLiteral("040904B0"), {}, 0, 1, stringEntries);
    const QByteArray stringFileInfo = buildWinVersionBlock(QStringLiteral("StringFileInfo"), {}, 0, 1, {stringTable});

    const uint32_t trans = qToLittleEndian<uint32_t>(0x04B00409u); // lang 0x0409 (en-US), codepage 0x04B0 (UTF-16)
    const QByteArray transBytes(reinterpret_cast<const char*>(&trans), 4);
    const QByteArray varEntry = buildWinVersionBlock(QStringLiteral("Translation"), transBytes, 4, 0);
    const QByteArray varFileInfo = buildWinVersionBlock(QStringLiteral("VarFileInfo"), {}, 0, 1, {varEntry});

    const QByteArray ffiBytes(reinterpret_cast<const char*>(&ffi), sizeof(ffi));
    const QByteArray verResource = buildWinVersionBlock(QStringLiteral("VS_VERSION_INFO"), ffiBytes,
                                                        static_cast<WORD>(sizeof(ffi)), 0,
                                                        {stringFileInfo, varFileInfo});

    const std::wstring wPath = QDir::toNativeSeparators(pePath).toStdWString();
    std::vector<ExistingWinResource> oldVersions;
    if (HMODULE hMod = LoadLibraryExW(wPath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) {
        EnumResContext vCtx{RT_VERSION, &oldVersions};
        EnumResourceNamesW(hMod, RT_VERSION, enumIconNameProc, reinterpret_cast<LONG_PTR>(&vCtx));
        FreeLibrary(hMod);
    }

    HANDLE hUpdate = BeginUpdateResourceW(wPath.c_str(), FALSE);
    if (!hUpdate) {
        if (errorOut) *errorOut = QStringLiteral("BeginUpdateResource(RT_VERSION) failed (error %1)").arg(GetLastError());
        return false;
    }
    for (const auto& v : oldVersions) {
        LPCWSTR resName = v.isInt ? MAKEINTRESOURCEW(v.intId) : v.strName.c_str();
        UpdateResourceW(hUpdate, RT_VERSION, resName, v.lang, nullptr, 0);
    }
    const BOOL ok = UpdateResourceW(hUpdate, RT_VERSION, MAKEINTRESOURCEW(VS_VERSION_INFO),
                                    MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US),
                                    const_cast<char*>(verResource.constData()),
                                    static_cast<DWORD>(verResource.size()));
    if (!ok && errorOut) {
        *errorOut = QStringLiteral("UpdateResource(RT_VERSION) failed (error %1)").arg(GetLastError());
    }
    if (!EndUpdateResourceW(hUpdate, ok ? FALSE : TRUE)) {
        if (ok && errorOut) *errorOut = QStringLiteral("EndUpdateResource(RT_VERSION) failed (error %1)").arg(GetLastError());
        return false;
    }
    return ok != FALSE;
}
#endif

bool copyDirectoryTreePreservingSymlinks(const QString& srcDirPath, const QString& dstDirPath, QString* errorOut) {
    std::error_code ec;
    const std::filesystem::path src(QDir::toNativeSeparators(srcDirPath).toStdU16String());
    const std::filesystem::path dst(QDir::toNativeSeparators(dstDirPath).toStdU16String());
    if (!std::filesystem::exists(src, ec) || !std::filesystem::is_directory(src, ec)) return true;
    std::filesystem::remove_all(dst, ec);
    ec.clear();
    std::filesystem::copy(src, dst,
                          std::filesystem::copy_options::recursive |
                          std::filesystem::copy_options::copy_symlinks |
                          std::filesystem::copy_options::overwrite_existing,
                          ec);
    if (ec) {
        if (errorOut) *errorOut = QStringLiteral("Cannot copy bundle directory %1: %2")
                                      .arg(srcDirPath, QString::fromLocal8Bit(ec.message().c_str()));
        return false;
    }
    return true;
}

} // namespace

bool Packager::compileToExe(const QString& runnerExePath,
                            const Script& script,
                            const PlayOptions& options,
                            const QString& outputExePath,
                            QString* errorOut,
                            const CompileMetadata& metadata) {
    if (outputExePath.endsWith(QStringLiteral(".app"), Qt::CaseInsensitive)) {
        return compileToMacAppBundle(runnerExePath, script, options, outputExePath, errorOut, metadata);
    }
    if (script.actions.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Script is empty.");
        return false;
    }

    if (QFileInfo(runnerExePath) == QFileInfo(outputExePath)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot overwrite the runner stub.");
        return false;
    }
    QFile stubFile(runnerExePath);
    if (!stubFile.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open runner stub: %1").arg(stubFile.errorString());
        return false;
    }
    const QByteArray stubBytes = stubFile.readAll();
    if (stubBytes.isEmpty() || stubBytes.size() != stubFile.size()) {
        if (errorOut) *errorOut = QStringLiteral("Cannot read runner stub.");
        return false;
    }
    stubFile.close();

    // If runner stub itself already contains a payload, strip it so re-compiling stays clean
    qint64 baseSize = stubBytes.size();
    if (stubBytes.size() >= kTrailerSize &&
        std::memcmp(stubBytes.constData() + stubBytes.size() - 8, kMagic, 8) == 0) {
        quint64 prevCompSize = 0;
        std::memcpy(&prevCompSize, stubBytes.constData() + stubBytes.size() - kTrailerSize, 8);
        prevCompSize = qFromLittleEndian(prevCompSize);
        if (prevCompSize >= quint64(stubBytes.size() - kTrailerSize)) {
            if (errorOut) *errorOut = QStringLiteral("Invalid embedded stub payload.");
            return false;
        }
        baseSize = stubBytes.size() - kTrailerSize - qint64(prevCompSize);
    }

    const QByteArray rawBundle = serializeBundle(script, options);
    if (quint64(rawBundle.size()) > maxBundleSize) {
        if (errorOut) *errorOut = QStringLiteral("Embedded bundle exceeds 192 MB.");
        return false;
    }
    const QByteArray compressed = qCompress(rawBundle, 9);

    QByteArray finalStub(stubBytes.constData(), baseSize);
#if defined(_WIN32)
    if (!metadata.iconPath.trimmed().isEmpty() || !metadata.copyright.trimmed().isEmpty()) {
        QTemporaryFile tmpPe(QDir::tempPath() + QStringLiteral("/openamk_stub_XXXXXX.exe"));
        if (!tmpPe.open() || tmpPe.write(finalStub) != finalStub.size()) {
            if (errorOut) *errorOut = QStringLiteral("Cannot stage temporary executable for resource embedding.");
            return false;
        }
        const QString tmpName = tmpPe.fileName();
        tmpPe.close();
        if (!metadata.iconPath.trimmed().isEmpty() &&
            !embedWindowsIcon(tmpName, metadata.iconPath.trimmed(), errorOut)) {
            return false;
        }
        if (!metadata.copyright.trimmed().isEmpty() &&
            !embedWindowsCopyright(tmpName, QFileInfo(outputExePath).completeBaseName(), metadata.copyright, errorOut)) {
            return false;
        }
        QFile patched(tmpName);
        if (!patched.open(QIODevice::ReadOnly)) {
            if (errorOut) *errorOut = QStringLiteral("Cannot read patched executable.");
            return false;
        }
        finalStub = patched.readAll();
    }
#endif

    quint64 compSizeLE = qToLittleEndian(static_cast<quint64>(compressed.size()));
    quint64 rawSizeLE = qToLittleEndian(static_cast<quint64>(rawBundle.size()));

    QSaveFile outFile(outputExePath);
    if (compressed.isEmpty() || !outFile.open(QIODevice::WriteOnly) ||
        outFile.write(finalStub) != finalStub.size() ||
        outFile.write(compressed) != compressed.size() ||
        outFile.write(reinterpret_cast<const char*>(&compSizeLE), 8) != 8 ||
        outFile.write(reinterpret_cast<const char*>(&rawSizeLE), 8) != 8 ||
        outFile.write(kMagic, 8) != 8) {
        if (errorOut) *errorOut = QStringLiteral("Cannot write output executable: %1").arg(outFile.errorString());
        return false;
    }
#if !defined(_WIN32)
    if (!outFile.setPermissions(outFile.permissions() |
                                QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther)) {
        if (errorOut) *errorOut = outFile.errorString();
        return false;
    }
#endif
    if (!outFile.commit()) {
        if (errorOut) *errorOut = outFile.errorString();
        return false;
    }
#if !defined(_WIN32) && !defined(__APPLE__)
    // Native Linux ELF: if icon or metadata provided, also generate a companion .desktop launcher.
    if (!metadata.iconPath.trimmed().isEmpty() || !metadata.copyright.trimmed().isEmpty()) {
        const QFileInfo exeInfo(outputExePath);
        const QString absExe = exeInfo.absoluteFilePath();
        if (!absExe.contains(QLatin1Char('\r')) && !absExe.contains(QLatin1Char('\n'))) {
            QString iconEntry;
            if (!metadata.iconPath.trimmed().isEmpty() && QFileInfo::exists(metadata.iconPath.trimmed())) {
                const QFileInfo iconSrc(metadata.iconPath.trimmed());
                const QString dstIcon = exeInfo.absolutePath() + QLatin1Char('/') + exeInfo.completeBaseName() +
                                        QLatin1Char('.') + iconSrc.suffix().toLower();
                if (QFileInfo(iconSrc.absoluteFilePath()) == QFileInfo(dstIcon)) {
                    iconEntry = dstIcon;
                } else {
                    QFile::remove(dstIcon);
                    iconEntry = QFile::copy(iconSrc.absoluteFilePath(), dstIcon) ? dstIcon : iconSrc.absoluteFilePath();
                }
            }
            QString desktop = QStringLiteral(
                "[Desktop Entry]\n"
                "Type=Application\n"
                "Name=%1\n"
                "Exec=\"%2\"\n"
                "Terminal=false\n"
                "Categories=Utility;\n").arg(sanitizeDesktopValue(exeInfo.completeBaseName()), escapeDesktopExecArg(absExe));
            if (!iconEntry.isEmpty()) desktop += QStringLiteral("Icon=%1\n").arg(sanitizeDesktopValue(iconEntry));
            if (!metadata.copyright.trimmed().isEmpty()) desktop += QStringLiteral("Comment=%1\n").arg(sanitizeDesktopValue(metadata.copyright));
            QSaveFile deskFile(absExe + QStringLiteral(".desktop"));
            const QByteArray utf8 = desktop.toUtf8();
            if (deskFile.open(QIODevice::WriteOnly) && deskFile.write(utf8) == utf8.size()) {
                deskFile.setPermissions(deskFile.permissions() |
                                        QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
                deskFile.commit();
            }
        }
    }
#elif defined(__APPLE__)
    Q_UNUSED(metadata);
#endif
    return true;
}

bool Packager::compileToMacAppBundle(const QString& runnerExePath,
                                     const Script& script,
                                     const PlayOptions& options,
                                     const QString& outputAppPath,
                                     QString* errorOut,
                                     const CompileMetadata& metadata) {
    if (script.actions.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Script is empty.");
        return false;
    }
    const QFileInfo appInfo(outputAppPath);
    const QString bundleName = appInfo.completeBaseName().isEmpty()
                                   ? QStringLiteral("OpenAMKScript")
                                   : appInfo.completeBaseName();
    const QString macosDir = outputAppPath + QStringLiteral("/Contents/MacOS");
    const QString resDir = outputAppPath + QStringLiteral("/Contents/Resources");
    const QString binPath = macosDir + QLatin1Char('/') + bundleName;
    if (QFileInfo(runnerExePath) == QFileInfo(binPath)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot overwrite the runner stub.");
        return false;
    }

    QFile stubFile(runnerExePath);
    if (!stubFile.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open runner stub: %1").arg(stubFile.errorString());
        return false;
    }
    const QByteArray stubBytes = stubFile.readAll();
    const qint64 expectedStubSize = stubFile.size();
    stubFile.close();
    if (stubBytes.isEmpty() || stubBytes.size() != expectedStubSize) {
        if (errorOut) *errorOut = QStringLiteral("Cannot read runner stub.");
        return false;
    }

    const QByteArray rawBundle = serializeBundle(script, options);
    if (quint64(rawBundle.size()) > maxBundleSize) {
        if (errorOut) *errorOut = QStringLiteral("Embedded bundle exceeds 192 MB.");
        return false;
    }
    const QByteArray compressed = qCompress(rawBundle, 9);
    if (compressed.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Compression failed.");
        return false;
    }

    if (!QDir().mkpath(macosDir) || !QDir().mkpath(resDir)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot create .app bundle directories.");
        return false;
    }

    // Copy unmodified runner binary (strip any appended payload if stub had one)
    qint64 baseSize = stubBytes.size();
    if (stubBytes.size() >= kTrailerSize &&
        std::memcmp(stubBytes.constData() + stubBytes.size() - 8, kMagic, 8) == 0) {
        quint64 prevComp = 0;
        std::memcpy(&prevComp, stubBytes.constData() + stubBytes.size() - kTrailerSize, 8);
        prevComp = qFromLittleEndian(prevComp);
        if (prevComp >= quint64(stubBytes.size() - kTrailerSize)) {
            if (errorOut) *errorOut = QStringLiteral("Invalid embedded stub payload.");
            return false;
        }
        baseSize = stubBytes.size() - kTrailerSize - qint64(prevComp);
    }

    QSaveFile binOut(binPath);
    if (!binOut.open(QIODevice::WriteOnly) || binOut.write(stubBytes.constData(), baseSize) != baseSize) {
        if (errorOut) *errorOut = QStringLiteral("Cannot write bundle executable: %1").arg(binOut.errorString());
        return false;
    }
#if !defined(_WIN32)
    binOut.setPermissions(binOut.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
#endif
    if (!binOut.commit()) {
        if (errorOut) *errorOut = binOut.errorString();
        return false;
    }

    // If the runner stub lives inside an .app/Contents/MacOS/ bundle, copy sibling
    // Frameworks, PlugIns, and Resources/qt.conf so the output .app is self-contained.
    const QDir runnerDir = QFileInfo(runnerExePath).dir();
    if (runnerDir.dirName() == QLatin1String("MacOS")) {
        QDir srcContents = runnerDir;
        if (srcContents.cdUp() && srcContents.dirName() == QLatin1String("Contents")) {
            const QString dstContents = outputAppPath + QStringLiteral("/Contents");
            const QString srcFrameworks = srcContents.filePath(QStringLiteral("Frameworks"));
            const QString dstFrameworks = dstContents + QStringLiteral("/Frameworks");
            if (QFileInfo(srcFrameworks).isDir() && QFileInfo(srcFrameworks) != QFileInfo(dstFrameworks)) {
                if (!copyDirectoryTreePreservingSymlinks(srcFrameworks, dstFrameworks, errorOut)) return false;
            }
            const QString srcPlugIns = srcContents.filePath(QStringLiteral("PlugIns"));
            const QString dstPlugIns = dstContents + QStringLiteral("/PlugIns");
            if (QFileInfo(srcPlugIns).isDir() && QFileInfo(srcPlugIns) != QFileInfo(dstPlugIns)) {
                if (!copyDirectoryTreePreservingSymlinks(srcPlugIns, dstPlugIns, errorOut)) return false;
            }
            const QString srcQtConf = srcContents.filePath(QStringLiteral("Resources/qt.conf"));
            const QString dstQtConf = resDir + QStringLiteral("/qt.conf");
            if (QFileInfo(srcQtConf).isFile() && QFileInfo(srcQtConf) != QFileInfo(dstQtConf)) {
                QFile::remove(dstQtConf);
                if (!QFile::copy(srcQtConf, dstQtConf)) {
                    if (errorOut) *errorOut = QStringLiteral("Cannot copy qt.conf into .app bundle.");
                    return false;
                }
            }
        }
    }

    // Write sidecar resource payload Contents/Resources/embedded.oamkpkg
    quint64 compSizeLE = qToLittleEndian(static_cast<quint64>(compressed.size()));
    quint64 rawSizeLE = qToLittleEndian(static_cast<quint64>(rawBundle.size()));
    QSaveFile resOut(resDir + QStringLiteral("/embedded.oamkpkg"));
    if (!resOut.open(QIODevice::WriteOnly) ||
        resOut.write("OAMKRES1", 8) != 8 ||
        resOut.write(compressed) != compressed.size() ||
        resOut.write(reinterpret_cast<const char*>(&compSizeLE), 8) != 8 ||
        resOut.write(reinterpret_cast<const char*>(&rawSizeLE), 8) != 8 ||
        resOut.write(kMagic, 8) != 8 ||
        !resOut.commit()) {
        if (errorOut) *errorOut = QStringLiteral("Cannot write bundle resource payload.");
        return false;
    }

    QString extraPlistKeys;
    const QString srcIconPath = metadata.iconPath.trimmed();
    if (!srcIconPath.isEmpty() && QFileInfo::exists(srcIconPath)) {
        const QString dstIcon = resDir + QStringLiteral("/AppIcon.icns");
        bool iconReady = (QFileInfo(srcIconPath) == QFileInfo(dstIcon));
        if (!iconReady) {
            QFile::remove(dstIcon);
            iconReady = QFile::copy(srcIconPath, dstIcon);
        }
        if (iconReady) {
            extraPlistKeys += QStringLiteral("  <key>CFBundleIconFile</key><string>AppIcon</string>\n");
        }
    }
    if (!metadata.copyright.trimmed().isEmpty()) {
        extraPlistKeys += QStringLiteral("  <key>NSHumanReadableCopyright</key><string>%1</string>\n")
                              .arg(metadata.copyright.trimmed().toHtmlEscaped());
    }

    // Write Info.plist with Accessibility & Screen Capture usage descriptions and Retina flag
    const QString safeBundleId = sanitizeBundleIdentifierSuffix(bundleName);
    const QString plist = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<dict>\n"
        "  <key>CFBundleName</key><string>%1</string>\n"
        "  <key>CFBundleDisplayName</key><string>%1</string>\n"
        "  <key>CFBundleIdentifier</key><string>org.openamk.script.%2</string>\n"
        "  <key>CFBundleVersion</key><string>" OPENAMK_VERSION "</string>\n"
        "  <key>CFBundleShortVersionString</key><string>" OPENAMK_VERSION "</string>\n"
        "  <key>CFBundlePackageType</key><string>APPL</string>\n"
        "  <key>CFBundleExecutable</key><string>%1</string>\n"
        "  <key>NSHighResolutionCapable</key><true/>\n"
        "%3"
        "  <key>NSAppleEventsUsageDescription</key><string>OpenAMK needs Accessibility access to replay mouse and keyboard actions.</string>\n"
        "  <key>NSScreenCaptureUsageDescription</key><string>OpenAMK needs Screen Recording access to find template images on screen.</string>\n"
        "</dict>\n"
        "</plist>\n").arg(bundleName.toHtmlEscaped(), safeBundleId, extraPlistKeys);

    QSaveFile plistOut(outputAppPath + QStringLiteral("/Contents/Info.plist"));
    const QByteArray plistUtf8 = plist.toUtf8();
    if (!plistOut.open(QIODevice::WriteOnly) || plistOut.write(plistUtf8) != plistUtf8.size() || !plistOut.commit()) {
        if (errorOut) *errorOut = QStringLiteral("Cannot write Info.plist.");
        return false;
    }
    return true;
}

bool Packager::hasEmbeddedPayload(const QString& exePath) {
    auto checkFile = [](const QString& path) -> bool {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return false;
        if (file.size() < kTrailerSize) return false;
        file.seek(file.size() - 8);
        return file.read(8) == QByteArray(kMagic, 8);
    };
    const QFileInfo info(exePath);
    const QString macResource = info.absolutePath() + QStringLiteral("/../Resources/embedded.oamkpkg");
    if (QFileInfo::exists(macResource) && checkFile(QFileInfo(macResource).absoluteFilePath())) {
        return true;
    }
    return checkFile(exePath);
}

std::optional<PackagedPayload> Packager::extractFromFile(const QString& exePath, QString* errorOut) {
    QFile file(exePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return std::nullopt;
    }
    const qint64 fileSize = file.size();
    if (fileSize < kTrailerSize) {
        return std::nullopt;
    }

    file.seek(fileSize - kTrailerSize);
    const QByteArray trailer = file.read(kTrailerSize);
    if (trailer.size() != kTrailerSize || std::memcmp(trailer.constData() + 16, kMagic, 8) != 0) {
        return std::nullopt;
    }

    quint64 compSize = 0;
    quint64 rawSize = 0;
    std::memcpy(&compSize, trailer.constData(), 8);
    std::memcpy(&rawSize, trailer.constData() + 8, 8);
    compSize = qFromLittleEndian(compSize);
    rawSize = qFromLittleEndian(rawSize);
    if (compSize < 5 || compSize > maxCompressedSize || compSize >= quint64(fileSize - kTrailerSize)
        || rawSize == 0 || rawSize > maxBundleSize) {
        if (errorOut) *errorOut = QStringLiteral("Invalid embedded payload size.");
        return std::nullopt;
    }

    file.seek(fileSize - kTrailerSize - static_cast<qint64>(compSize));
    const QByteArray compressed = file.read(static_cast<qint64>(compSize));
    if (quint64(compressed.size()) != compSize || qFromBigEndian<quint32>(compressed.constData()) != rawSize) {
        if (errorOut) *errorOut = QStringLiteral("Mismatched payload header.");
        return std::nullopt;
    }
    const QByteArray rawBundle = qUncompress(compressed);
    if (quint64(rawBundle.size()) != rawSize) {
        if (errorOut) *errorOut = QStringLiteral("Failed to decompress embedded payload.");
        return std::nullopt;
    }

    PackagedPayload payload;
    if (!deserializeBundle(rawBundle, payload, errorOut)) {
        return std::nullopt;
    }
    return payload;
}

std::optional<PackagedPayload> Packager::extractForExecutable(const QString& exePath, QString* errorOut) {
    const QFileInfo info(exePath);
    const QString macResource = info.absolutePath() + QStringLiteral("/../Resources/embedded.oamkpkg");
    if (QFileInfo::exists(macResource)) {
        return extractFromFile(QFileInfo(macResource).absoluteFilePath(), errorOut);
    }
    return extractFromFile(exePath, errorOut);
}

} // namespace openamk

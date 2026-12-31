#include "core/Updater.hpp"
#include "core/Localization.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cstring>

#if defined(OPENAMK_ZIP)
#include <private/qzipreader_p.h>
#endif

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace openamk {

namespace {

constexpr char kPortableMagic[8] = {'O', 'A', 'M', 'K', 'P', 'O', 'R', 'T'};

#pragma pack(push, 1)
struct PortableTrailer {
    quint64 compSize;
    quint64 rawSize;
    quint64 hash;
    char magic[8];
};
#pragma pack(pop)
static_assert(sizeof(PortableTrailer) == 32);

struct ParsedVersion {
    QVector<int> numbers;
    QString prerelease;
};

ParsedVersion parseVersion(const QString& raw) {
    QString s = normalizeVersion(raw);
    const int plus = s.indexOf('+');
    if (plus >= 0) s = s.left(plus);
    ParsedVersion out;
    const int dash = s.indexOf('-');
    if (dash >= 0) {
        out.prerelease = s.mid(dash + 1);
        s = s.left(dash);
    }
    const auto parts = s.split('.', Qt::SkipEmptyParts);
    for (const auto& p : parts) {
        bool ok = false;
        const int n = p.toInt(&ok);
        out.numbers.append(ok ? n : 0);
    }
    while (out.numbers.size() < 3) out.numbers.append(0);
    return out;
}

bool isTrustedHttpsUrl(const QString& urlStr) {
    return isTrustedUpdateUrl(urlStr);
}

QNetworkRequest makeRequest(const QUrl& url, const QString& accept, const QString& version) {
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(30000);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("OpenAMK/%1").arg(version.isEmpty() ? QStringLiteral(OPENAMK_VERSION) : version));
    if (!accept.isEmpty()) {
        req.setRawHeader("Accept", accept.toUtf8());
    }
    return req;
}

} // namespace

bool isTrustedUpdateUrl(const QString& urlStr) {
    const QUrl url(urlStr.trimmed());
    if (!url.isValid() || url.host().isEmpty()) return false;
    const QString scheme = url.scheme().toLower();
    const QString host = url.host().toLower();
    const auto isGitHubHost = [](const QString& h) {
        return h == QLatin1String("github.com") ||
               h == QLatin1String("api.github.com") ||
               h == QLatin1String("objects.githubusercontent.com") ||
               h == QLatin1String("release-assets.githubusercontent.com") ||
               h == QLatin1String("codeload.github.com");
    };
    if (scheme == QLatin1String("https") && isGitHubHost(host)) {
        return true;
    }
    const QString overrideRaw = qEnvironmentVariable("OPENAMK_UPDATE_API_URL").trimmed();
    if (!overrideRaw.isEmpty()) {
        const QUrl overrideUrl(overrideRaw);
        if (overrideUrl.isValid() && !overrideUrl.host().isEmpty() &&
            host == overrideUrl.host().toLower()) {
            if (scheme == QLatin1String("https")) return true;
            const bool isLoopback = host == QLatin1String("127.0.0.1") ||
                                    host == QLatin1String("localhost") ||
                                    host == QLatin1String("::1");
            if (scheme == QLatin1String("http") && isLoopback) return true;
        }
    }
    return false;
}

QString normalizeVersion(const QString& raw) {
    QString s = raw.trimmed();
    if (s.startsWith('v') || s.startsWith('V')) s.remove(0, 1);
    return s;
}

int compareVersions(const QString& a, const QString& b) {
    const auto pa = parseVersion(a);
    const auto pb = parseVersion(b);
    const qsizetype count = std::max(pa.numbers.size(), pb.numbers.size());
    for (qsizetype i = 0; i < count; ++i) {
        const int na = i < pa.numbers.size() ? pa.numbers[i] : 0;
        const int nb = i < pb.numbers.size() ? pb.numbers[i] : 0;
        if (na != nb) return na < nb ? -1 : 1;
    }
    if (pa.prerelease.isEmpty() != pb.prerelease.isEmpty()) {
        return pa.prerelease.isEmpty() ? 1 : -1;
    }
    const int cmp = pa.prerelease.compare(pb.prerelease, Qt::CaseInsensitive);
    return cmp < 0 ? -1 : (cmp > 0 ? 1 : 0);
}

QString expectedPlatformAssetName() {
#if defined(Q_OS_WIN)
    return QStringLiteral("OpenAMK-Windows-x64.exe");
#elif defined(Q_OS_MACOS)
#if defined(Q_PROCESSOR_ARM_64) || defined(__aarch64__)
    return QStringLiteral("OpenAMK-macOS-arm64.dmg");
#else
    return QStringLiteral("OpenAMK-macOS-x86_64.dmg");
#endif
#elif defined(Q_OS_FREEBSD) || defined(__FreeBSD__)
#if defined(Q_PROCESSOR_ARM_64) || defined(__aarch64__)
    return QStringLiteral("OpenAMK-FreeBSD-arm64.tar.gz");
#else
    return QStringLiteral("OpenAMK-FreeBSD-x86_64.tar.gz");
#endif
#elif defined(Q_OS_OPENBSD) || defined(__OpenBSD__)
    return QStringLiteral("OpenAMK-OpenBSD-x86_64.tar.gz");
#elif defined(Q_OS_NETBSD) || defined(__NetBSD__)
    return QStringLiteral("OpenAMK-NetBSD-x86_64.tar.gz");
#elif defined(__e2k__)
    return QStringLiteral("OpenAMK-Linux-e2k.deb");
#elif defined(Q_PROCESSOR_ARM_64) || defined(__aarch64__)
    return QStringLiteral("OpenAMK-Linux-arm64.deb");
#else
    return QStringLiteral("OpenAMK-Linux-x86_64.deb");
#endif
}

QString expectedPlatformArchiveAssetName() {
#if defined(Q_OS_WIN)
    return QStringLiteral("OpenAMK-Windows-x64.zip");
#else
    return {};
#endif
}

std::optional<ReleaseInfo> parseGitHubReleaseJson(const QByteArray& json,
                                                  const QString& desiredAsset,
                                                  QString* errorOut) {
    QJsonParseError jerr;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid GitHub release JSON");
        return std::nullopt;
    }
    const QJsonObject obj = doc.object();
    if (obj.value(QStringLiteral("draft")).toBool()) {
        if (errorOut) *errorOut = QStringLiteral("Release is a draft");
        return std::nullopt;
    }
    ReleaseInfo info;
    info.tagName = obj.value(QStringLiteral("tag_name")).toString().trimmed();
    info.version = normalizeVersion(info.tagName);
    info.htmlUrl = obj.value(QStringLiteral("html_url")).toString().trimmed();
    info.notes = obj.value(QStringLiteral("body")).toString().trimmed();
    if (info.version.isEmpty() || !isTrustedHttpsUrl(info.htmlUrl)) {
        if (errorOut) *errorOut = QStringLiteral("Missing version or release URL");
        return std::nullopt;
    }

    const QString desiredArchive =
        (desiredAsset.compare(QStringLiteral("OpenAMK-Windows-x64.exe"), Qt::CaseInsensitive) == 0)
            ? QStringLiteral("OpenAMK-Windows-x64.zip")
            : expectedPlatformArchiveAssetName();

    const QJsonArray assets = obj.value(QStringLiteral("assets")).toArray();
    for (const QJsonValue& v : assets) {
        const QJsonObject a = v.toObject();
        const QString name = a.value(QStringLiteral("name")).toString().trimmed();
        const QString url = a.value(QStringLiteral("browser_download_url")).toString().trimmed();
        if (!isTrustedHttpsUrl(url)) continue;
        if (name.compare(QStringLiteral("SHA256SUMS.txt"), Qt::CaseInsensitive) == 0) {
            info.checksumsUrl = url;
        } else if (!desiredAsset.isEmpty() && name.compare(desiredAsset, Qt::CaseInsensitive) == 0) {
            info.assetName = name;
            info.assetUrl = url;
            info.assetSize = a.value(QStringLiteral("size")).toVariant().toLongLong();
        } else if (!desiredArchive.isEmpty() && name.compare(desiredArchive, Qt::CaseInsensitive) == 0) {
            info.zipAssetName = name;
            info.zipAssetUrl = url;
            info.zipAssetSize = a.value(QStringLiteral("size")).toVariant().toLongLong();
        }
    }
    return info;
}

QString parseSha256ForAsset(const QByteArray& checksumsText, const QString& assetName) {
    if (assetName.trimmed().isEmpty()) return {};
    static const QRegularExpression re(QStringLiteral("^\\s*([0-9a-fA-F]{64})\\s+\\*?(.+?)\\s*$"));
    const QString text = QString::fromUtf8(checksumsText);
    const auto lines = text.split('\n', Qt::SkipEmptyParts);
    for (const QString& rawLine : lines) {
        const auto m = re.match(rawLine.trimmed());
        if (!m.hasMatch()) continue;
        const QString file = QFileInfo(m.captured(2).trimmed()).fileName();
        if (file.compare(assetName, Qt::CaseInsensitive) == 0) {
            return m.captured(1).toLower();
        }
    }
    return {};
}

QString computeFileSha256(const QString& filePath, QString* errorOut) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        if (errorOut) *errorOut = QStringLiteral("Failed to read file for hashing");
        return {};
    }
    return QString::fromLatin1(hash.result().toHex()).toLower();
}

bool isValidPortablePackage(const QString& filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const qint64 size = file.size();
    if (size < static_cast<qint64>(sizeof(PortableTrailer))) return false;
    if (!file.seek(size - static_cast<qint64>(sizeof(PortableTrailer)))) return false;
    PortableTrailer tr{};
    if (file.read(reinterpret_cast<char*>(&tr), sizeof(tr)) != sizeof(tr)) return false;
    if (std::memcmp(tr.magic, kPortableMagic, sizeof(kPortableMagic)) != 0) return false;
    if (tr.compSize == 0 || tr.rawSize == 0 || tr.rawSize > 512ULL * 1024ULL * 1024ULL) return false;
    return tr.compSize <= static_cast<quint64>(size) - sizeof(PortableTrailer);
}

QString portableLauncherPath() {
#if defined(Q_OS_WIN)
    auto validate = [](const QString& raw, bool requireTrailer) -> QString {
        const QString path = raw.trimmed();
        if (path.isEmpty()) return {};
        const QFileInfo fi(path);
        if (!fi.exists() || !fi.isFile()) return {};
        const QString abs = fi.absoluteFilePath();
        if (requireTrailer && !isValidPortablePackage(abs)) return {};
        return abs;
    };
    if (const QString fromEnv = validate(qEnvironmentVariable("OPENAMK_PORTABLE_EXE"), false); !fromEnv.isEmpty()) {
        return fromEnv;
    }
    const QString appExe = QCoreApplication::applicationFilePath();
    if (!appExe.isEmpty()) {
        if (isValidPortablePackage(appExe)) {
            return QFileInfo(appExe).absoluteFilePath();
        }
        const QDir binDir = QFileInfo(appExe).dir();
        if (binDir.dirName().compare(QStringLiteral("bin"), Qt::CaseInsensitive) == 0) {
            QDir runtimeDir = binDir;
            if (runtimeDir.cdUp() && runtimeDir.dirName().startsWith(QStringLiteral("runtime-"), Qt::CaseInsensitive)) {
                auto readMarker = [&](const QString& markerPath) -> QString {
                    QFile f(markerPath);
                    if (!f.open(QIODevice::ReadOnly)) return {};
                    return validate(QString::fromUtf8(f.readAll()), true);
                };
                if (const QString fromRuntime = readMarker(runtimeDir.filePath(QStringLiteral(".launcher"))); !fromRuntime.isEmpty()) {
                    return fromRuntime;
                }
                QDir baseDir = runtimeDir;
                if (baseDir.cdUp()) {
                    if (const QString fromBase = readMarker(baseDir.filePath(QStringLiteral("launcher.path"))); !fromBase.isEmpty()) {
                        return fromBase;
                    }
                }
            }
        }
    }
    return {};
#else
    return {};
#endif
}

bool canSelfUpdateDirectory(const ReleaseInfo& info) {
#if defined(Q_OS_WIN)
    return !info.zipAssetUrl.isEmpty();
#else
    Q_UNUSED(info);
    return false;
#endif
}

namespace {

bool isSafeZipRelativePath(const QString& rel) {
    if (rel.isEmpty() || rel.size() > 1024) return false;
    if (rel.startsWith('/') || rel.startsWith('\\') || rel.contains(':')) return false;
    const auto parts = rel.split(QRegularExpression(QStringLiteral("[/\\\\]")), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        if (part == QStringLiteral(".") || part == QStringLiteral("..")) return false;
    }
    return !parts.isEmpty();
}

bool hasForbiddenBatchChars(const QString& s) {
    return s.contains(QLatin1Char('\r')) || s.contains(QLatin1Char('\n')) ||
           s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('%'));
}

QString normalizeRobocopyDir(QString path) {
    path = QDir::toNativeSeparators(path);
    // Drive roots like "E:\" must become "E:\." so trailing \" does not escape the closing quote in robocopy.
    if (path.size() == 3 && path.at(1) == QLatin1Char(':') && path.at(2) == QLatin1Char('\\')) {
        return path + QLatin1Char('.');
    }
    while (path.size() > 3 && path.endsWith(QLatin1Char('\\'))) {
        path.chop(1);
    }
    return path;
}

QString escapeBatchValue(QString s) {
    s.replace(QStringLiteral("%"), QStringLiteral("%%"));
    return s;
}

#if defined(Q_OS_WIN)
bool isDirectoryWritable(const QString& dirPath) {
    const QString probe = QDir(dirPath).filePath(QStringLiteral(".openamk_update_probe_%1.tmp")
                                                     .arg(QCoreApplication::applicationPid()));
    QFile f(probe);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.close();
    QFile::remove(probe);
    return true;
}
#endif

} // namespace

bool launchDirectoryUpdateScript(const QString& scriptPath, const QString& installDir, QString* errorOut) {
#if defined(Q_OS_WIN)
    const QString nativeScript = QDir::toNativeSeparators(scriptPath);
    if (hasForbiddenBatchChars(nativeScript)) {
        if (errorOut) *errorOut = QStringLiteral("Invalid characters in updater script path");
        return false;
    }
    const QString args = QStringLiteral("/C \"\"%1\"\"").arg(nativeScript);
    if (isDirectoryWritable(installDir)) {
        const std::wstring cmdLine = (QStringLiteral("cmd.exe ") + args).toStdWString();
        std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
        mutableCmd.push_back(L'\0');
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        // DETACHED_PROCESS overrides CREATE_NO_WINDOW and can hang the tasklist | find pipe.
        if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                            CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to launch updater script (error %1)").arg(GetLastError());
            return false;
        }
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return true;
    }
    const std::wstring argsW = args.toStdWString();
    const HINSTANCE res = ShellExecuteW(nullptr, L"runas", L"cmd.exe", argsW.c_str(), nullptr, SW_HIDE);
    if (reinterpret_cast<intptr_t>(res) <= 32) {
        if (errorOut) {
            *errorOut = T("Administrator permission is required to update OpenAMK in this folder.",
                          "Для обновления OpenAMK в этой папке требуются права администратора.",
                          "Für die Aktualisierung von OpenAMK in diesem Ordner sind Administratorrechte erforderlich.");
        }
        return false;
    }
    return true;
#else
    Q_UNUSED(scriptPath);
    Q_UNUSED(installDir);
    if (errorOut) *errorOut = QStringLiteral("Directory self-update is only supported on Windows");
    return false;
#endif
}

bool extractZipArchive(const QString& zipPath, const QString& destDir, QString* errorOut) {
    QDir root(destDir);
    if (!root.exists() && !root.mkpath(QStringLiteral("."))) {
        if (errorOut) *errorOut = QStringLiteral("Cannot create extraction directory");
        return false;
    }
#if defined(OPENAMK_ZIP)
    QZipReader zip(zipPath);
    if (!zip.isReadable() || zip.status() != QZipReader::NoError) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open update archive");
        return false;
    }
    const auto entries = zip.fileInfoList();
    if (entries.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Update archive is empty");
        return false;
    }
    constexpr qint64 kMaxFileExtracted = 256LL * 1024 * 1024;
    constexpr qint64 kMaxTotalExtracted = 512LL * 1024 * 1024;
    qint64 totalExtracted = 0;
    for (const auto& entry : entries) {
        const QString rel = entry.filePath;
        if (entry.isSymLink) {
            if (errorOut) *errorOut = QStringLiteral("Symlink entry not allowed in update archive: ") + rel;
            return false;
        }
        if (rel.isEmpty() || rel.endsWith('/') || rel.endsWith('\\') || entry.isDir) {
            if (rel.isEmpty() || !isSafeZipRelativePath(rel)) {
                if (errorOut) *errorOut = QStringLiteral("Unsafe directory path in update archive: ") + rel;
                return false;
            }
            if (!root.mkpath(rel)) {
                if (errorOut) *errorOut = QStringLiteral("Cannot create extracted directory: ") + rel;
                return false;
            }
            continue;
        }
        if (!isSafeZipRelativePath(rel)) {
            if (errorOut) *errorOut = QStringLiteral("Unsafe path in update archive: ") + rel;
            return false;
        }
        if (entry.size < 0 || entry.size > kMaxFileExtracted || entry.size > kMaxTotalExtracted - totalExtracted) {
            if (errorOut) *errorOut = QStringLiteral("Update archive exceeds maximum safe extraction size");
            return false;
        }
        const QString outPath = root.filePath(rel);
        const QFileInfo outFi(outPath);
        if (!outFi.dir().exists() && !outFi.dir().mkpath(QStringLiteral("."))) {
            if (errorOut) *errorOut = QStringLiteral("Cannot create output directory for ") + rel;
            return false;
        }
        const QByteArray data = zip.fileData(rel);
        if (zip.status() != QZipReader::NoError || data.size() != entry.size) {
            if (errorOut) *errorOut = QStringLiteral("Corrupted or unsupported entry in update archive: ") + rel;
            return false;
        }
        if (data.size() > kMaxFileExtracted || data.size() > kMaxTotalExtracted - totalExtracted) {
            if (errorOut) *errorOut = QStringLiteral("Update archive exceeds maximum safe extraction size");
            return false;
        }
        QFile out(outPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            if (errorOut) *errorOut = QStringLiteral("Cannot write extracted file: ") + out.errorString();
            return false;
        }
        if (!data.isEmpty() && out.write(data) != data.size()) {
            if (errorOut) *errorOut = QStringLiteral("Failed writing extracted file: ") + rel;
            return false;
        }
        if (!out.flush()) {
            if (errorOut) *errorOut = QStringLiteral("Failed flushing extracted file: ") + rel;
            return false;
        }
        totalExtracted += data.size();
    }
    return true;
#else
    QProcess listProc;
    listProc.start(QStringLiteral("tar"), {QStringLiteral("-tf"), zipPath});
    if (!listProc.waitForFinished(60000) || listProc.exitStatus() != QProcess::NormalExit || listProc.exitCode() != 0) {
        if (errorOut) *errorOut = QStringLiteral("Failed to inspect update archive");
        return false;
    }
    const QString listing = QString::fromUtf8(listProc.readAllStandardOutput());
    const QStringList lines = listing.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Update archive is empty");
        return false;
    }
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r'))) line.chop(1);
        if (!isSafeZipRelativePath(line)) {
            if (errorOut) *errorOut = QStringLiteral("Unsafe path in update archive: ") + line;
            return false;
        }
    }
    QProcess proc;
    proc.start(QStringLiteral("tar"), {QStringLiteral("-xf"), zipPath, QStringLiteral("-C"), destDir});
    if (!proc.waitForFinished(180000) || proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        if (errorOut) *errorOut = QStringLiteral("Failed to extract update archive");
        return false;
    }
    return true;
#endif
}

bool stageDirectoryUpdateScript(const QString& extractedDir,
                                const QString& currentExePath,
                                qint64 pid,
                                const QStringList& relaunchArgs,
                                QString* scriptPathOut,
                                QString* installDirOut,
                                QString* errorOut) {
    if (extractedDir.isEmpty() || currentExePath.isEmpty() || !scriptPathOut) {
        if (errorOut) *errorOut = QStringLiteral("Invalid update staging parameters");
        return false;
    }
    QDir ext(extractedDir);
    if (!ext.exists()) {
        if (errorOut) *errorOut = QStringLiteral("Extracted update directory not found");
        return false;
    }
    QString packageRoot = ext.absolutePath();
    const auto topEntries = ext.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
    if (topEntries.size() == 1 && topEntries.first().isDir()) {
        packageRoot = topEntries.first().absoluteFilePath();
    }
    const QDir pkgDir(packageRoot);
    const bool pkgHasBinExe = QFileInfo::exists(pkgDir.filePath(QStringLiteral("bin/OpenAMK.exe")));
    const bool pkgHasFlatExe = QFileInfo::exists(pkgDir.filePath(QStringLiteral("OpenAMK.exe")));
    if (!pkgHasBinExe && !pkgHasFlatExe) {
        if (errorOut) *errorOut = QStringLiteral("Update archive does not contain OpenAMK.exe");
        return false;
    }

    const QFileInfo curFi(currentExePath);
    QDir curDir = curFi.dir();
    const bool curInBin = curDir.dirName().compare(QStringLiteral("bin"), Qt::CaseInsensitive) == 0;
    QString installDir = curDir.absolutePath();
    QString sourceDir = packageRoot;
    if (curInBin && pkgHasBinExe) {
        QDir parentDir = curDir;
        if (parentDir.cdUp()) {
            installDir = parentDir.absolutePath();
        }
    } else if (!curInBin && pkgHasBinExe) {
        sourceDir = pkgDir.filePath(QStringLiteral("bin"));
    }

    QDir stageDir = ext;
    stageDir.cdUp();
    const QString scriptPath = stageDir.filePath(QStringLiteral("apply_update.cmd"));

    const QString rawSrc = normalizeRobocopyDir(sourceDir);
    const QString rawDst = normalizeRobocopyDir(installDir);
    const QString rawExe = QDir::toNativeSeparators(curFi.absoluteFilePath());
    const QString rawStage = normalizeRobocopyDir(stageDir.absolutePath());
    if (hasForbiddenBatchChars(rawSrc) || hasForbiddenBatchChars(rawDst) ||
        hasForbiddenBatchChars(rawExe) || hasForbiddenBatchChars(rawStage)) {
        if (errorOut) *errorOut = QStringLiteral("Update path contains unsupported control or quote characters");
        return false;
    }

    QString quotedArgs;
    QString runasArgs;
    for (const QString& a : relaunchArgs) {
        if (hasForbiddenBatchChars(a)) {
            if (errorOut) *errorOut = QStringLiteral("Relaunch argument contains unsupported control or quote characters");
            return false;
        }
        const QString escaped = escapeBatchValue(a);
        quotedArgs += QStringLiteral(" \"%1\"").arg(escaped);
        runasArgs += QStringLiteral(" \\\"%1\\\"").arg(escaped);
    }

    const QString nativeSrc = escapeBatchValue(rawSrc);
    const QString nativeDst = escapeBatchValue(rawDst);
    const QString nativeExe = escapeBatchValue(rawExe);
    const QString nativeStage = escapeBatchValue(rawStage);

    QString relaunchBlock;
    if (relaunchArgs.isEmpty()) {
        relaunchBlock = QStringLiteral(
            "net session >nul 2>&1\r\n"
            "if not errorlevel 1 (\r\n"
            "    start \"\" explorer.exe \"%EXE%\"\r\n"
            ") else (\r\n"
            "    start \"\" \"%EXE%\"\r\n"
            ")\r\n");
    } else {
        relaunchBlock = QStringLiteral(
            "net session >nul 2>&1\r\n"
            "if not errorlevel 1 (\r\n"
            "    runas /trustlevel:0x20000 \"\\\"%EXE%\\\"%1\" >nul 2>&1\r\n"
            "    if errorlevel 1 start \"\" \"%EXE%\"%2\r\n"
            ") else (\r\n"
            "    start \"\" \"%EXE%\"%2\r\n"
            ")\r\n").arg(runasArgs, quotedArgs);
    }

    const QString script = QStringLiteral(
        "@echo off\r\n"
        "chcp 65001 >nul\r\n"
        "setlocal EnableExtensions\r\n"
        "set \"PID=%1\"\r\n"
        "set \"SRC=%2\"\r\n"
        "set \"DST=%3\"\r\n"
        "set \"EXE=%4\"\r\n"
        "set \"STAGE=%5\"\r\n"
        "for /L %%i in (1,1,60) do (\r\n"
        "    tasklist /FI \"PID eq %PID%\" 2>nul | find \"%PID%\" >nul\r\n"
        "    if errorlevel 1 goto :copy\r\n"
        "    ping -n 2 127.0.0.1 >nul\r\n"
        ")\r\n"
        ":copy\r\n"
        "robocopy \"%SRC%\" \"%DST%\" /E /IS /IT /R:5 /W:1 /NFL /NDL /NJH /NJS /NC /NS >nul\r\n"
        "set \"RC=%errorlevel%\"\r\n"
        "if errorlevel 8 goto :copy_failed\r\n"
        "%6"
        "start \"\" /b cmd /v:on /c \"ping -n 3 127.0.0.1 >nul & rmdir /s /q ^\"!STAGE!^\"\"\r\n"
        "exit /b 0\r\n"
        ":copy_failed\r\n"
        "echo OpenAMK update copy failed (robocopy exit %RC%)>>\"%STAGE%\\update_error.log\"\r\n"
        "exit /b %RC%\r\n")
        .arg(QString::number(pid), nativeSrc, nativeDst, nativeExe, nativeStage, relaunchBlock);

    QFile sf(scriptPath);
    if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot write updater script: ") + sf.errorString();
        return false;
    }
    const QByteArray bytes = script.toUtf8();
    if (sf.write(bytes) != bytes.size()) {
        if (errorOut) *errorOut = QStringLiteral("Failed to write updater script");
        return false;
    }
    sf.close();
    *scriptPathOut = scriptPath;
    if (installDirOut) *installDirOut = installDir;
    return true;
}

bool applyPortableUpdate(const QString& currentExePath, const QString& downloadedExePath, QString* errorOut) {
    if (currentExePath.isEmpty() || downloadedExePath.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid update paths");
        return false;
    }
    const QString backupPath = currentExePath + QStringLiteral(".old");
#if defined(Q_OS_WIN)
    const std::wstring curW = QDir::toNativeSeparators(currentExePath).toStdWString();
    const std::wstring bakW = QDir::toNativeSeparators(backupPath).toStdWString();
    const std::wstring newW = QDir::toNativeSeparators(downloadedExePath).toStdWString();
    DeleteFileW(bakW.c_str());
    if (!MoveFileExW(curW.c_str(), bakW.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot stage current executable for replacement (error %1)").arg(GetLastError());
        return false;
    }
    if (!MoveFileExW(newW.c_str(), curW.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        const DWORD err = GetLastError();
        MoveFileExW(bakW.c_str(), curW.c_str(), MOVEFILE_REPLACE_EXISTING);
        if (errorOut) *errorOut = QStringLiteral("Cannot place updated executable (error %1)").arg(err);
        return false;
    }
    return true;
#else
    QFile::remove(backupPath);
    if (!QFile::rename(currentExePath, backupPath)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot stage current executable for replacement");
        return false;
    }
    if (!QFile::rename(downloadedExePath, currentExePath)) {
        QFile::rename(backupPath, currentExePath);
        if (errorOut) *errorOut = QStringLiteral("Cannot place updated executable");
        return false;
    }
    return true;
#endif
}

UpdateManager::UpdateManager(QObject* parent)
    : QObject(parent), m_nam(new QNetworkAccessManager(this)) {}

UpdateManager::~UpdateManager() {
    cancel();
}

QString UpdateManager::defaultApiUrl() {
    const QString overrideUrl = qEnvironmentVariable("OPENAMK_UPDATE_API_URL").trimmed();
    if (!overrideUrl.isEmpty()) return overrideUrl;
    return QStringLiteral("https://api.github.com/repos/warfik/Open_AMK/releases/latest");
}

bool UpdateManager::isBusy() const {
    return !m_activeReply.isNull();
}

void UpdateManager::cancel() {
    ++m_requestId;
    m_cancelled = true;
    if (m_activeReply) {
        m_activeReply->disconnect(this);
        m_activeReply->abort();
        m_activeReply->deleteLater();
        m_activeReply.clear();
    }
    cleanupDownload();
}

void UpdateManager::cleanupDownload() {
    if (m_downloadFile) {
        if (m_downloadFile->isOpen()) m_downloadFile->close();
        m_downloadFile->deleteLater();
        m_downloadFile = nullptr;
    }
    if (!m_downloadPath.isEmpty()) {
        QFile::remove(m_downloadPath);
        m_downloadPath.clear();
    }
    if (!m_stagingDir.isEmpty()) {
        QDir(m_stagingDir).removeRecursively();
        m_stagingDir.clear();
    }
}

void UpdateManager::checkForUpdates(const QString& currentVersion, bool manual) {
    if (isBusy()) return;
    m_cancelled = false;
    const QString rawApiUrl = defaultApiUrl();
    const QUrl apiUrl(rawApiUrl);
    if (!isTrustedHttpsUrl(rawApiUrl)) {
        emit checkFailed(T("Invalid update URL.", "Некорректный адрес обновлений.", "Ungültige Update-URL."), manual);
        return;
    }
    const uint64_t reqId = ++m_requestId;
    QNetworkReply* reply = m_nam->get(makeRequest(apiUrl, QStringLiteral("application/vnd.github+json"), currentVersion));
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, reqId, currentVersion, manual] {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        if (m_activeReply == reply) m_activeReply.clear();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray payload = reply->readAll();
        reply->deleteLater();
        if (m_cancelled) return;
        if (err != QNetworkReply::NoError) {
            emit checkFailed(errStr, manual);
            return;
        }
        QString parseErr;
        const auto info = parseGitHubReleaseJson(payload, expectedPlatformAssetName(), &parseErr);
        if (!info) {
            emit checkFailed(parseErr, manual);
            return;
        }
        if (compareVersions(info->version, currentVersion) > 0) {
            emit updateAvailable(*info, manual);
        } else {
            emit upToDate(currentVersion, manual);
        }
    });
}

void UpdateManager::downloadAndInstallPortable(const ReleaseInfo& info, const QString& targetPortableExe) {
    if (isBusy()) return;
    if (!isTrustedHttpsUrl(info.assetUrl) || targetPortableExe.isEmpty()) {
        emit installFailed(T("Update package URL is unavailable.", "Ссылка на пакет обновления недоступна.", "Download-URL für das Update nicht verfügbar."));
        return;
    }
    if (info.checksumsUrl.isEmpty() || !isTrustedHttpsUrl(info.checksumsUrl)) {
        emit installFailed(T("Checksum entry for the update package was not found.", "Контрольная сумма для пакета обновления не найдена.", "Prüfsumme für das Update-Paket wurde nicht gefunden."));
        return;
    }
    m_cancelled = false;
    const uint64_t reqId = ++m_requestId;
    emit statusText(T("Fetching checksums...", "Загрузка контрольных сумм…", "Prüfsummen werden geladen..."));
    QNetworkReply* reply = m_nam->get(makeRequest(QUrl(info.checksumsUrl), QStringLiteral("text/plain"), info.version));
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, reqId, info, targetPortableExe] {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        if (m_activeReply == reply) m_activeReply.clear();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray data = reply->readAll();
        reply->deleteLater();
        if (m_cancelled) return;
        if (err != QNetworkReply::NoError) {
            emit installFailed(T("Failed to download SHA256SUMS.txt: ", "Не удалось загрузить SHA256SUMS.txt: ", "SHA256SUMS.txt konnte nicht geladen werden: ") + errStr);
            return;
        }
        const QString expected = parseSha256ForAsset(data, info.assetName);
        if (expected.isEmpty()) {
            emit installFailed(T("Checksum entry for the update package was not found.", "Контрольная сумма для пакета обновления не найдена.", "Prüfsumme für das Update-Paket wurde nicht gefunden."));
            return;
        }
        startAssetDownload(info, targetPortableExe, expected);
    });
}

void UpdateManager::startAssetDownload(const ReleaseInfo& info, const QString& targetPortableExe, const QString& expectedSha256) {
    if (expectedSha256.trimmed().isEmpty()) {
        emit installFailed(T("Checksum entry for the update package was not found.", "Контрольная сумма для пакета обновления не найдена.", "Prüfsumme für das Update-Paket wurde nicht gefunden."));
        return;
    }
    cleanupDownload();
    m_downloadPath = targetPortableExe + QStringLiteral(".download");
    m_downloadFile = new QFile(m_downloadPath, this);
    if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString err = m_downloadFile->errorString();
        cleanupDownload();
        emit installFailed(T("Cannot write update file: ", "Не удалось создать файл обновления: ", "Update-Datei kann nicht geschrieben werden: ") + err);
        return;
    }
    emit statusText(T("Downloading update...", "Загрузка обновления…", "Update wird heruntergeladen..."));
    const uint64_t reqId = ++m_requestId;
    QNetworkRequest req = makeRequest(QUrl(info.assetUrl), QStringLiteral("application/octet-stream"), info.version);
    req.setTransferTimeout(180000);
    QNetworkReply* reply = m_nam->get(req);
    m_activeReply = reply;

    connect(reply, &QNetworkReply::readyRead, this, [this, reply, reqId] {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        if (!m_downloadFile || !m_downloadFile->isOpen()) return;
        const QByteArray chunk = reply->readAll();
        if (!chunk.isEmpty() && m_downloadFile->write(chunk) != chunk.size()) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, reply, reqId](qint64 rec, qint64 tot) {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        emit downloadProgress(rec, tot);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, reqId, targetPortableExe, expectedSha256] {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        if (m_activeReply == reply) m_activeReply.clear();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        bool writeOk = true;
        QString writeErr;
        if (m_downloadFile && m_downloadFile->isOpen()) {
            const QByteArray tail = reply->readAll();
            if (!tail.isEmpty() && m_downloadFile->write(tail) != tail.size()) {
                writeOk = false;
                writeErr = m_downloadFile->errorString();
            }
            if (writeOk && !m_downloadFile->flush()) {
                writeOk = false;
                writeErr = m_downloadFile->errorString();
            }
            m_downloadFile->close();
        }
        reply->deleteLater();
        if (m_cancelled) {
            cleanupDownload();
            return;
        }
        if (err != QNetworkReply::NoError) {
            cleanupDownload();
            emit installFailed(T("Download failed: ", "Ошибка загрузки: ", "Download fehlgeschlagen: ") + errStr);
            return;
        }
        if (!writeOk) {
            cleanupDownload();
            emit installFailed(T("Cannot write update file: ", "Не удалось создать файл обновления: ", "Update-Datei kann nicht geschrieben werden: ") + writeErr);
            return;
        }

        const QString stagedPath = m_downloadPath;
        if (m_downloadFile) {
            m_downloadFile->deleteLater();
            m_downloadFile = nullptr;
        }

        emit statusText(T("Verifying update...", "Проверка целостности…", "Update wird überprüft..."));
        {
            QString hashErr;
            const QString actual = computeFileSha256(stagedPath, &hashErr);
            if (actual.isEmpty() || actual.compare(expectedSha256, Qt::CaseInsensitive) != 0) {
                cleanupDownload();
                emit installFailed(T("Checksum verification failed.", "Проверка контрольной суммы SHA-256 не пройдена.", "SHA-256-Prüfsummenprüfung fehlgeschlagen."));
                return;
            }
        }
        if (!isValidPortablePackage(stagedPath)) {
            cleanupDownload();
            emit installFailed(T("Downloaded file is not a valid OpenAMK portable package.", "Скачанный файл не является корректным портативным пакетом OpenAMK.", "Die heruntergeladene Datei ist kein gültiges OpenAMK-Paket."));
            return;
        }

        QString applyErr;
        if (!applyPortableUpdate(targetPortableExe, stagedPath, &applyErr)) {
            cleanupDownload();
            emit installFailed(applyErr);
            return;
        }
        m_downloadPath.clear();
        emit installReadyToRestart(targetPortableExe);
    });
}

void UpdateManager::downloadAndInstallDirectory(const ReleaseInfo& info,
                                                const QString& currentExePath,
                                                const QStringList& relaunchArgs) {
    if (isBusy()) return;
    if (!isTrustedHttpsUrl(info.zipAssetUrl) || currentExePath.isEmpty()) {
        emit installFailed(T("Update package URL is unavailable.", "Ссылка на пакет обновления недоступна.", "Download-URL für das Update nicht verfügbar."));
        return;
    }
    if (info.checksumsUrl.isEmpty() || !isTrustedHttpsUrl(info.checksumsUrl)) {
        emit installFailed(T("Checksum entry for the update package was not found.", "Контрольная сумма для пакета обновления не найдена.", "Prüfsumme für das Update-Paket wurde nicht gefunden."));
        return;
    }
    m_cancelled = false;
    const uint64_t reqId = ++m_requestId;
    emit statusText(T("Fetching checksums...", "Загрузка контрольных сумм…", "Prüfsummen werden geladen..."));
    QNetworkReply* reply = m_nam->get(makeRequest(QUrl(info.checksumsUrl), QStringLiteral("text/plain"), info.version));
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, reqId, info, currentExePath, relaunchArgs] {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        if (m_activeReply == reply) m_activeReply.clear();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        const QByteArray data = reply->readAll();
        reply->deleteLater();
        if (m_cancelled) return;
        if (err != QNetworkReply::NoError) {
            emit installFailed(T("Failed to download SHA256SUMS.txt: ", "Не удалось загрузить SHA256SUMS.txt: ", "SHA256SUMS.txt konnte nicht geladen werden: ") + errStr);
            return;
        }
        const QString expected = parseSha256ForAsset(data, info.zipAssetName);
        if (expected.isEmpty()) {
            emit installFailed(T("Checksum entry for the update package was not found.", "Контрольная сумма для пакета обновления не найдена.", "Prüfsumme für das Update-Paket wurde nicht gefunden."));
            return;
        }
        startDirectoryDownload(info, currentExePath, relaunchArgs, expected);
    });
}

void UpdateManager::startDirectoryDownload(const ReleaseInfo& info,
                                           const QString& currentExePath,
                                           const QStringList& relaunchArgs,
                                           const QString& expectedSha256) {
    if (expectedSha256.trimmed().isEmpty()) {
        emit installFailed(T("Checksum entry for the update package was not found.", "Контрольная сумма для пакета обновления не найдена.", "Prüfsumme für das Update-Paket wurde nicht gefunden."));
        return;
    }
    cleanupDownload();
    const QString tempRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    m_stagingDir = QDir(tempRoot).filePath(QStringLiteral("openamk-update-%1").arg(QCoreApplication::applicationPid()));
    QDir(m_stagingDir).removeRecursively();
    if (!QDir().mkpath(m_stagingDir)) {
        m_stagingDir.clear();
        emit installFailed(T("Cannot create temporary update directory.", "Не удалось создать временную папку обновления.", "Temporärer Update-Ordner konnte nicht erstellt werden."));
        return;
    }

    m_downloadPath = QDir(m_stagingDir).filePath(info.zipAssetName.isEmpty() ? QStringLiteral("OpenAMK-update.zip") : info.zipAssetName);
    m_downloadFile = new QFile(m_downloadPath, this);
    if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString err = m_downloadFile->errorString();
        cleanupDownload();
        emit installFailed(T("Cannot write update file: ", "Не удалось создать файл обновления: ", "Update-Datei kann nicht geschrieben werden: ") + err);
        return;
    }

    emit statusText(T("Downloading update...", "Загрузка обновления…", "Update wird heruntergeladen..."));
    const uint64_t reqId = ++m_requestId;
    QNetworkRequest req = makeRequest(QUrl(info.zipAssetUrl), QStringLiteral("application/octet-stream"), info.version);
    req.setTransferTimeout(180000);
    QNetworkReply* reply = m_nam->get(req);
    m_activeReply = reply;

    connect(reply, &QNetworkReply::readyRead, this, [this, reply, reqId] {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        if (!m_downloadFile || !m_downloadFile->isOpen()) return;
        const QByteArray chunk = reply->readAll();
        if (!chunk.isEmpty() && m_downloadFile->write(chunk) != chunk.size()) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, reply, reqId](qint64 rec, qint64 tot) {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        emit downloadProgress(rec, tot);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, reqId, currentExePath, relaunchArgs, expectedSha256] {
        if (reqId != m_requestId) {
            reply->deleteLater();
            return;
        }
        if (m_activeReply == reply) m_activeReply.clear();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        bool writeOk = true;
        QString writeErr;
        if (m_downloadFile && m_downloadFile->isOpen()) {
            const QByteArray tail = reply->readAll();
            if (!tail.isEmpty() && m_downloadFile->write(tail) != tail.size()) {
                writeOk = false;
                writeErr = m_downloadFile->errorString();
            }
            if (writeOk && !m_downloadFile->flush()) {
                writeOk = false;
                writeErr = m_downloadFile->errorString();
            }
            m_downloadFile->close();
        }
        reply->deleteLater();
        if (m_cancelled) {
            cleanupDownload();
            return;
        }
        if (err != QNetworkReply::NoError) {
            cleanupDownload();
            emit installFailed(T("Download failed: ", "Ошибка загрузки: ", "Download fehlgeschlagen: ") + errStr);
            return;
        }
        if (!writeOk) {
            cleanupDownload();
            emit installFailed(T("Cannot write update file: ", "Не удалось создать файл обновления: ", "Update-Datei kann nicht geschrieben werden: ") + writeErr);
            return;
        }

        const QString zipPath = m_downloadPath;
        if (m_downloadFile) {
            m_downloadFile->deleteLater();
            m_downloadFile = nullptr;
        }

        emit statusText(T("Verifying update...", "Проверка целостности…", "Update wird überprüft..."));
        {
            QString hashErr;
            const QString actual = computeFileSha256(zipPath, &hashErr);
            if (actual.isEmpty() || actual.compare(expectedSha256, Qt::CaseInsensitive) != 0) {
                cleanupDownload();
                emit installFailed(T("Checksum verification failed.", "Проверка контрольной суммы SHA-256 не пройдена.", "SHA-256-Prüfsummenprüfung fehlgeschlagen."));
                return;
            }
        }

        emit statusText(T("Extracting update...", "Распаковка обновления…", "Update wird entpackt..."));
        const QString extractedDir = QDir(m_stagingDir).filePath(QStringLiteral("extracted"));
        QString extractErr;
        if (!extractZipArchive(zipPath, extractedDir, &extractErr)) {
            cleanupDownload();
            emit installFailed(extractErr);
            return;
        }
        QFile::remove(zipPath);
        m_downloadPath.clear();

        QString scriptPath;
        QString installDir;
        QString stageErr;
        if (!stageDirectoryUpdateScript(extractedDir, currentExePath, QCoreApplication::applicationPid(),
                                        relaunchArgs, &scriptPath, &installDir, &stageErr)) {
            cleanupDownload();
            emit installFailed(stageErr);
            return;
        }

        QString launchErr;
        if (!launchDirectoryUpdateScript(scriptPath, installDir, &launchErr)) {
            cleanupDownload();
            emit installFailed(launchErr);
            return;
        }

        // Script now owns m_stagingDir and will clean it up after copying.
        m_stagingDir.clear();
        emit updateScriptLaunched();
    });
}

} // namespace openamk

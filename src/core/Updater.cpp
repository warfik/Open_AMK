#include "core/Updater.hpp"
#include "core/Localization.hpp"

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
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <cstring>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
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
    const QUrl url(urlStr.trimmed());
    return url.isValid() && url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 && !url.host().isEmpty();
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
    return static_cast<quint64>(size) >= sizeof(PortableTrailer) + tr.compSize;
}

QString portableLauncherPath() {
#if defined(Q_OS_WIN)
    const QString path = qEnvironmentVariable("OPENAMK_PORTABLE_EXE").trimmed();
    if (path.isEmpty()) return {};
    const QFileInfo fi(path);
    return (fi.exists() && fi.isFile()) ? fi.absoluteFilePath() : QString{};
#else
    return {};
#endif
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
    m_cancelled = true;
    if (m_activeReply) {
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
}

void UpdateManager::checkForUpdates(const QString& currentVersion, bool manual) {
    if (isBusy()) return;
    m_cancelled = false;
    const QUrl apiUrl(defaultApiUrl());
    if (!apiUrl.isValid() || (apiUrl.scheme() != QStringLiteral("https") && apiUrl.scheme() != QStringLiteral("http"))) {
        emit checkFailed(T("Invalid update URL.", "Некорректный адрес обновлений.", "Ungültige Update-URL."), manual);
        return;
    }
    QNetworkReply* reply = m_nam->get(makeRequest(apiUrl, QStringLiteral("application/vnd.github+json"), currentVersion));
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, currentVersion, manual] {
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
    m_cancelled = false;
    if (info.checksumsUrl.isEmpty()) {
        startAssetDownload(info, targetPortableExe, {});
        return;
    }
    emit statusText(T("Fetching checksums...", "Загрузка контрольных сумм…", "Prüfsummen werden geladen..."));
    QNetworkReply* reply = m_nam->get(makeRequest(QUrl(info.checksumsUrl), QStringLiteral("text/plain"), info.version));
    m_activeReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, info, targetPortableExe] {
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
    QNetworkRequest req = makeRequest(QUrl(info.assetUrl), QStringLiteral("application/octet-stream"), info.version);
    req.setTransferTimeout(180000);
    QNetworkReply* reply = m_nam->get(req);
    m_activeReply = reply;

    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        if (!m_downloadFile || !m_downloadFile->isOpen()) return;
        const QByteArray chunk = reply->readAll();
        if (!chunk.isEmpty() && m_downloadFile->write(chunk) != chunk.size()) {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 rec, qint64 tot) {
        emit downloadProgress(rec, tot);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, targetPortableExe, expectedSha256] {
        if (m_activeReply == reply) m_activeReply.clear();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        if (m_downloadFile && m_downloadFile->isOpen()) {
            const QByteArray tail = reply->readAll();
            if (!tail.isEmpty()) m_downloadFile->write(tail);
            m_downloadFile->flush();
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

        const QString stagedPath = m_downloadPath;
        if (m_downloadFile) {
            m_downloadFile->deleteLater();
            m_downloadFile = nullptr;
        }

        emit statusText(T("Verifying update...", "Проверка целостности…", "Update wird überprüft..."));
        if (!expectedSha256.isEmpty()) {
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

} // namespace openamk

#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <optional>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

namespace openamk {

struct ReleaseInfo {
    QString tagName;
    QString version;
    QString htmlUrl;
    QString notes;
    QString assetName;
    QString assetUrl;
    QString zipAssetName;
    QString zipAssetUrl;
    QString checksumsUrl;
    qint64 assetSize = 0;
    qint64 zipAssetSize = 0;
};

// Pure helpers (unit-testable without network access)
int compareVersions(const QString& a, const QString& b);
QString normalizeVersion(const QString& raw);
QString expectedPlatformAssetName();
QString expectedPlatformArchiveAssetName();
std::optional<ReleaseInfo> parseGitHubReleaseJson(const QByteArray& json,
                                                  const QString& desiredAsset = expectedPlatformAssetName(),
                                                  QString* errorOut = nullptr);
QString parseSha256ForAsset(const QByteArray& checksumsText, const QString& assetName);
bool isTrustedUpdateUrl(const QString& urlStr);
QString computeFileSha256(const QString& filePath, QString* errorOut = nullptr);
bool isValidPortablePackage(const QString& filePath);
QString portableLauncherPath();
bool canSelfUpdateDirectory(const ReleaseInfo& info);
bool applyPortableUpdate(const QString& currentExePath, const QString& downloadedExePath, QString* errorOut = nullptr);
bool extractZipArchive(const QString& zipPath, const QString& destDir, QString* errorOut = nullptr);
bool stageDirectoryUpdateScript(const QString& extractedDir,
                                const QString& currentExePath,
                                qint64 pid,
                                const QStringList& relaunchArgs,
                                QString* scriptPathOut,
                                QString* installDirOut = nullptr,
                                QString* errorOut = nullptr);
bool launchDirectoryUpdateScript(const QString& scriptPath, const QString& installDir, QString* errorOut = nullptr);

class UpdateManager : public QObject {
    Q_OBJECT
public:
    explicit UpdateManager(QObject* parent = nullptr);
    ~UpdateManager() override;

    static QString defaultApiUrl();

    bool isBusy() const;
    void checkForUpdates(const QString& currentVersion, bool manual = false);
    void downloadAndInstallPortable(const ReleaseInfo& info, const QString& targetPortableExe);
    void downloadAndInstallDirectory(const ReleaseInfo& info, const QString& currentExePath, const QStringList& relaunchArgs = {});
    void cancel();

signals:
    void updateAvailable(const openamk::ReleaseInfo& info, bool manual);
    void upToDate(const QString& currentVersion, bool manual);
    void checkFailed(const QString& error, bool manual);
    void downloadProgress(qint64 received, qint64 total);
    void statusText(const QString& message);
    void installReadyToRestart(const QString& portableExePath);
    void updateScriptLaunched();
    void installFailed(const QString& error);

private:
    void startAssetDownload(const ReleaseInfo& info, const QString& targetPortableExe, const QString& expectedSha256);
    void startDirectoryDownload(const ReleaseInfo& info,
                                const QString& currentExePath,
                                const QStringList& relaunchArgs,
                                const QString& expectedSha256);
    void cleanupDownload();

    QNetworkAccessManager* m_nam = nullptr;
    QPointer<QNetworkReply> m_activeReply;
    QFile* m_downloadFile = nullptr;
    QString m_downloadPath;
    QString m_stagingDir;
    uint64_t m_requestId = 0;
    bool m_cancelled = false;
};

} // namespace openamk

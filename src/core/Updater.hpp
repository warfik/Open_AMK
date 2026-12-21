#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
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
    QString checksumsUrl;
    qint64 assetSize = 0;
};

// Pure helpers (unit-testable without network access)
int compareVersions(const QString& a, const QString& b);
QString normalizeVersion(const QString& raw);
QString expectedPlatformAssetName();
std::optional<ReleaseInfo> parseGitHubReleaseJson(const QByteArray& json,
                                                  const QString& desiredAsset = expectedPlatformAssetName(),
                                                  QString* errorOut = nullptr);
QString parseSha256ForAsset(const QByteArray& checksumsText, const QString& assetName);
QString computeFileSha256(const QString& filePath, QString* errorOut = nullptr);
bool isValidPortablePackage(const QString& filePath);
QString portableLauncherPath();
bool applyPortableUpdate(const QString& currentExePath, const QString& downloadedExePath, QString* errorOut = nullptr);

class UpdateManager : public QObject {
    Q_OBJECT
public:
    explicit UpdateManager(QObject* parent = nullptr);
    ~UpdateManager() override;

    static QString defaultApiUrl();

    bool isBusy() const;
    void checkForUpdates(const QString& currentVersion, bool manual = false);
    void downloadAndInstallPortable(const ReleaseInfo& info, const QString& targetPortableExe);
    void cancel();

signals:
    void updateAvailable(const openamk::ReleaseInfo& info, bool manual);
    void upToDate(const QString& currentVersion, bool manual);
    void checkFailed(const QString& error, bool manual);
    void downloadProgress(qint64 received, qint64 total);
    void statusText(const QString& message);
    void installReadyToRestart(const QString& portableExePath);
    void installFailed(const QString& error);

private:
    void startAssetDownload(const ReleaseInfo& info, const QString& targetPortableExe, const QString& expectedSha256);
    void cleanupDownload();

    QNetworkAccessManager* m_nam = nullptr;
    QPointer<QNetworkReply> m_activeReply;
    QFile* m_downloadFile = nullptr;
    QString m_downloadPath;
    bool m_cancelled = false;
};

} // namespace openamk

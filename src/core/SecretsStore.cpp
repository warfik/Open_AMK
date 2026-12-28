#include "core/SecretsStore.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <cstring>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dpapi.h>
#endif

namespace openamk {

namespace {

constexpr const char* kSettingsOrg = "OpenAMK";
constexpr const char* kSettingsApp = "OpenAMKSecrets";
constexpr const char* kServiceName = "OpenAMK";

#if defined(Q_OS_WIN)
constexpr char kEntropy[] = "OpenAMK-Secrets-v1";
#endif

#if !defined(Q_OS_WIN)
QString fallbackFilePath() {
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
    return base + QStringLiteral("/OpenAMK/secrets.json");
}

QJsonObject loadFallbackMap() {
    QFile f(fallbackFilePath());
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    return doc.isObject() ? doc.object() : QJsonObject{};
}

bool saveFallbackMap(const QJsonObject& obj, QString* errorOut) {
    const QString path = fallbackFilePath();
    const QString dir = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(dir)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot create secrets directory");
        return false;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (f.write(bytes) != bytes.size() || !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

void removeFromFallbackIfPresent(const QString& name) {
    QJsonObject map = loadFallbackMap();
    if (map.contains(name)) {
        map.remove(name);
        saveFallbackMap(map, nullptr);
    }
}
#endif

#if defined(Q_OS_MACOS)
constexpr char kMacB64Prefix[] = "oamk:b64:";

QByteArray encodeMacPayload(const QString& value) {
    return QByteArray(kMacB64Prefix) + value.toUtf8().toBase64();
}

QString decodeMacPayload(QByteArray raw) {
    while (raw.endsWith('\n') || raw.endsWith('\r')) raw.chop(1);
    if (raw.startsWith(kMacB64Prefix)) {
        return QString::fromUtf8(QByteArray::fromBase64(raw.mid(static_cast<qsizetype>(sizeof(kMacB64Prefix) - 1))));
    }
    return QString::fromUtf8(raw);
}
#elif !defined(Q_OS_WIN)
QString secretToolBin() {
    return QStandardPaths::findExecutable(QStringLiteral("secret-tool"));
}
#endif

} // namespace

bool SecretsStore::isValidName(const QString& name) {
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.-]{1,64}$"));
    return re.match(name).hasMatch();
}

QStringList SecretsStore::listNames() {
#if defined(Q_OS_WIN)
    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    s.beginGroup(QStringLiteral("entries"));
    QStringList names = s.childKeys();
    s.endGroup();
    names.sort(Qt::CaseInsensitive);
    return names;
#elif defined(Q_OS_MACOS)
    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    QStringList names = s.value(QStringLiteral("names")).toStringList();
    names.append(loadFallbackMap().keys());
    names.removeDuplicates();
    names.sort(Qt::CaseInsensitive);
    return names;
#else
    QStringList names = loadFallbackMap().keys();
    if (!secretToolBin().isEmpty()) {
        QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
        names.append(s.value(QStringLiteral("names")).toStringList());
    }
    names.removeDuplicates();
    names.sort(Qt::CaseInsensitive);
    return names;
#endif
}

std::optional<QString> SecretsStore::get(const QString& name) {
    if (!isValidName(name)) return std::nullopt;
#if defined(Q_OS_WIN)
    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    s.beginGroup(QStringLiteral("entries"));
    const QString b64 = s.value(name).toString();
    s.endGroup();
    if (b64.isEmpty()) return std::nullopt;
    const QByteArray cipher = QByteArray::fromBase64(b64.toLatin1());
    if (cipher.isEmpty()) return std::nullopt;

    DATA_BLOB inBlob{static_cast<DWORD>(cipher.size()),
                     reinterpret_cast<BYTE*>(const_cast<char*>(cipher.constData()))};
    DATA_BLOB entropyBlob{static_cast<DWORD>(sizeof(kEntropy) - 1),
                          reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy))};
    DATA_BLOB outBlob{0, nullptr};
    if (!CryptUnprotectData(&inBlob, nullptr, &entropyBlob, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return std::nullopt;
    }
    QString result = QString::fromUtf8(reinterpret_cast<const char*>(outBlob.pbData),
                                       static_cast<qsizetype>(outBlob.cbData));
    if (outBlob.pbData) {
        SecureZeroMemory(outBlob.pbData, outBlob.cbData);
        LocalFree(outBlob.pbData);
    }
    return result;
#elif defined(Q_OS_MACOS)
    QProcess p;
    p.start(QStringLiteral("/usr/bin/security"),
            {QStringLiteral("find-generic-password"), QStringLiteral("-s"),
             QString::fromLatin1(kServiceName), QStringLiteral("-a"), name, QStringLiteral("-w")});
    if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
        return decodeMacPayload(p.readAllStandardOutput());
    }
    const QJsonObject map = loadFallbackMap();
    if (!map.contains(name)) return std::nullopt;
    return map.value(name).toString();
#else
    const QString tool = secretToolBin();
    if (!tool.isEmpty()) {
        QProcess p;
        p.start(tool, {QStringLiteral("lookup"), QStringLiteral("application"),
                       QString::fromLatin1(kServiceName), QStringLiteral("key"), name});
        if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
            return QString::fromUtf8(p.readAllStandardOutput());
        }
    }
    const QJsonObject map = loadFallbackMap();
    if (!map.contains(name)) return std::nullopt;
    return map.value(name).toString();
#endif
}

bool SecretsStore::set(const QString& name, const QString& value, QString* errorOut) {
    if (!isValidName(name)) {
        if (errorOut) *errorOut = QStringLiteral("Secret name must match [A-Za-z0-9_.-]{1,64}");
        return false;
    }
#if defined(Q_OS_WIN)
    QByteArray plain = value.toUtf8();
    DATA_BLOB inBlob{static_cast<DWORD>(plain.size()),
                     reinterpret_cast<BYTE*>(plain.data())};
    DATA_BLOB entropyBlob{static_cast<DWORD>(sizeof(kEntropy) - 1),
                          reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy))};
    DATA_BLOB outBlob{0, nullptr};
    const BOOL ok = CryptProtectData(&inBlob, L"OpenAMKSecret", &entropyBlob, nullptr, nullptr,
                                     CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
    if (!plain.isEmpty()) SecureZeroMemory(plain.data(), static_cast<size_t>(plain.size()));
    if (!ok) {
        if (errorOut) *errorOut = QStringLiteral("DPAPI CryptProtectData failed (error %1)").arg(GetLastError());
        return false;
    }
    const QByteArray cipher(reinterpret_cast<const char*>(outBlob.pbData),
                            static_cast<qsizetype>(outBlob.cbData));
    LocalFree(outBlob.pbData);

    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    s.beginGroup(QStringLiteral("entries"));
    s.setValue(name, QString::fromLatin1(cipher.toBase64()));
    s.endGroup();
    s.sync();
    return s.status() == QSettings::NoError;
#elif defined(Q_OS_MACOS)
    QProcess p;
    p.start(QStringLiteral("/usr/bin/security"), {QStringLiteral("-i")});
    if (p.waitForStarted(3000)) {
        const QByteArray payload = encodeMacPayload(value);
        const QByteArray cmd = QByteArray("add-generic-password -U -s \"") + kServiceName +
                               "\" -a \"" + name.toUtf8() + "\" -w \"" + payload + "\"\n";
        p.write(cmd);
        p.closeWriteChannel();
        if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
            removeFromFallbackIfPresent(name);
            QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
            QStringList names = s.value(QStringLiteral("names")).toStringList();
            if (!names.contains(name)) names.append(name);
            s.setValue(QStringLiteral("names"), names);
            s.sync();
            return true;
        }
    }
    // Fallback to user-only (0600) config file when macOS Keychain is locked or unavailable (e.g. headless CI)
    QJsonObject map = loadFallbackMap();
    map.insert(name, value);
    return saveFallbackMap(map, errorOut);
#else
    const QString tool = secretToolBin();
    if (!tool.isEmpty()) {
        QProcess p;
        p.start(tool, {QStringLiteral("store"),
                       QStringLiteral("--label=OpenAMK:%1").arg(name),
                       QStringLiteral("application"), QString::fromLatin1(kServiceName),
                       QStringLiteral("key"), name});
        if (p.waitForStarted(3000)) {
            p.write(value.toUtf8());
            p.closeWriteChannel();
            if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                removeFromFallbackIfPresent(name);
                QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
                QStringList names = s.value(QStringLiteral("names")).toStringList();
                if (!names.contains(name)) names.append(name);
                s.setValue(QStringLiteral("names"), names);
                s.sync();
                return true;
            }
        }
    }
    // Fallback to user-only (0600) config file when secret-tool is absent or keyring daemon is unavailable
    QJsonObject map = loadFallbackMap();
    map.insert(name, value);
    return saveFallbackMap(map, errorOut);
#endif
}

bool SecretsStore::remove(const QString& name) {
    if (!isValidName(name)) return false;
#if defined(Q_OS_WIN)
    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    s.beginGroup(QStringLiteral("entries"));
    const bool existed = s.contains(name);
    s.remove(name);
    s.endGroup();
    s.sync();
    return existed;
#elif defined(Q_OS_MACOS)
    QProcess p;
    p.start(QStringLiteral("/usr/bin/security"),
            {QStringLiteral("delete-generic-password"), QStringLiteral("-s"),
             QString::fromLatin1(kServiceName), QStringLiteral("-a"), name});
    const bool secRemoved = p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    QStringList names = s.value(QStringLiteral("names")).toStringList();
    const bool metaExisted = names.removeAll(name) > 0;
    s.setValue(QStringLiteral("names"), names);
    s.sync();
    QJsonObject map = loadFallbackMap();
    bool fallbackExisted = false;
    if (map.contains(name)) {
        map.remove(name);
        fallbackExisted = saveFallbackMap(map, nullptr);
    }
    return secRemoved || metaExisted || fallbackExisted;
#else
    bool toolExisted = false;
    const QString tool = secretToolBin();
    if (!tool.isEmpty()) {
        QProcess p;
        p.start(tool, {QStringLiteral("clear"), QStringLiteral("application"),
                       QString::fromLatin1(kServiceName), QStringLiteral("key"), name});
        p.waitForFinished(5000);
        QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
        QStringList names = s.value(QStringLiteral("names")).toStringList();
        toolExisted = names.removeAll(name) > 0;
        s.setValue(QStringLiteral("names"), names);
        s.sync();
    }
    QJsonObject map = loadFallbackMap();
    bool fallbackExisted = false;
    if (map.contains(name)) {
        map.remove(name);
        fallbackExisted = saveFallbackMap(map, nullptr);
    }
    return toolExisted || fallbackExisted;
#endif
}

} // namespace openamk

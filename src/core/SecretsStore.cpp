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
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace openamk {

namespace {

constexpr const char* kSettingsOrg = "OpenAMK";
constexpr const char* kSettingsApp = "OpenAMKSecrets";
constexpr const char* kServiceName = "OpenAMK";

#if defined(Q_OS_WIN)
constexpr char kEntropy[] = "OpenAMK-Secrets-v1";
constexpr const char* kVaultBlobKey = "VaultBlob";

std::optional<QByteArray> dpapiEncryptBytes(QByteArray& plain, QString* errorOut) {
    DATA_BLOB inBlob{static_cast<DWORD>(plain.size()),
                     reinterpret_cast<BYTE*>(plain.data())};
    DATA_BLOB entropyBlob{static_cast<DWORD>(sizeof(kEntropy) - 1),
                          reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy))};
    DATA_BLOB outBlob{0, nullptr};
    const BOOL ok = CryptProtectData(&inBlob, L"OpenAMKSecret", &entropyBlob, nullptr, nullptr,
                                     CRYPTPROTECT_UI_FORBIDDEN, &outBlob);
    if (!plain.isEmpty()) SecureZeroMemory(plain.data(), static_cast<size_t>(plain.size()));
    plain.clear();
    if (!ok) {
        if (errorOut) *errorOut = QStringLiteral("DPAPI CryptProtectData failed (error %1)").arg(GetLastError());
        return std::nullopt;
    }
    QByteArray cipher(reinterpret_cast<const char*>(outBlob.pbData),
                      static_cast<qsizetype>(outBlob.cbData));
    LocalFree(outBlob.pbData);
    return cipher;
}

std::optional<QByteArray> dpapiDecryptBytes(const QByteArray& cipher) {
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
    QByteArray plain(reinterpret_cast<const char*>(outBlob.pbData),
                     static_cast<qsizetype>(outBlob.cbData));
    if (outBlob.pbData) {
        SecureZeroMemory(outBlob.pbData, outBlob.cbData);
        LocalFree(outBlob.pbData);
    }
    return plain;
}

QJsonObject loadWindowsVault(QSettings& s, bool* hadLegacyOut = nullptr) {
    QJsonObject vault;
    s.beginGroup(QStringLiteral("entries"));
    const QStringList legacyKeys = s.childKeys();
    for (const QString& key : legacyKeys) {
        const QString b64 = s.value(key).toString();
        if (b64.isEmpty()) continue;
        const QByteArray cipher = QByteArray::fromBase64(b64.toLatin1());
        if (auto plain = dpapiDecryptBytes(cipher)) {
            vault.insert(key, QString::fromUtf8(*plain));
            if (!plain->isEmpty()) SecureZeroMemory(plain->data(), static_cast<size_t>(plain->size()));
            if (hadLegacyOut) *hadLegacyOut = true;
        }
    }
    s.endGroup();

    const QByteArray blob = s.value(QString::fromLatin1(kVaultBlobKey)).toByteArray();
    if (!blob.isEmpty()) {
        if (auto plain = dpapiDecryptBytes(blob)) {
            const QJsonDocument doc = QJsonDocument::fromJson(*plain);
            if (!plain->isEmpty()) SecureZeroMemory(plain->data(), static_cast<size_t>(plain->size()));
            if (doc.isObject()) {
                const QJsonObject obj = doc.object();
                for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
                    vault.insert(it.key(), it.value().toString());
                }
            }
        }
    }
    return vault;
}

bool saveWindowsVault(QSettings& s, const QJsonObject& vault, QString* errorOut) {
    if (vault.isEmpty()) {
        s.remove(QString::fromLatin1(kVaultBlobKey));
        s.remove(QStringLiteral("entries"));
        s.sync();
        if (s.status() != QSettings::NoError) {
            if (errorOut) *errorOut = QStringLiteral("Failed to update Windows secrets vault");
            return false;
        }
        return true;
    }
    QByteArray plain = QJsonDocument(vault).toJson(QJsonDocument::Compact);
    const auto cipher = dpapiEncryptBytes(plain, errorOut);
    if (!cipher) return false;
    s.setValue(QString::fromLatin1(kVaultBlobKey), *cipher);
    s.remove(QStringLiteral("entries"));
    s.sync();
    if (s.status() != QSettings::NoError) {
        if (errorOut) *errorOut = QStringLiteral("Failed to persist Windows secrets vault");
        return false;
    }
    return true;
}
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
    const auto ownerDirPerms = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
    if (!QFile::setPermissions(dir, ownerDirPerms)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot secure secrets directory permissions");
        return false;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    const auto ownerFilePerms = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
    bool permOk = false;
    if (f.handle() >= 0 && ::fchmod(f.handle(), S_IRUSR | S_IWUSR) == 0) {
        permOk = true;
    }
    if (!permOk) {
        permOk = f.setPermissions(ownerFilePerms);
    }
    if (!permOk) {
        f.cancelWriting();
        if (errorOut) *errorOut = QStringLiteral("Cannot secure secrets file permissions");
        return false;
    }
    const QByteArray bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    if (f.write(bytes) != bytes.size() || !f.commit()) {
        if (errorOut) *errorOut = f.errorString();
        return false;
    }
    QFile::setPermissions(path, ownerFilePerms);
    const auto nonOwnerMask = QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup |
                              QFileDevice::ReadOther | QFileDevice::WriteOther | QFileDevice::ExeOther;
    if ((QFile::permissions(path) & nonOwnerMask) != 0) {
        if (errorOut) *errorOut = QStringLiteral("Secrets file permissions are too permissive");
        return false;
    }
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

QString macSecurityBin() {
    if (QFileInfo(QStringLiteral("/usr/bin/security")).isExecutable()) {
        return QStringLiteral("/usr/bin/security");
    }
    return QStandardPaths::findExecutable(QStringLiteral("security"));
}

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

void secureZeroMemory(void* ptr, size_t bytes) {
    if (!ptr || bytes == 0) return;
#if defined(Q_OS_WIN)
    SecureZeroMemory(ptr, bytes);
#else
    volatile unsigned char* vp = static_cast<volatile unsigned char*>(ptr);
    for (size_t i = 0; i < bytes; ++i) vp[i] = 0;
#endif
}

bool SecretsStore::isValidName(const QString& name) {
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_.-]{1,64}$"));
    return re.match(name).hasMatch();
}

QStringList SecretsStore::listNames() {
#if defined(Q_OS_WIN)
    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    bool hadLegacy = false;
    const QJsonObject vault = loadWindowsVault(s, &hadLegacy);
    if (hadLegacy) {
        saveWindowsVault(s, vault, nullptr);
    }
    QStringList names = vault.keys();
    names.sort(Qt::CaseInsensitive);
    return names;
#elif defined(Q_OS_MACOS)
    QStringList names = loadFallbackMap().keys();
    if (!macSecurityBin().isEmpty()) {
        QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
        names.append(s.value(QStringLiteral("names")).toStringList());
    }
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
    bool hadLegacy = false;
    const QJsonObject vault = loadWindowsVault(s, &hadLegacy);
    if (hadLegacy) {
        saveWindowsVault(s, vault, nullptr);
    }
    if (!vault.contains(name)) return std::nullopt;
    return vault.value(name).toString();
#elif defined(Q_OS_MACOS)
    const QString tool = macSecurityBin();
    if (!tool.isEmpty()) {
        QProcess p;
        p.start(tool,
                {QStringLiteral("find-generic-password"), QStringLiteral("-s"),
                 QString::fromLatin1(kServiceName), QStringLiteral("-a"), name, QStringLiteral("-w")});
        if (p.waitForFinished(5000)) {
            if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                return decodeMacPayload(p.readAllStandardOutput());
            }
        } else {
            p.kill();
            p.waitForFinished(1000);
        }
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
        if (p.waitForFinished(5000)) {
            if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
                return QString::fromUtf8(p.readAllStandardOutput());
            }
        } else {
            p.kill();
            p.waitForFinished(1000);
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
    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    QJsonObject vault = loadWindowsVault(s);
    vault.insert(name, value);
    return saveWindowsVault(s, vault, errorOut);
#elif defined(Q_OS_MACOS)
    const QString tool = macSecurityBin();
    if (!tool.isEmpty()) {
        QProcess p;
        p.start(tool, {QStringLiteral("-i")});
        if (!p.waitForStarted(3000)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to start macOS Keychain tool: %1").arg(p.errorString());
            return false;
        }
        const QByteArray payload = encodeMacPayload(value);
        const QByteArray cmd = QByteArray("add-generic-password -U -s \"") + kServiceName +
                               "\" -a \"" + name.toUtf8() + "\" -w \"" + payload + "\"\n";
        p.write(cmd);
        p.closeWriteChannel();
        if (!p.waitForFinished(5000)) {
            p.kill();
            p.waitForFinished(1000);
            if (errorOut) *errorOut = QStringLiteral("macOS Keychain operation timed out");
            return false;
        }
        if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
            const QString stderrText = QString::fromUtf8(p.readAllStandardError()).trimmed();
            if (errorOut) {
                *errorOut = stderrText.isEmpty()
                    ? QStringLiteral("macOS Keychain rejected secret (exit code %1)").arg(p.exitCode())
                    : QStringLiteral("macOS Keychain error: %1").arg(stderrText);
            }
            return false;
        }
        removeFromFallbackIfPresent(name);
        QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
        QStringList names = s.value(QStringLiteral("names")).toStringList();
        if (!names.contains(name)) names.append(name);
        s.setValue(QStringLiteral("names"), names);
        s.sync();
        return true;
    }
    // Only use 0600 fallback file when no keyring tool executable is available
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
        if (!p.waitForStarted(3000)) {
            if (errorOut) *errorOut = QStringLiteral("Failed to start secret-tool: %1").arg(p.errorString());
            return false;
        }
        p.write(value.toUtf8());
        p.closeWriteChannel();
        if (!p.waitForFinished(5000)) {
            p.kill();
            p.waitForFinished(1000);
            if (errorOut) *errorOut = QStringLiteral("secret-tool store timed out");
            return false;
        }
        if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
            const QString stderrText = QString::fromUtf8(p.readAllStandardError()).trimmed();
            if (errorOut) {
                *errorOut = stderrText.isEmpty()
                    ? QStringLiteral("secret-tool store failed (exit code %1)").arg(p.exitCode())
                    : QStringLiteral("secret-tool store failed: %1").arg(stderrText);
            }
            return false;
        }
        removeFromFallbackIfPresent(name);
        QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
        QStringList names = s.value(QStringLiteral("names")).toStringList();
        if (!names.contains(name)) names.append(name);
        s.setValue(QStringLiteral("names"), names);
        s.sync();
        return true;
    }
    // Only use 0600 fallback file when no keyring tool executable is available
    QJsonObject map = loadFallbackMap();
    map.insert(name, value);
    return saveFallbackMap(map, errorOut);
#endif
}

bool SecretsStore::remove(const QString& name) {
    if (!isValidName(name)) return false;
#if defined(Q_OS_WIN)
    QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
    bool hadLegacy = false;
    QJsonObject vault = loadWindowsVault(s, &hadLegacy);
    const bool existed = vault.contains(name);
    if (!existed) {
        if (hadLegacy) saveWindowsVault(s, vault, nullptr);
        return false;
    }
    vault.remove(name);
    return saveWindowsVault(s, vault, nullptr);
#elif defined(Q_OS_MACOS)
    bool secRemoved = false;
    bool metaExisted = false;
    const QString tool = macSecurityBin();
    if (!tool.isEmpty()) {
        QProcess p;
        p.start(tool,
                {QStringLiteral("delete-generic-password"), QStringLiteral("-s"),
                 QString::fromLatin1(kServiceName), QStringLiteral("-a"), name});
        const bool finished = p.waitForFinished(5000);
        if (!finished) {
            p.kill();
            p.waitForFinished(1000);
        } else if (p.exitStatus() == QProcess::NormalExit && (p.exitCode() == 0 || p.exitCode() == 44)) {
            secRemoved = (p.exitCode() == 0);
            QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
            QStringList names = s.value(QStringLiteral("names")).toStringList();
            metaExisted = names.removeAll(name) > 0;
            s.setValue(QStringLiteral("names"), names);
            s.sync();
        }
    }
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
        const bool finished = p.waitForFinished(5000);
        if (!finished) {
            p.kill();
            p.waitForFinished(1000);
        } else if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
            QSettings s(QString::fromLatin1(kSettingsOrg), QString::fromLatin1(kSettingsApp));
            QStringList names = s.value(QStringLiteral("names")).toStringList();
            toolExisted = names.removeAll(name) > 0;
            s.setValue(QStringLiteral("names"), names);
            s.sync();
        }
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

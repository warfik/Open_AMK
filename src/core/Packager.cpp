#include "core/Packager.hpp"
#include "core/ScriptIO.hpp"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <cstring>

namespace openamk {

namespace {

constexpr quint64 maxBundleSize = 192 * 1024 * 1024;
constexpr quint64 maxCompressedSize = maxBundleSize + 1024 * 1024;

QByteArray serializeBundle(const Script& script, const PlayOptions& options) {
    QJsonObject optsObj;
    optsObj.insert(QStringLiteral("repeatCount"), options.repeatCount);
    optsObj.insert(QStringLiteral("repeatMinutes"), options.repeatMinutes);
    optsObj.insert(QStringLiteral("repeatSeconds"), options.repeatSeconds);
    optsObj.insert(QStringLiteral("speedPercent"), options.speedPercent);
    optsObj.insert(QStringLiteral("backgroundMode"), options.backgroundMode);
    optsObj.insert(QStringLiteral("stopOnError"), options.stopOnError);
    optsObj.insert(QStringLiteral("moveCursorTopLeftOnSearch"), options.moveCursorTopLeftOnSearch);
    optsObj.insert(QStringLiteral("showStatusWindow"), options.showStatusWindow);
    optsObj.insert(QStringLiteral("logExecution"), options.logExecution);
    optsObj.insert(QStringLiteral("defaultDelayMs"), options.defaultDelayMs);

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
    out.playOptions.repeatCount = optsObj.value(QStringLiteral("repeatCount")).toInt(1);
    out.playOptions.repeatMinutes = optsObj.value(QStringLiteral("repeatMinutes")).toInt(0);
    out.playOptions.repeatSeconds = optsObj.value(QStringLiteral("repeatSeconds")).toInt(0);
    out.playOptions.speedPercent = optsObj.value(QStringLiteral("speedPercent")).toInt(100);
    out.playOptions.backgroundMode = optsObj.value(QStringLiteral("backgroundMode")).toBool(false);
    out.playOptions.stopOnError = optsObj.value(QStringLiteral("stopOnError")).toBool(true);
    out.playOptions.moveCursorTopLeftOnSearch = optsObj.value(QStringLiteral("moveCursorTopLeftOnSearch")).toBool(true);
    out.playOptions.showStatusWindow = optsObj.value(QStringLiteral("showStatusWindow")).toBool(true);
    out.playOptions.logExecution = optsObj.value(QStringLiteral("logExecution")).toBool(true);
    out.playOptions.defaultDelayMs = optsObj.value(QStringLiteral("defaultDelayMs")).toInt(out.playOptions.defaultDelayMs);
    return true;
}

} // namespace

bool Packager::compileToExe(const QString& runnerExePath,
                            const Script& script,
                            const PlayOptions& options,
                            const QString& outputExePath,
                            QString* errorOut) {
    if (outputExePath.endsWith(QStringLiteral(".app"), Qt::CaseInsensitive)) {
        return compileToMacAppBundle(runnerExePath, script, options, outputExePath, errorOut);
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

    quint64 compSizeLE = qToLittleEndian(static_cast<quint64>(compressed.size()));
    quint64 rawSizeLE = qToLittleEndian(static_cast<quint64>(rawBundle.size()));

    QSaveFile outFile(outputExePath);
    if (compressed.isEmpty() || !outFile.open(QIODevice::WriteOnly) ||
        outFile.write(stubBytes.constData(), baseSize) != baseSize ||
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
    return true;
}

bool Packager::compileToMacAppBundle(const QString& runnerExePath,
                                     const Script& script,
                                     const PlayOptions& options,
                                     const QString& outputAppPath,
                                     QString* errorOut) {
    if (script.actions.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Script is empty.");
        return false;
    }
    QFile stubFile(runnerExePath);
    if (!stubFile.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("Cannot open runner stub: %1").arg(stubFile.errorString());
        return false;
    }
    const QByteArray stubBytes = stubFile.readAll();
    stubFile.close();
    if (stubBytes.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Runner stub is empty.");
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

    const QFileInfo appInfo(outputAppPath);
    const QString bundleName = appInfo.completeBaseName().isEmpty()
                                   ? QStringLiteral("OpenAMKScript")
                                   : appInfo.completeBaseName();
    const QString macosDir = outputAppPath + QStringLiteral("/Contents/MacOS");
    const QString resDir = outputAppPath + QStringLiteral("/Contents/Resources");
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
        if (prevComp < quint64(stubBytes.size() - kTrailerSize))
            baseSize = stubBytes.size() - kTrailerSize - qint64(prevComp);
    }

    const QString binPath = macosDir + QLatin1Char('/') + bundleName;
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

    // Write Info.plist with Accessibility & Screen Capture usage descriptions and Retina flag
    const QString plist = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<dict>\n"
        "  <key>CFBundleName</key><string>%1</string>\n"
        "  <key>CFBundleDisplayName</key><string>%1</string>\n"
        "  <key>CFBundleIdentifier</key><string>org.openamk.script.%1</string>\n"
        "  <key>CFBundleVersion</key><string>" OPENAMK_VERSION "</string>\n"
        "  <key>CFBundleShortVersionString</key><string>" OPENAMK_VERSION "</string>\n"
        "  <key>CFBundlePackageType</key><string>APPL</string>\n"
        "  <key>CFBundleExecutable</key><string>%1</string>\n"
        "  <key>NSHighResolutionCapable</key><true/>\n"
        "  <key>NSAppleEventsUsageDescription</key><string>OpenAMK needs Accessibility access to replay mouse and keyboard actions.</string>\n"
        "  <key>NSScreenCaptureUsageDescription</key><string>OpenAMK needs Screen Recording access to find template images on screen.</string>\n"
        "</dict>\n"
        "</plist>\n").arg(bundleName.toHtmlEscaped());

    QSaveFile plistOut(outputAppPath + QStringLiteral("/Contents/Info.plist"));
    const QByteArray plistUtf8 = plist.toUtf8();
    if (!plistOut.open(QIODevice::WriteOnly) || plistOut.write(plistUtf8) != plistUtf8.size() || !plistOut.commit()) {
        if (errorOut) *errorOut = QStringLiteral("Cannot write Info.plist.");
        return false;
    }
    return true;
}

bool Packager::hasEmbeddedPayload(const QString& exePath) {
    QFile file(exePath);
    if (!file.open(QIODevice::ReadOnly)) return false;
    if (file.size() < kTrailerSize) return false;
    file.seek(file.size() - 8);
    return file.read(8) == QByteArray(kMagic, 8);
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

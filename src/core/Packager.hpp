#pragma once

#include "core/Types.hpp"
#include <QString>
#include <optional>

namespace openamk {

struct CompileMetadata {
    QString iconPath;
    QString copyright;
};

struct PackagedPayload {
    Script script;
    PlayOptions playOptions;
};

// Self-extracting runner appender (Windows PE / Linux ELF) & macOS .app bundle packager:
//   [runner binary or "OAMKRES1"][zlib-compressed JSON bundle][uint64 compSize LE][uint64 rawSize LE]["OAMKPK01"]
class Packager {
public:
    static constexpr const char* kMagic = "OAMKPK01";
    static constexpr qint64 kTrailerSize = 24; // 8 + 8 + 8 bytes

    // If outputExePath ends with ".app", creates a macOS .app bundle keeping the
    // Mach-O binary unmodified (preserving code signatures on Apple Silicon).
    static bool compileToExe(const QString& runnerExePath,
                             const Script& script,
                             const PlayOptions& options,
                             const QString& outputExePath,
                             QString* errorOut = nullptr,
                             const CompileMetadata& metadata = {});

    static bool compileToMacAppBundle(const QString& runnerExePath,
                                      const Script& script,
                                      const PlayOptions& options,
                                      const QString& outputAppPath,
                                      QString* errorOut = nullptr,
                                      const CompileMetadata& metadata = {});

    static std::optional<PackagedPayload> extractFromFile(const QString& exeOrResourcePath,
                                                          QString* errorOut = nullptr);

    // Checks macOS Contents/Resources/embedded.oamkpkg first, then exePath trailer
    static std::optional<PackagedPayload> extractForExecutable(const QString& exePath,
                                                               QString* errorOut = nullptr);

    static bool hasEmbeddedPayload(const QString& exePath);
};

} // namespace openamk

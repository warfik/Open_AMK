#include "core/Engine.hpp"
#include "core/Packager.hpp"
#include "core/PlatformDryRun.hpp"
#include "core/ScriptIO.hpp"
#include <QFile>

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QProcess>
#include <QTimer>
#include <csignal>
#include <cstring>
#include <memory>
#include <iostream>
#include <string>
#if defined(Q_OS_WIN)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {
volatile std::sig_atomic_t interrupted = 0;
void interrupt(int sig) { interrupted = sig ? sig : 1; }

bool stdinIsInteractive() {
#if defined(Q_OS_WIN)
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

bool executeOsShutdown() {
#if defined(Q_OS_WIN)
    return QProcess::startDetached(QStringLiteral("shutdown"), {QStringLiteral("/s"), QStringLiteral("/t"), QStringLiteral("0")});
#elif defined(Q_OS_MACOS)
    return QProcess::startDetached(QStringLiteral("osascript"),
                                   {QStringLiteral("-e"), QStringLiteral("tell application \"System Events\" to shut down")});
#else
    return QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")}) ||
           QProcess::startDetached(QStringLiteral("shutdown"), {QStringLiteral("-h"), QStringLiteral("now")});
#endif
}

// Each capture consumes one full frame, including the two samples used for
// motion detection. Never read the desktop or reuse the last frame on EOF.
class FrameSequence final : public openamk::IScreenCapturer {
    QVector<QImage> frames;
    qsizetype next = 0;
public:
    bool load(const QStringList& paths) {
        qint64 budget = 512LL*1024*1024;
        for (const auto& path : paths) {
            QImageReader reader(path);
            const auto size = reader.size();
            if (size.isEmpty() || (!frames.isEmpty() && size != frames.first().size()) ||
                qint64(size.width())*size.height() > budget/4) return false;
            auto image = reader.read();
            if (image.isNull() || image.size() != size || image.sizeInBytes() > budget) return false;
            budget -= image.sizeInBytes();
            frames.append(std::move(image));
        }
        return !frames.isEmpty();
    }
    QRect virtualScreenGeometry() const override { return frames.first().rect(); }
    double devicePixelRatio() const override { return 1.; }
    QImage capture(const QRect& rect) override {
        if (next >= frames.size()) return {};
        const auto& image = frames.at(next++);
        if (rect.isEmpty()) return image;
        const auto area=rect.intersected(image.rect());
        return area.isEmpty() ? QImage{} : image.copy(area);
    }
};
}

int main(int argc, char* argv[]) {
    // Stay display-independent in simulation (including headless CI). Native clipboard
    // and screen APIs need QGuiApplication in live mode when a display is present.
    bool cliLive = false;
    bool cliDry = false;
    bool hasPositional = false;
    bool afterDash = false;
    for (int i = 1; i < argc; ++i) {
        if (!afterDash && std::strcmp(argv[i], "--") == 0) { afterDash = true; continue; }
        if (!afterDash && std::strcmp(argv[i], "--live") == 0) { cliLive = true; continue; }
        if (!afterDash && (std::strcmp(argv[i], "--dry-run") == 0 ||
                           std::strcmp(argv[i], "-h") == 0 ||
                           std::strcmp(argv[i], "--help") == 0 ||
                           std::strcmp(argv[i], "--help-all") == 0 ||
                           std::strcmp(argv[i], "-v") == 0 ||
                           std::strcmp(argv[i], "--version") == 0)) { cliDry = true; continue; }
        if (!afterDash && (std::strcmp(argv[i], "--frame") == 0 || std::strcmp(argv[i], "--convert") == 0)) {
            cliDry = true;
            ++i;
            continue;
        }
        if (!afterDash && (std::strncmp(argv[i], "--frame=", 8) == 0 || std::strncmp(argv[i], "--convert=", 10) == 0)) {
            cliDry = true;
            continue;
        }
        if (!afterDash && (std::strcmp(argv[i], "--repeat") == 0 ||
                           std::strcmp(argv[i], "--speed") == 0 ||
                           std::strcmp(argv[i], "--argument") == 0)) { ++i; continue; }
        if (!afterDash && argv[i][0] == '-') continue;
        hasPositional = true;
    }
    // Compiled standalone executables (no positional .oamk arg) run LIVE by default
    // unless --dry-run is explicitly specified; external CLI scripts default to dry-run.
    const bool defaultLive = !hasPositional && !cliDry;
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    const bool hasDisplay = (qEnvironmentVariableIsSet("DISPLAY") && !qEnvironmentVariable("DISPLAY").trimmed().isEmpty()) ||
                            (qEnvironmentVariableIsSet("WAYLAND_DISPLAY") && !qEnvironmentVariable("WAYLAND_DISPLAY").trimmed().isEmpty()) ||
                            (qEnvironmentVariableIsSet("QT_QPA_PLATFORM") && !qEnvironmentVariable("QT_QPA_PLATFORM").trimmed().isEmpty());
#else
    const bool hasDisplay = true;
#endif
    const bool wantGui = (cliLive || defaultLive) && hasDisplay;
    std::unique_ptr<QCoreApplication> instance;
    if (wantGui) instance = std::make_unique<QGuiApplication>(argc, argv);
    else instance = std::make_unique<QCoreApplication>(argc, argv);
    auto& app = *instance;
    app.setApplicationName(QStringLiteral("OpenAMKRunner"));
    app.setApplicationVersion(QStringLiteral(OPENAMK_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("OpenAMK Headless Script Runner"));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption dryRunOpt(QStringLiteral("dry-run"), QStringLiteral("Simulate script actions (default)."));
    QCommandLineOption frameOpt(QStringLiteral("frame"), QStringLiteral("Simulate screen captures from images in order. Repeat for each frame. Implies --dry-run."), QStringLiteral("image"));
    QCommandLineOption liveOpt(QStringLiteral("live"), QStringLiteral("Run trusted script with real OS effects. Stop with Ctrl+C."));
    QCommandLineOption verboseOpt(QStringLiteral("verbose"), QStringLiteral("Print step-by-step execution log."));
    QCommandLineOption repeatOpt(QStringLiteral("repeat"), QStringLiteral("Override repeat count (0 = infinite)."), QStringLiteral("count"));
    QCommandLineOption speedOpt(QStringLiteral("speed"), QStringLiteral("Override playback speed percentage."), QStringLiteral("percent"));
    QCommandLineOption convertOpt("convert","Save a new .oamk or AMK 109 .amk copy without executing the input.","output");
    QCommandLineOption argOpt("argument","Text returned by GetScriptArgument.","value");
    parser.addOption(argOpt);
    parser.addOption(convertOpt);
    parser.addOption(dryRunOpt);
    parser.addOption(frameOpt);
    parser.addOption(liveOpt);
    parser.addOption(verboseOpt);
    parser.addOption(repeatOpt);
    parser.addOption(speedOpt);
    parser.addPositionalArgument(QStringLiteral("script"), QStringLiteral("Optional path to .oamk script file."),
                                 QStringLiteral("[script.oamk]"));
    parser.process(app);

    openamk::Script script;
    openamk::PlayOptions options;
    QString err;
    bool loaded = false;

    const QStringList posArgs = parser.positionalArguments();
    if(parser.isSet(convertOpt)){
        const auto dest=parser.value(convertOpt);
        if(posArgs.size()!=1 || parser.isSet(liveOpt) || (!dest.endsWith(".oamk",Qt::CaseInsensitive) && !dest.endsWith(".amk",Qt::CaseInsensitive))
            || QFile::exists(dest) || !openamk::ScriptIO::loadFromFile(posArgs.first(),script,&err)
            || !openamk::ScriptIO::saveToFile(dest,script,&err)){
            std::cerr<<"Conversion requires a readable input and a new .oamk or .amk path. "<<err.toStdString()<<std::endl;
            return 2;
        }
        return 0;
    }
    if (parser.isSet(liveOpt) && parser.isSet(frameOpt)) {
        std::cerr << "--frame cannot be used with --live." << std::endl;
        return 2;
    }
    if ((parser.isSet(liveOpt) && parser.isSet(dryRunOpt)) || posArgs.size() > 1) {
        parser.showHelp(2);
    }
    if (!posArgs.isEmpty()) {
        if (!openamk::ScriptIO::loadFromFile(posArgs.first(), script, &err)) {
            std::cerr << "Failed to load script: " << err.toStdString() << std::endl;
            return 2;
        }
        if (script.hasPlayOptions) options = script.playOptions;
        loaded = true;
    } else if (auto payload = openamk::Packager::extractForExecutable(QCoreApplication::applicationFilePath(), &err)) {
        script = std::move(payload->script);
        options = payload->playOptions;
        loaded = true;
    }

    if (!loaded) {
        std::cerr << (err.isEmpty() ? "No script argument provided and no embedded payload found." : err.toStdString()) << std::endl;
        return 1;
    }

    if (parser.isSet(repeatOpt)) {
        bool ok = false;
        options.repeatCount = parser.value(repeatOpt).toInt(&ok);
        if (!ok || options.repeatCount < 0) {
            std::cerr << "Invalid --repeat count (expected a nonnegative integer)." << std::endl;
            return 2;
        }
        options.repeatSeconds = 0;
        options.repeatMinutes = 0;
        options.repeatMode = (options.repeatCount == 1) ? 0 : 1;
    }
    if (parser.isSet(speedOpt)) {
        bool ok = false;
        options.speedPercent = parser.value(speedOpt).toInt(&ok);
        if (!ok || options.speedPercent < 10 || options.speedPercent > 1000) {
            std::cerr << "Invalid --speed (expected 10 to 1000)." << std::endl;
            return 2;
        }
    }
    options.logExecution = parser.isSet(verboseOpt);

    const bool embeddedMode = posArgs.isEmpty();
    const bool dryRun = parser.isSet(dryRunOpt) || parser.isSet(frameOpt) || (!embeddedMode && !parser.isSet(liveOpt));
    if (!dryRun && !hasDisplay) {
        std::cerr << "Live playback requires an active graphical display (DISPLAY or WAYLAND_DISPLAY). "
                     "Pass --dry-run to simulate in headless environments." << std::endl;
        return 2;
    }
    std::cout << (dryRun ? "Dry run. To run a trusted script with real effects use --live."
                         : "Live playback. Stop with Ctrl+C.") << std::endl;
    openamk::PlatformBackend platform = dryRun ? openamk::createDryRunPlatform() : openamk::createNativePlatform();
    if (!dryRun && platform.ensurePermissions) {
        QString diag;
        if (!platform.ensurePermissions(false, &diag) && !diag.isEmpty()) {
            std::cerr << "Permission warning: " << diag.toStdString() << std::endl;
        }
    }
    if (parser.isSet(frameOpt)) {
        auto sequence = std::make_shared<FrameSequence>();
        if (!sequence->load(parser.values(frameOpt))) {
            std::cerr << "Invalid --frame sequence. Use readable images of equal size, up to 512 MiB decoded." << std::endl;
            return 2;
        }
        platform.screen = sequence;
    }

    openamk::ScriptEngine engine(platform);
    engine.setScriptArgument(parser.value(argOpt));
    if (!posArgs.isEmpty()) {
        engine.setBaseDirectory(QFileInfo(posArgs.first()).absolutePath());
    } else {
        engine.setBaseDirectory(QCoreApplication::applicationDirPath());
    }
    QObject::connect(&engine, &openamk::ScriptEngine::logMessage, [](const QString& msg) {
        std::cout << msg.toStdString() << std::endl;
    });

    QObject::connect(&engine, &openamk::ScriptEngine::beepRequested, [] {
        std::cerr << '\a' << std::flush;
    });
    QObject::connect(&engine, &openamk::ScriptEngine::notificationRequested, [](const QString& title, const QString& msg) {
        std::cout << "[NOTIFICATION] " << title.toStdString() << ": " << msg.toStdString() << std::endl;
    });
    engine.setMessageHandler([](const QString& text,int) { std::cout << text.toStdString() << std::endl; });
    engine.setInputHandler([](QString prompt, QString defaultValue) -> std::optional<QString> {
        if (!stdinIsInteractive()) return defaultValue;
        std::cout << prompt.toStdString();
        if (!defaultValue.isEmpty()) std::cout << " [" << defaultValue.toStdString() << "]";
        std::cout << ": " << std::flush;
        std::string line;
        if (!std::getline(std::cin, line)) return defaultValue;
        const QString typed = QString::fromLocal8Bit(line.c_str(), static_cast<qsizetype>(line.size()));
        return typed.isEmpty() ? defaultValue : typed;
    });
    engine.setFormHandler([](const QVariantMap& spec, const openamk::FormDispatch&) -> std::optional<QVariantMap> {
        if (spec.value(QStringLiteral("messageBox")).toBool()) {
            std::cout << spec.value(QStringLiteral("title")).toString().toStdString() << ": "
                      << spec.value(QStringLiteral("text")).toString().toStdString() << std::endl;
            return QVariantMap{{QStringLiteral("button"), QStringLiteral("1")}};
        }
        const QString kind = spec.value(QStringLiteral("dialogKind")).toString();
        if (kind == QLatin1String("confirm")) {
            if (!stdinIsInteractive()) return QVariantMap{{QStringLiteral("value"), QStringLiteral("1")}};
            std::cout << spec.value(QStringLiteral("prompt")).toString().toStdString() << " [Y/n]: " << std::flush;
            std::string line;
            if (!std::getline(std::cin, line)) return QVariantMap{{QStringLiteral("value"), QStringLiteral("1")}};
            const QString ans = QString::fromLocal8Bit(line.c_str(), static_cast<qsizetype>(line.size())).trimmed().toLower();
            const bool yes = ans.isEmpty() || ans == QLatin1String("y") || ans == QLatin1String("yes") || ans == QLatin1String("1");
            return QVariantMap{{QStringLiteral("value"), yes ? QStringLiteral("1") : QStringLiteral("0")}};
        }
        if (kind == QLatin1String("input") || kind == QLatin1String("multiline") ||
            kind == QLatin1String("number") || kind == QLatin1String("select")) {
            QString defVal = spec.value(QStringLiteral("value")).toString();
            if (kind == QLatin1String("select") && defVal.isEmpty()) {
                const QStringList items = spec.value(QStringLiteral("items")).toStringList();
                if (!items.isEmpty()) defVal = items.first();
            }
            if (!stdinIsInteractive()) {
                return QVariantMap{{QStringLiteral("accepted"), true}, {QStringLiteral("value"), defVal}};
            }
            std::cout << spec.value(QStringLiteral("prompt")).toString().toStdString();
            if (!defVal.isEmpty()) std::cout << " [" << defVal.toStdString() << "]";
            std::cout << ": " << std::flush;
            std::string line;
            if (!std::getline(std::cin, line)) {
                return QVariantMap{{QStringLiteral("accepted"), true}, {QStringLiteral("value"), defVal}};
            }
            const QString typed = QString::fromLocal8Bit(line.c_str(), static_cast<qsizetype>(line.size()));
            return QVariantMap{{QStringLiteral("accepted"), true}, {QStringLiteral("value"), typed.isEmpty() ? defVal : typed}};
        }
        // Custom modal form fallback: return default edit values and first button.
        QVariantMap fields;
        QString selected;
        for (const auto& item : spec.value(QStringLiteral("controls")).toList()) {
            const QVariantMap c = item.toMap();
            if (c.value(QStringLiteral("type")).toString() == QLatin1String("CreateEdit")) {
                fields.insert(c.value(QStringLiteral("var")).toString(), c.value(QStringLiteral("value")));
            }
            if (c.value(QStringLiteral("type")).toString() == QLatin1String("CreateButton") && selected.isEmpty()) {
                selected = c.value(QStringLiteral("id")).toString();
            }
        }
        return QVariantMap{{QStringLiteral("button"), selected.isEmpty() ? QStringLiteral("OK") : selected},
                           {QStringLiteral("fields"), fields}};
    });
    std::signal(SIGINT, interrupt);
    std::signal(SIGTERM, interrupt);
    QTimer watchdog;
    QObject::connect(&watchdog, &QTimer::timeout, [&] {
        if (interrupted) engine.stop();
    });
    watchdog.start(20);

    const auto result = engine.executeSync(script, options);
    if (interrupted) return 128 + static_cast<int>(interrupted);
    if (!result.success) {
        std::cerr << "Execution failed: " << result.errorMessage.toStdString() << std::endl;
        return 3;
    }
    const char* status = engine.state() == openamk::EngineState::Stopped ? "Stopped" : "Completed";
    std::cout << status << ". Steps executed: " << result.stepsExecuted << std::endl;
    if (!result.errorMessage.isEmpty())
        std::cerr << "Last ignored error: " << result.errorMessage.toStdString() << std::endl;
    if (options.shutdownAfter && !dryRun && engine.state() == openamk::EngineState::Completed) {
        if (!executeOsShutdown()) {
            std::cerr << "Failed to invoke system shutdown." << std::endl;
        }
    }
    return 0;
}

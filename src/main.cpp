#include "gui/MainWindow.hpp"
#include "gui/Icons.hpp"
#include "core/Localization.hpp"
#include "core/Tools.hpp"
#include <QApplication>
#include <QCommandLineParser>
#include <QTranslator>
#include <QLibraryInfo>
#include <QDir>
#include <QTimer>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("OpenAMK");
    app.setOrganizationName("OpenAMK");
    app.setApplicationVersion(QStringLiteral(OPENAMK_VERSION));
    QCommandLineParser args;
    args.addHelpOption();
    args.addVersionOption();
    args.addOption({"lang", "Interface language (system, en, ru, de, fr, es, it, hi, ja, zh)", "language"});
    args.addOption({"screenshot", "Render main window to PNG and exit", "png"});
    args.addOption({"minimized", "Start minimized (or in system tray if enabled)"});
    args.addPositionalArgument("file", "Open a script without executing it", "[file.oamk]");
    args.process(app);
    using namespace openamk;
    applyTheme(AppSettingsStore::load().theme);
    auto& local = Localization::instance();
    if (args.isSet("lang")) local.applyCliOverride(args.value("lang"));
    auto* ui = new QTranslator(&app);
    auto translate = [&app, &local, ui]{
        app.removeTranslator(ui);
        const auto code = languageCode(local.currentLanguage());
        const auto qtCode = (code == QStringLiteral("zh")) ? QStringLiteral("zh_CN") : code;
        const auto base = "qtbase_" + qtCode;
        const auto path = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
        if (ui->load(base, app.applicationDirPath()+"/translations") ||
            ui->load(base, path) || ui->load("qt_" + qtCode, path) ||
            ui->load("qtbase_" + code, path) || ui->load("qt_" + code, path)) app.installTranslator(ui);
    };
    QObject::connect(&local,&Localization::languageChanged,&app,translate);
    translate();
    MainWindow editor(args.positionalArguments().value(0),args.isSet("screenshot"));
    if (editor.property("renderError").toBool()) return 2;
    if (args.isSet("minimized") && !args.isSet("screenshot")) {
        editor.startMinimized();
    } else {
        editor.show();
    }
    if (args.isSet("screenshot")) {
        QTimer::singleShot(120, &editor, [&] {
            app.exit(editor.grab().save(args.value("screenshot"), "PNG") ? 0 : 3);
        });
    }
    return app.exec();
}

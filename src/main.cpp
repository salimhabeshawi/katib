#include "mainwindow.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QLoggingCategory>
#include <QStyleFactory>
#include <QTimer>

// Desktops name their input method in QT_IM_MODULE, often "fcitx". This program cannot
// load that plugin, and Qt would then ignore the input method: typing Arabic through it
// would give Latin letters. The same input method is also reachable through Wayland
// itself, or through IBus, which fcitx answers to as well.
static void chooseInputMethod()
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    QByteArrayList wanted = qgetenv("QT_IM_MODULES").split(';');
    wanted.removeAll(QByteArray());
    if (wanted.isEmpty() && !qEnvironmentVariableIsEmpty("QT_IM_MODULE"))
        wanted << qgetenv("QT_IM_MODULE");
    if (wanted.isEmpty())
        return; // Qt's own choice is right
    // Without this, IBus is only used when its own daemon is installed.
    if (!wanted.contains("ibus") && !qEnvironmentVariableIsSet("IBUS_USE_PORTAL"))
        qputenv("IBUS_USE_PORTAL", "1");
    for (const char *fallback : { "wayland", "ibus" })
        if (!wanted.contains(fallback))
            wanted << fallback;
    qputenv("QT_IM_MODULES", wanted.join(';'));
#endif
}

int main(int argc, char **argv)
{
    QElapsedTimer clock;
    clock.start();
    chooseInputMethod();
    QApplication app(argc, argv);
    // Both names match Katib 0.1, so its settings are found.
    // Desktops do not know a program that is not installed, as from an AppImage. That is fine.
    QLoggingCategory::setFilterRules(QStringLiteral("qt.qpa.services.warning=false"));
    app.setApplicationName(QStringLiteral("Katib"));
    app.setOrganizationName(QStringLiteral("Katib"));
    app.setApplicationVersion(QStringLiteral(KATIB_VERSION));
    app.setDesktopFileName(QStringLiteral("io.github.salimhabeshawi.katib"));
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QCommandLineParser args;
    args.setApplicationDescription(QStringLiteral("Markdown editor for Arabic and English"));
    args.addHelpOption();
    args.addVersionOption();
    args.addPositionalArgument(QStringLiteral("path"), QStringLiteral("Markdown file or folder to open"), QStringLiteral("[path]"));
    // Prints the time until the window is ready, then quits.
    QCommandLineOption timing(QStringLiteral("startup-time"));
    timing.setFlags(QCommandLineOption::HiddenFromHelp);
    args.addOption(timing);
    args.process(app);

    Settings settings;
    settings.load();
    MainWindow window(settings);
    if (args.positionalArguments().isEmpty())
        window.restoreSession();
    else
        window.openPath(args.positionalArguments().constFirst());
    window.show();
    if (args.isSet(timing))
        QTimer::singleShot(0, &app, [&] {
            QCoreApplication::processEvents();
            printf("first paint %lld ms\n", static_cast<long long>(clock.elapsed()));
            fflush(stdout);
            app.exit(0);
        });
    return app.exec();
}

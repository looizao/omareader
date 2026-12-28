// omareader: an offline ebook reader for Omarchy that reads books aloud with
// Kokoros and highlights each word as it is spoken.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QUrl>
#include <QtQml>

#include "annotations.h"
#include "catalogs.h"
#include "cli.h"
#include "dictionary.h"
#include "exporter.h"
#include "highlight.h"
#include "library.h"
#include "narrator.h"
#include "portalfilepicker.h"
#include "progresssync.h"
#include "pronunciation.h"
#include "reader.h"
#include "remoteserver.h"
#include "rsvp.h"
#include "screenapp.h"
#include "stats.h"
#include "theme.h"
#include "titleagent.h"
#include "translator.h"
#include "version.h"
#include "webimport.h"

int main(int argc, char *argv[]) {
    // Before anything else is set up: it runs apart from the ebook reader.
    if (argc > 1 && qstrcmp(argv[1], "screen") == 0)
        return ScreenApp::run(argc, argv);

    QStringList arguments;
    for (int i = 0; i < argc; ++i)
        arguments.append(QString::fromLocal8Bit(argv[i]));
    const bool command = arguments.size() > 1 && Cli::isCommand(arguments.at(1));
    // Commands run without a display, so they work over SSH and for agents.
    if (command)
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    app.setOrganizationName("omareader");
    app.setApplicationName("omareader");
    app.setApplicationVersion(OMAREADER_VERSION);
    if (command)
        return Cli::run(arguments);

    // Matches the window to omareader.desktop, so the compositor (Wayland
    // app_id) and the launcher pick up the installed icon.
    app.setDesktopFileName("omareader");
    app.setWindowIcon(QIcon::fromTheme("omareader"));
    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Library library;
    // Before the reader, so it outlives it and counts its last moments.
    ReadingStats stats;
    Narrator narrator;
    PortalFilePicker picker;
    Reader reader(&library, &narrator, &picker);
    Exporter exporter;
    exporter.setPicker(&picker);
    exporter.setAudioCache(narrator.audioCache());
    // A book's kept audio goes when the book leaves the library.
    QObject::connect(&library, &Library::removed, &narrator,
                     [&narrator](const QString &path) { narrator.audioCache()->forgetPath(path); });
    reader.setExporter(&exporter);
    Annotations annotations;
    annotations.setPicker(&picker);
    reader.setAnnotations(&annotations);
    reader.setStats(&stats);
    Rsvp rsvp(&reader, &narrator, &stats);
    TitleAgent titleAgent;
    WebImport webImport;
    Catalogs catalogs;
    QObject::connect(&catalogs, &Catalogs::bookReady, &reader, [&reader](const QString &path) { reader.open(path); });
    ProgressSync progressSync(&catalogs);
    reader.setProgressSync(&progressSync);
    RemoteServer server(narrator.audioCache());
    narrator.setRemoteServer(&server);
    // A book opened is a book started: its audio from the server is kept.
    QObject::connect(&reader, &Reader::bookChanged, &server, [&] { server.bookOpened(reader.book()); });
    WordLookup lookup;
    Pronunciations pronunciations;

    qmlRegisterType<ReadingHighlight>("Omareader", 1, 0, "ReadingHighlight");
    qmlRegisterUncreatableType<Narrator>("Omareader", 1, 0, "Narrator", "Use the narrator context property.");
    qmlRegisterUncreatableType<Exporter>("Omareader", 1, 0, "Exporter", "Use the exporter context property.");

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("library", &library);
    engine.rootContext()->setContextProperty("narrator", &narrator);
    engine.rootContext()->setContextProperty("reader", &reader);
    engine.rootContext()->setContextProperty("exporter", &exporter);
    engine.rootContext()->setContextProperty("annotations", &annotations);
    engine.rootContext()->setContextProperty("titleAgent", &titleAgent);
    engine.rootContext()->setContextProperty("webImport", &webImport);
    engine.rootContext()->setContextProperty("catalogs", &catalogs);
    engine.rootContext()->setContextProperty("progressSync", &progressSync);
    engine.rootContext()->setContextProperty("server", &server);
    engine.rootContext()->setContextProperty("lookup", &lookup);
    engine.rootContext()->setContextProperty("pronunciations", &pronunciations);
    engine.rootContext()->setContextProperty("stats", &stats);
    engine.rootContext()->setContextProperty("rsvp", &rsvp);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omareader book.epub` and `omareader open book.epub` both open the book.
    const QStringList files = arguments.mid(arguments.value(1) == "open" ? 2 : 1);
    if (!files.isEmpty())
        reader.open(files.first());

    const int status = app.exec();
    narrator.stop();
    exporter.cancel();
    reader.saveNow();
    // Kavita hears where the reading stopped before the window goes.
    progressSync.flush();
    progressSync.waitForSent(3000);
    stats.checkpoint();
    stats.save();
    return status;
}

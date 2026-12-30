// Test code gains nothing from the optimiser, and this file is by far the
// slowest to compile, so it is built without it. The code under test in
// src/ keeps the flags it is built with.
#pragma GCC optimize("O0")

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QMutex>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJSEngine>
#include <QNetworkInterface>
#include <QLockFile>
#include <QClipboard>
#include <QGuiApplication>
#include <QProcess>
#include <functional>
#include <QQuickWindow>
#include <QQuickStyle>
#include <QQmlContext>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickTextDocument>
#include <QTextCursor>
#include <QTextDocument>
#include <QPainter>
#include <QPdfWriter>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtConcurrent>
#include <QtTest>
#include <zlib.h>

#include <csignal>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "annotations.h"
#include "article.h"
#include "audiocache.h"
#include "audioplayer.h"
#include "book.h"
#include "bookloader.h"
#include "catalogs.h"
#include "opds.h"
#include "progresssync.h"
#include "httpserver.h"
#include "preprocessserver.h"
#include "remoteserver.h"
#include "remotesynthesizer.h"
#include "tokenstore.h"
#include "cli.h"
#include "dictionary.h"
#include "exporter.h"
#include "filepicker.h"
#include "fixtures.h"
#include "highlight.h"
#include "dialogue.h"
#include "kokoro.h"
#include "language.h"
#include "pronunciation.h"
#include "library.h"
#include "narrator.h"
#include "ocr.h"
#include "qwen.h"
#include "reader.h"
#include "rsvp.h"
#include "screenfixtures.h"
#include "screenimage.h"
#include "screenreader.h"
#include "screencontent.h"
#include "screenscroll.h"
#include "screensession.h"
#include "screentext.h"
#include "speech.h"
#include "stats.h"
#include "synthesizer.h"
#include "theme.h"
#include "titleagent.h"
#include "translator.h"
#include "voicesettings.h"
#include "webimport.h"
#include "webreader.h"

// The real window (qrc:/Main.qml) with everything main() gives it, drawn
// offscreen, so tests can check what is actually on screen. Set
// OMAREADER_SCREENSHOTS to a folder to keep each shot for a look.
class AppWindow {
public:
    AppWindow(const QString &dir)
        : directory(dir), library(dir + "/library.json", dir + "/covers"), reader(&library, &narrator, nullptr),
          annotations(dir + "/annotations", "this-computer"), lookup(QStringList{dir + "/dictionaries"}),
          pronunciations(dir + "/pronunciations.json"), stats(dir + "/stats.json") {
        reader.setExporter(&exporter);
        reader.setAnnotations(&annotations);
        reader.setStats(&stats);
        QObject::connect(&catalogs, &Catalogs::bookReady, &reader, [this](const QString &path) { reader.open(path); });
        reader.setProgressSync(&progressSync);
        qmlRegisterType<ReadingHighlight>("Omareader", 1, 0, "ReadingHighlight");
        qmlRegisterUncreatableType<Narrator>("Omareader", 1, 0, "Narrator", "Use the narrator context property.");
        qmlRegisterUncreatableType<Exporter>("Omareader", 1, 0, "Exporter", "Use the exporter context property.");
        QQuickStyle::setStyle("Material");
        auto *context = engine.rootContext();
        context->setContextProperty("translator", &translator);
        context->setContextProperty("theme", &theme);
        context->setContextProperty("library", &library);
        context->setContextProperty("narrator", &narrator);
        context->setContextProperty("reader", &reader);
        context->setContextProperty("exporter", &exporter);
        context->setContextProperty("annotations", &annotations);
        context->setContextProperty("titleAgent", &titleAgent);
        context->setContextProperty("webImport", &webImport);
        context->setContextProperty("catalogs", &catalogs);
        context->setContextProperty("progressSync", &progressSync);
        context->setContextProperty("server", &server);
        context->setContextProperty("lookup", &lookup);
        context->setContextProperty("pronunciations", &pronunciations);
        context->setContextProperty("stats", &stats);
        context->setContextProperty("rsvp", &rsvp);
    }

    bool show(QSize size = {1100, 720}) {
        engine.load(QUrl("qrc:/Main.qml"));
        window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window)
            return false;
        window->resize(size);
        window->show();
        return QTest::qWaitForWindowExposed(window);
    }

    // Every visible item with this objectName, including those in views'
    // delegates, which findChild() can't see.
    QList<QQuickItem *> items(const QString &name) const {
        QList<QQuickItem *> found;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
            if (item->objectName() == name && item->isVisible())
                found.append(item);
            for (QQuickItem *child : item->childItems())
                walk(child);
        };
        walk(window->contentItem());
        return found;
    }

    QImage grab(const QString &name) {
        QTest::qWait(300);
        const QImage image = window->grabWindow();
        const QString folder = qEnvironmentVariable("OMAREADER_SCREENSHOTS");
        if (!folder.isEmpty()) {
            QDir().mkpath(folder);
            image.save(folder + "/" + name + ".png");
        }
        return image;
    }

    // An item's area of a grab, in the grab's pixels.
    QRect area(const QImage &image, QQuickItem *item) const {
        const qreal ratio = image.devicePixelRatio();
        const QRectF r = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
        return QRect(qRound(r.x() * ratio), qRound(r.y() * ratio), qRound(r.width() * ratio), qRound(r.height() * ratio));
    }

    QString directory;
    Translator translator;
    Theme theme;
    Library library;
    Narrator narrator;
    Reader reader;
    Annotations annotations;
    Exporter exporter;
    TitleAgent titleAgent;
    WebImport webImport;
    WordLookup lookup;
    Pronunciations pronunciations;
    ReadingStats stats;
    Rsvp rsvp{&reader, &narrator, &stats};
    MemoryTokenStore tokens;
    Catalogs catalogs{directory, &tokens};
    ProgressSync progressSync{&catalogs};
    RemoteServer server{narrator.audioCache(), &tokens, directory};
    QQmlApplicationEngine engine;
    QQuickWindow *window = nullptr;
};

// A voice for testing the cache: says each line as a tone, one tenth of a
// second per word, and remembers which lines it was asked for.
class ToneSynthesizer : public Synthesizer {
public:
    QString engine() const override { return Engine::Kokoro; }
    bool start(const SynthesisOptions &, const QList<Line> &lines) override {
        asked.append(lines);
        m_running = true;
        QTimer::singleShot(0, this, [this, lines] {
            for (const Line &line : lines) {
                SpokenSentence s;
                const QStringList words = line.text.split(' ', Qt::SkipEmptyParts);
                s.audio.sampleRate = SampleRate;
                const int frames = int(words.size()) * SampleRate / 10;
                s.audio.samples.resize(frames * qsizetype(sizeof(float)));
                float *data = reinterpret_cast<float *>(s.audio.samples.data());
                for (int i = 0; i < frames; ++i)
                    data[i] = 0.4f * float(std::sin(2 * M_PI * 220.0 * i / SampleRate));
                for (int w = 0; w < words.size(); ++w)
                    s.words.append({words.at(w), w * 0.1, w * 0.1 + 0.08});
                emit sentenceReady(line.id, s);
            }
            m_running = false;
            emit finished(true, {});
        });
        return true;
    }
    void stop() override { m_running = false; }
    void setHeld(bool held) override { m_held = held; }
    bool isRunning() const override { return m_running; }
    bool isHeld() const override { return m_held; }
    QList<Line> asked;

private:
    bool m_running = false;
    bool m_held = false;
};

// One request written out by hand, so a test can send the headers a browser
// or a hostile page would, and the answer to it.
struct RawAnswer {
    int status = 0;
    QByteArray head; // in lower case
    QByteArray body;
    QJsonObject json() const { return QJsonDocument::fromJson(body).object(); }
};
static RawAnswer askRaw(quint16 port, const QByteArray &method, const QByteArray &path,
                        const QList<QPair<QByteArray, QByteArray>> &headers = {}, const QByteArray &body = {}) {
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, port);
    if (!socket.waitForConnected(3000))
        return {};
    QByteArray request = method + " " + path + " HTTP/1.1\r\n";
    bool host = false;
    for (const auto &[name, value] : headers) {
        host = host || name == "Host";
        request += name + ": " + value + "\r\n";
    }
    if (!host)
        request += "Host: 127.0.0.1:" + QByteArray::number(port) + "\r\n";
    request += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
    socket.write(request + body);
    // The server answers from this same thread's event loop.
    QByteArray all;
    QObject::connect(&socket, &QTcpSocket::readyRead, &socket, [&] { all += socket.readAll(); });
    if (!QTest::qWaitFor([&] { return socket.state() == QAbstractSocket::UnconnectedState; }, 15000))
        return {};
    all += socket.readAll();
    const qsizetype end = all.indexOf("\r\n\r\n");
    return {all.mid(9, 3).toInt(), all.left(end).toLower(), all.mid(end + 4)};
}

// What a player window sends the web reader: its page, for the token in it,
// then requests as the browser makes them for that page's script.
class FakePlayer {
public:
    explicit FakePlayer(quint16 port) : m_port(port) {
        static const QRegularExpression token("data-token=\"([^\"]+)\"");
        m_token = token.match(QString::fromUtf8(askRaw(port, "GET", "/player").body)).captured(1).toLatin1();
    }
    QByteArray token() const { return m_token; }
    RawAnswer ask(const QByteArray &method, const QByteArray &path, const QJsonObject &body = {}) const {
        QList<QPair<QByteArray, QByteArray>> headers{{"Authorization", "Bearer " + m_token}, {"Sec-Fetch-Site", "same-origin"}};
        if (method != "GET")
            headers.append({"Origin", "http://127.0.0.1:" + QByteArray::number(m_port)});
        return askRaw(m_port, method, path, headers, body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson());
    }
    static QJsonObject text(const QStringList &paragraphs, const QString &language = "en") {
        QJsonArray list;
        for (const QString &p : paragraphs)
            list.append(QJsonObject{{"text", p}, {"level", 0}});
        return {{"title", "A page"}, {"language", language}, {"paragraphs", list}};
    }

private:
    quint16 m_port;
    QByteArray m_token;
};

// Where the light marks inside a round control sit: the bounding box of the
// pixels brighter than the threshold within the circle inscribed in area,
// so whatever shows past the circle's edge is left out.
static QRect brightBoxInCircle(const QImage &image, const QRect &area, int threshold = 190) {
    const QPointF centre = QRectF(area).center();
    const qreal radius = qMin(area.width(), area.height()) / 2.0 - 2;
    QRect box;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            if (QLineF(centre, QPointF(x + 0.5, y + 0.5)).length() <= radius && qGray(image.pixel(x, y)) > threshold)
                box |= QRect(x, y, 1, 1);
    return box;
}

// A desktop for the screen reader to read, with these outputs and no mouse.
class FakeDesk : public ScreenDesk {
public:
    QList<Output> outputs() const override { return list; }
    void hidePointer(const std::function<void()> &done) override {
        hidden = true;
        done();
    }
    void showPointer() override { hidden = false; }
    Target under(const QPoint &) const override { return target; }
    void turn(const QPointF &, int notches, const std::function<void(bool)> &done) override {
        turned << notches;
        if (scroll)
            scroll(notches);
        done(true);
    }
    void stopTurning() override {}
    Target target{"window", false, {}};
    std::function<void(int)> scroll;
    QList<int> turned;
    QList<Output> list{{"FAKE-1", QRect(100, 50, 800, 600)}};
    bool hidden = false;
};

// An app with a page in it, scrolled as a real one would be.
class FakePlace : public ScreenPlace {
public:
    explicit FakePlace(const ScrollFixture &page, int y = 0) : fixture(page), y(y) {}
    void grab(const std::function<void(const QImage &)> &done) override {
        QImage view = fixture.view(y);
        if (!covered.isNull() && !uncovered) {
            QPainter painter(&view);
            painter.fillRect(covered, Qt::black);
        }
        QTimer::singleShot(0, &context, [done, view] { done(view); });
    }
    void turn(int notches, const std::function<void(bool)> &done) override {
        ++turns;
        const bool safe = turns <= mostTurns;
        if (safe)
            y = qBound(0, y + qBound(-mostNotches, notches, mostNotches) * notch, fixture.end());
        QTimer::singleShot(0, &context, [done, safe] { done(safe); });
    }
    void uncover(const std::function<void()> &done) override {
        uncovered = true;
        QTimer::singleShot(0, &context, done);
    }
    ScrollFixture fixture;
    int y = 0;
    int notch = 57;
    int turns = 0;
    int mostTurns = 1000000;
    int mostNotches = 1000000; // that it follows at a time
    QRect covered;
    bool uncovered = false;
    QObject context;
};

// The reader's own view, drawn offscreen over a red sheet, as the overlay is
// drawn over the desktop.
class ScreenWindow {
public:
    ScreenWindow(ScreenReader *reader, Theme *theme, QSize size) {
        qmlRegisterType<ScreenImage>("Omareader", 1, 0, "ScreenImage");
        qmlRegisterUncreatableType<ScreenReader>("Omareader", 1, 0, "ScreenReader", "");
        engine.rootContext()->setContextProperty("theme", theme);
        engine.rootContext()->setContextProperty("screenReader", reader);
        QQmlComponent component(&engine, QUrl("qrc:/ScreenView.qml"));
        view.reset(qobject_cast<QQuickItem *>(component.create()));
        if (!view)
            qWarning() << component.errorString();
        window.setColor(Qt::red);
        window.resize(size);
        if (view) {
            view->setParentItem(window.contentItem());
            view->setSize(size);
            view->setFocus(true);
        }
        window.show();
    }
    QImage grab(const QString &name) {
        QTest::qWait(150);
        const QImage image = window.grabWindow();
        const QString folder = qEnvironmentVariable("OMAREADER_SCREENSHOTS");
        if (!folder.isEmpty()) {
            QDir().mkpath(folder);
            image.save(folder + "/" + name + ".png");
        }
        return image;
    }
    QQmlEngine engine;
    QQuickWindow window;
    std::unique_ptr<QQuickItem> view;
};

// Each file under folder that has text in it, however it is written.
static QStringList filesHolding(const QString &folder, const QByteArray &text) {
    QStringList found;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        if (file.open(QIODevice::ReadOnly) && file.readAll().toLower().contains(text.toLower()))
            found << file.fileName();
    }
    return found;
}

// A row of Tesseract's TSV for a word.
static QByteArray tsvWord(int block, int paragraph, int line, int word, const QRect &box, const QByteArray &text,
                          int confidence = 95) {
    QByteArrayList cells{"5", "1"};
    for (const int n : {block, paragraph, line, word, box.x(), box.y(), box.width(), box.height(), confidence})
        cells << QByteArray::number(n);
    return (cells << text).join('\t') + "\n";
}

// How many pixels in area are light, as text is on the dark theme.
static int brightPixels(const QImage &image, const QRect &area, int threshold = 150) {
    int count = 0;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x)
            count += qGray(image.pixel(x, y)) > threshold;
    return count;
}

// How many pixels in area are the error box's red border or text.
static int redPixels(const QImage &image, const QRect &area) {
    int count = 0;
    for (int y = qMax(0, area.top()); y <= qMin(image.height() - 1, area.bottom()); ++y)
        for (int x = qMax(0, area.left()); x <= qMin(image.width() - 1, area.right()); ++x) {
            const QColor c = image.pixelColor(x, y);
            count += c.red() > 140 && c.red() > c.green() + 40 && c.red() > c.blue() + 40;
        }
    return count;
}

// A scanned book as a test can make one: each page a picture of its text,
// with no text layer, as a scanner writes it.
static void writeScannedPdf(const QString &path, const QStringList &pages) {
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A5));
    writer.setResolution(150);
    QPainter painter(&writer);
    const QRect page = painter.viewport();
    for (int i = 0; i < pages.size(); ++i) {
        if (i > 0)
            writer.newPage();
        QImage image(page.size(), QImage::Format_Grayscale8);
        image.fill(Qt::white);
        QPainter pen(&image);
        QFont font("DejaVu Sans");
        font.setPixelSize(28);
        pen.setFont(font);
        pen.setPen(Qt::black);
        pen.drawText(image.rect().adjusted(60, 80, -60, -80), Qt::TextWordWrap, pages.at(i));
        pen.end();
        painter.drawImage(page, image);
    }
}

// A stand-in for tesseract that answers at once for the first page and
// takes FAKE_TESSERACT_DELAY seconds over every other, so a test can catch
// recognition part way through.
static QString writeFakeTesseract(const QString &folder) {
    const QString path = folder + "/tesseract";
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(R"(#!/bin/sh
if [ "$1" = "--list-langs" ]; then
  printf 'List of available languages in "/fake/" (2):\neng\nosd\n'
  exit 0
fi
case "$1" in
  */page-1.pgm) echo "The first page tells of a river." ;;
  */page-2.pgm) sleep "${FAKE_TESSERACT_DELAY:-0}"; echo "A second page climbs a mountain." ;;
  */page-3.pgm) sleep "${FAKE_TESSERACT_DELAY:-0}"; echo "On the third the weather turns." ;;
  *) sleep "${FAKE_TESSERACT_DELAY:-0}"; echo "Then night falls over the valley." ;;
esac
printf '\f'
)");
    file.close();
    file.setPermissions(file.permissions() | QFileDevice::ExeOwner);
    return path;
}

// Puts folder first on PATH until it goes out of scope.
class PathPrefix {
public:
    explicit PathPrefix(const QString &folder, bool only = false) : m_saved(qgetenv("PATH")) {
        qputenv("PATH", only ? folder.toUtf8() : (folder + ":").toUtf8() + m_saved);
    }
    ~PathPrefix() { qputenv("PATH", m_saved); }

private:
    QByteArray m_saved;
};

// Every book here is made up inside the test, so nothing personal or
// copyrighted is checked in.
// Each stretch Dialogue::find() takes for speech, as "paragraph:text".
static QStringList speechIn(const QList<Paragraph> &paragraphs) {
    QStringList out;
    const QList<QList<Dialogue::Range>> found = Dialogue::find(paragraphs);
    for (int p = 0; p < found.size(); ++p)
        for (const auto &range : found.at(p))
            out << QString::number(p) + ":" + paragraphs.at(p).text.mid(range.first, range.second - range.first);
    return out;
}

static QList<Paragraph> bodyParagraphs(const QStringList &texts) {
    QList<Paragraph> out;
    for (const QString &text : texts)
        out.append({text, 0, {}});
    return out;
}

// What the engine is asked to say for each of a line's pieces, with "D:"
// before what the dialogue voice says.
static QStringList piecesOf(const Synthesizer::Line &line) {
    QStringList out;
    for (const auto &piece : line.pieces)
        out << (piece.dialogue ? "D:" : "") + piece.text;
    return out;
}

class OmareaderTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        // Tests never see the real home: no saved library, no installed model.
        qputenv("HOME", m_home.path().toUtf8());
        qputenv("XDG_DATA_HOME", (m_home.path() + "/.local/share").toUtf8());
        qputenv("XDG_CACHE_HOME", (m_home.path() + "/.cache").toUtf8());
        qunsetenv("OMAREADER_MODELS");
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, m_settings.path());
        QCoreApplication::setOrganizationName("omareader-tests");
        QCoreApplication::setApplicationName("omareader-tests");
    }

    // Theme and language, from the Omarchy app template.

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent() {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        write(dir.path() + "/theme/colors.toml", "accent = \"#112233\"\n");
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    void themeFollowsHyprlandRounding() {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json"), command = dir.filePath("hyprctl");
        write(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n");
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        write(response, "{\"int\":0}");
        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        write(response, "{\"int\":6}");
        QTRY_COMPARE(theme.radius(), 6);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        write(dir.path() + "/language", "pt-BR\n");
        write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})");
        write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})");
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        write(dir.path() + "/language", "ru\n");
        write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"}})");
        write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})");
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
    }

    void shippedCatalogsAreValidJson() {
        const QDir dir(QFINDTESTDATA("../src/i18n"));
        QVERIFY(dir.exists());
        for (const QString &name : dir.entryList({"*.json"})) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QJsonParseError error;
            QJsonDocument::fromJson(file.readAll(), &error);
            QVERIFY2(error.error == QJsonParseError::NoError, qPrintable(name + ": " + error.errorString()));
        }
    }

    // Splitting text into sentences and words.

    void sentencesSplitAndKeepAbbreviations() {
        const QString text = "Mr. Smith arrived. He sat down! Did he stay? Yes.";
        const auto ranges = Text::sentenceRanges(text);
        QCOMPARE(ranges.size(), 4);
        QCOMPARE(text.mid(ranges[0].first, ranges[0].second - ranges[0].first), QString("Mr. Smith arrived."));
        QCOMPARE(text.mid(ranges[3].first, ranges[3].second - ranges[3].first), QString("Yes."));
    }

    void longSentencesBreakAtClauses() {
        QString text;
        for (int i = 0; i < 40; ++i)
            text += QString("clause number %1, ").arg(i);
        text += "end.";
        const auto ranges = Text::sentenceRanges(text, 120);
        QVERIFY(ranges.size() > 4);
        for (const auto &r : ranges) {
            QVERIFY(r.second - r.first <= 120);
            QVERIFY(!text.at(r.first).isSpace());
        }
        QCOMPARE(ranges.last().second, int(text.size()));
    }

    void wordsKeepApostrophesAndHyphens() {
        const QString text = QString("“Don’t worry,” said the well-known café owner ") + QChar(0x2014) + " 1984.";
        QStringList words;
        for (const auto &w : Text::words(text, 0, int(text.size())))
            words << text.mid(w.start, w.length);
        QCOMPARE(words, (QStringList{"Don’t", "worry", "said", "the", "well-known", "café", "owner", "1984"}));
        QCOMPARE(Text::normalizeWord("Café’s"), QString("cafes"));
    }

    void bookFindsSentenceAtOffset() {
        Book book;
        book.chapters = {{"One", {{"First. Second.", 0}, {"Third.", 0}}}, {"Two", {{"Fourth.", 0}}}};
        book.segment();
        QCOMPARE(book.sentenceCount(), 4);
        QCOMPARE(book.chapterFirstSentence, (QList<int>{0, 3}));
        QCOMPARE(book.sentenceAt(0, 0, 0), 0);
        QCOMPARE(book.sentenceAt(0, 0, 8), 1);
        QCOMPARE(book.sentenceAt(0, 1, 0), 2);
        QCOMPARE(book.sentenceAt(1, 0, 0), 3);
        QCOMPARE(book.sentenceText(1), QString("Second."));
        QCOMPARE(book.sentenceWords(3), QStringList{"Fourth"});
    }

    // What clutter() leaves out, as the pieces of text it covers.
    static QStringList clutterIn(const QString &text, bool pdf = false) {
        QStringList pieces;
        for (const auto &range : Text::clutter(text, pdf))
            pieces << text.mid(range.first, range.second - range.first);
        return pieces;
    }

    void clutterFindsMarkersLinksAndAsides() {
        // Bare footnote numbers only in a PDF's text; other formats mark
        // their notes up, and the loader drops them.
        QCOMPARE(clutterIn("A single point of failure.1 While replication helps,23 it costs.", true),
                 (QStringList{"1", "23"}));
        QCOMPARE(clutterIn("This is a common pattern1 . For example", true), QStringList{"1"});
        QVERIFY(clutterIn("A single point of failure.1 While").isEmpty());
        QCOMPARE(clutterIn("It gained a cult following,[5] and wide use [12, 14]. Others agree [3–7]."),
                 (QStringList{"[5]", "[12, 14]", "[3–7]"}));
        QCOMPARE(clutterIn("Good enough is best [You95], as argued before [GHJV95; KP99]."),
                 (QStringList{"[You95]", "[GHJV95; KP99]"}));
        QCOMPARE(clutterIn("He wrote it [sic] himself [citation needed]. Then [...] it ended.[a]"),
                 (QStringList{"[sic]", "[citation needed]", "[...]", "[a]"}));
        QCOMPARE(clutterIn("See https://example.com/a(b)c, or (www.example.org/x). Read oreil.ly/2R1CB."),
                 (QStringList{"https://example.com/a(b)c", "www.example.org/x", "oreil.ly/2R1CB"}));
        // A PDF breaks long addresses across lines, after a hyphen or inside the path.
        QCOMPARE(clutterIn("At https://aws.amazon.com/builders- library/avoiding-overload. Then"),
                 QStringList{"https://aws.amazon.com/builders- library/avoiding-overload"});
        QCOMPARE(clutterIn("At https://brooker.co.za/blog/co ntrol.html today"),
                 QStringList{"https://brooker.co.za/blog/co ntrol.html"});
        QCOMPARE(clutterIn("A sidecar (see Figure 6-5) runs beside it (Chapter 11), as in (pp. 12–15)."),
                 (QStringList{"(see Figure 6-5)", "(Chapter 11)", "(pp. 12–15)"}));
        QCOMPARE(clutterIn("It was trained from scratch (Zhu et al., 2017) and tuned (Smith, 2020; Lee and Park, 2019)."),
                 (QStringList{"(Zhu et al., 2017)", "(Smith, 2020; Lee and Park, 2019)"}));
        // A footnote number after a reference that goes, goes with it.
        QCOMPARE(clutterIn("by one pixel (see Figure 4-12).49 Then", true), (QStringList{"(see Figure 4-12)", "49"}));
        // An address stops before a quote, and before a word with a slash.
        QCOMPARE(clutterIn("See https://example.com/path- \"the tutorial\" now"),
                 QStringList{"https://example.com/path-"});
        QCOMPARE(clutterIn("Use https://example.org/a and/or ask your admin."), QStringList{"https://example.org/a"});
        QCOMPARE(clutterIn("Go to https://example.org/a. Then docs/index.html says more."),
                 QStringList{"https://example.org/a"});
    }

    void clutterLeavesCodeNumbersAndWords() {
        for (const QString &text : {
                 QString("Read argv[2] and x[i] from the list."),
                 QString("Scale it to the range [0, 1] first."),
                 QString("The logits computed from the last layer are [1, 2]."),
                 QString("The tensor has a shape of [4]."),
                 QString("Tokens: Hello [11] --> , [1644] --> Ar"),
                 QString(">jobs [1] 5036 Running foo"),
                 QString("GPT4 and x86 and base64 stay whole words."),
                 QString("As Appendix A.1 shows, and Fig.1 too, Python 3.10 is out."),
                 QString("It shipped with (Windows 2000) back then."),
                 QString("Children [with ADHD] do well with structure."),
                 QString("For more, see examples (see examples above) and oreilly.com today."),
                 QString("For a complete list, see [110]."),
                 QString("Write to support@example.com for help."),
                 QString("Keep server:443 open, at a ratio of 3:1.")})
            QVERIFY2(Text::clutter(text, true).isEmpty(), qPrintable(text + " → " + clutterIn(text, true).join(" | ")));
    }

    // Pronunciations: respellings the voice says in place of the written words.

    void lexiconMatchesWholeWordsAndKeepsCapitalsApart() {
        Lexicon lexicon;
        QVERIFY(lexicon.set("Hermione", "Her-my-oh-nee"));
        QVERIFY(lexicon.set("US", "you ess"));
        QVERIFY(lexicon.set("New York", "Noo York"));
        QVERIFY(lexicon.set("New York City", "the big apple"));
        QVERIFY(lexicon.set("Ender's", "Ender-z"));
        auto said = [&](const QString &text) {
            QString out = text;
            const auto found = lexicon.find(text);
            for (int i = int(found.size()) - 1; i >= 0; --i)
                out.replace(found[i].start, found[i].end - found[i].start, found[i].spoken);
            return out;
        };
        // Any case, whole words only, and a possessive keeps its ending.
        QCOMPARE(said("HERMIONE and hermione's cat"), QString("Her-my-oh-nee and Her-my-oh-nee's cat"));
        QCOMPARE(said("Hermiones and xHermione"), QString("Hermiones and xHermione"));
        // An entry in capitals leaves the ordinary word alone.
        QCOMPARE(said("Tell us about the US."), QString("Tell us about the you ess."));
        // The longest entry wins, and a phrase may break across lines.
        QCOMPARE(said("New York City, New\nYork"), QString("the big apple, Noo York"));
        // Either apostrophe matches.
        QCOMPARE(said("Ender’s Game"), QString("Ender-z Game"));
        QVERIFY(lexicon.find("nothing here").isEmpty());
        QVERIFY(Lexicon().find("Hermione").isEmpty());
    }

    void lexiconKeepsOneEntryPerWordAndSavesIt() {
        QTemporaryDir dir;
        const QString file = dir.filePath("sub/pronunciations.json");
        Lexicon lexicon;
        QVERIFY(lexicon.set("  Saoirse   Ronan ", "Sur-sha Ronan"));
        QCOMPARE(lexicon.entries().first().written, QString("Saoirse Ronan"));
        // The same word in another case replaces it; capitals are their own.
        QVERIFY(lexicon.set("kubectl", "cube control"));
        QVERIFY(lexicon.set("Kubectl", "cube cuddle"));
        QVERIFY(lexicon.set("SQL", "sequel"));
        QVERIFY(lexicon.set("sql", "squeal"));
        QCOMPARE(lexicon.entries().size(), 4);
        QCOMPARE(lexicon.entries().value(lexicon.indexOf("kubectl")).spoken, QString("cube cuddle"));
        QCOMPARE(lexicon.entries().value(lexicon.indexOf("SQL")).spoken, QString("sequel"));
        QCOMPARE(lexicon.entries().value(lexicon.indexOf("sql")).spoken, QString("squeal"));
        QCOMPARE(lexicon.indexOf("KUBECTL"), -1); // in capitals, it would be an entry of its own
        // Each side needs something to say.
        QVERIFY(!lexicon.set("", "x"));
        QVERIFY(!lexicon.set("word", " ... "));
        QVERIFY(!lexicon.set("one two three four five six seven", "x"));
        QVERIFY(lexicon.save(file));
        Lexicon loaded = Lexicon::load(file);
        QCOMPARE(loaded.entries().size(), 4);
        QVERIFY(loaded.remove("sql"));
        QVERIFY(!loaded.remove("sql"));
        QCOMPARE(loaded.find("SQL and sql").size(), 1);
        QVERIFY(Lexicon::load(dir.filePath("missing.json")).isEmpty());

        // The window's list reads the file again before each change, so an
        // entry added from the command line meanwhile is kept.
        Pronunciations list(file);
        QSignalSpy changed(&list, &Pronunciations::changed);
        QCOMPARE(list.count(), 4);
        Lexicon outside = Lexicon::load(file);
        outside.set("Nguyen", "Win");
        QVERIFY(outside.save(file));
        QVERIFY(list.set("Hermione", "Her-my-oh-nee"));
        QCOMPARE(list.count(), 6);
        QCOMPARE(list.spokenFor("nguyen"), QString("Win"));
        // Editing an entry under a new written form replaces it.
        QVERIFY(list.set("Hermione Granger", "Her-my-oh-nee Granger", "Hermione"));
        QCOMPARE(list.spokenFor("Hermione"), QString());
        QCOMPARE(list.count(), 6);
        QVERIFY(list.remove("Hermione Granger"));
        QVERIFY(!list.set("x", ""));
        QCOMPARE(changed.size(), 3);
        const QVariantList entries = list.entries();
        QCOMPARE(entries.first().toMap().value("written").toString(), QString("Kubectl"));
        QCOMPARE(Lexicon::load(file).entries().size(), 5);
    }

    void lexiconStaysWholeWhateverItHolds() {
        // An entry with an emoji, or a very long list, leaves every other
        // entry working.
        Lexicon lexicon;
        QVERIFY(lexicon.set("Hermione", "Her-my-oh-nee"));
        QVERIFY(lexicon.set(QString::fromUtf8("A\xF0\x9F\x98\x80"), "ay"));
        auto said = [&](const QString &text) {
            QString out = text;
            const auto found = lexicon.find(text);
            for (int i = int(found.size()) - 1; i >= 0; --i)
                out.replace(found[i].start, found[i].end - found[i].start, found[i].spoken);
            return out;
        };
        QCOMPARE(said(QString::fromUtf8("Hermione and A\xF0\x9F\x98\x80 here")), QString("Her-my-oh-nee and ay here"));
        for (int i = 0; i < 1001; ++i)
            QVERIFY(lexicon.set(QString("term%1").arg(i), QString("word %1").arg(i)));
        QCOMPARE(said("term0, term999 and term1000 with Hermione"),
                 QString("word 0, word 999 and word 1000 with Her-my-oh-nee"));

        // An entry in capitals wins over the same word in any case, whichever came first.
        Lexicon cases;
        QVERIFY(cases.set("us", "uss"));
        QVERIFY(cases.set("US", "you ess"));
        QVERIFY(cases.set("Don", "Dawn"));
        QString text = "Tell us about the US. Don't go, Don's car, Don. O'Don stays.";
        const auto found = cases.find(text);
        for (int i = int(found.size()) - 1; i >= 0; --i)
            text.replace(found[i].start, found[i].end - found[i].start, found[i].spoken);
        // A contraction is one word, and stays; a possessive keeps its ending.
        QCOMPARE(text, QString("Tell uss about the you ess. Don't go, Dawn's car, Dawn. O'Don stays."));
    }

    void pronunciationsNeverSaveOverWhatTheyCantRead() {
        QTemporaryDir dir;
        const QString file = dir.filePath("pronunciations.json");
        const QByteArray broken = "{\"entries\": [{\"written\": \"Hermione\", \"spoken\": \"Her-my-oh-nee\"}";
        write(file, broken);
        Pronunciations list(file);
        QVERIFY(!list.set("SQL", "sequel"));
        QVERIFY(!list.remove("Hermione"));
        QFile in(file);
        QVERIFY(in.open(QIODevice::ReadOnly));
        QCOMPARE(in.readAll(), broken);
        in.close();
        Lexicon lexicon;
        QString error;
        QVERIFY(!Lexicon::read(file, &lexicon, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(Lexicon::read(dir.filePath("missing.json"), &lexicon));
        QVERIFY(lexicon.isEmpty());

        // While another change holds the file, this one waits, then gives
        // up rather than saving over it.
        QFile::remove(file);
        QLockFile other(file + ".lock");
        QVERIFY(other.tryLock(0));
        QVERIFY(!list.set("SQL", "sequel"));
        other.unlock();
        QVERIFY(list.set("SQL", "sequel"));
        QVERIFY(list.set("Hermione", "Her-my-oh-nee"));
        QCOMPARE(Lexicon::load(file).entries().size(), 2);
    }

    void utteranceRespellsTheTextAndKeepsThePageWords() {
        Book book;
        book.format = "pdf";
        const QString text = "Hermione’s wand [12] met the US Navy in New York City today.";
        book.chapters = {{"One", {{text, 0}, {"Nothing to respell here.", 0}}}};
        book.segment();
        Lexicon lexicon;
        lexicon.set("Hermione", "Her my oh nee");
        lexicon.set("US", "you ess");
        lexicon.set("New York City", "Gotham");
        const Utterance u = Pronounce::utterance(book, 0, lexicon);
        // The citation is still left out, and the respellings are in.
        QCOMPARE(u.text, QString("Her my oh nee’s wand met the you ess Navy in Gotham today."));
        QCOMPARE(u.words, (QStringList{"Her", "my", "oh", "nee’s", "wand", "met", "the", "you", "ess", "Navy",
                                       "in", "Gotham", "today"}));
        const QStringList page = book.sentenceWords(0);
        QCOMPARE(page, (QStringList{"Hermione’s", "wand", "met", "the", "US", "Navy", "in", "New", "York", "City", "today"}));
        QCOMPARE(u.heard.size(), page.size());
        QCOMPARE(u.heard.at(0), qMakePair(0, 3));  // Hermione's is heard as four words
        QCOMPARE(u.heard.at(1), qMakePair(4, 4));
        QCOMPARE(u.heard.at(4), qMakePair(7, 8));  // US
        QCOMPARE(u.heard.at(7), qMakePair(11, 11)); // New York City, all three as one word
        QCOMPARE(u.heard.at(9), qMakePair(11, 11));
        QCOMPARE(u.heard.at(10), qMakePair(12, 12));
        // Without a match, or a lexicon, the sentence is said as written.
        const Utterance plain = Pronounce::utterance(book, 1, lexicon);
        QCOMPARE(plain.text, book.sentenceText(1));
        QCOMPARE(plain.words, book.sentenceWords(1));
        QCOMPARE(Pronounce::utterance(book, 0, Lexicon()).text, book.sentenceText(0));
        QVERIFY(Pronounce::utterance(book, 9, lexicon).words.isEmpty());
    }

    void pronunciationTimingsLightThePageWords() {
        Book book;
        book.chapters = {{"One", {{"Ask Hermione in New York now.", 0}}}};
        book.segment();
        Lexicon lexicon;
        lexicon.set("Hermione", "Her-my-oh-nee");
        lexicon.set("New York", "Gotham");
        const Utterance u = Pronounce::utterance(book, 0, lexicon);
        QCOMPARE(u.text, QString("Ask Her-my-oh-nee in Gotham now."));
        // The engine reports the respelling in pieces; the page word is lit
        // from the first to the last.
        const QList<SpokenWord> spoken{{"Ask", 0.0, 0.3}, {"Her", 0.3, 0.5}, {"my", 0.5, 0.7}, {"oh", 0.7, 0.8},
                                       {"nee", 0.8, 1.0}, {"in", 1.0, 1.2}, {"Gotham", 1.2, 1.8}, {"now", 1.8, 2.0}};
        const QStringList page = book.sentenceWords(0);
        const auto timings = Pronounce::timings(u, page, spoken, 2.0);
        QCOMPARE(timings.size(), page.size());
        QCOMPARE(timings[0].start, 0.0);
        QCOMPARE(timings[1].start, 0.3);
        QCOMPARE(timings[1].end, 1.0);
        QCOMPARE(timings[2].start, 1.0);
        // "New York" shares Gotham's time by length: 4 to 5.
        QCOMPARE(timings[3].start, 1.2);
        QVERIFY(qAbs(timings[3].end - (1.2 + 0.6 * 4 / 9)) < 1e-9);
        QCOMPARE(timings[4].end, 1.8);
        QCOMPARE(timings[5].start, 1.8);
    }

    void clutterIsShownButNotRead() {
        Book book;
        book.format = "pdf";
        const QString text = "Replication helps.1 See https://example.com/x for more [12].";
        book.chapters = {{"One", {{text, 0}, {"https://example.com/only", 0}, {"1 A footnote the voice skips.", 0, {}, true}}}};
        book.segment();
        QCOMPARE(book.chapters[0].paragraphs[0].text, text); // the text shown is untouched
        QCOMPARE(book.sentenceCount(), 4);
        // The footnote number ends the first sentence, as the voice hears it.
        QCOMPARE(book.sentenceText(0), QString("Replication helps."));
        QCOMPARE(book.sentenceText(1), QString("See for more."));
        QCOMPARE(book.sentenceWords(1), (QStringList{"See", "for", "more"}));
        // The words keep their places in the text, for the highlight.
        const WordSpan more = book.sentences[1].words.last();
        QCOMPARE(text.mid(more.start, more.length), QString("more"));
        QCOMPARE(book.sentences[1].skipped.size(), 2);
        // A sentence of nothing but clutter, and a footnote, aren't read at all.
        QVERIFY(!book.sentences[2].speakable());
        QVERIFY(!book.sentences[3].speakable());
        QCOMPARE(book.wordCount(), 5);
        // Sentences with nothing skipped read as they are shown.
        Book plain;
        plain.chapters = {{"One", {{"It was, as they say ( quietly ) , over.", 0}}}};
        plain.segment();
        QCOMPARE(plain.sentenceText(0), QString("It was, as they say ( quietly ) , over."));
    }

    // Formats.

    void htmlBecomesParagraphs() {
        QString title;
        const auto paragraphs = BookLoader::htmlParagraphs(
            "<html><head><title>T</title><style>p{}</style></head><body>"
            "<h2>Chapter&nbsp;One</h2><p>It was a <i>dark</i> &amp; stormy\nnight<sup>1</sup>.</p>"
            "<p>Line one<br/>line two</p><script>ignored()</script><div><p>Caf&eacute; &#8212; &#x41;</p></div>"
            "<p>   </p></body></html>",
            &title);
        QCOMPARE(title, QString("T"));
        QCOMPARE(paragraphs.size(), 4);
        QCOMPARE(paragraphs[0].level, 2);
        QCOMPARE(paragraphs[0].text, QString("Chapter One"));
        QCOMPARE(paragraphs[1].text, QString("It was a dark & stormy night."));
        QCOMPARE(paragraphs[2].text, QString("Line one\nline two"));
        QCOMPARE(paragraphs[3].text, QString("Café ") + QChar(0x2014) + " A");
    }

    void plainTextFindsChaptersAndDropsGutenbergWrapper() {
        const QString text =
            "Licence header\n*** START OF THE PROJECT GUTENBERG EBOOK TEST ***\n\n"
            "CHAPTER I.\n\nThe first line\nwraps here.\n\nSecond paragraph.\n\n"
            "CHAPTER II.\n\nAnother chapter.\n\n*** END OF THE PROJECT GUTENBERG EBOOK TEST ***\nfooter";
        const auto chapters = BookLoader::textChapters(text);
        QCOMPARE(chapters.size(), 2);
        QCOMPARE(chapters[0].title, QString("CHAPTER I."));
        QCOMPARE(chapters[0].paragraphs.size(), 3);
        QCOMPARE(chapters[0].paragraphs[1].text, QString("The first line wraps here."));
        QCOMPARE(chapters[1].paragraphs.last().text, QString("Another chapter."));
    }

    void markdownHeadingsMakeChapters() {
        const QString text = "---\ntitle: X\n---\n# Intro\n\nSome *emphasis* and a [link](http://x).\n\n"
                             "```\ncode()\n```\n\n## Next\n\n- item one\n- item two\n";
        const auto chapters = BookLoader::markdownChapters(text);
        QCOMPARE(chapters.size(), 2);
        QCOMPARE(chapters[0].title, QString("Intro"));
        QCOMPARE(chapters[0].paragraphs[1].text, QString("Some emphasis and a link."));
        QCOMPARE(chapters[1].paragraphs.size(), 3);
        QCOMPARE(chapters[1].paragraphs[2].text, QString("item two"));
    }

    void markdownInlineKeepsStylesAndDropsMarks() {
        QList<TextStyle> styles;
        QCOMPARE(BookLoader::markdownInline("Some **bold text here** and *slanted* words.", &styles),
                 QString("Some bold text here and slanted words."));
        QCOMPARE(styles.size(), 2);
        QCOMPARE(styles[0], (TextStyle{5, 14, TextStyle::Bold}));
        QCOMPARE(styles[1], (TextStyle{24, 7, TextStyle::Italic}));

        QCOMPARE(BookLoader::markdownInline("***both*** __strong__ _em_ ~~gone~~ `x * y`", &styles),
                 QString("both strong em gone x * y"));
        QCOMPARE(styles,
                 (QList<TextStyle>{{0, 4, TextStyle::Bold | TextStyle::Italic},
                                   {5, 6, TextStyle::Bold},
                                   {12, 2, TextStyle::Italic},
                                   {15, 4, TextStyle::Strike},
                                   {20, 5, TextStyle::Code}}));

        // Emphasis nests, and a link reads as its text, styles and all.
        QCOMPARE(BookLoader::markdownInline("**bold with *italic* inside** and [a **link**](http://x \"t\").", &styles),
                 QString("bold with italic inside and a link."));
        QCOMPARE(styles,
                 (QList<TextStyle>{{0, 10, TextStyle::Bold},
                                   {10, 6, TextStyle::Bold | TextStyle::Italic},
                                   {16, 7, TextStyle::Bold},
                                   {30, 4, TextStyle::Bold}}));

        // What isn't emphasis stays as written.
        QCOMPARE(BookLoader::markdownInline("2 * 3 * 4 = 24, snake_case_name, ~5 min, \\*not*", &styles),
                 QString("2 * 3 * 4 = 24, snake_case_name, ~5 min, *not*"));
        QVERIFY(styles.isEmpty());
        QCOMPARE(BookLoader::markdownInline("\\*literal\\* and an ![image](i.png) gone"),
                 QString("*literal* and an gone"));
        QCOMPARE(BookLoader::markdownInline("a lone * star and **unclosed"), QString("a lone * star and **unclosed"));
    }

    void pastedMarkdownReadsWithoutMarks() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        const QString path = library.addText(
            {}, "# **Shopping** list\n\nBuy *bread* and **milk** today.\n\n- one `item`\n- two\n\n```\ncode()\n```\n");
        QCOMPARE(library.entry(path).title, QString("Shopping list"));
        QCOMPARE(PastedTitle::fromText("Buy **fresh** bread, `now`."), QString("Buy fresh bread, now."));

        QString error;
        const auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        const auto &paragraphs = book->chapters.first().paragraphs;
        QCOMPARE(paragraphs.size(), 4);
        QCOMPARE(paragraphs[0].text, QString("Shopping list"));
        QCOMPARE(paragraphs[0].level, 1);
        QCOMPARE(paragraphs[0].styles, (QList<TextStyle>{{0, 8, TextStyle::Bold}}));
        QCOMPARE(paragraphs[1].text, QString("Buy bread and milk today."));
        QCOMPARE(paragraphs[1].styles,
                 (QList<TextStyle>{{4, 5, TextStyle::Italic}, {14, 4, TextStyle::Bold}}));
        QCOMPARE(paragraphs[2].text, QString("one item"));
        QCOMPARE(paragraphs[3].text, QString("two"));
        // The voice gets the words, never the marks.
        for (int i = 0; i < book->sentenceCount(); ++i) {
            QVERIFY2(!book->sentenceText(i).contains('*'), qPrintable(book->sentenceText(i)));
            QVERIFY2(!book->sentenceText(i).contains('`'), qPrintable(book->sentenceText(i)));
        }

        // Headings in pasted text stay headings, but the text stays one chapter.
        const QString sections = library.addText(
            "Sections", "# One\n\nFirst part.\n\n## Two\n\nSecond part.\n\n# Three\n\nThird part.");
        const auto whole = BookLoader::load(sections, &error);
        QVERIFY2(whole, qPrintable(error));
        QCOMPARE(whole->chapters.size(), 1);
        QCOMPARE(whole->chapters.first().title, QString("Sections"));
        QCOMPARE(whole->chapters.first().paragraphs.size(), 6);
        QCOMPARE(whole->chapters.first().paragraphs[2].text, QString("Two"));
        QCOMPARE(whole->chapters.first().paragraphs[2].level, 2);

        // Pasted lines with no blank line between them stay separate paragraphs.
        const auto lines = BookLoader::markdownChapters("First line.\n*Second* line.\nThird line.");
        QCOMPARE(lines.first().paragraphs.size(), 3);
        QCOMPARE(lines.first().paragraphs[1].text, QString("Second line."));
    }

    void readerListsParagraphStyles() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Reader reader(&library, nullptr, nullptr);
        QVERIFY(reader.addText("Styled", "Plain and **bold**."));
        QTRY_VERIFY(reader.hasBook());
        const QVariantMap paragraph = reader.paragraphs().first().toMap();
        QCOMPARE(paragraph.value("text").toString(), QString("Plain and bold."));
        const QVariantList styles = paragraph.value("styles").toList();
        QCOMPARE(styles.size(), 1);
        QCOMPARE(styles.first().toMap().value("start").toInt(), 10);
        QCOMPARE(styles.first().toMap().value("length").toInt(), 4);
        QCOMPARE(styles.first().toMap().value("flags").toInt(), int(TextStyle::Bold));
        QVERIFY(library.books().first().toMap().value("pasted").toBool());
        reader.closeBook();
    }

    void highlightKeepsInlineStyles() {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick\nTextEdit { text: \"Plain and bold words.\" }", QUrl());
        std::unique_ptr<QObject> edit(component.create());
        QVERIFY2(edit, qPrintable(component.errorString()));
        auto *quickDocument = edit->property("textDocument").value<QQuickTextDocument *>();
        QVERIFY(quickDocument);
        QTextDocument *document = quickDocument->textDocument();

        ReadingHighlight highlight;
        highlight.setStyles({QVariantMap{{"start", 10}, {"length", 4}, {"flags", int(TextStyle::Bold)}}});
        highlight.setDocument(quickDocument);
        auto weightAt = [&](int position) {
            QTextCursor cursor(document);
            cursor.setPosition(position + 1);
            return cursor.charFormat().fontWeight();
        };
        QCOMPARE(weightAt(11), int(QFont::Bold));
        QVERIFY(weightAt(2) != int(QFont::Bold));
        // The highlight passes over the bold word and leaves it bold.
        highlight.setWordStart(10);
        highlight.setWordEnd(14);
        QCOMPARE(weightAt(11), int(QFont::Bold));
        highlight.setWordStart(15);
        highlight.setWordEnd(20);
        QCOMPARE(weightAt(11), int(QFont::Bold));
        QVERIFY(weightAt(16) != int(QFont::Bold));
    }

    void highlightFadesWhatWasReadAndQuietsTheRest() {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        //                                               0         1         2         3
        //                                               0123456789012345678901234567890123456
        component.setData("import QtQuick\nTextEdit { text: \"One done. Two being read. Three next.\" }", QUrl());
        std::unique_ptr<QObject> edit(component.create());
        QVERIFY2(edit, qPrintable(component.errorString()));
        auto *quickDocument = edit->property("textDocument").value<QQuickTextDocument *>();
        QTextDocument *document = quickDocument->textDocument();
        auto formatAt = [&](int position) {
            QTextCursor cursor(document);
            cursor.setPosition(position + 1);
            return cursor.charFormat();
        };
        auto foregroundAt = [&](int position) {
            const QTextCharFormat format = formatAt(position);
            return format.hasProperty(QTextFormat::ForegroundBrush) ? format.foreground().color() : QColor();
        };

        const QColor read("#202020"), quiet("#404040"), word("#ffd60a"), wordText("#101010");
        ReadingHighlight highlight;
        highlight.setDocument(quickDocument);
        highlight.setSentenceStart(10);
        highlight.setSentenceEnd(25);
        highlight.setWordStart(14);
        highlight.setWordEnd(19);
        highlight.setWordColor(word);
        highlight.setWordTextColor(wordText);
        highlight.setReadColor(read);
        highlight.setQuietColor(quiet);
        highlight.setReadEnd(14);
        // Before the word: read. The word: highlighted. After it, in the
        // sentence: untouched. Past the sentence: quiet.
        QCOMPARE(foregroundAt(2), read);
        QCOMPARE(foregroundAt(11), read);
        QCOMPARE(foregroundAt(15), wordText);
        QCOMPARE(formatAt(15).background().color(), word);
        QVERIFY(!foregroundAt(21).isValid());
        QCOMPARE(foregroundAt(30), quiet);

        // Without a quiet colour, only what was read changes.
        highlight.setQuietColor(Qt::transparent);
        QVERIFY(!foregroundAt(30).isValid());
        QCOMPARE(foregroundAt(2), read);
        // A transparent word colour leaves the word's background alone and
        // marks it with the text colour only.
        highlight.setWordColor(Qt::transparent);
        QVERIFY(!formatAt(15).hasProperty(QTextFormat::BackgroundBrush));
        QCOMPARE(foregroundAt(15), wordText);
        // When reading stops, every colour is taken off again.
        highlight.setSentenceStart(-1);
        highlight.setSentenceEnd(-1);
        highlight.setWordStart(-1);
        highlight.setWordEnd(-1);
        highlight.setReadEnd(-1);
        for (int position : {2, 11, 15, 21, 30})
            QVERIFY2(!foregroundAt(position).isValid(), qPrintable(QString::number(position)));
    }

    void pdfTextReflows() {
        const QString output = "The quick brown fox jumps over the lazy dog and keeps run-\n"
                               "ning far away.\n\n12\n\fit continues on the next page.\nA new one.\n";
        const auto chapters = BookLoader::pdfChapters(output, {}, 10);
        QCOMPARE(chapters.size(), 1);
        QCOMPARE(chapters[0].title, QString("Pages 1–2"));
        QCOMPARE(chapters[0].paragraphs.size(), 2);
        QCOMPARE(chapters[0].paragraphs[0].text,
                 QString("The quick brown fox jumps over the lazy dog and keeps running far away."));
    }

    void pdfOutlineParses() {
        const auto items = BookLoader::pdfOutline(
            "<pdf2xml><page number=\"1\"></page><outline><item page=\"1\">Cover</item>"
            "<item page=\"3\">1 Fish &amp; Chips</item><outline><item page=\"4\">1.1 Batter</item></outline>"
            "<item page=\"6\">2 Peas</item></outline></pdf2xml>");
        QCOMPARE(items.size(), 4);
        QCOMPARE(items[1].title, QString("1 Fish & Chips"));
        QCOMPARE(items[1].page, 3);
        QCOMPARE(items[2].level, 1);
        QCOMPARE(items[3].level, 0);
    }

    void pdfChaptersFollowTheOutlineAndDropFurniture() {
        // Six pages; every page carries a running head, and page 4 a figure.
        QStringList pages;
        for (int page = 1; page <= 6; ++page) {
            QString text = QString("%1\n\nCHAPTER %2\n\n").arg(page).arg(page < 4 ? 1 : 2);
            if (page == 1)
                text += "1 Opening\n\nThe story starts on the first page.\n";
            else if (page == 4)
                text += "2 Middle\n\nInput\n0.25\nOutput layer\nHidden layer\n\nThe middle chapter begins here.\n";
            else
                text += QStringList{"", "", "Rain fell on the second page.", "Wind rose by the third.", "",
                                    "Snow came with the fifth page.", "Sun returned on the last one."}.at(page) + "\n";
            pages << text;
        }
        const QList<PdfOutlineItem> outline{{1, 0, "1 Opening"}, {4, 0, "2 Middle"}, {2, 1, "Chapter 2"}};
        const auto chapters = BookLoader::pdfChapters(pages.join('\f'), outline);
        QCOMPARE(chapters.size(), 2);
        QCOMPARE(chapters[0].title, QString("1 Opening"));
        QCOMPARE(chapters[1].title, QString("2 Middle"));
        QStringList second;
        for (const auto &p : chapters[1].paragraphs)
            second << p.text;
        QCOMPARE(second, (QStringList{"2 Middle", "The middle chapter begins here.",
                                      "Snow came with the fifth page.", "Sun returned on the last one."}));
        QCOMPARE(chapters[1].paragraphs[0].level, 2);
    }

    void pdfFootnotesAreKeptAsNotesTheVoiceSkips() {
        // A page whose paragraph runs over the break, with two footnotes at
        // its foot, and a numbered heading low on the next page.
        QStringList pages;
        pages << "Replication keeps a copy of the data on several machines, which\n"
                 "removes a single point of failure.1 While replication helps,2 it\n"
                 "also brings problems of its own, which the rest of this chap-\n"
                 "ter describes in some detail, starting with the leader and its\n"
                 "followers.\n"
                 "The leader takes every write and sends it on to the others, so\n"
                 "the followers apply the writes in the same order as the leader\n"
                 "does, and readers can ask any of them\n"
                 "1 Some systems call it a primary, and the\n"
                 "followers secondaries.\n"
                 "2 See the next chapter.\n"
                 "7\n";
        pages << "for the latest data they have.\n"
                 "Another paragraph follows here on the second page, and it is\n"
                 "long enough to read as plain text.\n"
                 "Some more text comes on this page, and then a heading after it.\n"
                 "It runs on for a few lines, with nothing like a note marker here.\n"
                 "One more line of reading text.\n"
                 "2 Leaders and Followers\n"
                 "The heading above is in the outline, and stays a heading.\n";
        const QList<PdfOutlineItem> outline{{1, 0, "Replication"}, {2, 1, "2 Leaders and Followers"}};
        const auto chapters = BookLoader::pdfChapters(pages.join('\f'), outline);
        QCOMPARE(chapters.size(), 1);
        const auto &paragraphs = chapters[0].paragraphs;
        QStringList notes, text;
        for (const auto &p : paragraphs)
            (p.note ? notes : text) << p.text;
        QCOMPARE(notes, (QStringList{"1 Some systems call it a primary, and the followers secondaries.",
                                     "2 See the next chapter."}));
        QVERIFY2(text.at(1).endsWith("readers can ask any of them for the latest data they have."), qPrintable(text.at(1)));
        QVERIFY(text.contains("2 Leaders and Followers"));
        QVERIFY(text.contains("The heading above is in the outline, and stays a heading."));

        Book book;
        book.format = "pdf";
        book.chapters = chapters;
        book.segment();
        for (int i = 0; i < book.sentenceCount(); ++i) {
            const Sentence &s = book.sentences.at(i);
            QCOMPARE(s.speakable(), !paragraphs.at(s.paragraph).note);
        }
        QVERIFY2(book.sentenceText(0).endsWith("removes a single point of failure."), qPrintable(book.sentenceText(0)));
        QVERIFY2(book.sentenceText(1).startsWith("While replication helps, it also"), qPrintable(book.sentenceText(1)));
    }

    void pdfFootnotesNeedAMarkerTheyAnswer() {
        auto notesIn = [](const QString &page) {
            QStringList notes;
            for (const auto &chapter : BookLoader::pdfChapters(page, {}))
                for (const auto &p : chapter.paragraphs)
                    if (p.note)
                        notes << p.text;
            return notes;
        };
        const QString lead = "The deployment script is written for Python3 and runs on every host we\n"
                             "manage, so the steps below apply to each of them in the same order\n"
                             "without any change at all, whatever the host is used for.\n"
                             "1 Copy the build to the host and unpack it in place.\n"
                             "2 Restart the service and wait for it to come back.\n";
        // A word's last digit is no footnote marker: the steps stay text.
        QVERIFY(notesIn(lead + "3 Verify that the deployment is healthy and serving.\n").isEmpty());
        // A marker in brackets is.
        const QString cited = "Take care when updating a foreign key in a large table [7]. The lock it\n"
                              "takes can hold up every write to that table for as long as it lasts,\n"
                              "which is why the migration runs at night when the traffic is low.\n"
                              "It runs in batches, each one small enough to finish in seconds.\n"
                              "7 The database lock can last for ten minutes on the largest tables.\n";
        QCOMPARE(notesIn(cited), QStringList{"7 The database lock can last for ten minutes on the largest tables."});
        // A line that carries on a sentence is text, cited number or not,
        // and so is a table after an index ("a[3]").
        const QString scaled = "Ideally, if you have ten times as many nodes, you can handle about\n"
                               "ten times the load, as the partitioning papers show [10]. With\n"
                               "every node taking an equal share, there is no hot spot at all, and\n"
                               "the system scales as far as the hardware lets it scale,\n"
                               "10 times as much data and 10 times the read and write throughput.\n";
        QVERIFY(notesIn(scaled).isEmpty());
        const QString table = "The cache holds a[3] and a[4] after the loop has run once over the\n"
                              "array, with each line holding four of its elements in a row and the\n"
                              "rest of the lines left empty until the next pass reaches them at last.\n"
                              "Element Address Hit or miss\n"
                              "3 [h]\n4 [h]\n";
        QVERIFY(notesIn(table).isEmpty());
    }

    void pdfDropsPageNumbersAndRunningHeadsNamingTheSection() {
        // The book's chapters are its parts; the running heads name the
        // section ("CHAPTER 22. CONTROL PLANES") a level down.
        QStringList pages;
        pages << "Part one\nThe part starts with words on its first page.\n";
        for (int page = 2; page <= 5; ++page)
            pages << QString("CHAPTER 22. CONTROL PLANES AND DATA PLANES\n%1 fill this page of the section.\n%2\n")
                         .arg(QStringList{"", "", "Words", "Lines", "Figures", "Tables"}.at(page))
                         .arg(page == 2 ? "Page 2 of 9" : page == 3 ? "- 3 -" : QString::number(page));
        const QList<PdfOutlineItem> outline{{1, 0, "Part one"}, {2, 1, "Control planes and data planes"}};
        const auto chapters = BookLoader::pdfChapters(pages.join('\f'), outline);
        QStringList text;
        for (const auto &p : chapters.last().paragraphs)
            text << p.text;
        QCOMPARE(text, (QStringList{"Part one", "The part starts with words on its first page.",
                                    "Words fill this page of the section.", "Lines fill this page of the section.",
                                    "Figures fill this page of the section.", "Tables fill this page of the section."}));
        // A line of code that merely names a short section stays.
        QStringList code{"Intro\nThe spec starts here.\n",
                         "OpenAPI\nFor example, this is how part of the endpoint could be defined in the spec\n"
                         "openapi: 3.0.0\ninfo: version 1 of the catalog service and its endpoints.\n"};
        const auto spec = BookLoader::pdfChapters(code.join('\f'), {{1, 0, "Intro"}, {2, 1, "OpenAPI"}});
        bool kept = false;
        for (const auto &p : spec.last().paragraphs)
            kept = kept || p.text.contains("openapi: 3.0.0");
        QVERIFY(kept);
    }

    void epubLoadsWithTocTitlesAndCover() {
        QTemporaryDir dir;
        const QString path = dir.filePath("book.epub");
        QImage cover(40, 60, QImage::Format_RGB32);
        cover.fill(Qt::red);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        cover.save(&buffer, "PNG");
        Fixtures::writeEpub(path, png);
        QString error;
        const auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(book->title, QString("A Made-up Book"));
        QCOMPARE(book->author, QString("Ada Example"));
        QCOMPARE(book->format, QString("epub"));
        QCOMPARE(book->chapters.size(), 2);
        QCOMPARE(book->chapters[0].title, QString("The Beginning"));
        QCOMPARE(book->chapters[0].paragraphs.size(), 3); // the split file joins its chapter
        QCOMPARE(book->chapters[1].title, QString("The End"));
        QVERIFY(!QImage::fromData(book->cover).isNull());
    }

    void fb2Loads() {
        QTemporaryDir dir;
        const QString path = dir.filePath("book.fb2");
        Fixtures::writeFb2(path);
        QString error;
        const auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(book->title, QString("Short Tale"));
        QCOMPARE(book->author, QString("Ivan Example"));
        QCOMPARE(book->chapters.size(), 2);
        QCOMPARE(book->chapters[0].title, QString("Part One"));
        QCOMPARE(book->chapters[0].paragraphs[1].text, QString("First words here."));
        QCOMPARE(book->chapters[0].paragraphs[2].level, 3);
        QCOMPARE(book->chapters[1].paragraphs.last().text, QString("Last words."));
    }

    void docxLoads() {
        QTemporaryDir dir;
        const QString path = dir.filePath("book.docx");
        Fixtures::writeDocx(path);
        QString error;
        const auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(book->title, QString("Doc Title"));
        QCOMPARE(book->chapters.size(), 2);
        QCOMPARE(book->chapters[0].paragraphs[1].text, QString("Hello world."));
        QCOMPARE(book->chapters[1].paragraphs[1].text, QString("Goodbye."));
    }

    void odtLoads() {
        QTemporaryDir dir;
        const QString path = dir.filePath("book.odt");
        Fixtures::writeOdt(path);
        QString error;
        const auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(book->title, QString("Odt Title"));
        QCOMPARE(book->chapters[0].title, QString("Heading"));
        QCOMPARE(book->chapters[0].paragraphs[1].text, QString("Two words and\na break."));
    }

    void pdfLoadsThroughPdftotext() {
        if (QStandardPaths::findExecutable("pdftotext").isEmpty())
            QSKIP("pdftotext is not installed");
        QTemporaryDir dir;
        const QString path = dir.filePath("book.pdf");
        {
            QPdfWriter writer(path);
            writer.setTitle("Pdf Title");
            QPainter painter(&writer);
            QFont font("sans-serif");
            font.setPointSize(14);
            painter.setFont(font);
            painter.drawText(QPointF(200, 400), "A sentence printed into a PDF.");
            writer.newPage();
            painter.drawText(QPointF(200, 400), "The second page.");
        }
        // Short pages of real text are read as they are, never sent for
        // recognition: this opens with no Tesseract at all.
        QTemporaryDir tools;
        for (const char *tool : {"pdftotext", "pdfinfo", "pdftohtml", "pdftoppm"})
            QVERIFY(QFile::link(QStandardPaths::findExecutable(tool), tools.filePath(tool)));
        PathPrefix path_(tools.path(), true);
        QString error;
        const auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(book->format, QString("pdf"));
        QCOMPARE(book->title, QString("Pdf Title"));
        QCOMPARE(book->chapters.size(), 1);
        QCOMPARE(book->chapters[0].paragraphs.size(), 2);
        QCOMPARE(book->chapters[0].paragraphs[0].text, QString("A sentence printed into a PDF."));
        QVERIFY(!book->recognised);
    }

    // Scanned PDFs: no text layer, so Tesseract recognises the pages.

    void pdfOutlineSkipsMergedFileNames() {
        const auto items = BookLoader::pdfOutline(
            "<pdf2xml><outline><item page=\"1\">e23072861823e60ffc2eb1bd4fa118177c11e7d9.pdf</item>"
            "<item page=\"2\">blank432x650</item><item page=\"3\">SCAN_0003.TIF</item>"
            "<item page=\"4\">Notes on file.pdf formats</item></outline></pdf2xml>");
        QCOMPARE(items.size(), 1);
        QCOMPARE(items[0].title, QString("Notes on file.pdf formats"));
    }

    void ocrChoosesLanguagesAndSpotsScans() {
        const QStringList installed{"eng", "por", "chi_tra", "deu"};
        QCOMPARE(PdfOcr::chooseLanguages(installed, "pt_BR"), QString("por+eng"));
        QCOMPARE(PdfOcr::chooseLanguages(installed, "en_US"), QString("eng"));
        QCOMPARE(PdfOcr::chooseLanguages(installed, "de_DE"), QString("deu+eng"));
        QCOMPARE(PdfOcr::chooseLanguages(installed, "zh_TW"), QString("chi_tra+eng"));
        QCOMPARE(PdfOcr::chooseLanguages(installed, "fr_FR"), QString("eng"));
        QCOMPARE(PdfOcr::chooseLanguages({"por"}, "fr_FR"), QString("por"));
        QCOMPARE(PdfOcr::chooseLanguages({}, "en_US"), QString());

        const QString line = "A line of printed words, long enough to be a real page of text.\n";
        // pdftotext's form feeds alone: every page a picture.
        QVERIFY(PdfOcr::looksScanned(QString(338, '\f')));
        QVERIFY(!PdfOcr::looksScanned(QString()));
        QVERIFY(!PdfOcr::looksScanned(line + "\f" + line + "\f"));
        // Short pages of real text are text: a title, a line of verse.
        QVERIFY(!PdfOcr::looksScanned("The second page.\fA title\fxviii\f"));
        // A scan with its cover's title recognised is still a scan.
        QString coverOnly = line + "\f";
        for (int i = 0; i < 30; ++i)
            coverOnly += "\f";
        QVERIFY(PdfOcr::looksScanned(coverOnly));
        // Page numbers and a stray mark don't make a text layer.
        QVERIFY(PdfOcr::looksScanned("1\f2\f iii \f"));
        QVERIFY(PdfOcr::looksScanned("xviii\f\f\f"));
    }

    void scannedPdfIsRecognisedOnceAndKept() {
        if (QStandardPaths::findExecutable("pdftoppm").isEmpty() || PdfOcr::tesseract().isEmpty()
            || PdfOcr::installedLanguages(PdfOcr::tesseract()).isEmpty())
            QSKIP("pdftoppm, tesseract or its language data is not installed");
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/ocr").removeRecursively();
        QTemporaryDir dir;
        const QString path = dir.filePath("scan.pdf");
        writeScannedPdf(path, {"The quick brown fox jumps over the lazy dog.",
                               "Rivers run down from the mountains to the sea."});
        QFile pdf(path);
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        const QByteArray before = pdf.readAll();
        pdf.close();

        QList<std::pair<int, int>> reports;
        QMutex mutex;
        PdfOcr::Control control;
        control.progress = [&](int done, int total) {
            QMutexLocker lock(&mutex);
            reports.append({done, total});
        };
        QString error;
        auto book = BookLoader::load(path, &error, control);
        QVERIFY2(book, qPrintable(error));
        QVERIFY(book->recognised);
        QCOMPARE(book->format, QString("pdf"));
        QString text;
        for (const auto &p : book->chapters.at(0).paragraphs)
            text += p.text + "\n";
        QVERIFY2(text.contains("quick brown fox"), qPrintable(text));
        QVERIFY2(text.contains("mountains to the sea"), qPrintable(text));
        QCOMPARE(reports.first(), std::pair(0, 2));
        QVERIFY(reports.contains(std::pair(2, 2)));
        // The PDF is only read.
        QVERIFY(pdf.open(QIODevice::ReadOnly));
        QCOMPARE(pdf.readAll(), before);
        pdf.close();
        // The text is kept under the book's hash, and the pages put away.
        QCOMPARE(book->fingerprint, Annotations::fingerprint(path));
        const QString kept = PdfOcr::cacheFile(book->fingerprint);
        QVERIFY(QFileInfo::exists(kept));
        QVERIFY(!QFileInfo::exists(kept.chopped(4) + ".pages"));

        // The second time needs no Tesseract, and reports no progress.
        QTemporaryDir tools;
        for (const char *tool : {"pdftotext", "pdfinfo", "pdftohtml", "pdftoppm"})
            QVERIFY(QFile::link(QStandardPaths::findExecutable(tool), tools.filePath(tool)));
        PathPrefix path_(tools.path(), true);
        QVERIFY(PdfOcr::tesseract().isEmpty());
        reports.clear();
        book = BookLoader::load(path, &error, control);
        QVERIFY2(book, qPrintable(error));
        QVERIFY(book->recognised);
        QVERIFY(reports.isEmpty());
        QCOMPARE(book->chapters.at(0).paragraphs.first().text, QString(text.section('\n', 0, 0)));
    }

    void scannedPdfWithoutTesseractSaysWhatToInstall() {
        if (QStandardPaths::findExecutable("pdftoppm").isEmpty())
            QSKIP("poppler is not installed");
        QTemporaryDir dir;
        const QString path = dir.filePath("scan.pdf");
        writeScannedPdf(path, {"Nothing to see without a reader of pictures."});
        QTemporaryDir tools;
        for (const char *tool : {"pdftotext", "pdfinfo", "pdftohtml", "pdftoppm"})
            QVERIFY(QFile::link(QStandardPaths::findExecutable(tool), tools.filePath(tool)));
        PathPrefix path_(tools.path(), true);
        QString error;
        QVERIFY(!BookLoader::load(path, &error));
        QVERIFY2(error.contains("Tesseract") && error.contains("omarchy-pkg-add tesseract tesseract-data-eng"),
                 qPrintable(error));

        // Tesseract with no language data says which to install.
        const QString fake = tools.filePath("tesseract");
        write(fake, "#!/bin/sh\nprintf 'List of available languages in \"/x/\" (1):\\nosd\\n'\n");
        QFile(fake).setPermissions(QFile(fake).permissions() | QFileDevice::ExeOwner);
        QVERIFY(!BookLoader::load(path, &error));
        QVERIFY2(error.contains("tesseract-data-eng") && error.contains("language data"), qPrintable(error));
    }

    void stoppingRecognitionKeepsThePagesDone() {
        if (QStandardPaths::findExecutable("pdftoppm").isEmpty())
            QSKIP("poppler is not installed");
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/ocr").removeRecursively();
        QTemporaryDir dir;
        const QString path = dir.filePath("long-scan.pdf");
        QStringList pages;
        for (int i = 0; i < 12; ++i)
            pages << QString("Page %1 of a long scan.").arg(i + 1);
        writeScannedPdf(path, pages);
        QTemporaryDir tools;
        QVERIFY(!writeFakeTesseract(tools.path()).isEmpty());
        PathPrefix path_(tools.path());
        qputenv("FAKE_TESSERACT_DELAY", "30");

        std::atomic<bool> cancel(false);
        PdfOcr::Control control;
        control.cancel = &cancel;
        control.progress = [&](int done, int) {
            if (done >= 1)
                cancel = true;
        };
        QElapsedTimer clock;
        clock.start();
        QString error;
        bool cancelled = false;
        QVERIFY(!BookLoader::load(path, &error, control, &cancelled));
        // The pages being read are dropped at once, not waited for.
        QVERIFY2(clock.elapsed() < 10000, qPrintable(QString::number(clock.elapsed())));
        QVERIFY(cancelled);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const QString folder = PdfOcr::cacheFile(Annotations::fingerprint(path)).chopped(4) + ".pages";
        const QStringList kept = QDir(folder).entryList({"*.txt"}, QDir::Files);
        QVERIFY2(kept.contains("00001.txt"), qPrintable(kept.join(' ')));
        QVERIFY(kept.size() < 12);

        // The next time picks up after the pages kept.
        qputenv("FAKE_TESSERACT_DELAY", "0");
        int first = -1;
        control.cancel = nullptr;
        control.progress = [&](int done, int) {
            if (first < 0)
                first = done;
        };
        const auto book = BookLoader::load(path, &error, control, &cancelled);
        qunsetenv("FAKE_TESSERACT_DELAY");
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(first, int(kept.size()));
        QVERIFY(!QFileInfo::exists(folder));
        QCOMPARE(book->chapters.at(0).paragraphs.first().text, QString("The first page tells of a river."));
    }

    void twoOpensOfOneScanShareTheWork() {
        if (QStandardPaths::findExecutable("pdftoppm").isEmpty())
            QSKIP("poppler is not installed");
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/ocr").removeRecursively();
        QTemporaryDir dir;
        const QString path = dir.filePath("shared-scan.pdf");
        writeScannedPdf(path, {"One.", "Two.", "Three.", "Four."});
        QTemporaryDir tools;
        QVERIFY(!writeFakeTesseract(tools.path()).isEmpty());
        PathPrefix path_(tools.path());
        // Slow enough that the two overlap, as the window and a command
        // opening the same scan do.
        qputenv("FAKE_TESSERACT_DELAY", "1");
        std::atomic<int> recognising(0);
        auto open = [&] {
            PdfOcr::Control control;
            bool counted = false;
            control.progress = [&](int, int) {
                if (!counted) {
                    counted = true;
                    ++recognising;
                }
            };
            QString error;
            const auto book = BookLoader::load(path, &error, control);
            return book ? book->chapters.at(0).paragraphs.first().text : "error: " + error;
        };
        QFuture<QString> first = QtConcurrent::run(open);
        QFuture<QString> second = QtConcurrent::run(open);
        const QString a = first.result(), b = second.result();
        qunsetenv("FAKE_TESSERACT_DELAY");
        QCOMPARE(a, QString("The first page tells of a river."));
        QCOMPARE(b, a);
        // Only one of them read the pages; the other took what it kept.
        QCOMPARE(recognising.load(), 1);
        QVERIFY(!QFileInfo::exists(PdfOcr::cacheFile(Annotations::fingerprint(path)).chopped(4) + ".pages"));
    }

    void recognisingAScanShowsProgressAndStops() {
        if (QStandardPaths::findExecutable("pdftoppm").isEmpty())
            QSKIP("poppler is not installed");
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/ocr").removeRecursively();
        QTemporaryDir dir;
        const QString path = dir.filePath("window-scan.pdf");
        writeScannedPdf(path, {"One.", "Two.", "Three.", "Four."});
        QTemporaryDir tools;
        QVERIFY(!writeFakeTesseract(tools.path()).isEmpty());
        PathPrefix path_(tools.path());
        qputenv("FAKE_TESSERACT_DELAY", "30");

        AppWindow app(dir.path());
        QVERIFY(app.show());
        app.reader.open(path);
        QVERIFY(app.reader.loading());
        // The first page answers at once and the rest hang: one in four.
        QTRY_COMPARE(app.reader.pagesRecognised(), 1);
        QCOMPARE(app.reader.pagesToRecognise(), 4);
        QTRY_COMPARE(app.items("recognitionProgress").size(), 1);
        QQuickItem *bar = app.items("recognitionProgress").first();
        const QImage shot = app.grab("ocr-progress");
        const QRect area = app.area(shot, bar);
        // The filled part of the bar is drawn in the accent, a quarter of
        // the way along.
        const QColor accent(app.theme.accent());
        int filled = -1;
        for (int x = area.left(); x <= area.right(); ++x)
            for (int y = area.top(); y <= area.bottom(); ++y) {
                const QColor c = shot.pixelColor(x, y);
                if (qAbs(c.red() - accent.red()) + qAbs(c.green() - accent.green()) + qAbs(c.blue() - accent.blue()) < 30)
                    filled = x;
            }
        QVERIFY2(filled >= 0, "no progress drawn");
        const double share = double(filled - area.left() + 1) / area.width();
        QVERIFY2(share > 0.2 && share < 0.3, qPrintable(QString("the bar is %1 full").arg(share)));
        // Its words say so too.
        QVERIFY(brightPixels(shot, area.adjusted(-40, -80, 40, 120)) > 200);

        // Stop leaves the window as it was, with nothing to complain about.
        QTRY_COMPARE(app.items("stopRecognitionButton").size(), 1);
        QQuickItem *stop = app.items("stopRecognitionButton").first();
        QTest::mouseClick(app.window, Qt::LeftButton, {},
                          stop->mapToScene(QPointF(stop->width() / 2, stop->height() / 2)).toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(!app.reader.loading(), 10000);
        QVERIFY(!app.reader.hasBook());
        QCOMPARE(app.reader.error(), QString());
        QCOMPARE(app.reader.pagesToRecognise(), 0);

        // Opening it again goes on from there and opens the book.
        qputenv("FAKE_TESSERACT_DELAY", "0");
        app.reader.open(path);
        QTRY_VERIFY_WITH_TIMEOUT(app.reader.hasBook(), 20000);
        qunsetenv("FAKE_TESSERACT_DELAY");
        QCOMPARE(app.reader.error(), QString());
        QVERIFY(app.items("recognitionProgress").isEmpty());
    }

    void loaderReportsProblems() {
        QString error;
        QVERIFY(!BookLoader::load("/nonexistent/book.epub", &error));
        QVERIFY(error.contains("does not exist"));
        QTemporaryDir dir;
        write(dir.filePath("x.cbz"), "PK");
        QVERIFY(!BookLoader::load(dir.filePath("x.cbz"), &error));
        QVERIFY(error.contains(".cbz"));
        write(dir.filePath("empty.txt"), "\n\n  \n");
        QVERIFY(!BookLoader::load(dir.filePath("empty.txt"), &error));
        QVERIFY(error.contains("No readable text"));
        write(dir.filePath("bad.epub"), "not a zip");
        QVERIFY(!BookLoader::load(dir.filePath("bad.epub"), &error));
    }

    void textDecodingFallsBackFromUtf8() {
        QCOMPARE(BookLoader::decodeText("caf\xc3\xa9"), QString("café"));
        QCOMPARE(BookLoader::decodeText("caf\xe9"), QString("café"));
        QCOMPARE(BookLoader::decodeText("\xef\xbb\xbfhi"), QString("hi"));
    }

    // Timing words to Kokoro's audio.

    void timestampsParse() {
        const auto words = Speech::parseTimestamps("word\tstart_sec\tend_sec\nHello\t0.000\t0.250\n,\t0.250\t0.300\nworld\t0.300\t0.700\n");
        QCOMPARE(words.size(), 3);
        QCOMPARE(words[2].word, QString("world"));
        QCOMPARE(words[2].start, 0.3);
    }

    void alignmentMatchesKokoroWords() {
        const QStringList text{"Don’t", "worry", "it", "was", "1984", "and", "Mr", "Smith", "read", "well-known", "books"};
        const auto spoken = Speech::parseTimestamps(
            "word\tstart_sec\tend_sec\nDon't\t0.000\t0.222\nworry\t0.222\t0.620\n:\t0.620\t0.800\nit\t0.800\t0.878\n"
            "was\t0.878\t1.039\n1984\t1.039\t2.409\n,\t2.409\t2.544\nand\t2.544\t2.664\nMr\t2.664\t3.336\n.\t3.336\t3.606\n"
            "Smith\t3.606\t3.920\nread\t3.920\t4.198\nwell\t4.198\t4.400\nknown\t4.400\t4.659\nbooks\t4.659\t5.330\n");
        const auto timings = Speech::align(text, spoken, 5.6);
        QCOMPARE(timings.size(), text.size());
        QCOMPARE(timings[0].start, 0.0);
        QCOMPARE(timings[4].start, 1.039);
        QCOMPARE(timings[7].start, 3.606);
        QCOMPARE(timings[9].start, 4.198); // "well" + "known" become one word
        QCOMPARE(timings[9].end, 4.659);
        QCOMPARE(timings[10].start, 4.659);
    }

    void alignmentInterpolatesSkippedWords() {
        const QStringList text{"one", "two", "three", "four"};
        const auto spoken = Speech::parseTimestamps("w\ts\te\none\t0\t1\nthree\t2\t3\nfour\t3\t4\n");
        const auto timings = Speech::align(text, spoken, 4);
        QCOMPARE(timings[1].start, 1.0);
        QVERIFY(timings[1].end <= 2.0 + 1e-9);
        QCOMPARE(timings[2].start, 2.0);
    }

    void alignmentFallsBackToEstimates() {
        const QStringList text{"alpha", "beta", "gamma"};
        const auto timings = Speech::align(text, {}, 3.0);
        QCOMPARE(timings.size(), 3);
        QCOMPARE(timings[0].start, 0.0);
        QVERIFY(timings[1].start > 0 && timings[2].start > timings[1].start);
        QVERIFY(qAbs(timings[2].end - 3.0) < 1e-9);
    }

    void wavParsesFloatAndStereoInt16() {
        Audio audio;
        QString error;
        QVERIFY2(Speech::parseWav(wav(24000, 1, {0.5f, -0.25f}), &audio, &error), qPrintable(error));
        QCOMPARE(audio.sampleRate, 24000);
        QCOMPARE(audio.frames(), 2);
        QCOMPARE(reinterpret_cast<const float *>(audio.samples.constData())[1], -0.25f);

        QByteArray pcm;
        for (qint16 s : {qint16(16384), qint16(0), qint16(-16384), qint16(-16384)})
            pcm.append(reinterpret_cast<const char *>(&s), 2);
        QVERIFY(Speech::parseWav(wavHeader(1, 2, 22050, 16, pcm.size()) + pcm, &audio, &error));
        QCOMPARE(audio.frames(), 2);
        QCOMPARE(reinterpret_cast<const float *>(audio.samples.constData())[0], 0.25f);
        QCOMPARE(reinterpret_cast<const float *>(audio.samples.constData())[1], -0.5f);

        QVERIFY(!Speech::parseWav("garbage", &audio, &error));
    }

    // The narration is mono, but its channel must be positioned: an unknown
    // layout reaches PipeWire as AUX0, which plays in one ear only.
    void narrationFormatIsPositionedMono() {
        for (const auto sampleFormat : {QAudioFormat::Float, QAudioFormat::Int16}) {
            const QAudioFormat format = AudioPlayer::narrationFormat(24000, sampleFormat);
            QCOMPARE(format.channelConfig(), QAudioFormat::ChannelConfigMono);
            QCOMPARE(format.channelCount(), 1);
            QCOMPARE(format.sampleRate(), 24000);
            QCOMPARE(format.sampleFormat(), sampleFormat);
            QCOMPARE(format.bytesPerFrame(), sampleFormat == QAudioFormat::Float ? 4 : 2);
            QCOMPARE(format.framesForDuration(1000000), qint64(24000));
        }
    }

    // Kokoros.

    void kokoroSetupSearchesOverrides() {
        QTemporaryDir dir;
        const QString koko = dir.filePath("koko");
        write(koko, "#!/bin/sh\n");
        QFile::setPermissions(koko, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        KokoroSetup setup = KokoroSetup::find(koko, dir.path());
        QVERIFY(!setup.ready());
        QVERIFY(setup.problem().contains("kokoro-v1.0.onnx"));
        write(dir.filePath("kokoro-v1.0.onnx"), "x");
        write(dir.filePath("voices-v1.0.bin"), "x");
        setup = KokoroSetup::find(koko, dir.path());
        QVERIFY(setup.ready());
        QVERIFY(setup.problem().isEmpty());
        QCOMPARE(setup.model, dir.filePath("kokoro-v1.0.onnx"));
        QVERIFY(!KokoroSetup::find(dir.filePath("missing"), dir.path()).ready());
    }

    void voicesMapToLanguages() {
        QCOMPARE(Voices::languageFor("af_heart"), QString("en-us"));
        QCOMPARE(Voices::languageFor("bm_george"), QString("en-gb"));
        QCOMPARE(Voices::languageFor("pf_dora"), QString("pt-br"));
        QCOMPARE(Voices::languageFor("zf_xiaobei"), QString("cmn"));
        QVERIFY(Voices::all().size() > 20);
        const QStringList arguments = KokoroRunner::arguments({{}, "pf_dora", 1.25}, "in.txt", "s_{line}.wav");
        QVERIFY(arguments.contains("--timestamps"));
        QCOMPARE(arguments.at(arguments.indexOf("--lan") + 1), QString("pt-br"));
        QCOMPARE(arguments.at(arguments.indexOf("--speed") + 1), QString("1.25"));
        QVERIFY(arguments.indexOf("file") < arguments.indexOf("--output"));
    }

    void runnerReportsSentencesFromKoko() {
        QTemporaryDir dir;
        const KokoroSetup setup = fakeKoko(dir);
        KokoroRunner runner;
        QSignalSpy ready(&runner, &KokoroRunner::sentenceReady);
        QSignalSpy failed(&runner, &KokoroRunner::sentenceFailed);
        QSignalSpy finished(&runner, &KokoroRunner::finished);
        QVERIFY(runner.start({setup, "af_heart", 1.0}, {{10, "Hello there."}, {11, "FAIL"}, {14, "Line\nwith break."}}));
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(finished.first().at(0).toBool());
        QCOMPARE(ready.size(), 2);
        QCOMPARE(ready.at(0).at(0).toInt(), 10);
        QCOMPARE(ready.at(1).at(0).toInt(), 14);
        QVERIFY(QFile::exists(ready.at(1).at(1).toString()));
        QVERIFY(ready.at(1).at(2).toString().endsWith(".tsv"));
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed.first().at(0).toInt(), 11);
    }

    void runnerReportsAMissingSetup() {
        KokoroRunner runner;
        QSignalSpy finished(&runner, &KokoroRunner::finished);
        QVERIFY(!runner.start({KokoroSetup{}, "af_heart", 1.0}, {{0, "Hi."}}));
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(0).toBool());
        QVERIFY(finished.first().at(1).toString().contains("omareader setup"));
    }

    void narratorHasNothingToPlayWhereNothingIsRead() {
        QTemporaryDir dir;
        Narrator narrator;
        narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        Book book;
        book.chapters = {{"One", {{"https://example.com/only", 0}, {"1 A footnote.", 0, {}, true}}}};
        book.segment();
        narrator.setBook(std::make_shared<Book>(book));
        narrator.play(0);
        QCOMPARE(narrator.state(), Narrator::Stopped);
        narrator.play(1);
        QCOMPARE(narrator.state(), Narrator::Stopped);
        QVERIFY(narrator.error().isEmpty());
    }

    void narratorSaysWhatIsMissing() {
        QTemporaryDir dir;
        Narrator narrator;
        narrator.setOverrides(dir.filePath("no-koko"), dir.path());
        QVERIFY(!narrator.available());
        Book book;
        book.chapters = {{"One", {{"Hello world.", 0}}}};
        book.segment();
        narrator.setBook(std::make_shared<Book>(book));
        narrator.play(0);
        QCOMPARE(narrator.state(), Narrator::Stopped);
        QVERIFY(narrator.error().contains("koko"));
        narrator.setOverrides({}, {});
    }

    // The sleep timer.

    void sleepTimerCountsListening() {
        SleepTimer timer;
        QVERIFY(!timer.isOn());
        QCOMPARE(timer.msLeft(), -1);
        QVERIFY(!timer.overdue());

        timer.setMinutes(1);
        QVERIFY(timer.isOn());
        QCOMPARE(timer.minutes(), 1);
        QCOMPARE(timer.msLeft(), 60000);
        timer.listen(59000);
        timer.listen(-5);
        QCOMPARE(timer.msLeft(), 1000);
        timer.listen(1000);
        QCOMPARE(timer.msLeft(), 0);
        // A sentence may run on past the time, but not for long.
        timer.listen(SleepTimer::GraceMs - 1);
        QVERIFY(!timer.overdue());
        timer.listen(1);
        QVERIFY(timer.overdue());
        QCOMPARE(timer.msLeft(), 0);

        // Setting it again starts over; 0 turns it off.
        timer.setMinutes(15);
        QCOMPARE(timer.msLeft(), 15 * 60000);
        QVERIFY(!timer.overdue());
        timer.setMinutes(0);
        QVERIFY(!timer.isOn());

        timer.setChapterEnd();
        QVERIFY(timer.isOn());
        QCOMPARE(timer.minutes(), 0);
        QCOMPARE(timer.msLeft(), -1);
        timer.listen(10 * 3600 * 1000);
        QVERIFY(!timer.overdue());
        timer.cancel();
        QVERIFY(!timer.isOn());
    }

    void sleepTimerStopsTheStreamAtTheStartOfASentence() {
        // Three sentences of chapter 0, then two of chapter 1, a second
        // (100 frames at 100 Hz) apart.
        const int rate = 100;
        const QList<SleepTimer::Queued> queued{{0, 0}, {0, 100}, {0, 200}, {1, 300}, {1, 400}};
        SleepTimer timer;
        QCOMPARE(timer.stopFrame(queued, 0, rate), -1);

        // At the end of the chapter: where the next chapter starts, wherever
        // in the chapter the voice is.
        timer.setChapterEnd();
        QCOMPARE(timer.stopFrame(queued, 0, rate), 300);
        QCOMPARE(timer.stopFrame(queued, 250, rate), 300);
        // Set again where it stopped, it goes on to the end of the next one,
        // which isn't queued yet.
        QCOMPARE(timer.stopFrame(queued, 300, rate), -1);
        QCOMPARE(timer.stopFrame(queued + QList<SleepTimer::Queued>{{2, 500}}, 300, rate), 500);
        // A sentence that couldn't be spoken is never queued, so the chapter
        // still ends where the next one starts.
        QCOMPARE(timer.stopFrame({{0, 0}, {0, 100}, {1, 200}}, 50, rate), 200);
        // Nothing queued past the chapter yet: no stopping point yet.
        QCOMPARE(timer.stopFrame({{0, 0}, {0, 100}}, 50, rate), -1);
        QCOMPARE(timer.stopFrame({}, 0, rate), -1);

        // Counting minutes: the first sentence to start once the time is up,
        // so the one it runs out in is finished.
        timer.setMinutes(1);
        timer.listen(60000 - 1500);
        QCOMPARE(timer.stopFrame(queued, 0, rate), 200);
        QCOMPARE(timer.stopFrame(queued, 120, rate), 300);
        timer.listen(1500);
        QCOMPARE(timer.stopFrame(queued, 100, rate), 200);
        QCOMPARE(timer.stopFrame(queued, 200, rate), 300);
        // Ran out in the last sentence queued: wait for the next one.
        QCOMPARE(timer.stopFrame(queued, 450, rate), -1);
        timer.cancel();
        QCOMPARE(timer.stopFrame(queued, 0, rate), -1);
    }

    void audioPlayerCountsTheLastFrameHeard() {
        // The sink counts whole microseconds: 366442 frames at 24 kHz are
        // 15268416.67 of them, reported as 15268416, and the narration only
        // ends once the last frame is counted as heard.
        QCOMPARE(AudioPlayer::framesIn(15268416, 24000), qint64(366442));
        QCOMPARE(AudioPlayer::framesIn(1000000, 24000), qint64(24000));
        QCOMPARE(AudioPlayer::framesIn(0, 24000), qint64(0));
    }

    void audioPlayerWritesNothingPastItsLimit() {
        // Four bytes a frame; room for 100 frames, 80 pending.
        QCOMPARE(AudioPlayer::writable(400, 320, 0, -1, 4), qsizetype(320));
        QCOMPARE(AudioPlayer::writable(200, 320, 0, -1, 4), qsizetype(200));
        QCOMPARE(AudioPlayer::writable(400, 320, 10, 50, 4), qsizetype(160));
        QCOMPARE(AudioPlayer::writable(400, 320, 50, 50, 4), qsizetype(0));
        QCOMPARE(AudioPlayer::writable(400, 320, 60, 50, 4), qsizetype(0));
        // Whole frames only.
        QCOMPARE(AudioPlayer::writable(399, 400, 0, -1, 4), qsizetype(396));
        QCOMPARE(AudioPlayer::writable(0, 320, 0, -1, 4), qsizetype(0));
    }

    void narratorSleepTimerCountsOnlyWhilePlaying() {
        Narrator narrator;
        QSignalSpy changed(&narrator, &Narrator::sleepChanged);
        QSignalSpy asleep(&narrator, &Narrator::fellAsleep);
        Book book;
        book.chapters = {{"One", {{"First. Second.", 0}}}, {"Two", {{"Third. Fourth.", 0}}}};
        book.segment();
        narrator.setBook(std::make_shared<Book>(book));
        QCOMPARE(narrator.sleepSecondsLeft(), -1);

        narrator.sleepAfter(1);
        QVERIFY(narrator.sleepTimerOn());
        QCOMPARE(narrator.sleepMinutes(), 1);
        QVERIFY(!narrator.sleepAtChapterEnd());
        QCOMPARE(narrator.sleepSecondsLeft(), 60);
        QCOMPARE(changed.size(), 1);

        // Nothing goes by while paused.
        narrator.showForTests(Narrator::Paused, 0, 0);
        narrator.listenForTests(90000);
        QCOMPARE(narrator.sleepSecondsLeft(), 60);
        QCOMPARE(narrator.state(), Narrator::Paused);

        narrator.showForTests(Narrator::Playing, 0, 0);
        narrator.listenForTests(30500);
        QCOMPARE(narrator.sleepSecondsLeft(), 30);
        narrator.listenForTests(29500);
        QCOMPARE(narrator.sleepSecondsLeft(), 0);
        // With nothing queued to stop at, it waits for the sentence, but
        // not for ever.
        QCOMPARE(narrator.state(), Narrator::Playing);
        narrator.listenForTests(SleepTimer::GraceMs);
        QCOMPARE(narrator.state(), Narrator::Paused);
        QVERIFY(!narrator.sleepTimerOn());
        QCOMPARE(narrator.sleepSecondsLeft(), -1);
        QCOMPARE(asleep.size(), 1);

        narrator.sleepAtEndOfChapter();
        QVERIFY(narrator.sleepAtChapterEnd());
        QCOMPARE(narrator.sleepMinutes(), 0);
        QCOMPARE(narrator.sleepSecondsLeft(), -1);
        narrator.showForTests(Narrator::Playing, 0, 0);
        narrator.listenForTests(3600 * 1000);
        QCOMPARE(narrator.state(), Narrator::Playing);

        // Turning it off, or another book, ends it.
        narrator.cancelSleep();
        QVERIFY(!narrator.sleepTimerOn());
        narrator.sleepAfter(15);
        narrator.setBook(nullptr);
        QVERIFY(!narrator.sleepTimerOn());
        QCOMPARE(asleep.size(), 1);
    }

    // Voice settings for both engines.

    void voiceSettingsKeepKokoroAsTheDefault() {
        QSettings().remove("voice");
        QCOMPARE(VoiceSettings::selectedEngine(), Engine::Kokoro);
        const VoiceSettings kokoro = VoiceSettings::loadSelected();
        QCOMPARE(kokoro.engine, Engine::Kokoro);
        QCOMPARE(kokoro.voice, QString("af_heart"));
        QCOMPARE(kokoro.speed, 1.0);
        QCOMPARE(kokoro.number("volume"), 100.0);
        QCOMPARE(kokoro.number("paragraphPause"), 0.45);
        VoiceSettings::setSelectedEngine("espeak");
        QCOMPARE(VoiceSettings::selectedEngine(), Engine::Kokoro);
        VoiceSettings::setSelectedEngine(Engine::Qwen);
        const VoiceSettings qwen = VoiceSettings::loadSelected();
        QCOMPARE(qwen.engine, Engine::Qwen);
        QCOMPARE(qwen.voice, QString("ryan"));
        QCOMPARE(qwen.language, QString("English"));
        QCOMPARE(qwen.text("model"), QString("0.6b"));
        QCOMPARE(qwen.number("temperature"), 0.9);
        QSettings().remove("voice");
    }

    void voiceSettingsReadTheOldKokoroKeys() {
        QSettings stored;
        stored.remove("voice");
        // What versions before Qwen3-TTS saved.
        stored.setValue("voice/name", "pf_dora");
        stored.setValue("voice/speed", 1.25);
        VoiceSettings kokoro = VoiceSettings::load(Engine::Kokoro);
        QCOMPARE(kokoro.voice, QString("pf_dora"));
        QCOMPARE(kokoro.speed, 1.25);
        QCOMPARE(VoiceSettings::selectedEngine(), Engine::Kokoro);
        kokoro.speed = 1.5;
        kokoro.save();
        QCOMPARE(stored.value("voice/speed").toDouble(), 1.5);
        QCOMPARE(stored.value("voice/name").toString(), QString("pf_dora"));
        stored.setValue("voice/name", "zz_nobody");
        QCOMPARE(VoiceSettings::load(Engine::Kokoro).voice, QString("af_heart"));
        stored.remove("voice");
    }

    void voiceSettingsArePerEngineAndReset() {
        QSettings().remove("voice");
        VoiceSettings qwen = VoiceSettings::load(Engine::Qwen);
        QVERIFY(qwen.set("voice", "serena"));
        QVERIFY(qwen.set("language", "Portuguese"));
        QVERIFY(qwen.set("temperature", 0.6));
        QVERIFY(qwen.set("speed", "1.3"));
        qwen.save();
        VoiceSettings kokoro = VoiceSettings::load(Engine::Kokoro);
        QVERIFY(kokoro.set("volume", 120));
        kokoro.save();

        qwen = VoiceSettings::load(Engine::Qwen);
        QCOMPARE(qwen.voice, QString("serena"));
        QCOMPARE(qwen.language, QString("Portuguese"));
        QCOMPARE(qwen.number("temperature"), 0.6);
        QCOMPARE(qwen.speed, 1.3);
        QCOMPARE(qwen.number("volume"), 100.0); // Kokoro's volume is Kokoro's own
        QCOMPARE(VoiceSettings::load(Engine::Kokoro).number("volume"), 120.0);
        QCOMPARE(VoiceSettings::load(Engine::Kokoro).voice, QString("af_heart"));
        // Only what differs from the recommendation is stored.
        QVERIFY(QSettings().contains("voice/qwen/tuning/temperature"));
        QVERIFY(!QSettings().contains("voice/qwen/tuning/topP"));

        VoiceSettings::reset(Engine::Qwen);
        qwen = VoiceSettings::load(Engine::Qwen);
        QCOMPARE(qwen.voice, QString("serena")); // the voice is a choice, not tuning
        QCOMPARE(qwen.language, QString("Portuguese"));
        QCOMPARE(qwen.number("temperature"), 0.9);
        QCOMPARE(qwen.speed, 1.0);
        QCOMPARE(VoiceSettings::load(Engine::Kokoro).number("volume"), 120.0);
        QSettings().remove("voice");
    }

    void voiceSettingsRejectWhatTheEngineDoesNotSupport() {
        VoiceSettings qwen = VoiceSettings::recommended(Engine::Qwen);
        QString error;
        QVERIFY(!qwen.set("voice", "af_heart", &error));
        QVERIFY(error.contains("af_heart"));
        QVERIFY(!qwen.set("language", "Klingon", &error));
        QVERIFY(!qwen.set("blend", "af_bella", &error)); // a Kokoro setting
        QVERIFY(error.contains("blend"));
        QVERIFY(!qwen.set("temperature", 5, &error));
        QVERIFY(error.contains("0.3"));
        QVERIFY(!qwen.set("speed", 2.5, &error));
        QVERIFY(!qwen.set("model", "7b", &error));
        QVERIFY(error.contains("1.7b"));
        QVERIFY(qwen.set("temperature", 0.6234));
        QCOMPARE(qwen.number("temperature"), 0.6); // to the slider's step
        QVERIFY(qwen.set("paragraphPause", 0.45));
        QCOMPARE(qwen.number("paragraphPause"), 0.45);
        VoiceSettings kokoro = VoiceSettings::recommended(Engine::Kokoro);
        QVERIFY(!kokoro.set("language", "English", &error)); // Kokoro's language comes with its voice
        QVERIFY(!kokoro.set("temperature", 0.6, &error));
        QCOMPARE(VoiceSettings::clampSpeed(0.1), 0.5);
        QCOMPARE(VoiceSettings::clampSpeed(1.234), 1.25);
    }

    void enginesOfferOnlyTheirOwnVoicesAndLanguages() {
        QVERIFY(EngineCatalog::hasVoice(Engine::Kokoro, "af_heart"));
        QVERIFY(!EngineCatalog::hasVoice(Engine::Kokoro, "ryan"));
        QVERIFY(EngineCatalog::hasVoice(Engine::Qwen, "ryan"));
        QCOMPARE(EngineCatalog::voices(Engine::Qwen).size(), 9);
        QVERIFY(EngineCatalog::languages(Engine::Kokoro).isEmpty());
        QVERIFY(EngineCatalog::hasLanguage(Engine::Qwen, "Portuguese"));
        QVERIFY(EngineCatalog::hasLanguage(Engine::Qwen, "Auto"));
        QVERIFY(!EngineCatalog::hasLanguage(Engine::Qwen, "Hindi"));
        // Kokoro has no sampling knobs, and Qwen has no voice blending.
        QVERIFY(!Tuning::find(Tuning::parameters(Engine::Kokoro), "temperature"));
        QVERIFY(!Tuning::find(Tuning::parameters(Engine::Qwen), "blend"));
        for (const QString &engine : Engine::all()) {
            for (const char *shared : {"volume", "sentencePause", "paragraphPause", "headingPause", "chapterPause"})
                QVERIFY(Tuning::find(Tuning::parameters(engine), shared));
            for (const TuningParameter &p : Tuning::parameters(engine)) {
                bool ok = false;
                QCOMPARE(Tuning::normalize(p, p.recommended, &ok), p.recommended);
                QVERIFY2(ok, qPrintable(engine + "/" + p.key));
                QVERIFY(!p.label.isEmpty() && !p.description.isEmpty());
            }
        }
        QCOMPARE(EngineCatalog::previewLanguage(Engine::Kokoro, "pf_dora", {}), QString("pt"));
        QCOMPARE(EngineCatalog::previewLanguage(Engine::Qwen, "ryan", "Portuguese"), QString("pt"));
        QVERIFY(EngineCatalog::previewText("pt").contains(" "));
    }

    // A paragraph in each language, written for these tests: the same
    // story of a lighthouse keeper, so every language has the same chance.
    static QString storyIn(const QString &code) {
        static const QHash<QString, QString> stories = {
            {"en", "The old lighthouse keeper climbed the stairs every evening. He was tired, but he never missed a "
                   "night, because the ships that passed the rocks needed his light. When the storm came, the waves "
                   "were higher than the house, and the wind would not stop. His daughter stayed with him, and "
                   "together they kept the lamp burning until the morning. They had little money, but they were "
                   "proud of the work, and the town remembered them for many years."},
            {"pt", "O velho faroleiro subia a escada todas as noites. Ele estava cansado, mas nunca faltou uma "
                   "noite, porque os navios que passavam pelas pedras precisavam da sua luz. Quando a tempestade "
                   "chegou, as ondas eram mais altas do que a casa, e o vento não parava. A filha ficou com ele, e "
                   "juntos mantiveram a lâmpada acesa até a manhã. Eles tinham pouco dinheiro, mas tinham orgulho "
                   "do trabalho, e a cidade se lembrou deles por muitos anos."},
            {"es", "El viejo farero subía la escalera todas las noches. Estaba cansado, pero nunca faltó una noche, "
                   "porque los barcos que pasaban por las rocas necesitaban su luz. Cuando llegó la tormenta, las "
                   "olas eran más altas que la casa, y el viento no paraba. Su hija se quedó con él, y juntos "
                   "mantuvieron la lámpara encendida hasta la mañana. Tenían poco dinero, pero estaban orgullosos "
                   "del trabajo, y el pueblo los recordó durante muchos años."},
            {"fr", "Le vieux gardien du phare montait l'escalier tous les soirs. Il était fatigué, mais il ne "
                   "manquait jamais une nuit, parce que les bateaux qui passaient près des rochers avaient besoin "
                   "de sa lumière. Quand la tempête est arrivée, les vagues étaient plus hautes que la maison, et le "
                   "vent ne s'arrêtait pas. Sa fille est restée avec lui, et ensemble ils ont gardé la lampe allumée "
                   "jusqu'au matin. Ils avaient peu d'argent, mais ils étaient fiers de leur travail."},
            {"it", "Il vecchio guardiano del faro saliva le scale ogni sera. Era stanco, ma non mancava mai una "
                   "notte, perché le navi che passavano vicino agli scogli avevano bisogno della sua luce. Quando "
                   "arrivò la tempesta, le onde erano più alte della casa, e il vento non si fermava. Sua figlia "
                   "rimase con lui, e insieme tennero la lampada accesa fino al mattino. Avevano pochi soldi, ma "
                   "erano orgogliosi del loro lavoro, e la città si ricordò di loro per molti anni."},
            {"de", "Der alte Leuchtturmwärter stieg jeden Abend die Treppe hinauf. Er war müde, aber er hat nie "
                   "eine Nacht verpasst, weil die Schiffe, die an den Felsen vorbeifuhren, sein Licht brauchten. Als "
                   "der Sturm kam, waren die Wellen höher als das Haus, und der Wind hörte nicht auf. Seine Tochter "
                   "blieb bei ihm, und zusammen ließen sie die Lampe bis zum Morgen brennen. Sie hatten wenig Geld, "
                   "aber sie waren stolz auf ihre Arbeit, und die Stadt erinnerte sich noch viele Jahre an sie."},
            {"nl", "De oude vuurtorenwachter klom elke avond de trap op. Hij was moe, maar hij heeft nooit een "
                   "nacht overgeslagen, omdat de schepen die langs de rotsen voeren zijn licht nodig hadden. Toen "
                   "de storm kwam, waren de golven hoger dan het huis, en de wind hield niet op. Zijn dochter bleef "
                   "bij hem, en samen hielden ze de lamp aan tot de ochtend. Ze hadden weinig geld, maar ze waren "
                   "trots op hun werk, en de stad heeft hen nog lang herinnerd."},
            {"ru", "Старый смотритель маяка каждый вечер поднимался по лестнице. Он устал, но не пропустил ни "
                   "одной ночи, потому что кораблям, проходившим мимо скал, был нужен его свет."},
            {"uk", "Старий доглядач маяка щовечора піднімався сходами. Він був втомлений, але ніколи не пропускав "
                   "жодної ночі, бо кораблям, що пропливали повз скелі, було потрібне його світло."},
            {"zh", "老灯塔看守人每天晚上都爬上楼梯。他很累，但从来没有错过一个夜晚，因为经过礁石的船只需要他的灯光。"},
            {"ja", "年老いた灯台守は毎晩階段を上った。彼は疲れていたが、一晩も休まなかった。岩のそばを通る船には彼の光が"
                   "必要だったからだ。"},
            {"ko", "늙은 등대지기는 매일 저녁 계단을 올랐다. 그는 지쳤지만 하룻밤도 거르지 않았다. 바위 옆을 지나는 "
                   "배들에게 그의 불빛이 필요했기 때문이다."},
            {"hi", "बूढ़ा प्रकाशस्तंभ रक्षक हर शाम सीढ़ियाँ चढ़ता था। वह थका हुआ था, लेकिन उसने कभी एक भी रात नहीं "
                   "छोड़ी, क्योंकि चट्टानों के पास से गुजरने वाले जहाजों को उसकी रोशनी की ज़रूरत थी।"},
            {"bg", "Старият пазач на фара всяка вечер се изкачваше по стълбите. Той беше уморен, но никога не "
                   "пропусна нито една нощ, защото корабите, които минаваха покрай скалите, имаха нужда от "
                   "светлината му."},
            {"pl", "Stary latarnik co wieczór wspinał się po schodach. Był zmęczony, ale nigdy nie opuścił ani "
                   "jednej nocy, bo statki płynące obok skał potrzebowały jego światła. Kiedy przyszła burza, fale "
                   "były wyższe niż dom, a wiatr nie ustawał."},
        };
        return stories.value(code);
    }

    void languageTagsBecomeCodes() {
        QCOMPARE(Language::fromTag("en-US"), QString("en"));
        QCOMPARE(Language::fromTag("pt_BR"), QString("pt"));
        QCOMPARE(Language::fromTag(" por "), QString("pt"));
        QCOMPARE(Language::fromTag("Português"), QString("pt"));
        QCOMPARE(Language::fromTag("English"), QString("en"));
        QCOMPARE(Language::fromTag("fre"), QString("fr"));
        QCOMPARE(Language::fromTag("ger"), QString("de"));
        QCOMPARE(Language::fromTag("zh-Hant-TW"), QString("zh"));
        QCOMPARE(Language::fromTag("cmn"), QString("zh"));
        // Kokoro's espeak codes, as its voices give them.
        QCOMPARE(Language::fromTag("en-gb"), QString("en"));
        QCOMPARE(Language::fromTag("fr-fr"), QString("fr"));
        QCOMPARE(Language::fromTag("pt-br"), QString("pt"));
        for (const char *none : {"", "und", "mul", "zxx", "Auto", "xx", "klingon"})
            QVERIFY2(Language::fromTag(none).isEmpty(), none);
        QCOMPARE(Language::name("pt"), QString("Portuguese"));
        QVERIFY(Language::name("xx").isEmpty());
    }

    void languageIsGuessedFromTheText() {
        for (const char *code : {"en", "pt", "es", "fr", "it", "de", "nl", "ru", "uk", "zh", "ja", "ko", "hi"}) {
            const Language::Guess guess = Language::guess(storyIn(code));
            QVERIFY2(guess.code == code, qPrintable(QString("%1 guessed as %2").arg(code, guess.code)));
            QVERIFY(guess.confidence > 0);
        }
        // A long text is sure; a line or two never is, nor a language with
        // no list of little words, nor code.
        QVERIFY(Language::guess(storyIn("pt").repeated(3)).confidence > Language::guess(storyIn("pt").left(150)).confidence);
        QVERIFY(Language::guess("The house is on the hill.").code.isEmpty());
        QVERIFY(Language::guess(storyIn("pl")).code.isEmpty());
        // Cyrillic without Russian's or Ukrainian's own letters could be
        // Bulgarian, Serbian or another: no guess.
        QVERIFY(Language::guess(storyIn("bg")).code.isEmpty());
        QVERIFY(Language::guess("for (int i = 0; i < n; ++i) { x[i] = y[i] * 2; } return x;").code.isEmpty());
        QVERIFY(Language::guess("").code.isEmpty());
    }

    void bookLanguageComesFromItsMetadataFirst() {
        QTemporaryDir dir;
        const QStringList portuguese(3, storyIn("pt"));
        auto load = [&](const QString &name, const QString &tag, const QStringList &paragraphs, bool other = false) {
            const QString path = dir.filePath(name);
            Fixtures::writeLanguageEpub(path, tag, paragraphs, other);
            QString error;
            auto book = BookLoader::load(path, &error);
            return book ? std::pair{book->language, book->languageSource} : std::pair{QString("failed"), error};
        };
        QCOMPARE(load("a.epub", "pt-BR", portuguese), std::pair(QString("pt"), QString("metadata")));
        // The metadata comes first, whatever the text looks like.
        QCOMPARE(load("b.epub", "en", portuguese), std::pair(QString("en"), QString("metadata")));
        // Another vocabulary's <language>, with elements inside, is skipped
        // and the book still opens.
        QCOMPARE(load("g.epub", "pt", portuguese, true), std::pair(QString("pt"), QString("metadata")));
        QCOMPARE(load("h.epub", "", portuguese, true), std::pair(QString("pt"), QString("text")));
        // Too little text to be sure: the metadata stands.
        QCOMPARE(load("c.epub", "pt", {"Hello there."}), std::pair(QString("pt"), QString("metadata")));
        QCOMPARE(load("d.epub", "", {storyIn("es")}), std::pair(QString("es"), QString("text")));
        QCOMPARE(load("e.epub", "und", {storyIn("fr")}), std::pair(QString("fr"), QString("text")));
        QCOMPARE(load("f.epub", "", {"Hi."}), std::pair(QString(), QString()));
        // A short book is read whole: a Russian preface doesn't speak for
        // an English body twice its length.
        QStringList mixed(2, storyIn("ru"));
        for (int i = 0; i < 4; ++i)
            mixed << storyIn("en");
        QCOMPARE(load("i.epub", "", mixed), std::pair(QString("en"), QString("text")));

        // The other formats' metadata.
        QString error;
        Fixtures::writeFb2(dir.filePath("t.fb2"));
        QCOMPARE(BookLoader::load(dir.filePath("t.fb2"), &error)->language, QString("ru"));
        Fixtures::writeDocx(dir.filePath("t.docx"));
        QCOMPARE(BookLoader::load(dir.filePath("t.docx"), &error)->language, QString("en"));
        Fixtures::writeOdt(dir.filePath("t.odt"));
        QCOMPARE(BookLoader::load(dir.filePath("t.odt"), &error)->language, QString("de"));
        write(dir.filePath("t.md"), "---\ntitle: Uno\nlang: \"es-MX\"\n---\n\n# Uno\n\nHello.\n");
        QCOMPARE(BookLoader::load(dir.filePath("t.md"), &error)->language, QString("es"));
        // A "lang:" after the front matter is text, not metadata.
        write(dir.filePath("u.md"), "---\ntitle: Uno\n---\n\nlang: es\n\nHello.\n");
        QVERIFY(BookLoader::load(dir.filePath("u.md"), &error)->language.isEmpty());
        write(dir.filePath("t.html"), "<!DOCTYPE html><html lang='it-IT'><head><title>T</title></head><body><p>Hello.</p></body></html>");
        QCOMPARE(BookLoader::load(dir.filePath("t.html"), &error)->language, QString("it"));
        // Only the root's own lang: not data-lang, nor one commented out.
        write(dir.filePath("u.html"), "<!-- <html lang=\"en\"> --><html data-lang=\"en\" lang=\"pt-BR\"><body><p>Hi.</p></body></html>");
        QCOMPARE(BookLoader::load(dir.filePath("u.html"), &error)->language, QString("pt"));
        write(dir.filePath("t.txt"), "The Project Gutenberg eBook of Contes\n\nTitle: Contes\nAuthor: Someone\n"
                                     "Language: French\n\n*** START OF THE PROJECT GUTENBERG EBOOK CONTES ***\n\nHello.\n");
        QCOMPARE(BookLoader::load(dir.filePath("t.txt"), &error)->language, QString("fr"));
        // In any other text, such a line is prose.
        write(dir.filePath("u.txt"), "A note\n\nLanguage: Spanish was what she studied.\n");
        QCOMPARE(BookLoader::load(dir.filePath("u.txt"), &error)->languageSource, QString());
    }

    void voiceSuggestionOffersOnlyInstalledVoices() {
        QSettings().remove("voice");
        const auto cleanup = qScopeGuard([] { QSettings().remove("voice"); });
        VoiceSettings heart = VoiceSettings::recommended(Engine::Kokoro);
        heart.voice = "af_heart";
        const QStringList kokoro{Engine::Kokoro}, both{Engine::Kokoro, Engine::Qwen}, qwen{Engine::Qwen};
        VoiceSuggestion s;

        // Nothing to say: the voice reads the language, it isn't known, or
        // the voice isn't installed (the window says that already).
        QCOMPARE(VoiceSuggestion::forBook("en", heart, kokoro).kind, VoiceSuggestion::None);
        QCOMPARE(VoiceSuggestion::forBook({}, heart, kokoro).kind, VoiceSuggestion::None);
        QCOMPARE(VoiceSuggestion::forBook("en", heart, qwen).kind, VoiceSuggestion::None);
        // The selected engine missing, an installed one that reads the
        // book is still offered.
        s = VoiceSuggestion::forBook("pt", heart, qwen);
        QCOMPARE(s.kind, VoiceSuggestion::OtherEngine);
        QCOMPARE(s.engine, Engine::Qwen);
        QCOMPARE(s.language, QString("Portuguese"));
        QCOMPARE(VoiceSuggestion::forBook("pt", heart, {}).kind, VoiceSuggestion::NoVoice);
        VoiceSettings emma = heart;
        emma.voice = "bf_emma";
        QCOMPARE(VoiceSuggestion::forBook("en", emma, kokoro).kind, VoiceSuggestion::None);

        // Another Kokoro voice, of the same sex as the one replaced.
        s = VoiceSuggestion::forBook("pt", heart, kokoro);
        QCOMPARE(s.kind, VoiceSuggestion::OtherVoice);
        QCOMPARE(s.engine, Engine::Kokoro);
        QCOMPARE(s.voice, QString("pf_dora"));
        VoiceSettings michael = heart;
        michael.voice = "am_michael";
        QCOMPARE(VoiceSuggestion::forBook("pt", michael, kokoro).voice, QString("pm_alex"));
        QCOMPARE(VoiceSuggestion::forBook("fr", michael, kokoro).voice, QString("ff_siwis"));

        // German: only Qwen3-TTS reads it. Installed, switch to it; not,
        // say so and name it.
        s = VoiceSuggestion::forBook("de", heart, both);
        QCOMPARE(s.kind, VoiceSuggestion::OtherEngine);
        QCOMPARE(s.engine, Engine::Qwen);
        QCOMPARE(s.voice, VoiceSettings::load(Engine::Qwen).voice);
        QCOMPARE(s.language, QString("German"));
        s = VoiceSuggestion::forBook("de", heart, kokoro);
        QCOMPARE(s.kind, VoiceSuggestion::NoVoice);
        QCOMPARE(s.engine, Engine::Qwen);
        QCOMPARE(VoiceSuggestion::forBook("pl", heart, both).kind, VoiceSuggestion::NoVoice);
        QVERIFY(VoiceSuggestion::forBook("pl", heart, both).engine.isEmpty());

        // Qwen3-TTS keeps its voice and changes the language it reads.
        VoiceSettings ryan = VoiceSettings::recommended(Engine::Qwen);
        ryan.voice = "ryan";
        ryan.language = "English";
        s = VoiceSuggestion::forBook("pt", ryan, qwen);
        QCOMPARE(s.kind, VoiceSuggestion::SetLanguage);
        QCOMPARE(s.voice, QString("ryan"));
        QCOMPARE(s.language, QString("Portuguese"));
        // Set to detect the language, it reads any it has.
        ryan.language = "Auto";
        QCOMPARE(VoiceSuggestion::forBook("pt", ryan, qwen).kind, VoiceSuggestion::None);
        QVERIFY(VoiceSuggestion::readsIn(ryan).isEmpty());
        // Hindi is Kokoro's alone; the user's own Kokoro voice comes first
        // when it reads it.
        s = VoiceSuggestion::forBook("hi", ryan, both);
        QCOMPARE(s.kind, VoiceSuggestion::OtherEngine);
        QCOMPARE(s.engine, Engine::Kokoro);
        QCOMPARE(s.voice, QString("hf_alpha"));
        VoiceSettings saved = VoiceSettings::load(Engine::Kokoro);
        saved.voice = "hm_omega";
        saved.save();
        QCOMPARE(VoiceSuggestion::forBook("hi", ryan, both).voice, QString("hm_omega"));
        s = VoiceSuggestion::forBook("hi", ryan, qwen);
        QCOMPARE(s.kind, VoiceSuggestion::NoVoice);
        QCOMPARE(s.engine, Engine::Kokoro);
    }

    void narratorSuggestsAVoiceForTheBooksLanguage() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        auto book = std::make_shared<Book>(sampleBook(dir.filePath("farol.txt")));
        book->language = "pt";
        {
            Narrator narrator;
            narrator.setOverrides(fakeKoko(dir).binary, dir.path());
            narrator.setVoice("af_heart");
            QSignalSpy changed(&narrator, &Narrator::languageSuggestionChanged);
            narrator.setBook(book);
            QCOMPARE(changed.size(), 1);
            QVariantMap s = narrator.languageSuggestion();
            QCOMPARE(s.value("kind").toString(), QString("voice"));
            QCOMPARE(s.value("bookLanguage").toString(), QString("Portuguese"));
            QCOMPARE(s.value("voiceName").toString(), QString("Heart"));
            QCOMPARE(s.value("voiceLanguage").toString(), QString("English"));
            QCOMPARE(s.value("targetVoice").toString(), QString("pf_dora"));
            QCOMPARE(s.value("targetVoiceName").toString(), QString("Dora"));
            narrator.acceptLanguageSuggestion();
            QCOMPARE(narrator.voice(), QString("pf_dora"));
            QVERIFY(narrator.languageSuggestion().isEmpty());
            // Back to a voice that doesn't read it, the notice is back.
            narrator.setVoice("am_adam");
            QCOMPARE(narrator.languageSuggestion().value("targetVoice").toString(), QString("pm_alex"));
            // Dismissed, it stays away for this book, but not for others.
            narrator.dismissLanguageSuggestion();
            QVERIFY(narrator.languageSuggestion().isEmpty());
            narrator.setVoice("af_heart");
            QVERIFY(narrator.languageSuggestion().isEmpty());
            auto other = std::make_shared<Book>(sampleBook(dir.filePath("outro.txt")));
            other->language = "pt";
            narrator.setBook(other);
            QCOMPARE(narrator.languageSuggestion().value("kind").toString(), QString("voice"));
            // No book, no notice.
            narrator.setBook(nullptr);
            QVERIFY(narrator.languageSuggestion().isEmpty());
        }
        {
            Narrator narrator;
            narrator.setBook(book);
            QVERIFY(narrator.languageSuggestion().isEmpty());
            narrator.setOverrides({}, {});
        }
        QSettings().remove("voice");
    }

    void everyVoiceStringHasAPortugueseTranslation() {
        QFile file(QFINDTESTDATA("../src/i18n/pt-BR.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject catalog = QJsonDocument::fromJson(file.readAll()).object();
        QStringList shown;
        for (const QString &engine : Engine::all()) {
            for (const TuningParameter &p : Tuning::parameters(engine)) {
                shown << p.label << p.description;
                if (p.key != "blend") // the other labels are voice names
                    shown << p.choiceLabels;
            }
            for (const EngineVoice &voice : EngineCatalog::voices(engine))
                if (!voice.description.isEmpty())
                    shown << voice.description;
            for (const EngineLanguage &language : EngineCatalog::languages(engine))
                shown << language.name;
        }
        shown << "No second voice";
        for (const QString &text : std::as_const(shown))
            QVERIFY2(catalog.contains(text), qPrintable("No pt-BR entry for: " + text));
    }

    // The settings and the export dialog say a lot; check each of their
    // strings so none ships in English to a Portuguese reader.
    void everySettingsStringHasAPortugueseTranslation() {
        QFile file(QString(OMAREADER_SOURCE) + "/src/i18n/pt-BR.json");
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject catalog = QJsonDocument::fromJson(file.readAll()).object();
        static const QRegularExpression call("\\b(?:qsTr|tr)\\(\\s*\"((?:[^\"\\\\]|\\\\.)*)\"");
        int found = 0;
        for (const QString name : {"src/SettingsPanel.qml", "src/ExportDialog.qml", "src/ReaderView.qml",
                                   "src/NarrationBar.qml", "src/HelpOverlay.qml", "src/StatsPanel.qml",
                                   "src/LibraryView.qml", "src/CollectionPicker.qml",
                                   "src/CollectionDialog.qml", "src/stats.cpp",
                                   "src/LanguageNotice.qml", "src/CatalogView.qml", "src/CatalogDialog.qml",
                                   "src/catalogs.cpp", "src/SyncNotice.qml", "src/audiocache.cpp",
                                   "src/ServerDialog.qml", "src/remoteserver.cpp"}) {
            QFile source(QString(OMAREADER_SOURCE) + "/" + name);
            QVERIFY(source.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(source.readAll());
            for (auto it = call.globalMatch(text); it.hasNext();) {
                QString key = it.next().captured(1);
                key.replace("\\\"", "\"").replace("\\n", "\n");
                ++found;
                QVERIFY2(catalog.contains(key), qPrintable(name + ": no pt-BR entry for: " + key));
            }
        }
        QVERIFY(found > 20);
    }

    void kokoroBlendsVoicesInTenths() {
        VoiceSettings voice = VoiceSettings::recommended(Engine::Kokoro);
        QCOMPARE(KokoroSynthesizer::style(voice), QString("af_heart"));
        QVERIFY(voice.set("blend", "af_bella"));
        QCOMPARE(KokoroSynthesizer::style(voice), QString("af_heart.7+af_bella.3"));
        QVERIFY(voice.set("blendAmount", 60));
        QCOMPARE(KokoroSynthesizer::style(voice), QString("af_heart.4+af_bella.6"));
        QVERIFY(voice.set("blend", "af_heart")); // a voice blended with itself is itself
        QCOMPARE(KokoroSynthesizer::style(voice), QString("af_heart"));
    }

    void qwenRequestsCarryTheVoiceAndASteadySeed() {
        VoiceSettings voice = VoiceSettings::recommended(Engine::Qwen);
        QVERIFY(voice.set("voice", "serena"));
        QVERIFY(voice.set("language", "Portuguese"));
        QVERIFY(voice.set("temperature", 0.7));
        QVERIFY(voice.set("style", "calm narration"));
        QJsonObject request = QwenSynthesizer::voiceRequest(voice);
        QCOMPARE(request.value("speaker").toString(), QString("serena"));
        QCOMPARE(request.value("language").toString(), QString("Portuguese"));
        QCOMPARE(request.value("generation").toObject().value("temperature").toDouble(), 0.7);
        QCOMPARE(request.value("seed").toInt(), 1001);
        QVERIFY(!request.contains("instruct")); // the 0.6B model can't follow one
        QVERIFY(voice.set("model", "1.7b"));
        QVERIFY(voice.set("take", 3));
        request = QwenSynthesizer::voiceRequest(voice);
        QCOMPARE(request.value("instruct").toString(), QString("calm narration"));
        QCOMPARE(request.value("seed").toInt(), 1003);
        // Speed and volume are applied afterwards, so they never change the take.
        VoiceSettings faster = voice;
        faster.speed = 1.6;
        QVERIFY(faster.set("volume", 150));
        QCOMPARE(QwenSynthesizer::voiceRequest(faster), request);
    }

    void pausesFollowTheVoiceSettings() {
        QTemporaryDir dir;
        Book book = sampleBook(dir.filePath("a.txt"));
        book.chapters[1].paragraphs.prepend({"Heading", 1});
        book.segment();
        VoiceSettings voice = VoiceSettings::recommended(Engine::Qwen);
        QVERIFY(voice.set("sentencePause", 0.3));
        QVERIFY(voice.set("paragraphPause", 1.2));
        QVERIFY(voice.set("headingPause", 2));
        QVERIFY(voice.set("chapterPause", 3.5));
        QCOMPARE(Synthesis::pauseAfter(book, 0, voice), 0.3);   // "First." mid-paragraph
        QCOMPARE(Synthesis::pauseAfter(book, 1, voice), 1.2);   // "Second." ends it
        QCOMPARE(Synthesis::pauseAfter(book, 2, voice), 3.5);   // "Third." ends chapter One
        QCOMPARE(Synthesis::pauseAfter(book, 3, voice), 2.0);   // the heading
        QCOMPARE(Synthesis::pauseAfter(book, 4, voice), 3.5);   // the book's end ends its last chapter
        QCOMPARE(Synthesis::pauseAfter(book, 99, voice), 0.0);
        QCOMPARE(Synthesis::pauseAfter(book, -1, voice), 0.0);
        QCOMPARE(Synthesis::pauseFramesAfter(book, 0, voice), qint64(0.3 * Synthesizer::SampleRate));
        QCOMPARE(Synthesis::pauseFramesAfter(book, 2, voice), qint64(3.5 * Synthesizer::SampleRate));
    }

    void pausesSkipWhatTheVoiceDoesNotRead() {
        VoiceSettings voice = VoiceSettings::recommended(Engine::Kokoro);
        QVERIFY(voice.set("sentencePause", 0.3));
        QVERIFY(voice.set("paragraphPause", 1.2));
        QVERIFY(voice.set("chapterPause", 3.5));
        Book book;
        // A footnote closes chapter One and another sits between two
        // paragraphs; neither is read, so neither hides the break it sits on.
        book.chapters = {{"One", {{"Before the note.", 0}, {"1 A note.", 0, {}, true}, {"After it.", 0},
                                  {"2 Last note.", 0, {}, true}}},
                         {"Two", {{"Next chapter.", 0}}}};
        book.segment();
        QCOMPARE(book.sentenceCount(), 5);
        QCOMPARE(Synthesis::pauseAfter(book, 0, voice), 1.2);
        QCOMPARE(Synthesis::pauseAfter(book, 2, voice), 3.5);

        // A sentence too long for the voice is broken at a comma, and the
        // break is not a sentence's end, so it gets no sentence pause.
        QString clause = "a clause that runs on and on with many words in it";
        QString longSentence = clause;
        while (longSentence.size() < 600)
            longSentence += ", " + clause;
        book.chapters = {{"One", {{longSentence + ". Short one. Last.", 0}}}};
        book.segment();
        QVERIFY(book.sentenceCount() > 3);
        QCOMPARE(Synthesis::pauseAfter(book, 0, voice), 0.0);
        const int shortOne = book.sentenceCount() - 2;
        QCOMPARE(book.sentenceText(shortOne), QString("Short one."));
        QCOMPARE(Synthesis::pauseAfter(book, shortOne - 1, voice), 0.3); // the long sentence's last piece
        QCOMPARE(Synthesis::pauseAfter(book, shortOne, voice), 0.3);
    }

    void pausesFollowWhereSentencesReallyEnd() {
        VoiceSettings voice = VoiceSettings::recommended(Engine::Kokoro);
        QVERIFY(voice.set("sentencePause", 0.3));
        Book book;
        // Hindi ends a sentence with a danda, not a full stop.
        book.chapters = {{"One", {{QString::fromUtf8("\u0935\u0939 \u0906\u092f\u093e\u0964 \u0935\u0939 "
                                                     "\u092c\u0948\u0920 \u0917\u092f\u093e\u0964 Last."),
                                   0}}}};
        book.segment();
        QCOMPARE(book.sentenceCount(), 3);
        QCOMPARE(Synthesis::pauseAfter(book, 0, voice), 0.3);
        QCOMPARE(Synthesis::pauseAfter(book, 1, voice), 0.3);

        // A long sentence the voice can't take whole, broken at the space
        // after "e.g.": the piece ends in a full stop but not the sentence.
        const QString text = QString("x ").repeated(156) + "xx e.g. " + QString("y ").repeated(200) + "end. Next.";
        QList<bool> ends;
        const auto ranges = Text::sentenceRanges(text, 320, &ends);
        QCOMPARE(ends.size(), ranges.size());
        QVERIFY(text.mid(ranges.first().first, ranges.first().second - ranges.first().first).trimmed().endsWith("e.g."));
        QVERIFY(!ends.first());
        QCOMPARE(ends.last(), true);
        book.chapters = {{"One", {{text, 0}}}};
        book.segment();
        QVERIFY(!book.sentences.first().ends);
        QCOMPARE(Synthesis::pauseAfter(book, 0, voice), 0.0);
        QCOMPARE(Synthesis::pauseAfter(book, book.sentenceCount() - 2, voice), 0.3);

        // Abbreviations glued back keep the sentence they join.
        const auto glued = Text::sentenceRanges("Mr. Smith arrived. He sat.", 320, &ends);
        QCOMPARE(glued.size(), 2);
        QCOMPARE(ends, (QList<bool>{true, true}));
    }

    // Timing and the audio both engines deliver.

    void audioIsResampledStretchedAndAmplified() {
        Audio audio;
        audio.sampleRate = 12000;
        QList<float> tone;
        for (int i = 0; i < 12000; ++i)
            tone << 0.5f * float(std::sin(2 * M_PI * 220 * i / 12000.0));
        audio.samples = QByteArray(reinterpret_cast<const char *>(tone.constData()), tone.size() * 4);
        const Audio resampled = Speech::resample(audio, 24000);
        QCOMPARE(resampled.sampleRate, 24000);
        QVERIFY(qAbs(resampled.frames() - 24000) <= 1);

        const Audio faster = Speech::timeStretch(resampled, 2.0);
        QVERIFY2(qAbs(faster.seconds() - 0.5) < 0.03, qPrintable(QString::number(faster.seconds())));
        const Audio slower = Speech::timeStretch(resampled, 0.5);
        QVERIFY2(qAbs(slower.seconds() - 2.0) < 0.05, qPrintable(QString::number(slower.seconds())));
        QCOMPARE(Speech::timeStretch(resampled, 1.0).frames(), resampled.frames());
        // Stretching keeps the loudness: no silence and no blow-up.
        auto peak = [](const Audio &a) {
            const float *s = reinterpret_cast<const float *>(a.samples.constData());
            float p = 0;
            for (qint64 i = 0; i < a.frames(); ++i)
                p = std::max(p, std::abs(s[i]));
            return p;
        };
        QVERIFY(peak(faster) > 0.35f && peak(faster) < 0.65f);

        Audio louder = resampled;
        Speech::applyGain(&louder, 3.0);
        QCOMPARE(peak(louder), 1.0f); // clipped, never past full scale
        Audio quieter = resampled;
        Speech::applyGain(&quieter, 0.5);
        QVERIFY(qAbs(peak(quieter) - 0.25f) < 0.01f);
    }

    void qwenWordTimesFollowTheSpeed() {
        QTemporaryDir dir;
        if (QStandardPaths::findExecutable("python3").isEmpty())
            QSKIP("python3 is not installed");
        QwenWorker worker;
        QwenSynthesizer synth(nullptr, &worker);
        QSignalSpy ready(&synth, &Synthesizer::sentenceReady);
        QSignalSpy finished(&synth, &Synthesizer::finished);
        SynthesisOptions options{VoiceSettings::recommended(Engine::Qwen)};
        options.qwen = fakeQwen(dir);
        options.voice.speed = 2.0;
        QVERIFY(synth.start(options, {{7, "One two three four."}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.first().at(0).toInt(), 7);
        const SpokenSentence sentence = ready.first().at(1).value<SpokenSentence>();
        QCOMPARE(sentence.audio.sampleRate, Synthesizer::SampleRate);
        // Two seconds of 12 kHz audio, at twice the speed.
        QVERIFY2(qAbs(sentence.audio.seconds() - 1.0) < 0.05, qPrintable(QString::number(sentence.audio.seconds())));
        QCOMPARE(sentence.words.size(), 4);
        QCOMPARE(sentence.words.at(2).word, QString("three"));
        QCOMPARE(sentence.words.at(2).start, 0.5);
        QCOMPARE(sentence.words.at(2).end, 0.7);
        // And the highlight finds each word where it is heard.
        const QList<WordTiming> timings =
            Speech::align({"One", "two", "three", "four"}, sentence.words, sentence.audio.seconds());
        QCOMPARE(timings.size(), 4);
        QCOMPARE(timings.at(3).start, 0.75);
    }

    void qwenWorkerSharesOneProcessByPriority() {
        QTemporaryDir dir;
        if (QStandardPaths::findExecutable("python3").isEmpty())
            QSKIP("python3 is not installed");
        const QString log = dir.filePath("worker.log");
        qputenv("FAKE_QWEN_LOG", log.toUtf8());
        const QwenSetup setup = fakeQwen(dir);
        QwenWorker worker;
        QwenSynthesizer exporting(nullptr, &worker), listening(nullptr, &worker);
        QSignalSpy exported(&exporting, &Synthesizer::sentenceReady);
        QSignalSpy heard(&listening, &Synthesizer::sentenceReady);
        QSignalSpy exportDone(&exporting, &Synthesizer::finished);
        QSignalSpy listenDone(&listening, &Synthesizer::finished);
        SynthesisOptions background{VoiceSettings::recommended(Engine::Qwen)};
        background.qwen = setup;
        background.background = true;
        SynthesisOptions foreground = background;
        foreground.background = false;
        QList<Synthesizer::Line> lines;
        for (int i = 0; i < 12; ++i)
            lines.append({i, QString("Sentence %1.").arg(i)});
        QVERIFY(exporting.start(background, lines));
        QVERIFY(listening.start(foreground, {{100, "Listen to me."}, {101, "FAIL"}}));
        QTRY_COMPARE_WITH_TIMEOUT(exportDone.size(), 1, 20000);
        QCOMPARE(listenDone.size(), 1);
        QCOMPARE(heard.size(), 1);
        QCOMPARE(exported.size(), 12);
        unsetenv("FAKE_QWEN_LOG");

        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QList<QByteArray> entries = file.readAll().split('\n');
        int processes = 0, firstListening = -1, lastExport = -1, index = 0;
        for (const QByteArray &line : entries) {
            const QJsonObject entry = QJsonDocument::fromJson(line).object();
            if (entry.contains("args"))
                ++processes;
            const QJsonArray items = entry.value("request").toObject().value("items").toArray();
            for (const QJsonValue &item : items) {
                const QString text = item.toObject().value("text").toString();
                if (text.startsWith("Listen") && firstListening < 0)
                    firstListening = index;
                if (text.startsWith("Sentence"))
                    lastExport = index;
            }
            if (!items.isEmpty())
                ++index;
        }
        QCOMPARE(processes, 1); // one model in memory for both
        // The listener jumped the export's queue rather than waiting for it.
        QVERIFY2(firstListening >= 0 && firstListening < lastExport,
                 qPrintable(QString("%1 %2").arg(firstListening).arg(lastExport)));
    }

    void qwenDropsStaleOutputAndCancels() {
        QTemporaryDir dir;
        if (QStandardPaths::findExecutable("python3").isEmpty())
            QSKIP("python3 is not installed");
        qputenv("FAKE_QWEN_DELAY", "0.2");
        QwenWorker worker;
        QwenSynthesizer synth(nullptr, &worker);
        QSignalSpy ready(&synth, &Synthesizer::sentenceReady);
        QSignalSpy finished(&synth, &Synthesizer::finished);
        SynthesisOptions options{VoiceSettings::recommended(Engine::Qwen)};
        options.qwen = fakeQwen(dir);
        QVERIFY(synth.start(options, {{1, "Old one."}, {2, "Old two."}}));
        QTRY_VERIFY_WITH_TIMEOUT(worker.isLoaded(), 15000);
        // A seek: the old sentences are already in flight, but must never arrive.
        QVERIFY(synth.start(options, {{50, "New one."}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
        QTest::qWait(600);
        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.first().at(0).toInt(), 50);

        // Stopping leaves nothing to arrive later, and no error.
        QVERIFY(synth.start(options, {{60, "Never heard."}, {61, "Nor this."}}));
        synth.stop();
        QVERIFY(!synth.isRunning());
        QTest::qWait(800);
        QCOMPARE(ready.size(), 1);
        QCOMPARE(finished.size(), 1);
        unsetenv("FAKE_QWEN_DELAY");
    }

    void qwenCancelsStaleRequestsInTheWorker() {
        QTemporaryDir dir;
        if (QStandardPaths::findExecutable("python3").isEmpty())
            QSKIP("python3 is not installed");
        const QString log = dir.filePath("qwen.log");
        qputenv("FAKE_QWEN_LOG", log.toUtf8());
        // Each request takes two seconds unless the worker is told to stop.
        qputenv("FAKE_QWEN_DELAY", "2");
        QwenWorker worker;
        QwenSynthesizer synth(nullptr, &worker);
        QSignalSpy ready(&synth, &Synthesizer::sentenceReady);
        QSignalSpy finished(&synth, &Synthesizer::finished);
        SynthesisOptions options{VoiceSettings::recommended(Engine::Qwen)};
        options.qwen = fakeQwen(dir);
        QVERIFY(synth.start(options, {{1, "Old one."}, {2, "Old two."}, {3, "Old three."}}));
        QTRY_VERIFY_WITH_TIMEOUT(worker.isLoaded(), 15000);
        QTest::qWait(100);

        // A seek: both old requests are in the worker. Waiting them out would
        // take four seconds before the new sentence even started.
        QElapsedTimer clock;
        clock.start();
        QVERIFY(synth.start(options, {{50, "New one."}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
        QVERIFY2(clock.elapsed() < 3500, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(ready.size(), 1);
        QCOMPARE(ready.first().at(0).toInt(), 50);

        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QList<qint64> requested, cancelled;
        for (const QByteArray &line : file.readAll().split('\n')) {
            const QJsonObject entry = QJsonDocument::fromJson(line).object();
            if (entry.contains("request"))
                requested.append(entry.value("request").toObject().value("req").toInteger());
            if (entry.contains("cancelled"))
                cancelled.append(entry.value("cancelled").toInteger());
        }
        QCOMPARE(requested.size(), 3);
        QCOMPARE(cancelled, (QList<qint64>{requested.at(0), requested.at(1)}));
        unsetenv("FAKE_QWEN_DELAY");
        unsetenv("FAKE_QWEN_LOG");
    }

    void qwenFailuresAreReportedNotSwitched() {
        QTemporaryDir dir;
        if (QStandardPaths::findExecutable("python3").isEmpty())
            QSKIP("python3 is not installed");
        QwenWorker worker;
        QwenSynthesizer synth(nullptr, &worker);
        QSignalSpy ready(&synth, &Synthesizer::sentenceReady);
        QSignalSpy finished(&synth, &Synthesizer::finished);
        SynthesisOptions options{VoiceSettings::recommended(Engine::Qwen)};
        options.qwen = fakeQwen(dir, "Qwen3-TTS-broken");
        QVERIFY(synth.start(options, {{0, "Hello."}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 15000);
        QVERIFY(!finished.first().at(0).toBool());
        QVERIFY2(finished.first().at(1).toString().contains("broken"), qPrintable(finished.first().at(1).toString()));
        QCOMPARE(ready.size(), 0);
        QCOMPARE(synth.engine(), Engine::Qwen);

        // Without its setup, Qwen says how to install it and Kokoro is untouched.
        SynthesisOptions missing{VoiceSettings::recommended(Engine::Qwen)};
        QVERIFY(Synthesizer::problem(missing).contains("omareader setup --engine qwen"));
        missing.voice.set("model", "1.7b");
        missing.qwen.modelSize = "1.7b";
        QVERIFY(Synthesizer::problem(missing).contains("--model 1.7b"));
        SynthesisOptions kokoro{VoiceSettings::recommended(Engine::Kokoro)};
        kokoro.kokoro = fakeKoko(dir);
        QVERIFY(Synthesizer::problem(kokoro).isEmpty());
    }

    void qwenSetupCountsOnlyVerifiedFolders() {
        const QString data = qEnvironmentVariable("XDG_DATA_HOME");
        const QString models = data + "/omareader/models/qwen";
        const QString python = data + "/omareader/qwen/venv/bin/python";
        QVERIFY(QDir().mkpath(QFileInfo(python).path()));
        write(python, "#!/bin/sh\n");
        QFile::setPermissions(python, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        for (const QString &name : {QwenSetup::modelFolderName("0.6b"), QwenSetup::alignerFolderName()}) {
            QVERIFY(QDir().mkpath(models + "/" + name));
            write(models + "/" + name + "/model.safetensors", "x");
        }
        // Files alone, as a download stopped halfway leaves them, don't count.
        QwenSetup setup = QwenSetup::find();
        QVERIFY(!setup.ready());
        QVERIFY(setup.problem().contains("Python environment"));
        QVERIFY(setup.problem().contains("0.6B model"));
        write(data + "/omareader/qwen/venv/" + QwenSetup::verifiedMarker(), "lock");
        write(models + "/" + QwenSetup::modelFolderName("0.6b") + "/" + QwenSetup::verifiedMarker(), "rev");
        write(models + "/" + QwenSetup::alignerFolderName() + "/" + QwenSetup::verifiedMarker(), "rev");
        setup = QwenSetup::find("0.6b", "cpu");
        QVERIFY2(setup.ready(), qPrintable(setup.problem()));
        QCOMPARE(setup.device, QString("cpu"));
        QCOMPARE(setup.model, models + "/" + QwenSetup::modelFolderName("0.6b"));
        // The 1.7B model is a separate install.
        QVERIFY(QwenSetup::find("1.7b").problem().contains("--model 1.7b"));
        const QStringList arguments = QwenWorker::arguments({python, setup.model, setup.aligner, "cpu"}, "w.py");
        QCOMPARE(arguments.at(arguments.indexOf("--device") + 1), QString("cpu"));
        QCOMPARE(arguments.at(arguments.indexOf("--gpu-mib") + 1), QString::number(QwenHardware::neededMiB("0.6b")));
        QVERIFY(QDir(data + "/omareader").removeRecursively());
    }

    void qwenHardwareAdviceExplainsTheGpu() {
        QTemporaryDir dir;
        const QString smi = dir.filePath("nvidia-smi"), answer = dir.filePath("answer");
        write(smi, "#!/bin/sh\ncat '" + answer.toUtf8() + "'\n");
        QFile::setPermissions(smi, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        write(answer, "NVIDIA GeForce RTX 4050 Laptop GPU, 6141, 4380\n");
        QwenHardware hardware = QwenHardware::probe(smi);
        QVERIFY(hardware.nvidia);
        QCOMPARE(hardware.gpu, QString("NVIDIA GeForce RTX 4050 Laptop GPU"));
        QCOMPARE(hardware.totalMiB, 6141);
        QCOMPARE(hardware.freeMiB, 4380);
        QVERIFY(hardware.advice("0.6b").isEmpty());
        QVERIFY(hardware.advice("1.7b").contains("0.6B model fits"));
        write(answer, "Small GPU, 4096, 2000\n");
        hardware = QwenHardware::probe(smi);
        QVERIFY(hardware.advice("0.6b").contains("CPU"));
        QVERIFY(!QwenHardware::probe(dir.filePath("missing")).nvidia);
        QVERIFY(QwenHardware{}.advice("0.6b").contains("No NVIDIA GPU"));
        QCOMPARE(hardware.toJson("0.6b").value("neededMiB").toInt(), QwenHardware::neededMiB("0.6b"));
    }

    void narratorSwitchesEnginesAndKeepsEachOnesSettings() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        Narrator narrator;
        QSignalSpy engineChanged(&narrator, &Narrator::engineChanged);
        QCOMPARE(narrator.engine(), Engine::Kokoro);
        QVERIFY(narrator.languages().isEmpty());
        narrator.setVoice("bf_emma");
        narrator.setSpeed(1.4);
        narrator.setEngine(Engine::Qwen);
        QCOMPARE(engineChanged.size(), 1);
        QCOMPARE(VoiceSettings::selectedEngine(), Engine::Qwen);
        QCOMPARE(narrator.voice(), QString("ryan"));
        QCOMPARE(narrator.speed(), 1.0);
        QCOMPARE(narrator.languages().size(), EngineCatalog::languages(Engine::Qwen).size());
        QCOMPARE(narrator.voices().first().toMap().value("id").toString(), QString("ryan"));
        // Qwen isn't installed in the tests' home: it says so, and doesn't
        // quietly read with Kokoro instead.
        QVERIFY(!narrator.available());
        QVERIFY(narrator.problem().contains("--engine qwen"));
        narrator.setVoice("af_heart"); // not a Qwen voice
        QCOMPARE(narrator.voice(), QString("ryan"));
        narrator.setEngine("espeak");
        QCOMPARE(narrator.engine(), Engine::Qwen);
        narrator.setEngine(Engine::Kokoro);
        QCOMPARE(narrator.voice(), QString("bf_emma"));
        QCOMPARE(narrator.speed(), 1.4);
        QSettings().remove("voice");
    }

    void narratorTuningAndResetFollowTheEngine() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        Narrator narrator;
        QSignalSpy tuningChanged(&narrator, &Narrator::tuningChanged);
        QVERIFY(!narrator.tuned());
        auto find = [&](const QString &key) {
            for (const QVariant &item : narrator.tuning())
                if (item.toMap().value("key") == key)
                    return item.toMap();
            return QVariantMap();
        };
        QVERIFY(!find("blendAmount").value("visible").toBool()); // nothing to blend yet
        narrator.setTuning("blend", "af_bella");
        QVERIFY(find("blendAmount").value("visible").toBool());
        narrator.setTuning("volume", 130);
        QCOMPARE(find("volume").value("value").toDouble(), 130.0);
        QCOMPARE(find("volume").value("recommended").toDouble(), 100.0);
        narrator.setTuning("volume", 9999); // out of range: ignored
        QCOMPARE(find("volume").value("value").toDouble(), 130.0);
        QVERIFY(narrator.tuned());
        QVERIFY(tuningChanged.size() >= 2);
        narrator.setEngine(Engine::Qwen);
        QVERIFY(!narrator.tuned());
        QVERIFY(find("temperature").value("visible").toBool());
        QVERIFY(!find("style").value("visible").toBool()); // only the 1.7B model follows a style
        narrator.setTuning("model", "1.7b");
        QVERIFY(find("style").value("visible").toBool());
        QVERIFY(narrator.problem().contains("--model 1.7b"));
        narrator.setEngine(Engine::Kokoro);
        QVERIFY(narrator.tuned());
        narrator.resetTuning();
        QVERIFY(!narrator.tuned());
        QCOMPARE(narrator.voiceSettings().number("volume"), 100.0);
        QCOMPARE(narrator.voiceSettings().text("blend"), QString());
        QSettings().remove("voice");
    }

    void narratorPreviewsTheCurrentVoice() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        Narrator narrator;
        const KokoroSetup setup = fakeKoko(dir);
        narrator.setOverrides(setup.binary, dir.path());
        QVERIFY(narrator.available());
        QSignalSpy previewChanged(&narrator, &Narrator::previewChanged);
        narrator.preview();
        QVERIFY(narrator.previewing());
        // It either plays (and ends) or this machine has no audio output; both end the preview.
        QTRY_VERIFY_WITH_TIMEOUT(!narrator.previewing(), 15000);
        QCOMPARE(previewChanged.size(), 2);
        narrator.preview();
        narrator.stopPreview();
        QVERIFY(!narrator.previewing());
        // A preview of an engine that isn't installed says why.
        narrator.setEngine(Engine::Qwen);
        narrator.preview();
        QVERIFY(!narrator.previewing());
        QVERIFY(narrator.error().contains("--engine qwen"));
        narrator.setOverrides({}, {});
        QSettings().remove("voice");
    }

    void narratorSaysTheRespellings() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        const QString spoken = dir.filePath("spoken.txt");
        qputenv("FAKE_KOKO_TEXT", spoken.toUtf8());
        Lexicon lexicon;
        lexicon.set("Hermione", "Her-my-oh-nee");
        QVERIFY(lexicon.save());
        Narrator narrator;
        narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        Book book;
        book.chapters = {{"One", {{"Hermione waved. Then she left.", 0}}}};
        book.segment();
        narrator.setBook(std::make_shared<Book>(book));
        // The export gets the pronunciations along with the voice.
        QCOMPARE(narrator.synthesisOptions().lexicon.entries().size(), 1);
        QFile file(spoken);
        auto heard = [&] {
            const QStringList lines = file.open(QIODevice::ReadOnly)
                                          ? QString::fromUtf8(file.readAll()).trimmed().split('\n') : QStringList();
            file.close();
            file.remove();
            return lines;
        };
        // A respelling is heard as it is, before it is saved.
        narrator.previewText("  Her-my-oh-nee ");
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(spoken).size() > 0, 10000);
        narrator.stopPreview();
        QCOMPARE(heard(), QStringList{"Her-my-oh-nee"});
        narrator.play(0);
        const bool playing = narrator.state() != Narrator::Stopped; // no audio output here otherwise
        if (playing)
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(spoken).size() > 0, 10000);
        narrator.stop();
        unsetenv("FAKE_KOKO_TEXT");
        QFile::remove(Lexicon::defaultFile());
        narrator.setOverrides({}, {});
        QSettings().remove("voice");
        if (!playing)
            QSKIP("There is no audio output to read aloud through.");
        QCOMPARE(heard(), (QStringList{"Her-my-oh-nee waved.", "Then she left."}));
    }

    void narratorKeepsTheChapterPauseOfAFailedSentence() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        Narrator narrator;
        narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        narrator.setTuning("paragraphPause", 0.5);
        narrator.setTuning("chapterPause", 1.5);
        // The fake voice fails on "FAIL", which ends chapter One: the
        // paragraph before it gets the chapter pause, as exports give it.
        Book book;
        book.chapters = {{"One", {{"Hello there.", 0}, {"FAIL", 0}}}, {"Two", {{"Next.", 0}}}};
        book.segment();
        narrator.setBook(std::make_shared<Book>(book));
        narrator.play(0);
        const bool playing = narrator.state() != Narrator::Stopped; // no audio output here otherwise
        // Each sentence the fake voice says is three samples long.
        const qint64 expected = 3 + qint64(1.5 * Synthesizer::SampleRate) + 3 + qint64(1.5 * Synthesizer::SampleRate);
        if (playing)
            QTRY_COMPARE_WITH_TIMEOUT(narrator.queuedFramesForTests(), expected, 10000);
        narrator.stop();
        narrator.setOverrides({}, {});
        QSettings().remove("voice");
        if (!playing)
            QSKIP("There is no audio output to read aloud through.");
    }

    void narratorHandsExportsACopyOfItsVoice() {
        QSettings().remove("voice");
        Narrator narrator;
        narrator.setTuning("volume", 140);
        SynthesisOptions copy = narrator.synthesisOptions();
        narrator.setTuning("volume", 60);
        narrator.setSpeed(1.8);
        QCOMPARE(copy.voice.number("volume"), 140.0);
        QCOMPARE(copy.voice.speed, 1.0);
        QCOMPARE(narrator.synthesisOptions().voice.number("volume"), 60.0);
        QSettings().remove("voice");
    }

    // Exporting the book as audio.

    void exportPlanSkipsChaptersWithNothingToSay() {
        Book book;
        book.chapters = {{"Cover", {}}, {"", {{"Hello there. Again.", 0}}}, {"Two", {{"Bye.", 0}}}};
        book.segment();
        const QList<Exporter::Track> tracks = Exporter::plan(book);
        QCOMPARE(tracks.size(), 2);
        QCOMPARE(tracks.at(0).chapter, 1);
        QCOMPARE(tracks.at(0).title, QString("Chapter 2"));
        QCOMPARE(tracks.at(0).sentences.size(), 2);
        QCOMPARE(tracks.at(0).words, 3);
        QCOMPARE(Exporter::plan(book, 2, 2).size(), 1);
        QCOMPARE(Exporter::plan(book, 2, 2).first().title, QString("Two"));
    }

    void exportNamesAreSafeForPhones() {
        QCOMPARE(Exporter::safeName("Step One: To Get Started / Evaluated?"), QString("Step One To Get Started Evaluated"));
        QCOMPARE(Exporter::safeName("...hidden. "), QString("hidden"));
        QCOMPARE(Exporter::safeName("  "), QString("Audiobook"));
        QVERIFY(Exporter::safeName(QString(200, 'a')).size() <= 80);
        QCOMPARE(Exporter::trackFileName(3, 12, "Down the Rabbit-Hole", "mp3"), QString("03 Down the Rabbit-Hole.mp3"));
        QCOMPARE(Exporter::trackFileName(7, 120, "", "m4a"), QString("007 Chapter 7.m4a"));
        QCOMPARE(Exporter::extension(Exporter::M4b, Exporter::SingleFile), QString("m4b"));
        QCOMPARE(Exporter::extension(Exporter::M4b, Exporter::ChapterFiles), QString("m4a"));
    }

    void exportNeverReplacesExistingFiles() {
        QTemporaryDir dir;
        const QString file = dir.filePath("Book.mp3");
        QCOMPARE(Exporter::uniquePath(file, false), file);
        write(file, "x");
        QCOMPARE(Exporter::uniquePath(file, false), dir.filePath("Book (2).mp3"));
        write(dir.filePath("Book (2).mp3"), "x");
        QCOMPARE(Exporter::uniquePath(file, false), dir.filePath("Book (3).mp3"));
        QVERIFY(QDir(dir.path()).mkdir("Book"));
        QCOMPARE(Exporter::uniquePath(dir.filePath("Book"), true), dir.filePath("Book (2)"));
    }

    void exportChapterMetadataMarksEveryChapter() {
        const QString metadata = Exporter::chapterMetadata("A = B; #1", "Ann", {"One", "Two\\Three"}, {24000, 12000}, 24000);
        QVERIFY(metadata.startsWith(";FFMETADATA1\n"));
        QVERIFY(metadata.contains("title=A \\= B\\; \\#1\n"));
        QVERIFY(metadata.contains("artist=Ann\n"));
        QVERIFY(metadata.contains("TIMEBASE=1/24000\nSTART=0\nEND=24000\ntitle=One\n"));
        QVERIFY(metadata.contains("START=24000\nEND=36000\ntitle=Two\\\\Three\n"));
        QCOMPARE(metadata.count("[CHAPTER]"), 2);
    }

    void exportArgumentsFollowTheFormat() {
        const QStringList mp3 = Exporter::encodeArguments(Exporter::Mp3, 24000, "cover.jpg", {{"title", "One"}, {"album", "Book"}}, "out.mp3");
        QCOMPARE(mp3.at(mp3.indexOf("-ar") + 1), QString("24000"));
        QCOMPARE(mp3.at(mp3.indexOf("-c:a") + 1), QString("libmp3lame"));
        QVERIFY(mp3.contains("attached_pic"));
        QVERIFY(mp3.indexOf("album=Book") < mp3.indexOf("title=One"));
        QVERIFY(mp3.contains("-n")); // never overwrite
        QCOMPARE(mp3.last(), QString("out.mp3"));
        const QStringList m4b = Exporter::joinArguments(Exporter::M4b, "parts.txt", "chapters.txt", {}, "book.m4b");
        QCOMPARE(m4b.at(m4b.indexOf("-c:a") + 1), QString("copy"));
        QCOMPARE(m4b.at(m4b.indexOf("-map_chapters") + 1), QString("1"));
        QCOMPARE(m4b.at(m4b.indexOf("-f", m4b.indexOf("-map_chapters")) + 1), QString("mp4"));
        QVERIFY(!m4b.contains("attached_pic"));
    }

    void exportSaysWhatIsMissing() {
        QTemporaryDir dir;
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.folder = dir.filePath("out");
        options.ffmpeg = dir.filePath("no-ffmpeg");
        auto book = std::make_shared<Book>(sampleBook(dir.filePath("a.txt")));

        QVERIFY(!exporter.start(book, options));
        QVERIFY(exporter.error().contains("omareader setup"));
        options.synthesis.kokoro = fakeKoko(dir);
        QVERIFY(!exporter.start(book, options));
        QVERIFY(exporter.error().contains("ffmpeg"));
        QVERIFY(!exporter.start(std::make_shared<Book>(), options));
        QVERIFY(exporter.error().contains("nothing to read"));
        QCOMPARE(finished.size(), 3);
        QVERIFY(!exporter.running());
    }

    void exportReportsAnEncoderFailureAndCleansUp() {
        QTemporaryDir dir;
        const QString ffmpeg = dir.filePath("ffmpeg");
        write(ffmpeg, "#!/bin/sh\ncat > /dev/null\necho 'no encoder here' >&2\nexit 1\n");
        QFile::setPermissions(ffmpeg, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        options.ffmpeg = ffmpeg;
        options.folder = dir.filePath("out");
        QVERIFY(exporter.start(std::make_shared<Book>(sampleBook(dir.filePath("a.txt"))), options));
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(0).toBool());
        QVERIFY(exporter.error().contains("no encoder here"));
        QVERIFY(QDir(options.folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
    }

    void exportWritesOneFileWithChapters() {
        if (Exporter::findFfmpeg().isEmpty())
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        QSignalSpy progress(&exporter, &Exporter::progressChanged);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        options.folder = dir.filePath("out");
        options.format = Exporter::M4b;
        QVERIFY(exporter.start(std::make_shared<Book>(sampleBook(dir.filePath("a.txt"))), options));
        QVERIFY(exporter.running());
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        QCOMPARE(exporter.result(), dir.filePath("out/Sample.m4b"));
        QCOMPARE(exporter.progress(), 1.0);
        QVERIFY(progress.size() > 2);
        QCOMPARE(QDir(options.folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 QStringList{"Sample.m4b"});

        const QString ffprobe = QStandardPaths::findExecutable("ffprobe");
        if (!ffprobe.isEmpty()) {
            QProcess probe;
            probe.start(ffprobe, {"-v", "error", "-show_chapters", "-of", "json", exporter.result()});
            QVERIFY(probe.waitForFinished());
            const QJsonArray chapters = QJsonDocument::fromJson(probe.readAllStandardOutput()).object().value("chapters").toArray();
            QCOMPARE(chapters.size(), 2);
            QCOMPARE(chapters.at(1).toObject().value("tags").toObject().value("title").toString(), QString("Two"));
        }

        // A second export never replaces the first.
        QVERIFY(exporter.start(std::make_shared<Book>(sampleBook(dir.filePath("a.txt"))), options));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, 20000);
        QCOMPARE(exporter.result(), dir.filePath("out/Sample (2).m4b"));
    }

    void exportPausesBetweenSentencesParagraphsAndChapters() {
        const QString ffprobe = QStandardPaths::findExecutable("ffprobe");
        if (Exporter::findFfmpeg().isEmpty() || ffprobe.isEmpty())
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        QVERIFY(options.synthesis.voice.set("sentencePause", 0.25));
        QVERIFY(options.synthesis.voice.set("paragraphPause", 0.5));
        QVERIFY(options.synthesis.voice.set("chapterPause", 1.5));
        options.folder = dir.filePath("out");
        options.format = Exporter::M4b;
        QVERIFY(exporter.start(std::make_shared<Book>(sampleBook(dir.filePath("a.txt"))), options));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));

        // Each sentence the fake voice says is a few samples long, so a
        // chapter lasts as long as its pauses: "First." (sentence),
        // "Second." (paragraph) and "Third." (chapter), then "Fourth."
        // (chapter), as the narrator would leave them.
        QProcess probe;
        probe.start(ffprobe, {"-v", "error", "-show_chapters", "-of", "json", exporter.result()});
        QVERIFY(probe.waitForFinished());
        const QJsonArray chapters = QJsonDocument::fromJson(probe.readAllStandardOutput()).object().value("chapters").toArray();
        QCOMPARE(chapters.size(), 2);
        auto length = [&](int i) {
            const QJsonObject chapter = chapters.at(i).toObject();
            return chapter.value("end_time").toString().toDouble() - chapter.value("start_time").toString().toDouble();
        };
        QVERIFY2(qAbs(length(0) - 2.25) < 0.01, qPrintable(QString::number(length(0))));
        QVERIFY2(qAbs(length(1) - 1.5) < 0.01, qPrintable(QString::number(length(1))));
    }

    void exportKeepsTheChapterPauseOfAFailedSentence() {
        const QString ffprobe = QStandardPaths::findExecutable("ffprobe");
        if (Exporter::findFfmpeg().isEmpty() || ffprobe.isEmpty())
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        QVERIFY(options.synthesis.voice.set("paragraphPause", 0.5));
        QVERIFY(options.synthesis.voice.set("chapterPause", 1.5));
        options.folder = dir.filePath("out");
        options.format = Exporter::M4b;
        // The fake voice fails on "FAIL", which ends chapter One: the
        // paragraph before it gets the chapter pause, as narration gives it.
        write(dir.filePath("a.txt"), "sample");
        Book book;
        book.path = dir.filePath("a.txt");
        book.title = "Sample";
        book.format = "txt";
        book.chapters = {{"One", {{"Hello there.", 0}, {"FAIL", 0}}}, {"Two", {{"Next.", 0}}}};
        book.segment();
        QVERIFY(exporter.start(std::make_shared<Book>(book), options));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        QProcess probe;
        probe.start(ffprobe, {"-v", "error", "-show_chapters", "-of", "json", exporter.result()});
        QVERIFY(probe.waitForFinished());
        const QJsonArray chapters = QJsonDocument::fromJson(probe.readAllStandardOutput()).object().value("chapters").toArray();
        QCOMPARE(chapters.size(), 2);
        const QJsonObject first = chapters.at(0).toObject();
        const double length = first.value("end_time").toString().toDouble() - first.value("start_time").toString().toDouble();
        QVERIFY2(qAbs(length - 1.5) < 0.01, qPrintable(QString::number(length)));
    }

    void exportWritesAFolderWithAFilePerChapter() {
        if (Exporter::findFfmpeg().isEmpty())
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        options.folder = dir.filePath("out");
        options.layout = Exporter::ChapterFiles;
        QVERIFY(exporter.start(std::make_shared<Book>(sampleBook(dir.filePath("a.txt"))), options));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        QCOMPARE(exporter.result(), dir.filePath("out/Sample"));
        QCOMPARE(QDir(exporter.result()).entryList(QDir::Files), (QStringList{"01 One.mp3", "02 Two.mp3"}));
        QCOMPARE(QDir(options.folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden),
                 QStringList{"Sample"});
        QVERIFY(QFileInfo(exporter.result()).permissions() & QFile::ReadOther);
    }

    void exportCancelLeavesNothingBehind() {
        QTemporaryDir dir;
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        options.ffmpeg = QStandardPaths::findExecutable("sh"); // never reached
        options.folder = dir.filePath("out");
        QVERIFY(exporter.start(std::make_shared<Book>(sampleBook(dir.filePath("a.txt"))), options));
        exporter.cancel();
        QVERIFY(!exporter.running());
        QCOMPARE(finished.size(), 1);
        QVERIFY(exporter.error().isEmpty()); // cancelling is not an error
        QVERIFY(QDir(options.folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).isEmpty());
    }

    void exportReadsTheTextWithoutItsClutter() {
        if (Exporter::findFfmpeg().isEmpty())
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        const QString spoken = dir.filePath("spoken.txt");
        qputenv("FAKE_KOKO_TEXT", spoken.toUtf8());
        write(dir.filePath("a.txt"), "clutter");
        Book book;
        book.path = dir.filePath("a.txt");
        book.title = "Clutter";
        book.format = "pdf";
        book.chapters = {{"One",
                          {{"It helps.1 Read more at https://example.com/x today [4].", 0},
                           {"1 A note the voice skips.", 0, {}, true},
                           {"The end.", 0}}}};
        book.segment();
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        options.folder = dir.filePath("out");
        QVERIFY(exporter.start(std::make_shared<Book>(book), options));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        unsetenv("FAKE_KOKO_TEXT");
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        QFile file(spoken);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(file.readAll()).trimmed().split('\n'),
                 (QStringList{"It helps.", "Read more at today.", "The end."}));
    }

    void exportSaysTheRespellings() {
        if (Exporter::findFfmpeg().isEmpty())
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        const QString spoken = dir.filePath("spoken.txt");
        qputenv("FAKE_KOKO_TEXT", spoken.toUtf8());
        write(dir.filePath("a.txt"), "names");
        Book book;
        book.path = dir.filePath("a.txt");
        book.title = "Names";
        book.chapters = {{"One", {{"Kubectl talks to Kubernetes.", 0}, {"The end.", 0}}}};
        book.segment();
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        options.synthesis.lexicon.set("kubectl", "cube control");
        options.folder = dir.filePath("out");
        QVERIFY(exporter.start(std::make_shared<Book>(book), options));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        unsetenv("FAKE_KOKO_TEXT");
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        QFile file(spoken);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(file.readAll()).trimmed().split('\n'),
                 (QStringList{"cube control talks to Kubernetes.", "The end."}));
    }

    void exportKeepsTheSettingsItStartedWith() {
        if (Exporter::findFfmpeg().isEmpty())
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        const QString log = dir.filePath("koko.log");
        qputenv("FAKE_KOKO_LOG", log.toUtf8());
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        QVERIFY(options.synthesis.voice.set("voice", "pf_dora"));
        QVERIFY(options.synthesis.voice.set("speed", 1.5));
        QVERIFY(options.synthesis.voice.set("paragraphPause", 0.0));
        QVERIFY(options.synthesis.voice.set("headingPause", 0.0));
        QVERIFY(options.synthesis.voice.set("chapterPause", 0.0));
        options.folder = dir.filePath("out");
        options.layout = Exporter::ChapterFiles;
        QVERIFY(exporter.start(std::make_shared<Book>(sampleBook(dir.filePath("a.txt"))), options));
        // Changing the voice now, for the reader or the next export, doesn't
        // reach the chapters still to come.
        options.synthesis.voice.speed = 0.5;
        VoiceSettings saved = VoiceSettings::load(Engine::Kokoro);
        saved.speed = 0.5;
        saved.save();
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        unsetenv("FAKE_KOKO_LOG");
        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QStringList runs = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(runs.size(), 2); // one run per chapter
        for (const QString &run : runs) {
            QVERIFY2(run.contains("--speed 1.5"), qPrintable(run));
            QVERIFY2(run.contains("--style pf_dora"), qPrintable(run));
        }
        QSettings().remove("voice");
    }

    void exportRemembersItsChoices() {
        {
            Exporter exporter;
            QVERIFY(exporter.folder().endsWith("Audiobooks"));
            exporter.setLayout(Exporter::ChapterFiles);
            exporter.setFormat(Exporter::M4b);
            exporter.setFolder("/tmp/somewhere");
        }
        Exporter exporter;
        QCOMPARE(exporter.layout(), int(Exporter::ChapterFiles));
        QCOMPARE(exporter.format(), int(Exporter::M4b));
        QCOMPARE(exporter.folder(), QString("/tmp/somewhere"));
        exporter.setFormat(42);
        QCOMPARE(exporter.format(), int(Exporter::M4b));
    }

    void readerExportsTheOpenBook() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Reader reader(&library, nullptr, nullptr);
        Exporter exporter;
        reader.setExporter(&exporter);
        reader.exportAudio(); // no book: nothing happens
        QVERIFY(!exporter.running());
        QVERIFY(exporter.error().isEmpty());
        reader.openBook(std::make_shared<Book>(sampleBook(dir.filePath("a.txt"))));
        QCOMPARE(reader.audioMinutes(1.0), 1);
        reader.exportAudio(); // the tests' home has no model, so it says so
        QVERIFY(exporter.error().contains("omareader setup"));
    }

    // RSVP: the book one flash at a time.

    void rsvpFlashesShowTheVoicesWordsWithTheirPunctuation() {
        Book book;
        book.chapters = {{"One", {{"“Hello,” she said — softly. It failed.[12] See https://example.org/a now.", 0, {}},
                                  {"A well—known self-contained idea.", 0, {}}}}};
        book.segment();
        QStringList shown;
        for (const Flash &flash : Flashes::of(book, 1))
            shown << Flashes::text(book, flash);
        // The citation and the link are left out as the voice leaves them
        // out; a dash between words goes with the first of them.
        QCOMPARE(shown, (QStringList{"“Hello,”", "she", "said", "softly.", "It", "failed.", "See", "now.", "A", "well—",
                                     "known", "self-contained", "idea."}));
    }

    void rsvpFlashesGroupWithinSentencesAndSpeech() {
        Book book;
        book.chapters = {{"One", {{"The quick brown fox jumps over the lazy dog, and then it sleeps.", 0, {}},
                                  {"One two. Three four five six.", 0, {}},
                                  {"He said “come here now please” and left.", 0, {}},
                                  {"She said — quietly — no more.", 0, {}}}}};
        book.segment();
        auto flashes = [&](int size) {
            QStringList shown;
            for (const Flash &flash : Flashes::of(book, size))
                shown << Flashes::text(book, flash);
            return shown;
        };
        // Punctuation, a sentence's end and the start or end of speech
        // each close a flash early; a flash never holds more words than asked.
        QCOMPARE(flashes(3), (QStringList{"The quick brown", "fox jumps over", "the lazy dog,", "and then it", "sleeps.",
                                          "One two.", "Three four five", "six.",
                                          "He said", "“come here now", "please”", "and left.",
                                          "She said", "quietly", "no more."}));
        QCOMPARE(flashes(2).mid(0, 3), (QStringList{"The quick", "brown fox", "jumps over"}));
        QCOMPARE(flashes(1).size(), 32);
    }

    void rsvpRecognitionPointFollowsTheLengthOfTheFlash() {
        QCOMPARE(Flashes::recognitionPoint("a"), 0);
        QCOMPARE(Flashes::recognitionPoint("it"), 1);
        QCOMPARE(Flashes::recognitionPoint("hello"), 1);
        QCOMPARE(Flashes::recognitionPoint("reading"), 2);
        QCOMPARE(Flashes::recognitionPoint("recognition"), 3);
        QCOMPARE(Flashes::recognitionPoint("extraordinarily"), 4);
        // Leading punctuation isn't counted, and a group counts as one long word.
        QCOMPARE(Flashes::recognitionPoint("“Hello”"), 2);
        QCOMPARE(Flashes::recognitionPoint("— Olá"), 3);
        QCOMPARE(Flashes::recognitionPoint("the lazy dog,"), 4);
        QCOMPARE(Flashes::recognitionPoint("—"), -1);
        QCOMPARE(Flashes::recognitionPoint(""), -1);
    }

    void rsvpPacesLongWordsAndPausesAndKeepsTheRate() {
        Book book;
        book.chapters = {{"One", {{"Short words here, then extraordinarily long. Next.", 0, {}}, {"Para two.", 0, {}}}},
                         {"Two", {{"End.", 0, {}}}}};
        book.segment();
        const QList<Flash> flashes = Flashes::of(book, 1);
        QList<double> weights;
        for (const Flash &flash : flashes)
            weights << flash.weight;
        // A comma half again, a long word a third more, the end of a
        // sentence twice, of a paragraph two and a half times, and the
        // chapter's end twice a paragraph's.
        QCOMPARE(weights, (QList<double>{1, 1, 1.5, 1, 1.3, 2, 2.5, 1, 5, 5}));

        // The rate is the average, pauses and all.
        const double unit = Flashes::unitMs(flashes, 300);
        double total = 0;
        for (const Flash &flash : flashes)
            total += Flashes::durationMs(flash, unit, Flashes::RampLength);
        QVERIFY2(qAbs(total - 10 * 200) <= 10, qPrintable(QString::number(total)));
        // Groups share the same pauses, so their rate is the same.
        QVERIFY(qFuzzyCompare(Flashes::unitMs(Flashes::of(book, 2), 300), unit));

        // The first flashes after a start ease in, from half the rate.
        const Flash &first = flashes.first();
        const int full = Flashes::durationMs(first, unit, Flashes::RampLength);
        QCOMPARE(Flashes::durationMs(first, unit, 0), 2 * full);
        QVERIFY(Flashes::durationMs(first, unit, 1) < 2 * full);
        QVERIFY(Flashes::durationMs(first, unit, Flashes::RampLength - 1) > full);
    }

    void rsvpCommandChecksItsOptions() {
        QCOMPARE(Cli::run({"omareader", "rsvp", "book.epub", "--wpm", "50"}), 1);
        QCOMPARE(Cli::run({"omareader", "rsvp", "book.epub", "--size", "4"}), 1);
        QCOMPARE(Cli::run({"omareader", "rsvp"}), 1);
        QVERIFY(Cli::isCommand("rsvp"));
    }

    // Two chapters of a few sentences, for RSVP to read through.
    static Book rsvpSample(const QString &path) {
        write(path, "sample");
        Book book;
        book.path = path;
        book.title = "Sample";
        book.format = "txt";
        book.chapters = {{"One", {{"First words of the book. Then a second sentence.", 0, {}}, {"A new paragraph.", 0, {}}}},
                         {"Two", {{"Another chapter begins here. The end.", 0, {}}}}};
        book.segment();
        return book;
    }

    void rsvpClockReadsOnAndMovesTheReadingPlace() {
        QSettings().remove("rsvp");
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Narrator narrator;
        Reader reader(&library, &narrator, nullptr);
        Rsvp rsvp(&reader, &narrator, nullptr);
        rsvp.setActive(true); // no book, no RSVP
        QVERIFY(!rsvp.active());
        reader.openBook(std::make_shared<Book>(rsvpSample(dir.filePath("a.txt"))));
        rsvp.setActive(true);
        QVERIFY(rsvp.active());
        QCOMPARE(rsvp.text(), QString("First"));
        QCOMPARE(rsvp.before(), QString("F"));
        QCOMPARE(rsvp.pivot(), QString("i"));
        QCOMPARE(rsvp.after(), QString("rst"));
        QCOMPARE(rsvp.context().size(), 5);

        // The silent clock reads on, across the chapter, and stops at the end.
        rsvp.setWpm(1000);
        rsvp.play();
        QVERIFY(rsvp.running());
        QTRY_VERIFY(reader.sentence() >= 1);
        QTRY_COMPARE_WITH_TIMEOUT(rsvp.running(), false, 15000);
        QCOMPARE(rsvp.index(), int(rsvp.flashes().size()) - 1);
        QCOMPARE(rsvp.text(), QString("end."));
        QCOMPARE(reader.chapter(), 1);

        // Moving by sentence and by flash, and a jump of the reading place.
        rsvp.skip(-1);
        QCOMPARE(rsvp.text(), QString("Another"));
        rsvp.step(1);
        QCOMPARE(rsvp.text(), QString("chapter"));
        reader.goToChapter(0);
        QCOMPARE(rsvp.text(), QString("First"));
        rsvp.skip(1);
        QCOMPARE(rsvp.text(), QString("Then"));
        QCOMPARE(reader.sentence(), 1);
        rsvp.step(2);
        QCOMPARE(rsvp.text(), QString("second"));

        // A bigger flash keeps the word on screen.
        rsvp.setSize(3);
        QCOMPARE(rsvp.text(), QString("Then a second"));
        // and a smaller one its first word.
        rsvp.setSize(1);
        QCOMPARE(rsvp.text(), QString("Then"));

        // Leaving saves the place, and a book always opens on the page.
        rsvp.skip(1);
        rsvp.setActive(false);
        QCOMPARE(library.entry(reader.path()).sentence, 2);
        rsvp.setActive(true);
        QCOMPARE(rsvp.text(), QString("A"));
        reader.closeBook();
        QVERIFY(!rsvp.active());
        QSettings().remove("rsvp");
    }

    void rsvpFollowsTheVoiceAndHandsOverToTheClock() {
        QSettings().remove("rsvp");
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Narrator narrator;
        Reader reader(&library, &narrator, nullptr);
        Rsvp rsvp(&reader, &narrator, nullptr);
        reader.openBook(std::make_shared<Book>(rsvpSample(dir.filePath("a.txt"))));
        rsvp.setSize(2);
        // The voice reads the third word of the second sentence: RSVP
        // starts there, and the switch says the voice paces it.
        narrator.showForTests(Narrator::Playing, 1, 2);
        rsvp.setActive(true);
        QVERIFY(rsvp.aloud());
        QCOMPARE(rsvp.text(), QString("second sentence."));
        QCOMPARE(rsvp.word(), QString("second"));
        // A flash appears with its first word and stays for the rest.
        narrator.showForTests(Narrator::Playing, 1, 0);
        QCOMPARE(rsvp.text(), QString("Then a"));
        narrator.showForTests(Narrator::Playing, 1, 1);
        QCOMPARE(rsvp.text(), QString("Then a"));
        QCOMPARE(rsvp.word(), QString("a"));
        narrator.showForTests(Narrator::Playing, 2, 0);
        QCOMPARE(rsvp.text(), QString("A new"));
        QVERIFY(!rsvp.running());
        // Switching the voice off goes on silently from the same flash.
        rsvp.setAloud(false);
        QVERIFY(!narrator.active());
        QVERIFY(rsvp.running());
        QCOMPARE(rsvp.text(), QString("A new"));
        rsvp.pause();
        QVERIFY(!rsvp.running());
        reader.closeBook();
        QSettings().remove("rsvp");
    }

    void rsvpSilentReadingCountsAsReadTime() {
        QSettings().remove("rsvp");
        QTemporaryDir dir;
        QDateTime clock(QDate(2026, 11, 23), QTime(15, 0));
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Narrator narrator;
        Reader reader(&library, &narrator, nullptr);
        ReadingStats stats(dir.filePath("stats.json"));
        stats.setClock([&] { return clock; });
        stats.setActive(true);
        reader.setStats(&stats);
        Rsvp rsvp(&reader, &narrator, &stats);
        Book long_;
        long_.path = dir.filePath("long.txt");
        write(long_.path, "long");
        QString words;
        for (int i = 0; i < 400; ++i)
            words += "word ";
        long_.chapters = {{"One", {{words.trimmed() + ".", 0, {}}}}};
        long_.segment();
        reader.openBook(std::make_shared<Book>(long_));
        rsvp.setActive(true);
        rsvp.setWpm(1000);
        rsvp.play();
        // Four minutes with no key or mouse, twice over: the flashes keep
        // it counting past the five that end an idle stretch.
        for (int i = 0; i < 2; ++i) {
            clock = clock.addSecs(240);
            const int at = rsvp.index();
            QTRY_VERIFY(rsvp.index() > at);
        }
        rsvp.pause();
        stats.checkpoint();
        QCOMPARE(stats.book(long_.path).reading, 480000);
        QCOMPARE(stats.book(long_.path).listening, 0);
        reader.closeBook();
        QSettings().remove("rsvp");
    }

    // Reading statistics.

    void statsCountReadingAndListeningPerBookAndDay() {
        QTemporaryDir dir;
        QDateTime clock(QDate(2026, 11, 23), QTime(15, 0));
        ReadingStats stats(dir.filePath("stats.json"));
        stats.setClock([&] { return clock; });
        stats.setActive(true);
        stats.setBook("/books/a.epub", "A");
        clock = clock.addSecs(120);
        stats.noteActivity();
        stats.checkpoint();
        QCOMPARE(stats.book("/books/a.epub").reading, 120000);
        QCOMPARE(stats.book("/books/a.epub").listening, 0);
        // While the voice plays, its audio is the time heard, window or not,
        // and the minutes waiting for it count for nothing.
        stats.setListening(true);
        stats.setActive(false);
        clock = clock.addSecs(240);
        stats.noteActivity();
        stats.checkpoint();
        QCOMPARE(stats.book("/books/a.epub").listening, 0);
        QCOMPARE(stats.book("/books/a.epub").reading, 120000);
        stats.addHeard(180000);
        QCOMPARE(stats.book("/books/a.epub").listening, 180000);
        stats.setListening(false);
        stats.setActive(true);
        // Another book gets its own time; the day gets both.
        stats.setBook("/books/b.epub", "B");
        clock = clock.addSecs(60);
        stats.noteActivity();
        stats.setBook({});
        QCOMPARE(stats.book("/books/b.epub").reading, 60000);
        QCOMPARE(stats.day(clock.date()).reading, 180000);
        QCOMPARE(stats.day(clock.date()).listening, 180000);
        QCOMPARE(stats.book("/books/a.epub").days, 1);
        QCOMPARE(stats.book("/books/a.epub").first, clock.date());
        // No book open, nothing counts.
        clock = clock.addSecs(600);
        stats.noteActivity();
        stats.checkpoint();
        QCOMPARE(stats.day(clock.date()).reading, 180000);
    }

    void statsStopCountingWhenIdleOrBehind() {
        QTemporaryDir dir;
        QDateTime clock(QDate(2026, 11, 23), QTime(10, 0));
        ReadingStats stats(dir.filePath("stats.json"));
        stats.setClock([&] { return clock; });
        stats.setActive(true);
        stats.setBook("/books/a.epub", "A");
        // Left alone for an hour: only the minutes after the last input count.
        for (int i = 0; i < 120; ++i) {
            clock = clock.addSecs(30);
            stats.checkpoint();
        }
        QCOMPARE(stats.book("/books/a.epub").reading, ReadingStats::IdleLimit);
        // Coming back doesn't count the hour away.
        stats.noteActivity();
        clock = clock.addSecs(60);
        stats.checkpoint();
        QCOMPARE(stats.book("/books/a.epub").reading, ReadingStats::IdleLimit + 60000);
        // Behind other windows nothing is read.
        stats.setActive(false);
        clock = clock.addSecs(120);
        stats.noteActivity();
        stats.checkpoint();
        QCOMPARE(stats.book("/books/a.epub").reading, ReadingStats::IdleLimit + 60000);
        // A night with the voice on but nothing played counts nothing.
        stats.setListening(true);
        clock = clock.addSecs(8 * 3600);
        stats.checkpoint();
        QCOMPARE(stats.book("/books/a.epub").listening, 0);
        QCOMPARE(stats.book("/books/a.epub").reading, ReadingStats::IdleLimit + 60000);
    }

    void statsMeasureSpansOnAClockThatOnlyGoesForward() {
        QTemporaryDir dir;
        QDateTime wall(QDate(2026, 11, 23), QTime(10, 0));
        qint64 ticks = 0;
        ReadingStats stats(dir.filePath("stats.json"));
        stats.setClock([&] { return wall; }, [&] { return ticks; });
        stats.setActive(true);
        stats.setBook("/books/a.epub", "A");
        ticks += 5000;
        wall = wall.addSecs(5);
        stats.checkpoint();
        QCOMPARE(stats.book("/books/a.epub").reading, 5000);
        // The wall clock is set back an hour; half an hour then passes with
        // no input. Only the minutes after the last input count.
        wall = wall.addSecs(-3600);
        for (int i = 0; i < 60; ++i) {
            ticks += 30000;
            wall = wall.addSecs(30);
            stats.checkpoint();
        }
        QCOMPARE(stats.book("/books/a.epub").reading, ReadingStats::IdleLimit);
        // And the file was saved on the way, set back or not.
        ReadingStats saved(dir.filePath("stats.json"));
        QVERIFY(saved.book("/books/a.epub").reading >= 5000);
    }

    void statsFromTwoWindowsAddUp() {
        QTemporaryDir dir;
        const QString file = dir.filePath("stats.json");
        QDateTime clock(QDate(2026, 11, 23), QTime(9, 0));
        ReadingStats first(file), second(file);
        first.setClock([&] { return clock; });
        second.setClock([&] { return clock; });
        first.setBook("/books/a.epub", "A");
        second.setBook("/books/b.epub", "B");
        first.addHeard(60000);
        second.addHeard(60000);
        QVERIFY(first.save());
        QVERIFY(second.save());
        // Both books, and both minutes on the day; the second sees the first's.
        QCOMPARE(second.book("/books/a.epub").listening, 60000);
        ReadingStats reread(file);
        QCOMPARE(reread.book("/books/a.epub").listening, 60000);
        QCOMPARE(reread.book("/books/b.epub").listening, 60000);
        QCOMPARE(reread.day(clock.date()).listening, 120000);
        // The same book in both on the same day counts the day once.
        first.setBook("/books/b.epub", "B");
        first.addHeard(30000);
        QVERIFY(first.save());
        ReadingStats again(file);
        QCOMPARE(again.book("/books/b.epub").listening, 90000);
        QCOMPARE(again.book("/books/b.epub").days, 1);
        QVERIFY(!QFile::exists(file + ".lock"));
    }

    void statsSplitTimeAtMidnight() {
        QTemporaryDir dir;
        QDateTime clock(QDate(2026, 11, 23), QTime(23, 58));
        ReadingStats stats(dir.filePath("stats.json"));
        stats.setClock([&] { return clock; });
        stats.setActive(true);
        stats.setBook("/books/a.epub", "A");
        clock = clock.addSecs(4 * 60);
        stats.checkpoint();
        QCOMPARE(stats.day(QDate(2026, 11, 23)).reading, 120000);
        QCOMPARE(stats.day(QDate(2026, 11, 24)).reading, 120000);
        QCOMPARE(stats.book("/books/a.epub").days, 2);
        QCOMPARE(stats.book("/books/a.epub").first, QDate(2026, 11, 23));
        QCOMPARE(stats.book("/books/a.epub").last, QDate(2026, 11, 24));
    }

    void statsAreSavedAndForgotten() {
        QTemporaryDir dir;
        const QString file = dir.filePath("data/stats.json");
        QDateTime clock(QDate(2026, 11, 23), QTime(9, 0));
        {
            ReadingStats stats(file);
            stats.setClock([&] { return clock; });
            stats.setBook("/books/a.epub", "A");
            stats.addHeard(90000);
            stats.setBook("/books/b.epub", "B");
            stats.addHeard(30000);
        } // closing saves what wasn't saved yet
        QVERIFY(QFile::exists(file));
        QVERIFY(!QFile::exists(file + ".tmp"));
        QFile saved(file);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(QJsonDocument::fromJson(saved.readAll()).isObject());
        ReadingStats stats(file);
        stats.setClock([&] { return clock; });
        QCOMPARE(stats.book("/books/a.epub").listening, 90000);
        QCOMPARE(stats.book("/books/a.epub").title, QString("A"));
        QCOMPARE(stats.book("/books/b.epub").listening, 30000);
        QCOMPARE(stats.day(clock.date()).listening, 120000);
        // Forgetting a book keeps the day's time.
        stats.forget("/books/a.epub");
        QCOMPARE(stats.book("/books/a.epub").listening, 0);
        ReadingStats again(file);
        QCOMPARE(again.book("/books/a.epub").listening, 0);
        QCOMPARE(again.book("/books/b.epub").listening, 30000);
        QCOMPARE(again.day(clock.date()).listening, 120000);
        // A damaged file starts empty rather than failing.
        write(file, "{not json");
        ReadingStats damaged(file);
        QCOMPARE(damaged.book("/books/b.epub").listening, 0);
    }

    void statsOverviewShowsHabits() {
        QTemporaryDir dir;
        const QString file = dir.filePath("stats.json");
        // Two days before today, a gap, then yesterday and today.
        write(file, R"({"version": 1,
            "books": [{"path": "/b/long.epub", "title": "Long", "reading": 600000, "listening": 3000000},
                      {"path": "/b/short.epub", "title": "Short", "reading": 120000, "listening": 0},
                      {"path": "/b/none.epub", "title": "None", "reading": 0, "listening": 0}],
            "days": {"2026-11-20": {"reading": 600000, "listening": 0},
                     "2026-11-22": {"reading": 120000, "listening": 1800000},
                     "2026-11-23": {"reading": 0, "listening": 1200000},
                     "2026-11-01": {"reading": 60000, "listening": 0}}})");
        QDateTime clock(QDate(2026, 11, 23), QTime(20, 0));
        ReadingStats stats(file);
        stats.setClock([&] { return clock; });
        QVariantMap overview = stats.overview();
        QCOMPARE(overview.value("today").toLongLong(), 1200);
        QCOMPARE(overview.value("week").toLongLong(), 600 + 1920 + 1200);
        QCOMPARE(overview.value("total").toLongLong(), 600 + 1920 + 1200 + 60);
        QCOMPARE(overview.value("streak").toInt(), 2);
        const QVariantList days = overview.value("days").toList();
        QCOMPARE(days.size(), 7);
        QCOMPARE(days.first().toMap().value("date").toString(), QString("2026-11-17"));
        QCOMPARE(days.last().toMap().value("listening").toLongLong(), 1200);
        QVERIFY(!days.last().toMap().value("label").toString().isEmpty());
        const QVariantList books = overview.value("books").toList();
        QCOMPARE(books.size(), 2);
        QCOMPARE(books.first().toMap().value("title").toString(), QString("Long"));
        QCOMPARE(books.first().toMap().value("total").toLongLong(), 3600);
        // Tomorrow, before reading, the streak still stands.
        clock = clock.addDays(1);
        QCOMPARE(stats.overview().value("streak").toInt(), 2);
        clock = clock.addDays(1);
        QCOMPARE(stats.overview().value("streak").toInt(), 0);
    }

    void statsDurationsReadShort() {
        QCOMPARE(ReadingStats::duration(0), QString("0 min"));
        QCOMPARE(ReadingStats::duration(29), QString("0 min"));
        QCOMPARE(ReadingStats::duration(90), QString("2 min"));
        QCOMPARE(ReadingStats::duration(59 * 60), QString("59 min"));
        QCOMPARE(ReadingStats::duration(3600), QString("1 h"));
        QCOMPARE(ReadingStats::duration(3 * 3600 + 5 * 60), QString("3 h 5 min"));
        QCOMPARE(ReadingStats::duration(-5), QString("0 min"));
    }

    void readerCountsTimeForTheOpenBook() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Narrator narrator;
        Reader reader(&library, &narrator, nullptr);
        QDateTime clock(QDate(2026, 11, 23), QTime(12, 0));
        ReadingStats stats(dir.filePath("stats.json"));
        stats.setClock([&] { return clock; });
        stats.setActive(true);
        reader.setStats(&stats);
        Book book = sampleBook(dir.filePath("a.txt"));
        reader.openBook(std::make_shared<Book>(book));
        clock = clock.addSecs(60);
        reader.goToChapter(1); // a move through the book is reading
        stats.checkpoint();
        QCOMPARE(stats.book(book.path).reading, 60000);
        QCOMPARE(stats.current().value("reading").toLongLong(), 60);
        QCOMPARE(stats.book(book.path).title, QString("Sample"));
        // While the voice plays, what it played is heard, and nothing is read.
        narrator.showForTests(Narrator::Playing, 0, 0);
        clock = clock.addSecs(150);
        emit narrator.heard(120000);
        narrator.showForTests(Narrator::Paused, 0, 0);
        QCOMPARE(stats.book(book.path).listening, 120000);
        QCOMPARE(stats.book(book.path).reading, 60000);
        reader.closeBook();
        QVERIFY(stats.current().isEmpty());
        clock = clock.addSecs(120);
        stats.checkpoint();
        QCOMPARE(stats.book(book.path).reading, 60000);
        // Removing the book from the library takes its time with it.
        library.remove(book.path);
        QCOMPARE(stats.book(book.path).listening, 0);
        QCOMPARE(stats.day(clock.date()).listening, 120000);
    }

    void readerSaysHowLongTheRestOfTheBookTakes() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Narrator narrator;
        const double speed = narrator.speed();
        narrator.setSpeed(1.0);
        Reader reader(&library, &narrator, nullptr);
        QCOMPARE(reader.minutesLeft(), 0);
        write(dir.filePath("b.txt"), "b");
        Book book;
        book.path = dir.filePath("b.txt");
        book.title = "Words";
        // 320 words, then 480: five minutes in all at 160 a minute.
        book.chapters = {{"One", {{QString("word ").repeated(319) + "end.", 0}}},
                         {"Two", {{QString("word ").repeated(479) + "end.", 0}}}};
        book.segment();
        reader.openBook(std::make_shared<Book>(book));
        QCOMPARE(book.wordCount(), 800);
        QCOMPARE(reader.minutesLeft(), 5);
        QSignalSpy changed(&reader, &Reader::progressChanged);
        reader.goToChapter(1);
        QCOMPARE(reader.minutesLeft(), 3);
        narrator.setSpeed(2.0);
        QVERIFY(changed.size() >= 2); // the speed changes the time left too
        QCOMPARE(reader.minutesLeft(), 2);
        narrator.setSpeed(speed);
    }

    // Searching the open book.

    void foldingForSearchKeepsEveryOffset() {
        const QString text = QString::fromUtf8("Ação “Olá” — don’t\u00a0Ünïcode ÇA");
        QList<int> offsets;
        const QString folded = Text::fold(text, &offsets);
        QCOMPARE(folded, QString("acao \"ola\" - don't unicode ca"));
        QCOMPARE(offsets.size(), folded.size());
        for (int i = 0; i < offsets.size(); ++i)
            QCOMPARE(offsets.at(i), i);
        // Accents kept as separate marks are dropped too, and the letters
        // still point at where they are in the text.
        const QString marked = QString::fromUtf8("re\u0301sume\u0301");
        QCOMPARE(Text::fold(marked, &offsets), QString("resume"));
        QCOMPARE(offsets, (QList<int>{0, 1, 3, 4, 5, 6}));
        const QList<QPair<int, int>> found = Text::find(marked, Text::fold(marked, &offsets), offsets, "resume");
        QCOMPARE(found, (QList<QPair<int, int>>{{0, int(marked.size())}}));
        // Korean syllables come apart into their letters, which tell them
        // apart, and a match can't start or end inside one.
        const QString ga = QString::fromUtf8("가"), go = QString::fromUtf8("고"), gak = QString::fromUtf8("각");
        QVERIFY(Text::fold(ga) != Text::fold(go));
        QVERIFY(Text::find(go, Text::fold(go, &offsets), offsets, Text::fold(ga)).isEmpty());
        QVERIFY(Text::find(gak, Text::fold(gak, &offsets), offsets, Text::fold(ga)).isEmpty());
        QCOMPARE(Text::find(ga, Text::fold(ga, &offsets), offsets, Text::fold(ga)).size(), 1);
        // A ligature has no one-letter form, so it stays as it is.
        QCOMPARE(Text::fold(QString::fromUtf8("ﬁne")), QString::fromUtf8("ﬁne"));
        // Vowel signs in other scripts are part of the word.
        QVERIFY(Text::fold(QString::fromUtf8("कि")) != Text::fold(QString::fromUtf8("क")));
    }

    void searchFindsEveryMatchAndStepsThroughThem() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Reader reader(&library, nullptr, nullptr);
        reader.search("anything"); // no book: nothing happens
        QCOMPARE(reader.searchCount(), 0);

        const QString path = dir.filePath("search.txt");
        write(path, "search");
        Book book;
        book.path = path;
        book.title = "Search";
        book.format = "txt";
        book.chapters = {{"One", {{"The café opened early. Nobody came to the CAFE that day.", 0, {}},
                                  {QString::fromUtf8("Her résumé and 고 and 각."), 0, {}}}},
                         {"Two", {{"A quiet chapter.", 0, {}}, {"Later, the Café closed for good.", 0, {}}}},
                         {"Three", {{"No match here at all.", 0, {}}}}};
        book.segment();
        reader.openBook(std::make_shared<Book>(book));
        QSignalSpy searched(&reader, &Reader::searchChanged);

        // Case and accents don't matter, and spaces around the words are dropped.
        reader.search("  Cafe ");
        QCOMPARE(searched.count(), 1);
        QCOMPARE(reader.searchQuery(), QString("Cafe"));
        QCOMPARE(reader.searchCount(), 3);
        QCOMPARE(reader.searchIndex(), -1);
        QVERIFY(reader.match().isEmpty());
        const QVariantMap first = reader.searchResults().first().toMap();
        QCOMPARE(first.value("chapter").toInt(), 0);
        QCOMPARE(first.value("start").toInt(), 4);
        QCOMPARE(first.value("end").toInt(), 8);
        QCOMPARE(first.value("chapterTitle").toString(), QString("One"));
        QCOMPARE(first.value("before").toString(), QString("The "));
        QCOMPARE(first.value("text").toString(), QString::fromUtf8("café"));
        QVERIFY(first.value("after").toString().startsWith(" opened early."));
        const QVariantMap third = reader.searchResults().at(2).toMap();
        QCOMPARE(third.value("chapter").toInt(), 1);
        QCOMPARE(third.value("paragraph").toInt(), 1);
        QCOMPARE(third.value("start").toInt(), 11);
        // Asking again for the same thing changes nothing.
        reader.search("Cafe");
        QCOMPARE(searched.count(), 1);

        // The first match after the reading place, which is now in chapter two.
        reader.goToChapter(1);
        reader.nextMatch();
        QCOMPARE(reader.searchIndex(), 2);
        QCOMPARE(reader.chapter(), 1);
        QCOMPARE(reader.match().value("paragraph").toInt(), 1);
        QCOMPARE(reader.match().value("start").toInt(), 11);
        QCOMPARE(reader.match().value("end").toInt(), 15);
        // The reading place is the match's sentence, so reading goes on from there.
        QCOMPARE(reader.sentence(), book.sentenceAt(1, 1, 11));
        // Stepping on wraps around to the first, and back again to the last.
        reader.nextMatch();
        QCOMPARE(reader.searchIndex(), 0);
        QCOMPARE(reader.chapter(), 0);
        reader.previousMatch();
        QCOMPARE(reader.searchIndex(), 2);
        reader.previousMatch();
        QCOMPARE(reader.searchIndex(), 1);
        QCOMPARE(reader.match().value("start").toInt(), 42);

        // Putting the mark away keeps the search and the place in it.
        reader.hideMatch();
        QVERIFY(reader.match().isEmpty());
        QCOMPARE(reader.searchIndex(), 1);
        QCOMPARE(reader.searchCount(), 3);
        reader.nextMatch();
        QCOMPARE(reader.searchIndex(), 2);
        reader.showMatch(7); // past the end: nothing happens
        QCOMPARE(reader.searchIndex(), 2);

        // Once the reading has moved on, the next match is the first after
        // where it is now, not the one after the match shown.
        reader.showMatch(0);
        reader.goTo(1, 1, 0);
        reader.nextMatch();
        QCOMPARE(reader.searchIndex(), 2);
        reader.showMatch(0);
        reader.goTo(2, 0, 0);
        reader.nextMatch();
        QCOMPARE(reader.searchIndex(), 0); // none after it, so round to the first
        reader.goTo(2, 0, 0);
        reader.previousMatch();
        QCOMPARE(reader.searchIndex(), 2);

        // Before the reading place, with none shown yet, steps back.
        reader.search("chapter");
        QCOMPARE(reader.searchCount(), 1);
        reader.goToChapter(2);
        reader.previousMatch();
        QCOMPARE(reader.chapter(), 1);

        // Accents as separate marks, and Korean syllables kept apart.
        reader.search("resume");
        QCOMPARE(reader.searchCount(), 1);
        QCOMPARE(reader.searchResults().first().toMap().value("text").toString(),
                 QString::fromUtf8("résumé"));
        reader.search(QString::fromUtf8("가"));
        QCOMPARE(reader.searchCount(), 0);
        reader.search(QString::fromUtf8("고"));
        QCOMPARE(reader.searchCount(), 1);

        reader.search("nowhere to be found");
        QCOMPARE(reader.searchCount(), 0);
        QVERIFY(reader.searchResults().isEmpty());
        reader.nextMatch(); // nothing to step to
        QCOMPARE(reader.searchIndex(), -1);
        reader.search("   ");
        QCOMPARE(reader.searchQuery(), QString());

        // Another book, or none, starts with no search.
        reader.search("cafe");
        reader.nextMatch();
        reader.closeBook();
        QCOMPARE(reader.searchCount(), 0);
        QCOMPARE(reader.searchQuery(), QString());
        QVERIFY(reader.match().isEmpty());
        QCOMPARE(reader.searchIndex(), -1);
    }

    void searchListsTheFirstMatchesButStepsThroughAll() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Reader reader(&library, nullptr, nullptr);
        const QString path = dir.filePath("many.txt");
        write(path, "many");
        Book book;
        book.path = path;
        book.title = "Many";
        book.format = "txt";
        QList<Paragraph> paragraphs;
        for (int i = 0; i < 300; ++i)
            paragraphs.append({"Echo and echo again.", 0, {}});
        book.chapters = {{"Echoes", paragraphs}};
        book.segment();
        reader.openBook(std::make_shared<Book>(book));
        reader.search("echo");
        QCOMPARE(reader.searchCount(), 600);
        QCOMPARE(reader.searchResults().size(), Reader::SearchListLimit);
        reader.previousMatch(); // from the top, back round to the very last
        QCOMPARE(reader.searchIndex(), 599);
        QCOMPARE(reader.match().value("paragraph").toInt(), 299);
        QCOMPARE(reader.match().value("start").toInt(), 9);
    }

    // The library and the reading position.

    void libraryRemembersBooksAndPositions() {
        QTemporaryDir dir;
        const QString file = dir.filePath("library.json");
        Book book = sampleBook(dir.filePath("a.txt"));
        {
            Library library(file, dir.filePath("covers"));
            library.opened(book);
            library.savePosition(book.path, 1, 0, 3, book.sentenceCount());
        }
        Library library(file, dir.filePath("covers"));
        QCOMPARE(library.count(), 1);
        const LibraryEntry entry = library.entry(book.path);
        QCOMPARE(entry.title, QString("Sample"));
        QCOMPARE(entry.chapter, 1);
        QCOMPARE(entry.sentence, 3);
        QCOMPARE(library.books().first().toMap().value("progress").toDouble(), 1.0);
        library.remove(book.path);
        QCOMPARE(library.count(), 0);
        QVERIFY(QFile::exists(book.path)); // forgetting a book never deletes it
    }

    void readerFindsItsPlaceByTextWhenParagraphsMove() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Book before = sampleBook(dir.filePath("a.txt"));
        before.chapters = {{"One", {{"Opening words.", 0}, {"A running head", 0}, {"The place we stopped. More.", 0}}}};
        before.segment();
        library.opened(before);
        {
            Reader reader(&library, nullptr, nullptr);
            reader.openBook(std::make_shared<Book>(before));
            reader.goTo(0, 2, 22);
            reader.closeBook();
        }
        QCOMPARE(library.entry(before.path).anchor, QString("More."));
        // A newer reading of the same book drops the running head.
        Book after = before;
        after.chapters = {{"One", {{"Opening words.", 0}, {"The place we stopped. More.", 0}}}};
        after.segment();
        Reader reader(&library, nullptr, nullptr);
        reader.openBook(std::make_shared<Book>(after));
        QCOMPARE(reader.sentence(), after.sentenceAt(0, 1, 22));
        QCOMPARE(after.sentenceText(reader.sentence()), QString("More."));
    }

    void readerResumesWhereReadingStopped() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Book book = sampleBook(dir.filePath("a.txt"));
        library.opened(book);
        library.savePosition(book.path, 1, 0, 3, book.sentenceCount());

        Reader reader(&library, nullptr, nullptr);
        reader.openBook(std::make_shared<Book>(book));
        QVERIFY(reader.hasBook());
        QCOMPARE(reader.chapter(), 1);
        QCOMPARE(reader.sentence(), 3);
        QCOMPARE(reader.paragraphs().size(), 1);
        QCOMPARE(reader.chapterTitles(), (QStringList{"One", "Two"}));

        reader.goToChapter(0);
        QCOMPARE(reader.sentence(), 0);
        reader.setVisibleParagraph(1);
        QCOMPARE(reader.sentence(), 2);
        reader.saveNow();
        QCOMPARE(library.entry(book.path).sentence, 2);
        reader.closeBook();
        QVERIFY(!reader.hasBook());
    }

    // Bookmarks, highlights and notes.

    void annotationsMergeKeepsTheLatestChange() {
        auto make = [](const QString &id, const QString &note, int second, bool deleted = false) {
            Annotation a;
            a.id = id;
            a.kind = "highlight";
            a.note = note;
            a.modified = QDateTime::fromSecsSinceEpoch(1767225600 + second, QTimeZone::utc());
            a.deleted = deleted;
            return a;
        };
        const QList<Annotation> here{make("a", "old", 1), make("b", "mine", 5), make("c", "kept", 3), make("e", "same", 7)};
        const QList<Annotation> there{make("a", "new", 2), make("b", "theirs", 4), make("c", "kept", 3, true),
                                      make("d", "only there", 1), make("e", "same, elsewhere", 7)};
        auto byId = [](const QList<Annotation> &list) {
            QMap<QString, Annotation> map;
            for (const Annotation &a : list)
                map.insert(a.id, a);
            return map;
        };
        const auto merged = byId(Annotations::merge(here, there));
        QCOMPARE(merged.size(), 5);
        QCOMPARE(merged["a"].note, QString("new"));         // the later change
        QCOMPARE(merged["b"].note, QString("mine"));        // ours is later
        QVERIFY(merged["c"].deleted);                       // a removal at the same moment wins
        QCOMPARE(merged["d"].note, QString("only there"));  // new to us
        QCOMPARE(merged["e"].note, QString("same"));        // a tie keeps what is here

        // Either computer comes to the same removals and latest changes.
        const auto other = byId(Annotations::merge(there, here));
        for (const QString id : {"a", "b", "c", "d"}) {
            QCOMPARE(other[id].note, merged[id].note);
            QCOMPARE(other[id].deleted, merged[id].deleted);
        }
    }

    void annotationsFingerprintFollowsTheFile() {
        QTemporaryDir dir;
        write(dir.filePath("a.txt"), "The same words.");
        write(dir.filePath("elsewhere.txt"), "The same words.");
        write(dir.filePath("b.txt"), "Other words.");
        const QString a = Annotations::fingerprint(dir.filePath("a.txt"));
        QCOMPARE(a.size(), 32);
        QCOMPARE(Annotations::fingerprint(dir.filePath("elsewhere.txt")), a);
        QVERIFY(Annotations::fingerprint(dir.filePath("b.txt")) != a);
        QVERIFY(Annotations::fingerprint(dir.filePath("missing.txt")).isEmpty());
    }

    void annotationsKeepHighlightsBookmarksAndNotes() {
        QTemporaryDir dir;
        auto book = std::make_shared<Book>(notedBook(dir.filePath("book.txt")));
        const QString first = book->chapters.at(0).paragraphs.at(0).text;
        auto at = [&](const QString &word) { return int(first.indexOf(word)); };
        const QString folder = dir.filePath("annotations");
        QString wider, across;
        {
            Annotations notes(folder, "here");
            notes.setBook(book);
            QCOMPARE(notes.count(), 0);

            // A drag that starts and ends inside words takes in both whole words.
            const QString id = notes.addHighlight(0, at("bright") + 2, 0, at("cold") + 2);
            QVERIFY(!id.isEmpty());
            QCOMPARE(notes.item(id).value("text").toString(), QString("bright cold"));
            QCOMPARE(notes.highlightAt(0, at("cold")), id);
            QVERIFY(notes.highlightAt(0, at("day")).isEmpty());
            // Only spaces is nothing to highlight.
            QVERIFY(notes.addHighlight(0, at("bright") - 1, 0, at("bright")).isEmpty());

            notes.setNote(id, "  The weather.  ");
            QCOMPARE(notes.item(id).value("note").toString(), QString("The weather."));
            const QVariantList marks = notes.chapterMarks().at(0).toMap().value("marks").toList();
            QCOMPARE(marks.size(), 1);
            QCOMPARE(marks.first().toMap().value("start").toInt(), at("bright"));
            QCOMPARE(marks.first().toMap().value("end").toInt(), at("cold") + 4);
            QVERIFY(marks.first().toMap().value("note").toBool());

            // A highlight over it folds it in, note and all.
            wider = notes.addHighlight(0, at("a bright"), 0, at("day") + 3);
            QCOMPARE(notes.item(wider).value("text").toString(), QString("a bright cold day"));
            QCOMPARE(notes.item(wider).value("note").toString(), QString("The weather."));
            QVERIFY(notes.item(id).isEmpty());
            QCOMPARE(notes.count(), 1);

            // One can run on into the next paragraph.
            across = notes.addHighlight(1, 7, 0, at("striking"));
            QCOMPARE(notes.item(across).value("text").toString(), QString("striking thirteen.\nAnother"));
            QCOMPARE(notes.chapterMarks().at(1).toMap().value("marks").toList().size(), 1);

            // A bookmark marks the start of the sentence, in the margin of its paragraph.
            QVERIFY(!notes.toggleBookmark(0, 0, at("clocks")).isEmpty());
            QVERIFY(notes.hasBookmark(0, 0));
            QVERIFY(notes.chapterMarks().at(0).toMap().value("bookmark").toBool());
            QCOMPARE(notes.count(), 3);
            const QVariantList items = notes.items();
            QCOMPARE(items.at(0).toMap().value("kind").toString(), QString("highlight"));
            QCOMPARE(items.at(1).toMap().value("kind").toString(), QString("bookmark"));
            QVERIFY(items.at(1).toMap().value("text").toString().startsWith("The clocks were striking"));
            QCOMPARE(items.at(1).toMap().value("chapterTitle").toString(), QString("One"));
        }

        // Still there after a restart, readable only by their owner.
        const QString file = folder + "/" + Annotations::fingerprint(book->path) + ".json";
        QCOMPARE(QFileInfo(file).permissions() & (QFile::ReadOther | QFile::ReadGroup), QFileDevice::Permissions());
        Annotations again(folder, "here");
        again.setBook(book);
        QCOMPARE(again.count(), 3);
        QCOMPARE(again.item(wider).value("note").toString(), QString("The weather."));

        // A second press removes the bookmark; removing a highlight takes its note.
        QVERIFY(again.toggleBookmark(0, 0, 0).isEmpty());
        QVERIFY(!again.hasBookmark(0, 0));
        again.remove(across);
        QCOMPARE(again.count(), 1);
        // What was removed stays in the file, marked so, for the other computers.
        const QList<Annotation> saved = Annotations::read(file);
        QCOMPARE(saved.size(), 4);
        QCOMPARE(std::count_if(saved.begin(), saved.end(), [](const Annotation &a) { return a.deleted; }), 3);

        // Closing the book lets them go.
        again.setBook(nullptr);
        QCOMPARE(again.count(), 0);
        QVERIFY(again.chapterMarks().isEmpty());
    }

    void annotationsFindTheirTextAgain() {
        QTemporaryDir dir;
        const Book book = notedBook(dir.filePath("book.txt"));
        const QString folder = dir.filePath("annotations");
        QString highlight, bookmark;
        {
            Annotations notes(folder, "here");
            notes.setBook(std::make_shared<Book>(book));
            const QString first = book.chapters.at(0).paragraphs.at(0).text;
            highlight = notes.addHighlight(0, int(first.indexOf("striking")), 0, int(first.indexOf("thirteen")) + 3);
            bookmark = notes.toggleBookmark(1, 0, 0);
            QVERIFY(!highlight.isEmpty() && !bookmark.isEmpty());
        }

        // The same file read differently, as after a change to how its
        // format is parsed: a chapter and a paragraph now come first.
        Book moved = book;
        moved.chapters[0].paragraphs.prepend({"A foreword nobody asked for.", 0, {}});
        moved.chapters.prepend({"Preface", {{"Some preface text.", 0, {}}}});
        moved.segment();
        Annotations notes(folder, "here");
        notes.setBook(std::make_shared<Book>(moved));
        QVariantMap found = notes.item(highlight);
        QVERIFY(found.value("placed").toBool());
        QCOMPARE(found.value("chapter").toInt(), 1);
        QCOMPARE(found.value("paragraph").toInt(), 1);
        QCOMPARE(Annotations::passage(moved, 1, 1, found.value("start").toInt(), 1, found.value("end").toInt()),
                 QString("striking thirteen"));
        found = notes.item(bookmark);
        QCOMPARE(found.value("chapter").toInt(), 2);
        QCOMPARE(found.value("paragraph").toInt(), 0);

        // Text that is gone is still listed, but marks nothing.
        Book changed = book;
        changed.chapters[0].paragraphs[0].text = "Different words entirely.";
        changed.segment();
        Annotations lost(folder, "here");
        lost.setBook(std::make_shared<Book>(changed));
        QCOMPARE(lost.count(), 2);
        QVERIFY(!lost.item(highlight).value("placed").toBool());
        QVERIFY(!lost.chapterMarks().at(0).toMap().contains("marks"));
        QVERIFY(lost.highlightAt(0, 0).isEmpty());
    }

    void annotationsSyncThroughAFolder() {
        QSettings().remove("annotations");
        QTemporaryDir dir;
        const QString sync = dir.filePath("Sync");

        // Notes made before syncing go into the folder once it is chosen.
        Annotations tablet(dir.filePath("tablet"), "tablet");
        QVERIFY(tablet.syncFolder().isEmpty());
        Book other = sampleBook(dir.filePath("other.txt"));
        tablet.setBook(std::make_shared<Book>(other));
        tablet.toggleBookmark(0, 0, 0);
        tablet.setBook(nullptr);
        tablet.setSyncFolder(sync);
        const QString otherFolder = sync + "/omareader/" + Annotations::fingerprint(other.path);
        QCOMPARE(Annotations::read(otherFolder + "/tablet.json").size(), 1);

        // Two computers, each with its own copy of the book in its own place.
        QDir().mkpath(dir.filePath("desk"));
        auto here = std::make_shared<Book>(notedBook(dir.filePath("book.txt")));
        auto there = std::make_shared<Book>(notedBook(dir.filePath("desk/book.txt")));
        Annotations laptop(dir.filePath("laptop"), "laptop");
        Annotations desktop(dir.filePath("desktop"), "desktop");
        QCOMPARE(laptop.syncFolder(), QDir::cleanPath(sync)); // remembered
        laptop.setBook(here);
        desktop.setBook(there);
        // Opening a book without notes leaves nothing in the folder.
        const QString folder = sync + "/omareader/" + Annotations::fingerprint(here->path);
        QVERIFY(!QFileInfo::exists(folder));

        const QString id = laptop.addHighlight(0, 0, 0, 6);
        laptop.setNote(id, "From the laptop.");
        QTRY_COMPARE(desktop.item(id).value("note").toString(), QString("From the laptop."));
        QTRY_COMPARE(desktop.syncedDevices(), 1);
        QTRY_COMPARE(laptop.syncedDevices(), 1);
        // Each computer writes only its own file, so the sync tool never has two to choose from.
        QCOMPARE(QDir(folder).entryList({"*.json"}, QDir::Files, QDir::Name), QStringList({"desktop.json", "laptop.json"}));
        // And keeps it on this computer too, for when the folder isn't there.
        QCOMPARE(Annotations::read(dir.filePath("desktop") + "/" + Annotations::fingerprint(there->path) + ".json").size(), 1);

        // A removal on one reaches the other.
        desktop.toggleBookmark(0, 1, 0);
        QTRY_VERIFY(laptop.hasBookmark(0, 1));
        desktop.remove(id);
        QTRY_VERIFY(laptop.item(id).isEmpty());
        QCOMPARE(laptop.count(), 1);

        // Stopping leaves the notes on each computer.
        laptop.stopSyncing();
        QVERIFY(laptop.syncFolder().isEmpty());
        QCOMPARE(laptop.count(), 1);
        QSettings().remove("annotations");
    }

    void readerBookmarksTheReadingPlace() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Annotations notes(dir.filePath("annotations"), "here");
        Reader reader(&library, nullptr, nullptr);
        reader.setAnnotations(&notes);
        QSignalSpy changed(&reader, &Reader::bookmarkedChanged);
        reader.openBook(std::make_shared<Book>(notedBook(dir.filePath("book.txt"))));
        QVERIFY(!reader.bookmarked());

        reader.setVisibleParagraph(1);
        reader.toggleBookmark();
        QVERIFY(reader.bookmarked());
        QVERIFY(notes.hasBookmark(0, 1));
        QVERIFY(changed.count() > 0);

        // Going to a place moves the reading position there.
        reader.goTo(1, 0, 0);
        QCOMPARE(reader.chapter(), 1);
        QVERIFY(!reader.bookmarked());
        reader.goTo(0, 1, 0);
        QCOMPARE(reader.chapter(), 0);
        QCOMPARE(reader.anchorParagraph(), 1);
        QVERIFY(reader.bookmarked());
        reader.toggleBookmark();
        QVERIFY(!reader.bookmarked());

        // A passage reads the same whichever way it was dragged.
        QCOMPARE(reader.passage(0, 9, 0, 15), QString("bright"));
        QCOMPARE(reader.passage(0, 15, 0, 9), QString("bright"));
        QCOMPARE(reader.passage(0, 60, 1, 7), QString("thirteen.\nAnother"));
        reader.closeBook();
        QCOMPARE(notes.count(), 0);
    }

    // Text pasted into the library.

    void pastedTitleIsTheFirstWords() {
        QCOMPARE(PastedTitle::fromText("  Short   note.\n"), QString("Short note."));
        QCOMPARE(PastedTitle::fromText("One two three four five six seven eight nine ten"),
                 QString("One two three four five six seven eight…"));
        QCOMPARE(PastedTitle::fromText("Café com leite,\n\npão de queijo e mais coisas boas para o lanche"),
                 QString("Café com leite, pão de queijo e mais…"));
        QCOMPARE(PastedTitle::fromText("Hello, world, again", 2), QString("Hello, world…"));
        const QString longWord = QString(200, 'x');
        QCOMPARE(PastedTitle::fromText(longWord).size(), 60);
        QVERIFY(PastedTitle::fromText(longWord).endsWith(QChar(0x2026)));
        QVERIFY(PastedTitle::fromText(" \n\t ").isEmpty());
    }

    void agentRepliesBecomeBareTitles() {
        QCOMPARE(PastedTitle::fromAgentReply("\n  The Arctic Tern's Journey\n"), QString("The Arctic Tern's Journey"));
        QCOMPARE(PastedTitle::fromAgentReply("Title: \"Arctic Terns\"\nThey fly far."), QString("Arctic Terns"));
        QCOMPARE(PastedTitle::fromAgentReply("# **Título:** “Pão de Queijo”."), QString("Pão de Queijo"));
        QCOMPARE(PastedTitle::fromAgentReply("`Notes on Qt`"), QString("Notes on Qt"));
        QVERIFY(PastedTitle::fromAgentReply("\n \n").isEmpty());
        QVERIFY(PastedTitle::fromAgentReply("\"\"").isEmpty());
        QCOMPARE(PastedTitle::fromAgentReply(QString(300, 'a')).size(), 100);
    }

    // A library saved before collections and sorting loads as it was, and
    // saving it again keeps every book as it was written.
    void libraryLoadsOlderLibrariesUnchanged() {
        QTemporaryDir dir;
        const QString file = dir.filePath("library.json");
        const QByteArray old = R"({"version": 1, "books": [
            {"path": "/books/b.epub", "title": "Bravo", "author": "Ann", "format": "epub", "cover": "",
             "source": "", "chapter": 2, "paragraph": 4, "sentence": 30, "sentenceCount": 100,
             "offset": 12, "anchor": "Where we were.", "opened": "2026-11-20T10:00:00Z"},
            {"path": "/books/a.epub", "title": "Alpha", "author": "Bob", "format": "epub", "cover": "",
             "source": "", "chapter": 0, "paragraph": 0, "sentence": 0, "sentenceCount": 0,
             "offset": -1, "anchor": "", "opened": "2026-11-22T10:00:00Z"}]})";
        write(file, old);
        const QJsonArray before = QJsonDocument::fromJson(old).object().value("books").toArray();
        Library library(file, dir.filePath("covers"));
        QCOMPARE(library.count(), 2);
        QCOMPARE(library.collectionNames(), QStringList());
        QCOMPARE(library.sortOrder(), QString("recent"));
        QCOMPARE(library.collection(), QString());
        // Most recently opened first, every book on the shelf.
        QCOMPARE(library.shelf().size(), 2);
        QCOMPARE(library.shelf().first().toMap().value("title").toString(), QString("Alpha"));
        QCOMPARE(library.entry("/books/b.epub").anchor, QString("Where we were."));
        QCOMPARE(library.entry("/books/b.epub").sentence, 30);
        QVERIFY(library.save());
        QFile saved(file);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(saved.readAll()).object();
        QCOMPARE(root.value("version").toInt(), 1);
        QVERIFY(!root.contains("collections"));
        const QJsonArray after = root.value("books").toArray();
        QCOMPARE(after.size(), 2);
        // Saved in the same order, so each book compares with its old self.
        QCOMPARE(after.at(0).toObject(), before.at(1).toObject());
        QCOMPARE(after.at(1).toObject(), before.at(0).toObject());
    }

    void libraryKeepsBooksInCollections() {
        // Titles sort the way the reader's language does; English here, so
        // the test doesn't depend on the locale it runs under.
        const QLocale locale;
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        const auto restore = qScopeGuard([&] { QLocale::setDefault(locale); });
        QTemporaryDir dir;
        const QString file = dir.filePath("library.json");
        QString cat, dune, emma, notes;
        {
            Library library(file, dir.filePath("covers"));
            // A second apart, as the library keeps the time it was opened.
            cat = library.addText("Cat's Cradle", "A text.", {}, "Kurt Vonnegut");
            QTest::qWait(1000);
            dune = library.addText("Dune", "A text.", {}, "Frank Herbert");
            QTest::qWait(1000);
            emma = library.addText("Émile", "A text.", {}, "Jean-Jacques Rousseau");
            QTest::qWait(1000);
            notes = library.addText("notes", "A text.");
            QSignalSpy changed(&library, &Library::changed);

            QCOMPARE(library.addCollection("  Science   fiction "), QString("Science fiction"));
            QCOMPARE(library.addCollection("science FICTION"), QString("Science fiction")); // the same one
            QCOMPARE(library.addCollection("   "), QString());
            QCOMPARE(library.addCollection("Classics"), QString("Classics"));
            QCOMPARE(library.addCollection("Empty"), QString("Empty"));
            QCOMPARE(library.collectionNames(), (QStringList{"Classics", "Empty", "Science fiction"}));
            QCOMPARE(changed.count(), 3);

            library.setInCollection(cat, "science fiction", true);
            library.setInCollection(dune, "Science fiction", true);
            library.setInCollection(dune, "Science fiction", true); // once is enough
            library.setInCollection(emma, "Classics", true);
            // A book can be in several, and a new name starts a collection.
            library.setInCollection(dune, "To read", true);
            QCOMPARE(library.entry(dune).collections, (QStringList{"Science fiction", "To read"}));
            QCOMPARE(library.entry(cat).collections, QStringList{"Science fiction"});
            QCOMPARE(library.collectionNames(), (QStringList{"Classics", "Empty", "Science fiction", "To read"}));
            const QVariantList counts = library.collectionList();
            QCOMPARE(counts.at(1).toMap().value("count").toInt(), 0);
            QCOMPARE(counts.at(2).toMap().value("count").toInt(), 2);
            library.setInCollection(dune, "To read", false);
            QCOMPARE(library.entry(dune).collections, QStringList{"Science fiction"});
            library.setInCollection("/not/in/the/library", "Classics", true);
            QCOMPARE(library.collectionList().at(0).toMap().value("count").toInt(), 1);
            library.setSortOrder("title");
        }

        // Kept with the library: collections, even empty ones, and the order.
        Library library(file, dir.filePath("covers"));
        QCOMPARE(library.collectionNames(), (QStringList{"Classics", "Empty", "Science fiction", "To read"}));
        QCOMPARE(library.entry(cat).collections, QStringList{"Science fiction"});
        QCOMPARE(library.sortOrder(), QString("title"));
        auto titles = [&] {
            QStringList list;
            for (const QVariant &book : library.shelf())
                list << book.toMap().value("title").toString();
            return list;
        };
        QCOMPARE(titles(), (QStringList{"Cat's Cradle", "Dune", "Émile", "notes"}));
        QCOMPARE(library.shelf().at(1).toMap().value("collections").toStringList(), QStringList{"Science fiction"});

        // One collection at a time.
        library.setCollection("science fiction");
        QCOMPARE(library.collection(), QString("Science fiction"));
        QCOMPARE(titles(), (QStringList{"Cat's Cradle", "Dune"}));
        library.setCollection("No such collection");
        QCOMPARE(library.collection(), QString());
        QCOMPARE(titles().size(), 4);

        // The filter ignores case and accents, and wants every word.
        library.setFilter("emile");
        QCOMPARE(titles(), QStringList{"Émile"});
        library.setFilter("ROUSSEAU émile");
        QCOMPARE(titles(), QStringList{"Émile"});
        library.setFilter("herbert cradle");
        QCOMPARE(titles(), QStringList());
        library.setFilter("  ");
        QCOMPARE(titles().size(), 4);

        // By author, books with none last; by progress, furthest first.
        library.setSortOrder("author");
        QCOMPARE(titles(), (QStringList{"Dune", "Émile", "Cat's Cradle", "notes"}));
        library.savePosition(emma, 0, 0, 1, 2);
        library.savePosition(cat, 0, 0, 1, 3);
        library.setSortOrder("progress");
        QCOMPARE(titles().mid(0, 2), (QStringList{"Émile", "Cat's Cradle"}));
        library.setSortOrder("sideways");
        QCOMPARE(library.sortOrder(), QString("progress"));
        library.setSortOrder("recent");
        QCOMPARE(titles(), (QStringList{"notes", "Émile", "Dune", "Cat's Cradle"}));

        // Renaming takes the books along and refuses another's name.
        library.setCollection("Science fiction");
        QVERIFY(!library.renameCollection("Science fiction", "classics"));
        QVERIFY(!library.renameCollection("Science fiction", " "));
        QVERIFY(library.renameCollection("science fiction", "SF"));
        QCOMPARE(library.collection(), QString("SF"));
        QCOMPARE(library.entry(dune).collections, QStringList{"SF"});
        QVERIFY(library.renameCollection("SF", "sf")); // only its case
        QCOMPARE(library.collectionNames(), (QStringList{"Classics", "Empty", "sf", "To read"}));

        // Deleting one keeps its books; forgetting a book keeps its collections.
        library.removeCollection("sf");
        QCOMPARE(library.collection(), QString());
        QCOMPARE(library.count(), 4);
        QVERIFY(library.entry(dune).collections.isEmpty());
        library.remove(emma);
        QCOMPARE(library.collectionNames(), (QStringList{"Classics", "Empty", "To read"}));
        QCOMPARE(library.collectionList().at(0).toMap().value("count").toInt(), 0);
    }

    // A change the library can't save is undone, so a restart never brings
    // back something the window said was gone.
    void libraryUndoesCollectionChangesItCannotSave() {
        QTemporaryDir dir;
        write(dir.filePath("blocker"), "a file where the library's folder would be");
        Library library(dir.filePath("blocker/library.json"), dir.filePath("covers"));
        Book book = sampleBook(dir.filePath("a.txt"));
        library.opened(book);
        QCOMPARE(library.count(), 1);
        QSignalSpy changed(&library, &Library::changed);
        QCOMPARE(library.addCollection("Classics"), QString());
        QVERIFY(!library.setInCollection(book.path, "Classics", true));
        QCOMPARE(library.collectionNames(), QStringList());
        QVERIFY(library.entry(book.path).collections.isEmpty());
        library.setSortOrder("title");
        QCOMPARE(library.sortOrder(), QString("recent"));
        QVERIFY(changed.count() >= 1); // the window hears it was put back
    }

    void libraryKeepsPastedText() {
        QTemporaryDir dir;
        const QString file = dir.filePath("library.json");
        const QString text = "Olá, mundo! Ünïcödé text.\nSame paragraph.\n\n日本語の段落。\n\nThird paragraph.";
        QString path;
        {
            Library library(file, dir.filePath("covers"));
            QVERIFY(library.addText("Notes", "  \n\t ").isEmpty());
            QVERIFY(library.addText("Notes", {}).isEmpty());
            QCOMPARE(library.count(), 0);
            QVERIFY(!QFileInfo::exists(library.textDirectory()) || QDir(library.textDirectory()).isEmpty());

            path = library.addText("  My   notes ", text);
            QVERIFY(!path.isEmpty());
            QVERIFY(library.isText(path));
            QCOMPARE(QFileInfo(path).permissions() & (QFile::ReadOther | QFile::ReadGroup), QFileDevice::Permissions());
            QCOMPARE(library.count(), 1);
            QCOMPARE(library.entry(path).title, QString("My notes"));
            QCOMPARE(library.books().first().toMap().value("format").toString(), QString("TEXT"));
            QVERIFY(!library.books().first().toMap().value("missing").toBool());
        }

        // Still there after a restart, word for word.
        Library library(file, dir.filePath("covers"));
        QCOMPARE(library.count(), 1);
        QCOMPARE(library.entry(path).title, QString("My notes"));
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(saved.readAll()).object().value("text").toString(), text);

        QString error;
        const auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(book->title, QString("My notes"));
        QCOMPARE(book->format, QString("text"));
        QCOMPARE(book->chapters.size(), 1);
        QCOMPARE(book->chapters.first().title, QString("My notes"));
        const auto &paragraphs = book->chapters.first().paragraphs;
        QCOMPARE(paragraphs.size(), 3);
        QCOMPARE(paragraphs.at(0).text, QString("Olá, mundo! Ünïcödé text. Same paragraph."));
        QCOMPARE(paragraphs.at(1).text, QString("日本語の段落。"));
        QVERIFY(book->sentenceCount() >= 4);

        // Without a title, the first words name it.
        const QString untitled = library.addText(" ", "First words of a message\nthat goes on");
        QCOMPARE(library.entry(untitled).title, QString("First words of a message that goes on"));

        // Forgetting pasted text moves it to the trash rather than deleting it.
        // The trash lives in ~/.local/share, which a real home already has.
        const QString trash = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/Trash/files";
        QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
        library.remove(path);
        QVERIFY(!library.contains(path));
        QVERIFY(!QFileInfo::exists(path));
        QVERIFY(QFileInfo::exists(trash + "/" + QFileInfo(path).fileName()));
    }

    void loaderTurnsAwayOtherJson() {
        QTemporaryDir dir;
        write(dir.filePath("data.json"), R"({"text": "not ours"})");
        QString error;
        QVERIFY(!BookLoader::load(dir.filePath("data.json"), &error));
        QVERIFY(error.contains(".json"));
    }

    void readerAddsPastedTextAndResumesIt() {
        QTemporaryDir dir;
        const QString file = dir.filePath("library.json");
        QString path;
        {
            Library library(file, dir.filePath("covers"));
            Reader reader(&library, nullptr, nullptr);
            QVERIFY(!reader.addText("Empty", "\n \n"));
            QCOMPARE(library.count(), 0);
            QVERIFY(reader.error().isEmpty());

            QVERIFY(reader.addText("Letter", "Dear friend. How are you?\n\nI am well. Thank you."));
            QTRY_VERIFY(reader.hasBook());
            path = reader.path();
            QCOMPARE(reader.title(), QString("Letter"));
            QCOMPARE(reader.paragraphs().size(), 2);
            reader.setVisibleParagraph(1);
            QCOMPARE(reader.sentence(), 2);
            reader.saveNow();
            reader.closeBook();
        }

        Library library(file, dir.filePath("covers"));
        QCOMPARE(library.entry(path).sentence, 2);
        QCOMPARE(library.entry(path).sentenceCount, 4);
        Reader reader(&library, nullptr, nullptr);
        reader.open(path);
        QTRY_VERIFY(reader.hasBook());
        QCOMPARE(reader.title(), QString("Letter"));
        QCOMPARE(reader.sentence(), 2);
    }

    // Web pages, fetched once and read like pasted text. Every page here is
    // made up and served from this computer.

    void articleKeepsTheStoryAndDropsTheRest() {
        const Article article = ArticleExtractor::extract(Fixtures::articlePage(),
                                                          QUrl("https://www.fieldjournal.example/2026/terns"),
                                                          "text/html; charset=utf-8");
        QCOMPARE(article.title, QString("Why Terns Fly So Far"));
        QCOMPARE(article.author, QString("Ana Ribeiro"));
        QCOMPARE(article.site, QString("The Field Journal"));
        // The heading that repeats the title goes, as the reader shows the title.
        QVERIFY2(article.text.startsWith("Every year the Arctic tern"), qPrintable(article.text));
        for (const char *kept : {"Every year the Arctic tern", "**prevailing winds**", "*S-shaped*", "## Following the wind",
                                 "three trips to the Moon", "They see two summers every year.", "`tern_tracks.csv`"})
            QVERIFY2(article.text.contains(QString::fromUtf8(kept)), qPrintable(QString("lost: ") + kept + "\n" + article.text));
        // The site around the article, and anything that would run or load.
        for (const char *dropped : {"cookies", "Accept all", "About us", "binoculars", "Most read", "gulls", "Great article",
                                    "Related stories", "Penguins", "Copyright", "Privacy", "Share on", "track(", "color:",
                                    "loadComments", "tern.jpg", "http", "By Ana"})
            QVERIFY2(!article.text.contains(QString::fromUtf8(dropped)),
                     qPrintable(QString("kept: ") + dropped + "\n" + article.text));

        // It reads back as the reader shows it: a heading, styled words and
        // the list's items as paragraphs of their own.
        const auto chapters = BookLoader::markdownChapters(article.text, false);
        QList<Paragraph> paragraphs;
        for (const Chapter &chapter : chapters)
            paragraphs += chapter.paragraphs;
        QStringList texts;
        for (const Paragraph &p : paragraphs)
            texts << p.text;
        QVERIFY2(texts.contains("Following the wind"), qPrintable(texts.join(" | ")));
        QCOMPARE(paragraphs.at(texts.indexOf("Following the wind")).level, 2);
        QVERIFY(texts.contains("They spend more time in daylight than any other animal."));
        const Paragraph &winds = paragraphs.at(1);
        QCOMPARE(paragraphs.first().level, 0);
        QVERIFY2(winds.text.startsWith("The birds do not fly"), qPrintable(winds.text));
        QVERIFY(!winds.styles.isEmpty());
        QCOMPARE(winds.text.mid(winds.styles.first().start, winds.styles.first().length), QString("prevailing winds"));
        QCOMPARE(winds.styles.first().flags, int(TextStyle::Bold));
    }

    void articleTitleFallsBackToTheFirstWords() {
        const Article article = ArticleExtractor::extract(Fixtures::untitledPage(), QUrl("https://harbour.example/day"));
        QVERIFY2(article.text.startsWith("Rain fell over the harbour all morning"), qPrintable(article.text));
        QCOMPARE(article.title, PastedTitle::fromText(article.text));
        QVERIFY(article.title.startsWith("Rain fell over the harbour"));
        QCOMPARE(article.site, QString("harbour.example"));

        // Plain text comes whole, its marks kept as they are.
        const QString plain = "1. Not a list but a date\n\n*Not italic* and a_b_c\n\n# not a heading";
        const Article text = ArticleExtractor::extract(plain.toUtf8(), QUrl("https://notes.example/a.txt"), "text/plain");
        QStringList texts;
        for (const Chapter &chapter : BookLoader::markdownChapters(text.text, false))
            for (const Paragraph &p : chapter.paragraphs) {
                texts << p.text;
                QVERIFY(p.styles.isEmpty());
                QCOMPARE(p.level, 0);
            }
        QCOMPARE(texts, (QStringList{"1. Not a list but a date", "*Not italic* and a_b_c", "# not a heading"}));
        QCOMPARE(text.title, PastedTitle::fromText(text.text));
        QVERIFY(text.title.startsWith("1. Not a list but a date"));
        // Markdown is taken as Markdown.
        const Article markdown = ArticleExtractor::extract("# Notes\n\nSome *words*.", QUrl("https://notes.example/a"),
                                                           "text/markdown; charset=utf-8");
        QCOMPARE(markdown.text, QString("# Notes\n\nSome *words*."));
    }

    void articleTitleDropsTheSiteName() {
        using ArticleExtractor::cleanTitle;
        QCOMPARE(cleanTitle("Why Terns Fly | The Field Journal", "The Field Journal"), QString("Why Terns Fly"));
        QCOMPARE(cleanTitle("The Field Journal - Why Terns Fly", "The Field Journal"), QString("Why Terns Fly"));
        QCOMPARE(cleanTitle("Arctic tern - Wikipedia", {}, "en.wikipedia.org"), QString("Arctic tern"));
        QCOMPARE(cleanTitle("  Arctic   tern  ", {}, "example.com"), QString("Arctic tern"));
        // A title that only has a dash in it keeps it.
        QCOMPARE(cleanTitle("Rock - Paper", {}, "games.example"), QString("Rock - Paper"));
    }

    void articleReadsItsMetadataFromThePage() {
        // JSON-LD names the author when the page shows none, and its name
        // wins over a headline that doesn't match the title.
        const QByteArray page =
            "<html><head><title>Arctic tern - Encyclopedia</title>"
            "<script type=\"application/ld+json\">{\"@type\":\"Article\",\"name\":\"Arctic tern\","
            "\"headline\":\"species of seabird\",\"author\":[{\"@type\":\"Person\",\"name\":\"Lee Moss\"}]}</script>"
            "</head><body><div class=\"article\">"
            "<p>The Arctic tern is a tern in the family Laridae. It breeds in the Arctic and sub-Arctic regions.</p>"
            "<p>It sees two summers each year as it migrates along a convoluted route from its northern breeding grounds.</p>"
            "</div></body></html>";
        const Article article = ArticleExtractor::extract(page, QUrl("https://encyclopedia.example/wiki/Arctic_tern"));
        QCOMPARE(article.title, QString("Arctic tern"));
        QCOMPARE(article.author, QString("Lee Moss"));
        QCOMPARE(article.site, QString("encyclopedia.example"));
    }

    void articleEscapesMarkdownSoItReadsBack() {
        for (const QString &line : {QString("1. Not a list"), QString("# not a heading"), QString("*not italic*"),
                                    QString("snake_case_name and __init__"), QString("[a link](https://x.example)"),
                                    QString("- not an item"), QString("> not a quote"), QString("2 * 3 * 4 = 24"),
                                    QString("`not code`"), QString("a <b>tag</b> &amp; more"), QString("~~kept~~"),
                                    QString("C:\\path\\to\\file")}) {
            const QString escaped = ArticleExtractor::escapeMarkdown(line);
            const auto chapters = BookLoader::markdownChapters(escaped, false);
            QCOMPARE(chapters.size(), 1);
            QCOMPARE(chapters.first().paragraphs.size(), 1);
            const Paragraph &p = chapters.first().paragraphs.first();
            QVERIFY2(p.text == line, qPrintable(line + " came back as " + p.text + " from " + escaped));
            QVERIFY2(p.styles.isEmpty() && p.level == 0, qPrintable(line));
        }
    }

    void articleDecodesTheCharset() {
        // Windows-1252, named by the page.
        const QByteArray page = "<html><head><meta charset=\"windows-1252\"><title>Caf\xE9 notes</title></head><body>"
                                "<p>The caf\xE9 said \x93hello\x94 to everyone who came in from the rain that day.</p>"
                                "</body></html>";
        Article article = ArticleExtractor::extract(page, QUrl("https://cafe.example/"));
        QCOMPARE(article.title, QString::fromUtf8("Café notes"));
        QVERIFY2(article.text.contains(QString::fromUtf8("The café said “hello”")), qPrintable(article.text));
        // The response's charset wins over the page's, and Latin-1 reads as
        // browsers read it.
        const QByteArray labelled = "<html><head><meta charset=\"utf-8\"></head><body><p>Na\xEFve \x96 ok.</p></body></html>";
        QCOMPARE(ArticleExtractor::decode(labelled, "text/html; charset=ISO-8859-1").contains(QString::fromUtf8("Naïve – ok.")),
                 true);
        // UTF-8 without a label.
        QVERIFY(ArticleExtractor::decode("<p>Olá</p>", "text/html").contains(QString::fromUtf8("Olá")));
    }

    void webAddressesAreChecked() {
        QString error;
        QCOMPARE(WebImport::parseAddress("example.com/story?id=1", &error), QUrl("https://example.com/story?id=1"));
        QCOMPARE(WebImport::parseAddress("  http://example.com/a  ", &error), QUrl("http://example.com/a"));
        QCOMPARE(WebImport::parseAddress("HTTPS://Example.com", &error).host(), QString("example.com"));
        QVERIFY(WebImport::parseAddress("http://localhost:8080/x", &error).isValid());
        QVERIFY(WebImport::parseAddress("http://[::1]:8080/x", &error).isValid());
        for (const QString address : {"", "hello", "https://exa mple.com", "https://", "http://intranet/page"}) {
            error.clear();
            QVERIFY2(!WebImport::parseAddress(address, &error).isValid(), qPrintable(address));
            QVERIFY2(error.contains("such as https://example.com"), qPrintable(address + ": " + error));
        }
        for (const QString address : {"ftp://example.com/file", "file:///etc/passwd", "javascript:alert(1)",
                                       "data:text/html,<p>hi</p>", "mailto:someone@example.com"}) {
            error.clear();
            QVERIFY2(!WebImport::parseAddress(address, &error).isValid(), qPrintable(address));
            QVERIFY2(error.contains("http:// or https://"), qPrintable(address + ": " + error));
        }

        const QUrl base("https://site.example/old/page");
        QCOMPARE(WebImport::refreshTarget("<head><meta http-equiv=\"refresh\" content=\"0; url=/new/\"></head>", base),
                 QUrl("https://site.example/new/"));
        QCOMPARE(WebImport::refreshTarget("<META HTTP-EQUIV=Refresh CONTENT='1;URL=next.html'>", base),
                 QUrl("https://site.example/old/next.html"));
        // A page that waits has something to show, and only web pages are followed.
        QVERIFY(!WebImport::refreshTarget("<meta http-equiv=\"refresh\" content=\"30; url=/new/\">", base).isValid());
        QVERIFY(!WebImport::refreshTarget("<meta http-equiv=\"refresh\" content=\"0; url=javascript:x()\">", base).isValid());
        QVERIFY(!WebImport::refreshTarget("<meta http-equiv=\"refresh\" content=\"0; url=page\">", base).isValid());
        QVERIFY(!WebImport::refreshTarget("<meta name=\"viewport\" content=\"width=device-width\">", base).isValid());
    }

    // OPDS catalogues, such as a Kavita library.

    void opdsReadsAKavitaCatalogue() {
        const QString base = "http://kavita.local:5000/api/opds/abcd1234";
        const OpdsFeed root = Opds::parse(Fixtures::opdsRoot(base), QUrl(base));
        QVERIFY(root.error.isEmpty());
        QCOMPARE(root.title, QString("Kavita"));
        // The link to another site is dropped: the key stays on its own site.
        QCOMPARE(root.entries.size(), 1);
        QCOMPARE(root.entries.first().title, QString("Fiction"));
        QCOMPARE(root.entries.first().summary, QString("Novels & stories"));
        QVERIFY(!root.entries.first().isBook());
        QCOMPARE(root.entries.first().navigation, QUrl(base + "/libraries/1"));
        QCOMPARE(root.searchDescription, QUrl(base + "/search"));

        const OpdsFeed library = Opds::parse(Fixtures::opdsLibrary(base), QUrl(base + "/libraries/1"));
        QStringList titles;
        for (const OpdsEntry &e : library.entries)
            titles << e.title;
        // The comic archive and the book on another site are left out.
        QCOMPARE(titles, QStringList({"Alice's Adventures in Wonderland", "A Report", "Both Ways", "A Sign-in Page"}));
        const OpdsEntry alice = library.entries.at(0);
        QCOMPARE(alice.author, QString("Lewis Carroll"));
        QCOMPARE(alice.format, QString("epub"));
        QCOMPARE(alice.acquisition, QUrl(base + "/download/11/alice.epub"));
        QCOMPARE(alice.cover, QUrl(base + "/image/11"));
        QCOMPARE(library.entries.at(1).format, QString("pdf"));
        // A book offered as both comes as EPUB, which reflows as written.
        QCOMPARE(library.entries.at(2).format, QString("epub"));
        QCOMPARE(library.next, QUrl(base + "/libraries/1?pageNumber=2"));

        QVERIFY(!Opds::parse("<html><body>Sign in</body></html>", QUrl(base)).error.isEmpty());
    }

    void opdsFindsWhereToSearch() {
        const QString base = "https://books.example/api/opds/key";
        const QString pattern = Opds::searchTemplate(Fixtures::openSearchDescription(base), QUrl(base + "/search"));
        QCOMPARE(pattern, base + "/search?query={searchTerms}&page={startPage?}");
        QCOMPARE(Opds::searchUrl(pattern, "  alice   rabbit "), QUrl(base + "/search?query=alice%20rabbit&page="));
        // A template on another site is never used.
        QVERIFY(Opds::searchTemplate("<OpenSearchDescription><Url type=\"application/atom+xml\" "
                                     "template=\"https://evil.example/?q={searchTerms}\"/></OpenSearchDescription>",
                                     QUrl(base))
                    .isEmpty());
        QCOMPARE(Opds::displayAddress(QUrl("https://user:pw@books.example/api/opds/abcdef123456")),
                 QString("https://books.example/api/opds/abcd…"));
    }

    void catalogsBrowseAndDownloadBooks() {
        QTemporaryDir dir;
        QTemporaryDir books;
        Fixtures::writeEpub(books.filePath("alice.epub"), {});
        QFile epubFile(books.filePath("alice.epub"));
        QVERIFY(epubFile.open(QIODevice::ReadOnly));
        const QByteArray epub = epubFile.readAll();
        QString base;
        FakeHttpServer server([&](const FakeHttpServer::Request &r) -> FakeHttpServer::Response {
            const QByteArray path = r.target;
            const QList<QPair<QByteArray, QByteArray>> atom{{"Content-Type", "application/atom+xml"}};
            if (path == "/api/opds/sekret")
                return {200, Fixtures::opdsRoot(base), atom};
            if (path == "/api/opds/sekret/libraries/1")
                return {200, Fixtures::opdsLibrary(base), atom};
            if (path == "/api/opds/sekret/libraries/1?pageNumber=2")
                return {200, Fixtures::opdsLibraryPage2(base), atom};
            if (path == "/api/opds/sekret/search")
                return {200, Fixtures::openSearchDescription(base), {}};
            if (path.startsWith("/api/opds/sekret/search?query=looking"))
                return {200, Fixtures::opdsLibraryPage2(base), atom};
            if (path == "/api/opds/sekret/download/11/alice.epub")
                return {200, epub, {{"Content-Type", "application/epub+zip"}}};
            if (path == "/api/opds/sekret/download/16/login.epub")
                return {200, "<html>Please sign in</html>", {{"Content-Type", "text/html"}}};
            return {404, "missing", {}};
        });
        base = server.url() + "/api/opds/sekret";

        MemoryTokenStore tokens;
        Catalogs catalogs(dir.path(), &tokens);
        QVERIFY(catalogs.add("", "not a web address").isEmpty());
        QVERIFY(!catalogs.error().isEmpty());
        const QString id = catalogs.add("My Kavita", base);
        QVERIFY(!id.isEmpty());
        QVERIFY(catalogs.error().isEmpty());
        QCOMPARE(catalogs.list().size(), 1);
        QCOMPARE(catalogs.list().first().toMap().value("name").toString(), QString("My Kavita"));
        // The key is in the keyring only, never in the catalogue list.
        QCOMPARE(catalogs.address(id), base);
        QFile list(dir.filePath("catalogs.json"));
        QVERIFY(list.open(QIODevice::ReadOnly));
        QVERIFY(!list.readAll().contains("sekret"));

        catalogs.browse(id);
        QVERIFY(catalogs.browsing());
        QTRY_COMPARE(catalogs.entries().size(), 1);
        QCOMPARE(catalogs.title(), QString("Kavita"));
        QVERIFY(!catalogs.canGoBack());
        QTRY_VERIFY(catalogs.canSearch());

        catalogs.openEntry(0);
        QTRY_COMPARE(catalogs.entries().size(), 4);
        QVERIFY(catalogs.canGoBack());
        QVERIFY(catalogs.hasMore());
        catalogs.loadMore();
        QTRY_COMPARE(catalogs.entries().size(), 5);
        QVERIFY(!catalogs.hasMore());

        QSignalSpy ready(&catalogs, &Catalogs::bookReady);
        catalogs.openEntry(0);
        QTRY_COMPARE(ready.count(), 1);
        const QString path = ready.first().first().toString();
        QVERIFY(QFileInfo::exists(path));
        QCOMPARE(catalogs.catalogOf(path), id);
        QVERIFY(catalogs.entries().first().toMap().value("downloaded").toBool());
        QString loadError;
        QVERIFY2(BookLoader::load(path, &loadError), qPrintable(loadError));

        // Opened again, it comes from the copy, without the network.
        const int requests = int(server.requests.size());
        catalogs.openEntry(0);
        QCOMPARE(ready.count(), 2);
        QCOMPARE(ready.last().first().toString(), path);
        QCOMPARE(int(server.requests.size()), requests);

        // A page sent in place of the book is not kept.
        catalogs.openEntry(3);
        QTRY_VERIFY(!catalogs.error().isEmpty());
        QCOMPARE(ready.count(), 2);
        QVERIFY(QDir(catalogs.bookDirectory(id)).entryList(QDir::Files).size() == 1);

        // Searching, and Back after it.
        catalogs.search("looking glass");
        QTRY_COMPARE(catalogs.entries().size(), 1);
        QCOMPARE(catalogs.searching(), QString("looking glass"));
        catalogs.back();
        QTRY_COMPARE(catalogs.entries().size(), 4);
        QVERIFY(catalogs.searching().isEmpty());

        // Every request stayed on the catalogue's site and carried no cookie.
        for (const auto &request : std::as_const(server.requests))
            QVERIFY(!request.headers.contains("cookie"));

        QVERIFY(catalogs.remove(id));
        QVERIFY(!catalogs.browsing());
        QVERIFY(tokens.read("catalog:" + id).isEmpty());
        QVERIFY(QFileInfo::exists(path));
    }

    // A Kavita catalogue opens on every book, with its lists to narrow them.
    FakeHttpServer::Response kavita(const FakeHttpServer::Request &r, const QString &base, const QByteArray &epub) {
        const QByteArray path = r.target;
        const QList<QPair<QByteArray, QByteArray>> atom{{"Content-Type", "application/atom+xml"}};
        const QByteArray k = "/api/opds/sekret";
        if (path == k)
            return {200, Fixtures::kavitaRoot(base), atom};
        if (path == k + "/libraries")
            return {200, Fixtures::kavitaLibraries(base), atom};
        if (path == k + "/collections")
            return {200, Fixtures::kavitaCollections(base), atom};
        if (path == k + "/libraries/1")
            return {200, Fixtures::opdsLibrary(base), atom};
        if (path == k + "/libraries/1?pageNumber=2" || path == k + "/collections/3")
            return {200, Fixtures::opdsLibraryPage2(base), atom};
        if (path == k + "/libraries/2")
            return {200, Fixtures::kavitaStories(base), atom};
        if (path == k + "/series/7")
            return {200, Fixtures::kavitaSeries(base, 7, 1), atom};
        if (path == k + "/series/8")
            return {200, Fixtures::kavitaSeries(base, 8, 2), atom};
        if (path == k + "/on-deck" || path == k + "/want-to-read")
            return {200, Fixtures::kavitaStories(base), atom};
        if (path == k + "/search")
            return {200, Fixtures::openSearchDescription(base), {}};
        if (path.endsWith("/download/book.epub"))
            return {200, epub, {{"Content-Type", "application/epub+zip"}}};
        return {404, "missing", {}};
    }

    void catalogsShowEveryBookOfAKavitaLibrary() {
        QTemporaryDir dir;
        QTemporaryDir books;
        Fixtures::writeEpub(books.filePath("story.epub"), {});
        QFile epubFile(books.filePath("story.epub"));
        QVERIFY(epubFile.open(QIODevice::ReadOnly));
        const QByteArray epub = epubFile.readAll();
        QString base;
        FakeHttpServer server([&](const FakeHttpServer::Request &r) { return kavita(r, base, epub); });
        base = server.url() + "/api/opds/sekret";
        MemoryTokenStore tokens;
        Catalogs catalogs(dir.path(), &tokens);
        const QString id = catalogs.add("Kavita", base);
        catalogs.browse(id);

        // Every library's books, not Kavita's list of lists; then the lists
        // and collections to narrow them by.
        QTRY_COMPARE(catalogs.entries().size(), 4);
        QCOMPARE(catalogs.shelf(), 0);
        QVERIFY(!catalogs.canGoBack());
        QTRY_COMPARE(catalogs.shelves(),
                     QStringList({"All books", "Fiction", "Stories", "On Deck", "Want to Read", "Favourites"}));
        QTRY_VERIFY(catalogs.canSearch());
        QVERIFY(catalogs.hasMore());
        catalogs.loadMore();
        QTRY_COMPARE(catalogs.entries().size(), 5);
        // The next library follows the last page of the first.
        QVERIFY(catalogs.hasMore());
        catalogs.loadMore();
        QTRY_COMPARE(catalogs.entries().size(), 7);
        QVERIFY(!catalogs.hasMore());
        // A series of EPUBs shows as a book; a series of comics isn't there.
        const QVariantMap story = catalogs.entries().at(5).toMap();
        QCOMPARE(story.value("title").toString(), QString("A Short Story"));
        QVERIFY(story.value("book").toBool());
        QCOMPARE(story.value("format").toString(), QString("epub"));
        QVERIFY(!story.value("downloaded").toBool());
        QCOMPARE(catalogs.entries().at(6).toMap().value("title").toString(), QString("Two Volumes"));

        // A series of one book opens that book, staying on the same page.
        QSignalSpy ready(&catalogs, &Catalogs::bookReady);
        catalogs.openEntry(5);
        QTRY_COMPARE(ready.count(), 1);
        const QString path = ready.first().first().toString();
        QVERIFY(QFileInfo::exists(path));
        QVERIFY(!catalogs.canGoBack());
        QCOMPARE(catalogs.entries().size(), 7);
        QVERIFY(catalogs.entries().at(5).toMap().value("downloaded").toBool());
        // Which series held it is kept, without the key, and opens offline.
        QFile folders(catalogs.bookDirectory(id) + "/folders.json");
        QVERIFY(folders.open(QIODevice::ReadOnly));
        QVERIFY(!folders.readAll().contains("sekret"));
        const int requests = int(server.requests.size());
        catalogs.openEntry(5);
        QCOMPARE(ready.count(), 2);
        QCOMPARE(ready.last().first().toString(), path);
        QCOMPARE(int(server.requests.size()), requests);
        Catalogs again(dir.path(), &tokens);
        again.browse(id);
        QTRY_COMPARE(again.entries().size(), 4);
        again.loadMore();
        QTRY_COMPARE(again.entries().size(), 5);
        again.loadMore();
        QTRY_COMPARE(again.entries().size(), 7);
        QVERIFY(again.entries().at(5).toMap().value("downloaded").toBool());

        // A series of more than one opens as a folder.
        catalogs.openEntry(6);
        QTRY_COMPARE(catalogs.entries().size(), 2);
        QVERIFY(catalogs.canGoBack());
        QCOMPARE(ready.count(), 2);
        catalogs.back();
        QTRY_COMPARE(catalogs.entries().size(), 4);

        // A shelf shows its books alone, and All books all of them again.
        catalogs.showShelf(int(catalogs.shelves().indexOf("Favourites")));
        QTRY_COMPARE(catalogs.entries().size(), 1);
        QCOMPARE(catalogs.entries().first().toMap().value("title").toString(), QString("Through the Looking-Glass"));
        QVERIFY(!catalogs.hasMore());
        QVERIFY(!catalogs.canGoBack());
        catalogs.showShelf(0);
        QTRY_COMPARE(catalogs.entries().size(), 4);
        QVERIFY(catalogs.hasMore());

        // A catalogue that lists no libraries opens on its first page as before.
        catalogs.close();
        QVERIFY(catalogs.shelves().isEmpty());
    }

    void catalogWindowOffersTheShelves() {
        QTemporaryDir dir;
        QString base;
        FakeHttpServer server([&](const FakeHttpServer::Request &r) { return kavita(r, base, {}); });
        base = server.url() + "/api/opds/sekret";
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString id = app.catalogs.add("Kavita", base);
        QTest::keyClick(app.window, Qt::Key_L);
        app.catalogs.browse(id);
        QTRY_VERIFY(app.items("catalogEntry").size() >= 4);
        QTRY_COMPARE(app.items("catalogShelves").size(), 1);
        QQuickItem *picker = app.items("catalogShelves").first();
        QCOMPARE(picker->property("displayText").toString(), QString("All books"));
        // The pages that fit on screen come on their own, the next library's too.
        QTRY_COMPARE(app.items("catalogEntry").size(), 7);
        QVERIFY(!app.catalogs.hasMore());
        QImage shot = app.grab("catalog-all-books");
        QVERIFY(brightPixels(shot, app.area(shot, picker), 120) > 20);
        // Inside a folder, the page's title takes its place, with Back.
        app.catalogs.openEntry(6);
        QTRY_COMPARE(app.items("catalogEntry").size(), 2);
        QTRY_COMPARE(app.items("catalogShelves").size(), 0);
        QCOMPARE(app.items("catalogBackButton").size(), 1);
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_COMPARE(app.items("catalogShelves").size(), 1);
    }

    // To look at a real catalogue by hand: OMAREADER_REAL_CATALOG names a
    // catalogue whose address is in the keyring, and the shots show it.
    void catalogWindowShowsARealCatalogue() {
        const QString id = qEnvironmentVariable("OMAREADER_REAL_CATALOG");
        if (id.isEmpty())
            QSKIP("Set OMAREADER_REAL_CATALOG to look at a real catalogue.");
        KeyringTokenStore keyring;
        const QString address = keyring.read("catalog:" + id);
        QVERIFY(!address.isEmpty());
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString added = app.catalogs.add("Kavita", address);
        QTest::keyClick(app.window, Qt::Key_L);
        app.catalogs.browse(added);
        QTRY_VERIFY_WITH_TIMEOUT(app.items("catalogShelves").size() == 1 && app.items("catalogEntry").size() > 4, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!app.catalogs.busy(), 20000);
        QTest::qWait(3000);
        app.grab("real-catalog");
        qInfo() << "entries" << app.catalogs.entries().size() << "more" << app.catalogs.hasMore() << "shelves" << app.catalogs.shelves();
        app.catalogs.remove(added);
    }

    void catalogsExplainARefusedKey() {
        QTemporaryDir dir;
        FakeHttpServer server([](const FakeHttpServer::Request &) -> FakeHttpServer::Response { return {401, "no", {}}; });
        MemoryTokenStore tokens;
        Catalogs catalogs(dir.path(), &tokens);
        const QString id = catalogs.add("Kavita", server.url() + "/api/opds/wrong");
        catalogs.browse(id);
        QTRY_VERIFY(!catalogs.error().isEmpty());
        QVERIFY(catalogs.error().contains("key"));
        QVERIFY(!catalogs.error().contains("wrong"));
        QVERIFY(!catalogs.busy());
    }

    void libraryTrashesADownloadedCopy() {
        QTemporaryDir dir;
        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        const QString copy = dir.filePath("remote/abc/book.epub");
        QDir().mkpath(QFileInfo(copy).absolutePath());
        Fixtures::writeEpub(copy, {});
        QVERIFY(library.isDownloaded(copy));
        QVERIFY(!library.isDownloaded(dir.filePath("elsewhere/book.epub")));
        QString loadError;
        const auto loaded = BookLoader::load(copy, &loadError);
        QVERIFY(loaded);
        library.opened(*loaded);
        QVERIFY(library.contains(copy));
        library.remove(copy);
        QVERIFY(!QFileInfo::exists(copy));
    }

    void catalogWindowListsABooksLibrary() {
        QTemporaryDir dir;
        QString base;
        FakeHttpServer server([&](const FakeHttpServer::Request &r) -> FakeHttpServer::Response {
            const QList<QPair<QByteArray, QByteArray>> atom{{"Content-Type", "application/atom+xml"}};
            if (r.target == "/api/opds/k")
                return {200, Fixtures::opdsRoot(base), atom};
            if (r.target == "/api/opds/k/libraries/1")
                return {200, Fixtures::opdsLibrary(base), atom};
            if (r.target == "/api/opds/k/libraries/1?pageNumber=2")
                return {200, Fixtures::opdsLibraryPage2(base), atom};
            return {404, "", {}};
        });
        base = server.url() + "/api/opds/k";
        AppWindow app(dir.path());
        QVERIFY(app.show());
        // The library offers the catalogues, which start with how to add one.
        QCOMPARE(app.items("catalogsButton").size(), 1);
        QTest::keyClick(app.window, Qt::Key_L);
        QTRY_COMPARE(app.items("catalogIntro").size(), 1);
        QCOMPARE(app.items("addCatalogButton").size(), 1);
        app.grab("catalog-intro");

        const QString id = app.catalogs.add("Kavita", base);
        app.catalogs.browse(id);
        QTRY_COMPARE(app.items("catalogEntry").size(), 1);
        app.catalogs.openEntry(0);
        // Its second page comes on its own, since the first fits on screen.
        QTRY_COMPARE(app.items("catalogEntry").size(), 5);
        QTRY_VERIFY(!app.catalogs.busy());
        QCOMPARE(app.items("catalogIntro").size(), 0);
        QCOMPARE(app.items("catalogBackButton").size(), 1);
        const QImage shot = app.grab("catalog-library");
        // Each card draws its cover stand-in: light text on a raised card.
        const QList<QQuickItem *> cards = app.items("catalogEntry");
        QVERIFY(brightPixels(shot, app.area(shot, cards.first())) > 200);

        // Esc goes back a page, then back to the books.
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_COMPARE(app.items("catalogEntry").size(), 1);
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_COMPARE(app.items("catalogGrid").size(), 0);
        QVERIFY(!app.catalogs.browsing());
        QCOMPARE(app.items("catalogsButton").size(), 1);
    }

    // Reading progress kept in step with Kavita (KOReader's sync protocol).

    void progressSyncKnowsBooksAsKOReaderDoes() {
        QTemporaryDir dir;
        QByteArray data(300000, '\0');
        for (int i = 0; i < data.size(); ++i)
            data[i] = char(i % 251);
        write(dir.filePath("book.bin"), data);
        // The same sum KOReader and Kavita work out for this file.
        QCOMPARE(ProgressSync::partialMd5(dir.filePath("book.bin")), QString("c43e7af7c64be64ff8765e78ee771294"));
        QCOMPARE(ProgressSync::endpoint("https://k.example/api/opds/abc123"), QUrl("https://k.example/api/koreader/abc123"));
        QCOMPARE(ProgressSync::endpoint("http://h:5000/kavita/api/opds/KEY/"), QUrl("http://h:5000/kavita/api/koreader/KEY"));
        QVERIFY(ProgressSync::endpoint("https://calibre.example/opds").isEmpty());

        // Places are told by the EPUB's spine file, which every paragraph
        // remembers, a spine file merged into the chapter before included.
        Fixtures::writeEpub(dir.filePath("book.epub"), {});
        QString error;
        const auto book = BookLoader::load(dir.filePath("book.epub"), &error);
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(book->chapters.first().paragraphs.first().part, 0);
        QCOMPARE(book->chapters.last().paragraphs.last().part, 2);
        QCOMPARE(ProgressSync::position(*book, 0), QString("/body/DocFragment[1].0"));
        const int last = book->sentenceCount() - 1;
        QCOMPARE(ProgressSync::position(*book, last), QString("/body/DocFragment[3].0"));
        const int third = ProgressSync::sentenceAt(*book, "/body/DocFragment[3]/body/p[2].0", 0);
        QCOMPARE(book->sentences.at(third).chapter, int(book->chapters.size()) - 1);
        QCOMPARE(ProgressSync::position(*book, third), QString("/body/DocFragment[3].0"));
        // Without a place it knows, the fraction of the book does.
        QCOMPARE(ProgressSync::sentenceAt(*book, "", 0.999), last);

        Book pdf;
        pdf.format = "pdf";
        pdf.chapters = {{"Pages 1-2", {{"First page.", 0, {}, false, 0}, {"Second page.", 0, {}, false, 1}}}};
        pdf.segment();
        QCOMPARE(ProgressSync::position(pdf, 1), QString("2"));
        QCOMPARE(ProgressSync::sentenceAt(pdf, "2", 0), 1);
    }

    void progressSyncSendsThePlaceAndOffersKavitas() {
        QTemporaryDir dir;
        QString hash;
        QString kavitaDevice = "kavita-install";
        QList<QJsonObject> sent;
        FakeHttpServer server([&](const FakeHttpServer::Request &r) -> FakeHttpServer::Response {
            if (r.method == "GET" && r.target == "/api/koreader/KEY/syncs/progress/" + hash.toUtf8())
                return {200,
                        QJsonDocument(QJsonObject{{"document", hash}, {"progress", "/body/DocFragment[3].0"},
                                                  {"percentage", 0.8}, {"device", "Kavita"}, {"device_id", kavitaDevice}})
                            .toJson(),
                        {{"Content-Type", "application/json"}}};
            if (r.method == "PUT" && r.target == "/api/koreader/KEY/syncs/progress") {
                sent.append(QJsonDocument::fromJson(r.body).object());
                return {200, "{}", {{"Content-Type", "application/json"}}};
            }
            return {400, "file-missing", {}};
        });
        MemoryTokenStore tokens;
        Catalogs catalogs(dir.path(), &tokens);
        const QString id = catalogs.add("Kavita", server.url() + "/api/opds/KEY");
        const QString path = catalogs.bookDirectory(id) + "/alice.epub";
        QDir().mkpath(catalogs.bookDirectory(id));
        Fixtures::writeEpub(path, {});
        hash = ProgressSync::partialMd5(path);

        Library library(dir.filePath("library.json"), dir.filePath("covers"));
        Narrator narrator;
        Reader reader(&library, &narrator, nullptr);
        ProgressSync sync(&catalogs);
        sync.setInterval(50);
        reader.setProgressSync(&sync);
        reader.open(path);
        QTRY_VERIFY(reader.hasBook());
        // Kavita has the reading in the third spine file: offered, not taken.
        QTRY_VERIFY(!sync.offer().isEmpty());
        QCOMPARE(reader.chapter(), 0);
        QVERIFY(sync.offer().value("percent").toInt() > 0);
        sync.acceptOffer();
        QTRY_COMPARE(reader.chapter(), reader.chapterCount() - 1);
        QVERIFY(sync.offer().isEmpty());

        // The new place goes back to Kavita, told as KOReader tells it.
        QTRY_VERIFY(!sent.isEmpty());
        QCOMPARE(sent.last().value("document").toString(), hash);
        QCOMPARE(sent.last().value("progress").toString(), QString("/body/DocFragment[3].0"));
        QCOMPARE(sent.last().value("device_id").toString(), sync.deviceId());
        QVERIFY(sent.last().value("percentage").toDouble() > 0.5);
        // The key travels only in the address, on the catalogue's site.
        for (const auto &request : std::as_const(server.requests))
            QVERIFY(!request.headers.contains("cookie"));

        // A place this computer sent itself is never offered back.
        reader.closeBook();
        kavitaDevice = sync.deviceId();
        reader.open(path);
        QTRY_VERIFY(reader.hasBook());
        QTest::qWait(300);
        QVERIFY(sync.offer().isEmpty());
        reader.closeBook();

        // A book from anywhere else is never sent.
        const int before = int(server.requests.size());
        Fixtures::writeEpub(dir.filePath("local.epub"), {});
        reader.open(dir.filePath("local.epub"));
        QTRY_VERIFY(reader.hasBook());
        reader.goTo(reader.chapterCount() - 1, 0, 0);
        reader.saveNow();
        sync.flush();
        QTest::qWait(300);
        QCOMPARE(int(server.requests.size()), before);
    }

    void syncNoticeOffersKavitasPlaceInTheWindow() {
        QTemporaryDir dir;
        QString hash;
        FakeHttpServer server([&](const FakeHttpServer::Request &r) -> FakeHttpServer::Response {
            if (r.method == "GET" && r.target.endsWith(hash.toUtf8()))
                return {200, R"({"progress":"/body/DocFragment[3].0","percentage":0.8,"device_id":"kavita"})", {}};
            return {200, "{}", {}};
        });
        AppWindow app(dir.path());
        const QString id = app.catalogs.add("Kavita", server.url() + "/api/opds/KEY");
        const QString path = app.catalogs.bookDirectory(id) + "/alice.epub";
        QDir().mkpath(app.catalogs.bookDirectory(id));
        Fixtures::writeEpub(path, {});
        hash = ProgressSync::partialMd5(path);
        QVERIFY(app.show());
        app.reader.open(path);
        QTRY_COMPARE(app.items("syncNotice").size(), 1);
        QQuickItem *notice = app.items("syncNotice").first();
        const QImage shot = app.grab("sync-notice");
        // The notice is drawn above the narration bar, its text and button lit.
        QVERIFY(notice->mapToScene({0, notice->height()}).y() <= app.window->height() - 100);
        QVERIFY(brightPixels(shot, app.area(shot, notice)) > 300);
        QQuickItem *accept = app.items("syncNoticeAccept").first();
        QTest::mouseClick(app.window, Qt::LeftButton, {}, accept->mapToScene(QPointF(accept->width() / 2, accept->height() / 2)).toPoint());
        QTRY_COMPARE(app.items("syncNotice").size(), 0);
        QCOMPARE(app.reader.chapter(), app.reader.chapterCount() - 1);
    }

    // The audio of sentences already heard, kept on disk.

    void audioCacheKeepsSentencesExactly() {
        SpokenSentence sentence;
        sentence.audio.sampleRate = Synthesizer::SampleRate;
        const int frames = 29617; // not a whole number of Opus frames
        sentence.audio.samples.resize(frames * qsizetype(sizeof(float)));
        float *data = reinterpret_cast<float *>(sentence.audio.samples.data());
        for (int i = 0; i < frames; ++i)
            data[i] = 0.5f * float(std::sin(2 * M_PI * 180.0 * i / Synthesizer::SampleRate));
        sentence.words = {{"Hello", 0.0, 0.4}, {"Ünïcode", 0.45, 1.1}};
        const QByteArray record = AudioCache::encode("line-key", sentence, 1.25);
        // Opus keeps a second of speech in a few kilobytes.
        QVERIFY(record.size() < 6000);
        QByteArray line;
        AudioCache::Entry entry;
        QVERIFY(AudioCache::decode(record, &line, &entry));
        QCOMPARE(line, QByteArray("line-key"));
        QCOMPARE(entry.speed, 1.25);
        QCOMPARE(entry.sentence.audio.frames(), qint64(frames));
        QCOMPARE(entry.sentence.words.size(), 2);
        QCOMPARE(entry.sentence.words.at(1).word, QString("Ünïcode"));
        QVERIFY(qAbs(entry.sentence.words.at(1).end - 1.1) < 1e-6);
        // Lined up with the original, not shifted by the codec's delay.
        const float *back = reinterpret_cast<const float *>(entry.sentence.audio.samples.constData());
        double error = 0, signal = 0;
        for (int i = 2000; i < frames - 2000; ++i) {
            error += (back[i] - data[i]) * (back[i] - data[i]);
            signal += data[i] * data[i];
        }
        QVERIFY2(10 * std::log10(signal / error) > 12, qPrintable(QString::number(10 * std::log10(signal / error))));
        // A damaged record is refused.
        QByteArray damaged = record;
        damaged[damaged.size() / 2] = char(damaged.at(damaged.size() / 2) ^ 0x55);
        QVERIFY(!AudioCache::decode(damaged, &line, &entry));
    }

    void audioCacheFindsWhatItKeptAfterARestart() {
        QTemporaryDir dir;
        SpokenSentence sentence;
        sentence.audio.sampleRate = Synthesizer::SampleRate;
        sentence.audio.samples = QByteArray(4800 * qsizetype(sizeof(float)), '\0');
        sentence.words = {{"Hi", 0, 0.1}};
        VoiceSettings voice = VoiceSettings::recommended(Engine::Kokoro);
        const QString key = AudioCache::voiceKey(voice);
        // Speed and volume don't change which audio fits; the voice does.
        VoiceSettings faster = voice;
        faster.speed = 1.5;
        QVERIFY(faster.set("volume", 60));
        QCOMPARE(AudioCache::voiceKey(faster), key);
        VoiceSettings other = voice;
        other.voice = "am_adam";
        QVERIFY(AudioCache::voiceKey(other) != key);
        // Nor do two lines with the same text read in different voices.
        Synthesizer::Line plain{0, "“Hi,” she said."};
        Synthesizer::Line split{0, "“Hi,” she said.", {{"“Hi,”", true}, {"she said.", false}}};
        QVERIFY(AudioCache::lineKey(plain) != AudioCache::lineKey(split));

        {
            AudioCache cache(dir.path());
            QVERIFY(cache.store("book1", key, "one", sentence, 1.0, 0.5));
            QVERIFY(cache.store("book1", key, "two", sentence, 1.0, 1.0));
            QCOMPARE(cache.count("book1", key), 2);
            QVERIFY(cache.size("book1") > 0);
        }
        // A record cut short, as when the app stopped while writing it.
        QFile pack(AudioCache(dir.path()).packPath("book1", key));
        QVERIFY(pack.open(QIODevice::Append));
        pack.write(QByteArray("OMAS\xff\x00\x00\x00", 8));
        pack.close();

        AudioCache cache(dir.path());
        QCOMPARE(cache.count("book1", key), 2);
        AudioCache::Entry entry;
        QVERIFY(cache.find("book1", key, "one", &entry));
        // Kept at full volume: the gain it was made at is taken out.
        QCOMPARE(entry.sentence.audio.frames(), qint64(4800));
        QVERIFY(!cache.find("book1", key, "three", &entry));
        QVERIFY(cache.store("book1", key, "three", sentence, 1.0, 1.0));
        QVERIFY(AudioCache(dir.path()).contains("book1", key, "three"));

        cache.remember("book1", "/books/one.epub");
        cache.forgetPath("/books/one.epub");
        QCOMPARE(cache.size("book1"), qint64(0));
        QVERIFY(!cache.contains("book1", key, "one"));
    }

    void cachedSynthesizerAsksTheVoiceOnlyForWhatIsNew() {
        QTemporaryDir dir;
        AudioCache cache(dir.path());
        auto *tone = new ToneSynthesizer;
        CachedSynthesizer synth(std::unique_ptr<Synthesizer>(tone), &cache);
        synth.setBook("book-fingerprint");
        SynthesisOptions options;
        options.voice = VoiceSettings::recommended(Engine::Kokoro);
        QHash<int, SpokenSentence> heard;
        int finished = 0;
        connect(&synth, &Synthesizer::sentenceReady, this, [&](int id, const SpokenSentence &s) { heard.insert(id, s); });
        connect(&synth, &Synthesizer::finished, this, [&] { ++finished; });
        const QList<Synthesizer::Line> lines{{0, "One two three."}, {1, "Four five."}, {2, "Six."}};

        QVERIFY(synth.start(options, lines));
        QTRY_COMPARE(finished, 1);
        QCOMPARE(tone->asked.size(), 3);
        QCOMPARE(heard.size(), 3);
        QCOMPARE(synth.hits(), 0);

        // Again, and one sentence more: the voice is asked only for the new one.
        heard.clear();
        tone->asked.clear();
        QVERIFY(synth.start(options, lines + QList<Synthesizer::Line>{{3, "Seven eight."}}));
        QTRY_COMPARE(finished, 2);
        QCOMPARE(tone->asked.size(), 1);
        QCOMPARE(tone->asked.first().text, QString("Seven eight."));
        QCOMPARE(heard.size(), 4);
        QCOMPARE(synth.hits(), 3);
        QCOMPARE(heard.value(0).audio.frames(), qint64(3 * Synthesizer::SampleRate / 10));
        QCOMPARE(heard.value(0).words.size(), 3);

        // Twice as fast: the kept audio is played faster, its words timed to match.
        options.voice.speed = 2.0;
        heard.clear();
        QVERIFY(synth.start(options, lines.mid(0, 1)));
        QTRY_COMPARE(finished, 3);
        QVERIFY(qAbs(heard.value(0).audio.frames() - 3 * Synthesizer::SampleRate / 20) < 300);
        QVERIFY(qAbs(heard.value(0).words.at(2).start - 0.1) < 1e-6);

        // Held, nothing more comes until it is let go.
        options.voice.speed = 1.0;
        heard.clear();
        QVERIFY(synth.start(options, lines));
        synth.setHeld(true);
        QTest::qWait(100);
        const int whileHeld = int(heard.size());
        QVERIFY(whileHeld < 3);
        synth.setHeld(false);
        QTRY_COMPARE(heard.size(), 3);
    }

    void narratorReplaysWhatItHeardWithoutTheVoice() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        const QString log = dir.filePath("koko.log");
        qputenv("FAKE_KOKO_LOG", log.toUtf8());
        AudioCache cache(dir.filePath("audio"));
        Narrator narrator;
        narrator.setAudioCache(&cache);
        // OMAREADER_REAL_KOKO and OMAREADER_REAL_MODELS run it with the real
        // voice, to check by hand; the suite uses the fake one.
        if (qEnvironmentVariableIsEmpty("OMAREADER_REAL_KOKO"))
            narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        else
            narrator.setOverrides(qEnvironmentVariable("OMAREADER_REAL_KOKO"), qEnvironmentVariable("OMAREADER_REAL_MODELS"));
        Book book;
        book.path = dir.filePath("book.epub");
        book.fingerprint = "0123456789abcdef";
        book.chapters = {{"One", {{"Hello there. Then she left.", 0}}}};
        book.segment();
        narrator.setBook(std::make_shared<Book>(book));
        narrator.play(0);
        const bool playing = narrator.state() != Narrator::Stopped;
        if (playing) {
            QTRY_COMPARE_WITH_TIMEOUT(cache.count(book.fingerprint, AudioCache::voiceKey(narrator.synthesisOptions().voice)), 2, 10000);
            narrator.stop();
            QFile::remove(log);
            // Played again, it all comes from what was kept: the voice never runs.
            narrator.play(0);
            QTRY_VERIFY(narrator.queuedFramesForTests() > 0);
            QTest::qWait(200);
            QVERIFY(!QFileInfo::exists(log));
            QVERIFY(narrator.keptAudio() > 0);
            narrator.stop();
            narrator.clearKeptAudio();
            QCOMPARE(narrator.keptAudio(), qint64(0));
        }
        qunsetenv("FAKE_KOKO_LOG");
        narrator.setOverrides({}, {});
        QSettings().remove("voice");
        if (!playing)
            QSKIP("There is no audio output to read aloud through.");
    }

    void settingsShowTheAudioKeptForTheBook() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        AudioCache cache(dir.filePath("audio"));
        app.narrator.setAudioCache(&cache);
        QVERIFY(app.show({1100, 1900}));
        QVERIFY(app.reader.addText("Kept", "Some text to read."));
        QTRY_VERIFY(app.reader.hasBook());
        QObject *panel = app.window->findChild<QObject *>("settingsPanel");
        QVERIFY(panel);
        QMetaObject::invokeMethod(panel, "open");
        QTRY_VERIFY(panel->property("opened").toBool());
        // Nothing kept yet: nothing to say.
        QCOMPARE(app.items("keptAudioRow").size(), 0);

        SpokenSentence sentence;
        sentence.audio.sampleRate = Synthesizer::SampleRate;
        sentence.audio.samples = QByteArray(48000 * qsizetype(sizeof(float)), '\0');
        const BookPtr book = app.reader.book();
        const QString voice = AudioCache::voiceKey(app.narrator.synthesisOptions().voice);
        QVERIFY(cache.store(book->fingerprint, voice, "line", sentence, 1.0, 1.0));
        app.narrator.setBook(book); // as the narrator hears of a new sentence
        QTRY_COMPARE(app.items("keptAudioRow").size(), 1);
        QQuickItem *label = app.items("keptAudioLabel").first();
        QVERIFY(label->property("text").toString().contains("MB"));
        const QImage shot = app.grab("settings-kept-audio");
        QVERIFY(brightPixels(shot, app.area(shot, label), 90) > 20);

        QQuickItem *clear = app.items("clearKeptAudio").first();
        QTest::mouseClick(app.window, Qt::LeftButton, {}, clear->mapToScene(QPointF(clear->width() / 2, clear->height() / 2)).toPoint());
        QTRY_COMPARE(app.items("keptAudioRow").size(), 0);
        QCOMPARE(cache.size(book->fingerprint), qint64(0));
        QSettings().remove("voice");
    }

    // The pre-processing server and this computer's side of it.

    void httpServerKeepsToPrivateAddresses() {
        for (const char *address : {"127.0.0.1", "10.1.2.3", "172.16.0.9", "172.31.255.1", "192.168.1.20", "100.64.0.1",
                                    "100.127.255.254", "::1", "fd7a:115c:a1e0::1", "fe80::1", "::ffff:192.168.1.2"})
            QVERIFY2(HttpServer::isPrivate(QHostAddress(address)), address);
        for (const char *address : {"8.8.8.8", "172.32.0.1", "100.128.0.1", "192.169.0.1", "2001:4860::8888", "::ffff:8.8.8.8"})
            QVERIFY2(!HttpServer::isPrivate(QHostAddress(address)), address);
        const QString unit = PreprocessServer::unit("/usr/bin/omareader", true, 7373);
        QVERIFY(unit.contains("ExecStart=\"/usr/bin/omareader\" serve --port 7373 --lan"));
        QVERIFY(unit.contains("Nice=10"));
    }

    void preprocessServerPairsOnlyWithItsCode() {
        QSettings().remove("server");
        QTemporaryDir dir;
        PreprocessServer host(dir.filePath("server"));
        QVERIFY(host.start(0, false));
        const QString address = "127.0.0.1:" + QString::number(host.port());
        MemoryTokenStore tokens;
        AudioCache cache(dir.filePath("audio"));
        RemoteServer client(&cache, &tokens, dir.filePath("client"));
        QVERIFY(!client.paired());

        // No code waiting: refused.
        client.pair(address, "AAAA-BBBB-CCCC");
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.paired());
        QVERIFY(!client.error().isEmpty());

        // A wrong code a few times uses the real one up.
        const QString code = host.newPairingCode();
        QCOMPARE(code.size(), 14);
        for (int i = 0; i < 5; ++i) {
            client.pair(address, "WRONG-CODE-" + QString::number(i));
            QTRY_VERIFY(!client.busy());
        }
        client.pair(address, code);
        QTRY_VERIFY(!client.busy());
        QVERIFY(!client.paired());

        // A fresh one works once, typed in lower case without dashes.
        const QString fresh = host.newPairingCode();
        client.pair(address, fresh.toLower().remove('-'));
        QTRY_VERIFY(!client.busy());
        QVERIFY2(client.paired(), qPrintable(client.error()));
        QCOMPARE(client.address(), "http://" + address);
        QCOMPARE(host.devices().size(), 1);
        // The server keeps a hash of the token, never the token.
        const QString token = tokens.read("server:" + host.id());
        QVERIFY(token.size() > 30);
        QFile state(dir.filePath("server/server.json"));
        QVERIFY(state.open(QIODevice::ReadOnly));
        QVERIFY(!state.readAll().contains(token.toLatin1()));
        RemoteServer again(&cache, &tokens, dir.filePath("client2"));
        again.pair(address, fresh);
        QTRY_VERIFY(!again.busy());
        QCOMPARE(host.devices().size(), 1);

        // Without the token, or once revoked, nothing is answered.
        QNetworkAccessManager network;
        auto status = [&](const QByteArray &authorization) {
            QNetworkRequest r(QUrl("http://" + address + "/jobs/x"));
            if (!authorization.isEmpty())
                r.setRawHeader("Authorization", authorization);
            QNetworkReply *reply = network.get(r);
            QSignalSpy done(reply, &QNetworkReply::finished);
            done.wait(5000);
            reply->deleteLater();
            return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        };
        QCOMPARE(status({}), 401);
        QCOMPARE(status("Bearer " + token.toLatin1()), 404);
        QVERIFY(host.revoke(host.devices().first().toObject().value("name").toString()));
        QCOMPARE(status("Bearer " + token.toLatin1()), 401);
        QSettings().remove("server");
    }

    void preprocessServerReadsABookAheadForTheReader() {
        QSettings().remove("server");
        QSettings().remove("voice");
        QTemporaryDir dir;
        PreprocessServer host(dir.filePath("server"));
        host.setOverrides(fakeKoko(dir).binary, dir.path());
        host.setRunLength(2);
        QVERIFY(host.start(0, false));
        MemoryTokenStore tokens;
        AudioCache cache(dir.filePath("audio"));
        RemoteServer client(&cache, &tokens, dir.filePath("client"));
        client.pair("127.0.0.1:" + QString::number(host.port()), host.newPairingCode());
        QTRY_VERIFY(client.paired());

        const QString path = dir.filePath("book.epub");
        Fixtures::writeEpub(path, {});
        QString error;
        auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        book->fingerprint = Annotations::fingerprint(path);
        client.preprocess(path);
        QCOMPARE(client.progress(path).value("state").toString(), QString("sending"));
        // Kokoro reads it; Qwen3-TTS isn't set up here, and says so.
        QTRY_COMPARE_WITH_TIMEOUT(client.progress(path).value("state").toString(), QString("done"), 20000);
        const QVariantList engines = client.progress(path).value("engines").toList();
        QCOMPARE(engines.size(), 2);
        QCOMPARE(engines.at(0).toMap().value("engine").toString(), QString("kokoro"));
        QCOMPARE(engines.at(0).toMap().value("percent").toInt(), 100);
        QCOMPARE(engines.at(1).toMap().value("state").toString(), QString("unavailable"));
        QVERIFY(client.progress(path).value("text").toString().contains("100%"));

        // Nothing is downloaded for a book not started; opening it starts it.
        const QString voice = AudioCache::voiceKey(VoiceSettings::recommended(Engine::Kokoro));
        QCOMPARE(cache.count(book->fingerprint, voice), 0);
        client.bookOpened(book);
        int speakable = 0;
        for (const Sentence &s : book->sentences)
            speakable += s.speakable() ? 1 : 0;
        QTRY_VERIFY_WITH_TIMEOUT(cache.count(book->fingerprint, voice) >= speakable - 1, 10000);
        QVERIFY(QFileInfo(cache.serverPackPath(book->fingerprint, voice)).size() > 0);

        // The reader then plays it from what came, the voice never running.
        const QString log = dir.filePath("koko.log");
        qputenv("FAKE_KOKO_LOG", log.toUtf8());
        Narrator narrator;
        narrator.setAudioCache(&cache);
        narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        narrator.setBook(book);
        narrator.play(0);
        const bool playing = narrator.state() != Narrator::Stopped;
        if (playing) {
            QTRY_VERIFY(narrator.queuedFramesForTests() > 0);
            QTest::qWait(300);
            QVERIFY(!QFileInfo::exists(log));
            narrator.stop();
        }
        qunsetenv("FAKE_KOKO_LOG");
        narrator.setOverrides({}, {});

        // Sent again, the server has the book and all its audio already.
        const int before = int(host.findChildren<QObject *>().size());
        Q_UNUSED(before);
        client.preprocess(path);
        QTRY_COMPARE_WITH_TIMEOUT(client.progress(path).value("state").toString(), QString("done"), 20000);
        QSettings().remove("server");
        QSettings().remove("voice");
    }

    void preprocessServerRefusesABookThatIsntWhatItSays() {
        QSettings().remove("server");
        QTemporaryDir dir;
        PreprocessServer host(dir.filePath("server"));
        QVERIFY(host.start(0, false));
        MemoryTokenStore tokens;
        AudioCache cache(dir.filePath("audio"));
        RemoteServer client(&cache, &tokens, dir.filePath("client"));
        client.pair("127.0.0.1:" + QString::number(host.port()), host.newPairingCode());
        QTRY_VERIFY(client.paired());
        const QString token = tokens.read("server:" + host.id());
        QNetworkAccessManager network;
        QNetworkRequest r(QUrl("http://127.0.0.1:" + QString::number(host.port()) + "/books/0123456789abcdef0123456789abcdef?format=epub"));
        r.setRawHeader("Authorization", "Bearer " + token.toLatin1());
        QNetworkReply *reply = network.put(r, QByteArray("not the book it says"));
        QSignalSpy done(reply, &QNetworkReply::finished);
        QVERIFY(done.wait(5000));
        QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 400);
        reply->deleteLater();
        // Nor is a path that climbs out of the server's folders answered.
        QNetworkRequest climb(QUrl("http://127.0.0.1:" + QString::number(host.port()) + "/audio/..%2F..%2Fserver/x"));
        climb.setRawHeader("Authorization", "Bearer " + token.toLatin1());
        QNetworkReply *climbing = network.get(climb);
        QSignalSpy climbed(climbing, &QNetworkReply::finished);
        QVERIFY(climbed.wait(5000));
        QCOMPARE(climbing->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 404);
        climbing->deleteLater();
        QSettings().remove("server");
    }

    void preprocessServerTakesWebPagesAndMakesEachBookOnce() {
        QSettings().remove("server");
        QSettings().remove("voice");
        QTemporaryDir dir;
        // A voice that takes a while, so the book is still being made
        // while the reader asks again.
        const QString slow = dir.filePath("slow-koko");
        write(slow, "#!/bin/sh\nsleep 0.4\nexec '" + fakeKoko(dir).binary.toUtf8() + "' \"$@\"\n");
        QFile::setPermissions(slow, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        PreprocessServer host(dir.filePath("server"));
        host.setOverrides(slow, dir.path());
        host.setRunLength(1);
        QVERIFY(host.start(0, false));
        AppWindow app(dir.path());
        app.server.setEngines({"kokoro"});
        QVERIFY(app.show());
        app.server.pair("127.0.0.1:" + QString::number(host.port()), host.newPairingCode());
        QTRY_VERIFY(app.server.paired());

        // A web page is kept as JSON, and the server reads it like any book.
        const QString path = dir.filePath("page.json");
        write(path, BookLoader::pastedText("A page", "One sentence here. Two sentences here.\n\nThree. Four. Five. Six.",
                                          QDateTime::currentDateTimeUtc(), "https://example.com/a-page"));
        app.reader.open(path);
        QTRY_VERIFY(app.reader.hasBook());
        QTRY_COMPARE(app.items("serverButton").size(), 1);
        QQuickItem *button = app.items("serverButton").first();
        const QPoint centre = button->mapToScene(QPointF(button->width() / 2, button->height() / 2)).toPoint();
        QTest::mouseClick(app.window, Qt::LeftButton, {}, centre);
        QTest::mouseClick(app.window, Qt::LeftButton, {}, centre);
        QTRY_COMPARE(app.server.progress(path).value("state").toString(), QString("working"));
        QCOMPARE(app.server.error(), QString());

        // Pressed again while the server is at it, nothing more is queued.
        QTest::mouseClick(app.window, Qt::LeftButton, {}, centre);
        QCOMPARE(app.server.progress(path).value("state").toString(), QString("working"));
        const QDir jobs(dir.filePath("server/jobs"), "*.json");
        QCOMPARE(jobs.entryList().size(), 1);
        // Another reader asking for the same book gets the same job back.
        const QString token = app.tokens.read("server:" + host.id());
        QFile book(path);
        QVERIFY(book.open(QIODevice::ReadOnly));
        const QString fingerprint = QString::fromLatin1(
            QCryptographicHash::hash(book.readAll(), QCryptographicHash::Sha256).toHex().left(32));
        QNetworkAccessManager network;
        QNetworkRequest r(QUrl("http://127.0.0.1:" + QString::number(host.port()) + "/jobs"));
        r.setRawHeader("Authorization", "Bearer " + token.toLatin1());
        r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        QNetworkReply *reply = network.post(r, QJsonDocument(QJsonObject{{"id", "another"}, {"book", fingerprint}, {"format", "json"}}).toJson());
        QSignalSpy answered(reply, &QNetworkReply::finished);
        QVERIFY(answered.wait(5000));
        QCOMPARE(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 200);
        QCOMPARE(QJsonDocument::fromJson(reply->readAll()).object().value("id").toString(), QFileInfo(jobs.entryList().first()).baseName());
        reply->deleteLater();
        QCOMPARE(QDir(dir.filePath("server/jobs"), "*.json").entryList().size(), 1);

        // At work, the button shows how far it has got, in the accent.
        QTRY_VERIFY(app.server.progress(path).value("percent").toString().endsWith("%"));
        QQuickItem *percent = app.items("serverButtonPercent").first();
        QTRY_VERIFY(percent->isVisible());
        const QImage shot = app.grab("reader-server-percent");
        QVERIFY(brightPixels(shot, app.area(shot, button), 90) > 10);

        QTRY_COMPARE_WITH_TIMEOUT(app.server.progress(path).value("state").toString(), QString("done"), 30000);
        QVERIFY(app.server.progress(path).value("text").toString().contains("Kokoro 100%"));
        QTRY_VERIFY(!percent->isVisible());
        app.server.unpair();
        QSettings().remove("server");
        QSettings().remove("voice");
    }

    // Web pages read aloud in the browser: `omareader serve --web`.

    void webReaderAnswersThisComputerOnly() {
        WebReader web;
        QVERIFY(web.start(0));
        const quint16 port = web.port();
        QCOMPARE(web.origin(), "http://127.0.0.1:" + QString::number(port));

        // Nothing listens on any other address of this computer.
        QList<QHostAddress> others{QHostAddress("127.0.0.2"), QHostAddress(QHostAddress::LocalHostIPv6)};
        for (const QHostAddress &a : QNetworkInterface::allAddresses())
            if (!a.isLoopback())
                others.append(a);
        for (const QHostAddress &address : std::as_const(others)) {
            QTcpSocket socket;
            socket.connectToHost(address, port);
            QVERIFY2(!socket.waitForConnected(300), qPrintable(address.toString()));
        }

        // A site's own name pointed at this computer isn't omareader.
        const QByteArray at = ":" + QByteArray::number(port);
        for (const QByteArray &host : {"evil.example" + at, "localhost" + at, QByteArray("127.0.0.1"), "127.0.0.1.evil.example" + at,
                                       QByteArray()})
            for (const QByteArray path : {"/", "/player", "/player.js", "/sessions"}) {
                const RawAnswer answer = askRaw(port, "GET", path, {{"Host", host}});
                QVERIFY2(answer.status == 403, host + path);
                QVERIFY(!answer.body.contains("data-token"));
            }

        // Its pages can't be put inside another, run nothing of anyone
        // else's, and are readable by no other site.
        for (const QByteArray path : {"/", "/player", "/player.js", "/install.js", "/style.css", "/nothing"}) {
            const RawAnswer answer = askRaw(port, "GET", path, {{"Origin", "https://evil.example"}});
            QCOMPARE(answer.status, path == "/nothing" ? 404 : 200);
            QVERIFY(answer.head.contains("frame-ancestors 'none'"));
            QVERIFY(answer.head.contains("default-src 'none'; script-src 'self'"));
            QVERIFY(answer.head.contains("x-frame-options: deny"));
            QVERIFY(answer.head.contains("cross-origin-resource-policy: same-origin"));
            QVERIFY(!answer.head.contains("access-control-"));
        }
        QCOMPARE(askRaw(port, "GET", "/player", {{"Sec-Fetch-Dest", "iframe"}}).status, 403);
        QCOMPARE(askRaw(port, "GET", "/player", {{"Sec-Fetch-Dest", "document"}, {"Sec-Fetch-Site", "cross-site"}}).status, 200);
        QCOMPARE(askRaw(port, "GET", "/player.js", {{"Sec-Fetch-Site", "cross-site"}}).status, 403);

        // Asked for the network too, or to run on its own, it doesn't start.
        // With a stand-in for systemctl and a config folder of its own, so
        // that even if it did, it wouldn't be on the real desktop.
        QTemporaryDir dir;
        write(dir.filePath("systemctl"), "#!/bin/sh\ntouch '" + dir.filePath("called").toUtf8() + "'\n");
        QFile::setPermissions(dir.filePath("systemctl"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        const PathPrefix path(dir.path());
        const QByteArray config = qgetenv("XDG_CONFIG_HOME");
        const bool hadConfig = qEnvironmentVariableIsSet("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", dir.filePath("config").toUtf8());
        const auto restore = qScopeGuard([&] {
            if (hadConfig)
                qputenv("XDG_CONFIG_HOME", config);
            else
                qunsetenv("XDG_CONFIG_HOME");
        });
        QCOMPARE(Cli::run({"omareader", "serve", "--web", "--lan"}), 1);
        QCOMPARE(Cli::run({"omareader", "serve", "--web", "--install"}), 1);
        QCOMPARE(Cli::run({"omareader", "serve", "--web", "--uninstall"}), 1);
        QVERIFY(!QFileInfo::exists(dir.filePath("called")));
        QVERIFY(!QFileInfo::exists(dir.filePath("config")));
    }

    void webReaderTakesTextOnlyFromItsOwnPlayer() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        WebReader web;
        web.setOverrides(fakeKoko(dir).binary, dir.path());
        QVERIFY(web.start(0));
        const quint16 port = web.port();
        const QByteArray own = web.origin().toLatin1();
        const FakePlayer player(port);
        QVERIFY(player.token().size() > 40);
        const QByteArray bearer = "Bearer " + player.token();
        const QByteArray body = QJsonDocument(FakePlayer::text({"Read this aloud."})).toJson();
        WebReader another;
        QVERIFY(another.start(0));

        const QList<QList<QPair<QByteArray, QByteArray>>> refused{
            {},
            {{"Origin", own}},
            {{"Origin", own}, {"Authorization", "Bearer "}},
            {{"Origin", own}, {"Authorization", "Bearer made.up"}},
            {{"Origin", own}, {"Authorization", bearer + "x"}},
            {{"Origin", own}, {"Authorization", "Bearer x" + player.token()}},
            // One of another run of omareader's.
            {{"Origin", own}, {"Authorization", "Bearer " + FakePlayer(another.port()).token()}},
            // The right token, but not from the player's own page.
            {{"Authorization", bearer}},
            {{"Origin", "null"}, {"Authorization", bearer}},
            {{"Origin", "https://evil.example"}, {"Authorization", bearer}},
            {{"Origin", own}, {"Authorization", bearer}, {"Sec-Fetch-Site", "cross-site"}},
            {{"Origin", own}, {"Authorization", bearer}, {"Sec-Fetch-Site", "same-site"}},
        };
        for (const auto &headers : refused)
            QCOMPARE(askRaw(port, "POST", "/sessions", headers, body).status, 401);
        // A browser asking leave for another site to send the token gets none.
        const RawAnswer preflight = askRaw(port, "OPTIONS", "/sessions",
                                           {{"Origin", "https://evil.example"}, {"Access-Control-Request-Headers", "authorization"}});
        QCOMPARE(preflight.status, 401);
        QVERIFY(!preflight.head.contains("access-control-"));
        QCOMPARE(web.sessionCount(), 0);

        const RawAnswer opened = player.ask("POST", "/sessions", FakePlayer::text({"Read this aloud."}));
        QCOMPARE(opened.status, 201);
        QCOMPARE(web.sessionCount(), 1);
        const QByteArray session = "/sessions/" + opened.json().value("session").toString().toLatin1();
        QCOMPARE(player.ask("GET", session).status, 200);
        // Another player can neither hear it nor end it.
        const FakePlayer stranger(port);
        QVERIFY(stranger.token() != player.token());
        QCOMPARE(stranger.ask("GET", session).status, 404);
        QCOMPARE(stranger.ask("GET", session + "/sentences/0").status, 404);
        QCOMPARE(stranger.ask("DELETE", session).status, 404);
        QCOMPARE(askRaw(port, "GET", session + "/sentences/0").status, 401);
        QCOMPARE(web.sessionCount(), 1);

        // None of the pre-processing server is here, nor is this there.
        for (const QByteArray path : {"/.well-known/omareader", "/jobs/x", "/books/x", "/audio/a/b", "/admin/devices"})
            QCOMPARE(player.ask("GET", path).status, 404);
        for (const QByteArray path : {"/pair", "/jobs", "/speak", "/admin/pairing"})
            QCOMPARE(player.ask("POST", path, {{"code", "x"}}).status, 405);
        PreprocessServer host(dir.filePath("server"));
        QVERIFY(host.start(0, false));
        for (const QByteArray path : {"/", "/player", "/sessions", "/jobs/x"})
            QCOMPARE(askRaw(host.port(), "GET", path, {{"Authorization", bearer}}).status, 401);
    }

    void webReaderSpeaksATextWithItsWordsPlaced() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        WebReader web;
        web.setOverrides(fakeKoko(dir).binary, dir.path());
        QVERIFY(web.start(0));
        const FakePlayer player(web.port());
        auto kept = [] {
            QStringList files;
            QDirIterator it(qEnvironmentVariable("XDG_DATA_HOME"), QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QFileInfo file(it.next());
                files << file.filePath() + " " + QString::number(file.size());
            }
            files.sort();
            return files;
        };
        const QStringList before = kept();
        const QStringList paragraphs{"It rained,[3] all of  Tuesday. “Come in,” she said.", "https://example.com/a", "FAIL",
                                     "Naïve café 😀 owners don't mind."};
        const RawAnswer opened = player.ask("POST", "/sessions", FakePlayer::text(paragraphs));
        QCOMPARE(opened.status, 201);
        QVERIFY(!opened.json().value("voice").toString().isEmpty());

        // Every word is where the page has it, however odd what is around it.
        const QJsonArray sentences = opened.json().value("sentences").toArray();
        QStringList words;
        for (const QJsonValue &v : sentences)
            for (const QJsonValue &w : v.toArray().at(3).toArray())
                words << paragraphs.at(v.toArray().at(0).toInt()).mid(w.toArray().at(0).toInt(), w.toArray().at(1).toInt());
        QCOMPARE(words, QStringList({"It", "rained", "all", "of", "Tuesday", "Come", "in", "she", "said", "FAIL", "Naïve", "café",
                                     "owners", "don't", "mind"}));

        const QByteArray session = "/sessions/" + opened.json().value("session").toString().toLatin1();
        for (int i = 0; i < sentences.size(); ++i) {
            const RawAnswer answer = player.ask("GET", session + "/sentences/" + QByteArray::number(i));
            QCOMPARE(answer.status, 200);
            const int count = int(sentences.at(i).toArray().at(3).toArray().size());
            // An address is not read aloud, and a sentence the voice can't
            // say is passed over.
            const QString text = paragraphs.at(sentences.at(i).toArray().at(0).toInt());
            if (count == 0 || text == "FAIL") {
                QVERIFY(answer.json().value("skipped").toBool());
                continue;
            }
            QCOMPARE(answer.json().value("rate").toInt(), 24000);
            const QByteArray audio = QByteArray::fromBase64(answer.json().value("audio").toString().toLatin1());
            QCOMPARE(audio.size(), 3 * 2);
            QVERIFY(qAbs(qFromLittleEndian<qint16>(audio.constData()) - int(0.1 * 32767)) < 4);
            const QJsonArray timings = answer.json().value("words").toArray();
            QCOMPARE(int(timings.size()), count);
            for (int w = 1; w < count; ++w)
                QVERIFY(timings.at(w).toArray().at(0).toDouble() >= timings.at(w - 1).toArray().at(0).toDouble());
            // Paragraphs end with a pause, as in the window.
            if (i + 1 == sentences.size() || sentences.at(i + 1).toArray().at(0) != sentences.at(i).toArray().at(0))
                QVERIFY(answer.json().value("pause").toDouble() > 0);
        }
        QCOMPARE(player.ask("GET", session + "/sentences/" + QByteArray::number(sentences.size())).status, 404);
        QCOMPARE(player.ask("GET", session + "/sentences/-1").status, 404);
        QCOMPARE(player.ask("GET", session + "/sentences/x").status, 404);

        // Nothing of it is kept: not in the audio cache, the library or the
        // server's folder.
        QCOMPARE(kept(), before);

        // A new text from the same player takes the old one's place.
        const RawAnswer again = player.ask("POST", "/sessions", FakePlayer::text({"Something else."}));
        QCOMPARE(again.status, 201);
        QCOMPARE(web.sessionCount(), 1);
        QCOMPARE(player.ask("GET", session).status, 404);
        QCOMPARE(player.ask("DELETE", "/sessions/" + again.json().value("session").toString().toLatin1()).status, 200);
        QCOMPARE(web.sessionCount(), 0);
        // A window that went without a word is noticed.
        web.setSessionTimeout(100);
        QCOMPARE(player.ask("POST", "/sessions", FakePlayer::text({"Something else."})).status, 201);
        QTRY_COMPARE(web.sessionCount(), 0);
    }

    void webReaderFollowsJumpsThroughALongText() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        WebReader web;
        web.setOverrides(fakeKoko(dir).binary, dir.path());
        QVERIFY(web.start(0));
        const FakePlayer player(web.port());
        // Longer than one run of the voice.
        QStringList paragraphs;
        for (int i = 0; i < 150; ++i)
            paragraphs << QString("Sentence number %1.").arg(i);
        const RawAnswer opened = player.ask("POST", "/sessions", FakePlayer::text(paragraphs));
        QCOMPARE(opened.status, 201);
        const QByteArray sentences = "/sessions/" + opened.json().value("session").toString().toLatin1() + "/sentences/";
        QList<int> order;
        for (int i = 0; i < 70; ++i)
            order << i;
        order << 149 << 3 << 4 << 2 << 90 << 89 << 0;
        for (const int i : std::as_const(order)) {
            const RawAnswer answer = player.ask("GET", sentences + QByteArray::number(i));
            QCOMPARE(answer.status, 200);
            QVERIFY(!answer.json().value("audio").toString().isEmpty());
        }

        // A voice that stops says why, and can be asked again.
        const RawAnswer broken = player.ask("POST", "/sessions", FakePlayer::text({"CRASH"}));
        const QByteArray crash = "/sessions/" + broken.json().value("session").toString().toLatin1() + "/sentences/0";
        for (int i = 0; i < 2; ++i) {
            const RawAnswer answer = player.ask("GET", crash);
            QCOMPARE(answer.status, 500);
            QVERIFY(answer.json().value("error").toString().contains("Kokoros"));
        }
    }

    void webReaderReadsInThePagesLanguage() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        WebReader web;
        web.setOverrides(fakeKoko(dir).binary, dir.path());
        QVERIFY(web.start(0));
        const FakePlayer player(web.port());
        const QString log = dir.filePath("koko.log");
        qputenv("FAKE_KOKO_LOG", log.toUtf8());
        const RawAnswer opened = player.ask("POST", "/sessions", FakePlayer::text({"Bom dia a todos."}, "pt-BR"));
        const QByteArray session = "/sessions/" + opened.json().value("session").toString().toLatin1();
        QCOMPARE(player.ask("GET", session + "/sentences/0").status, 200);
        qunsetenv("FAKE_KOKO_LOG");
        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray arguments = file.readAll();
        QVERIFY2(arguments.contains("--lan pt-br"), arguments);
        // The voice the user chose is theirs still.
        QVERIFY(!QSettings().contains("voice/kokoro/voice"));
        QCOMPARE(VoiceSettings::loadSelected().voice, VoiceSettings::recommended(Engine::Kokoro).voice);
    }

    void webReaderRefusesWhatItCantRead() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        WebReader web;
        QVERIFY(web.start(0));
        const FakePlayer player(web.port());
        // No voice set up: it says so, and nothing is downloaded.
        const RawAnswer voiceless = player.ask("POST", "/sessions", FakePlayer::text({"Hello."}));
        QCOMPARE(voiceless.status, 409);
        QVERIFY(!voiceless.json().value("error").toString().isEmpty());
        web.setOverrides(fakeKoko(dir).binary, dir.path());

        QCOMPARE(player.ask("POST", "/sessions", {{"title", "Nothing"}}).status, 400);
        QCOMPARE(player.ask("POST", "/sessions", FakePlayer::text({"***", "https://example.com/only"})).status, 400);
        QCOMPARE(player.ask("POST", "/sessions", FakePlayer::text({QString(WebReader::MaxCharacters + 1, 'a')})).status, 413);
        QCOMPARE(player.ask("POST", "/sessions", FakePlayer::text(QStringList(WebReader::MaxParagraphs + 1, "a"))).status, 413);
        QCOMPARE(web.sessionCount(), 0);
        for (int i = 0; i < WebReader::MaxSessions; ++i)
            QCOMPARE(FakePlayer(web.port()).ask("POST", "/sessions", FakePlayer::text({"Hello."})).status, 201);
        QCOMPARE(player.ask("POST", "/sessions", FakePlayer::text({"Hello."})).status, 429);
        QCOMPARE(web.sessionCount(), WebReader::MaxSessions);
    }

    void webReaderPagesAndBookmarkAreWhole() {
        WebReader web;
        QVERIFY(web.start(0));
        const QString bookmark = web.bookmarklet();
        QVERIFY(bookmark.startsWith("javascript:"));
        // Firefox keeps bookmarks of up to 65536 characters.
        QVERIFY2(bookmark.size() < 60000, qPrintable(QString::number(bookmark.size())));
        static const QRegularExpression encoded("^javascript:[A-Za-z0-9%._~-]+$");
        QVERIFY(encoded.match(bookmark).hasMatch());
        const QString script = QUrl::fromPercentEncoding(bookmark.mid(11).toLatin1());
        QVERIFY(script.contains("const ORIGIN = \"" + web.origin() + "\";"));
        QVERIFY(!script.contains("__ORIGIN__") && !script.contains("__STRINGS__"));
        // It runs inside websites, so it holds nothing to authorise with
        // and never asks the server for anything itself.
        for (const char *never : {"data-token", "Bearer", "fetch(", "XMLHttpRequest", "innerHTML", "eval("})
            QVERIFY2(!script.contains(never), never);
        // Its text and its orders go to omareader's address only.
        QCOMPARE(script.count("postMessage("), 1);
        QVERIFY(script.contains("message), ORIGIN)"));

        QStringList scripts{script};
        for (const QByteArray path : {"/install.js", "/player.js"})
            scripts << QString::fromUtf8(askRaw(web.port(), "GET", path).body);
        QJSEngine engine;
        for (const QString &source : std::as_const(scripts)) {
            const QJSValue parsed = engine.evaluate("(function () {\n" + source + "\n})");
            QVERIFY2(!parsed.isError(), qPrintable(parsed.toString() + " at line " + parsed.property("lineNumber").toString()));
        }
        QVERIFY(engine.evaluate("(function () { const = 1; })").isError());

        for (const QByteArray path : {"/", "/player"}) {
            const QString page = QString::fromUtf8(askRaw(web.port(), "GET", path).body);
            QVERIFY(page.contains("omareader"));
            QVERIFY2(!page.contains("{{"), qPrintable(page.mid(page.indexOf("{{"), 60)));
            // The content policy would stop a script or a style of the
            // page's own.
            static const QRegularExpression inlined("<script(?![^>]*\\ssrc=)|<style|\\sstyle=|\\son[a-z]+=");
            QVERIFY(!inlined.match(page).hasMatch());
        }
        // Each window gets a token of its own.
        QVERIFY(FakePlayer(web.port()).token() != FakePlayer(web.port()).token());
    }

    void webPlayerIgnoresThePageAfterStop() {
        // Run the real message listener with a stand-in for the two windows.
        // Once stopped, only a click in the player may start a new session.
        QFile script(":/web/player.js");
        QVERIFY(script.open(QIODevice::ReadOnly));
        QJSEngine engine;
        const QJSValue result = engine.evaluate(
            "(function () {\n"
            "let listener, toggles = 0;\n"
            "const noop = () => {};\n"
            "const element = {addEventListener: noop, dataset: {strings: '{}'}};\n"
            "const document = {body: element, getElementById: () => element, addEventListener: noop};\n"
            "const window = {opener: {postMessage: noop}, addEventListener(name, handler) {\n"
            "  if (name === 'message') listener = handler;\n"
            "}};\n"
            "function BroadcastChannel() {}\n"
            "const setTimeout = noop, setInterval = noop;\n"
            + QString::fromUtf8(script.readAll()) +
            "\ntoggle = () => { ++toggles; };\n"
            "page = 'https://example.org';\n"
            "const event = {source: window.opener, origin: page, data: {omareader: PROTOCOL, type: 'toggle'}};\n"
            "listener(event);\n"
            "agreed = true; state = 'playing'; listener(event);\n"
            "state = 'stopped'; listener(event);\n"
            "return toggles; })()");
        QVERIFY2(!result.isError(), qPrintable(result.toString()));
        QCOMPARE(result.toInt(), 1);
    }

    void everyWebReaderStringHasAPortugueseTranslation() {
        QFile file(QString(OMAREADER_SOURCE) + "/src/i18n/pt-BR.json");
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject catalog = QJsonDocument::fromJson(file.readAll()).object();
        QFile source(QString(OMAREADER_SOURCE) + "/src/webreader.cpp");
        QVERIFY(source.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(source.readAll());
        // Long ones are written in several pieces, one after another.
        static const QRegularExpression call("\\btr\\(\\s*((?:\"(?:[^\"\\\\]|\\\\.)*\"\\s*)+)\\)");
        static const QRegularExpression piece("\"((?:[^\"\\\\]|\\\\.)*)\"");
        QVERIFY(call.isValid() && piece.isValid());
        int found = 0;
        for (auto it = call.globalMatch(text); it.hasNext(); ++found) {
            QString key;
            for (auto p = piece.globalMatch(it.next().captured(1)); p.hasNext();)
                key += p.next().captured(1);
            QVERIFY2(catalog.contains(key), qPrintable("no pt-BR entry for: " + key));
        }
        QCOMPARE(found, int(text.count(QRegularExpression("\\btr\\("))));
        QVERIFY(found > 40);

        // And the pages come out in it.
        QTemporaryDir dir;
        write(dir.filePath("language"), "pt-BR\n");
        const QLocale before;
        Translator translator(dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        WebReader web;
        QVERIFY(web.start(0));
        const QString page = QString::fromUtf8(askRaw(web.port(), "GET", "/").body);
        const QString bookmark = QUrl::fromPercentEncoding(web.bookmarklet().toLatin1());
        QCoreApplication::removeTranslator(&translator);
        QLocale::setDefault(before);
        QVERIFY(page.contains("lang=\"pt-BR\""));
        QVERIFY(page.contains("Ler com o omareader"));
        QVERIFY(bookmark.contains("Pausar"));
    }

    void serverPercentShowsTenthsWhileSmall() {
        const QLocale before;
        QLocale::setDefault(QLocale::c());
        auto restore = qScopeGuard([&] { QLocale::setDefault(before); });
        QCOMPARE(RemoteServer::percentText(0, 0), QString("0%"));
        QCOMPARE(RemoteServer::percentText(0, 10352), QString("0%"));
        QCOMPARE(RemoteServer::percentText(84, 10352), QString("0.8%"));
        QCOMPARE(RemoteServer::percentText(999, 10000), QString("9.9%"));
        QCOMPARE(RemoteServer::percentText(3700, 10000), QString("37%"));
        QCOMPARE(RemoteServer::percentText(10, 10), QString("100%"));
        // Written the way the reader's language writes numbers.
        QLocale::setDefault(QLocale("pt_BR"));
        QCOMPARE(RemoteServer::percentText(84, 10352), QString("0,8%"));
    }

    void serverDialogPairsAndTheLibraryShowsProgress() {
        QSettings().remove("server");
        QSettings().remove("voice");
        QTemporaryDir dir;
        PreprocessServer host(dir.filePath("server"));
        host.setOverrides(fakeKoko(dir).binary, dir.path());
        QVERIFY(host.start(0, false));
        AppWindow app(dir.path());
        app.server.setEngines({"kokoro"});
        QVERIFY(app.show());
        const QString path = dir.filePath("book.epub");
        Fixtures::writeEpub(path, {});
        app.reader.open(path);
        QTRY_VERIFY(app.reader.hasBook());
        app.reader.closeBook();
        QTRY_COMPARE(app.items("libraryStatsButton").size(), 1);

        // P on a book with no server paired asks to pair one.
        QTest::keyClick(app.window, Qt::Key_P);
        QObject *dialog = app.window->findChild<QObject *>("serverDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QTRY_COMPARE(app.items("serverAddress").size(), 1);
        app.items("serverAddress").first()->setProperty("text", "127.0.0.1:" + QString::number(host.port()));
        app.items("serverCode").first()->setProperty("text", host.newPairingCode());
        // Filled in, the accent button lights up to pair.
        QImage shot = app.grab("server-dialog");
        QVERIFY(brightPixels(shot, app.area(shot, app.items("serverPairButton").first())) > 50);
        QQuickItem *pairButton = app.items("serverPairButton").first();
        QTest::mouseClick(app.window, Qt::LeftButton, {}, pairButton->mapToScene(QPointF(pairButton->width() / 2, pairButton->height() / 2)).toPoint());
        QTRY_COMPARE(app.items("serverPairedLabel").size(), 1);
        QCOMPARE(app.items("serverStreaming").size(), 1);
        QVERIFY(!app.items("serverStreaming").first()->property("checked").toBool());
        shot = app.grab("server-dialog-paired");
        QVERIFY(brightPixels(shot, app.area(shot, app.items("serverStreaming").first()), 120) > 20);
        QMetaObject::invokeMethod(dialog, "close");
        // Gone, not only closing: a modal popup on its way out still holds the keys.
        QTRY_VERIFY(!dialog->property("visible").toBool());

        // P again sends the book, and its card shows how far the server got.
        QTest::keyClick(app.window, Qt::Key_P);
        QTRY_COMPARE_WITH_TIMEOUT(app.server.progress(path).value("state").toString(), QString("done"), 20000);
        QTRY_COMPARE(app.items("cardServerProgress").size(), 1);
        QQuickItem *progress = app.items("cardServerProgress").first();
        QVERIFY(progress->property("text").toString().contains("Kokoro 100%"));
        shot = app.grab("library-server-progress");
        QVERIFY(brightPixels(shot, app.area(shot, progress), 90) > 20);

        // In the reader, the server's button draws its icon in the top bar.
        app.reader.open(path);
        QTRY_COMPARE(app.items("serverButton").size(), 1);
        QQuickItem *button = app.items("serverButton").first();
        shot = app.grab("reader-server-button");
        QVERIFY(brightPixels(shot, app.area(shot, button), 120) > 10);
        app.server.unpair();
        QSettings().remove("server");
        QSettings().remove("voice");
    }

    void remoteSynthesizerReadsThroughTheServerOrFallsBack() {
        QSettings().remove("server");
        QTemporaryDir dir;
        auto host = std::make_unique<PreprocessServer>(dir.filePath("server"));
        // OMAREADER_REAL_KOKO and OMAREADER_REAL_MODELS run it with the real
        // voice, to check by hand; the suite uses the fake one.
        const bool real = !qEnvironmentVariableIsEmpty("OMAREADER_REAL_KOKO");
        if (real)
            host->setOverrides(qEnvironmentVariable("OMAREADER_REAL_KOKO"), qEnvironmentVariable("OMAREADER_REAL_MODELS"));
        else
            host->setOverrides(fakeKoko(dir).binary, dir.path());
        QVERIFY(host->start(0, false));
        MemoryTokenStore tokens;
        AudioCache cache(dir.filePath("audio"));
        RemoteServer client(&cache, &tokens, dir.filePath("client"));
        client.pair("127.0.0.1:" + QString::number(host->port()), host->newPairingCode());
        QTRY_VERIFY(client.paired());

        SynthesisOptions options;
        options.voice = VoiceSettings::recommended(Engine::Kokoro);
        QVERIFY(options.voice.set("volume", 50));
        const QList<Synthesizer::Line> lines{{0, "Hello there."}, {1, "Then she left."}, {2, "The end."}};
        auto *tone = new ToneSynthesizer;
        RemoteSynthesizer remote(std::unique_ptr<Synthesizer>(tone), &client);
        remote.setBook("0123456789abcdef");
        remote.setPatience(3000);
        QHash<int, SpokenSentence> heard;
        int finished = 0;
        bool lastOk = false;
        connect(&remote, &Synthesizer::sentenceReady, this, [&](int id, const SpokenSentence &s) { heard.insert(id, s); });
        connect(&remote, &Synthesizer::finished, this, [&](bool ok) {
            ++finished;
            lastOk = ok;
        });

        // The server says every sentence; this computer's voice says nothing.
        QVERIFY(remote.start(options, lines));
        QTRY_COMPARE_WITH_TIMEOUT(finished, 1, 15000);
        QVERIFY(lastOk);
        QCOMPARE(heard.size(), 3);
        QVERIFY(tone->asked.isEmpty());
        QVERIFY(!remote.fellBack());
        // The fake voice's three samples; the real one's whole sentence.
        if (real) {
            QVERIFY(heard.value(0).audio.seconds() > 0.5);
            QVERIFY(heard.value(0).words.size() >= 2); // Kokoro counts the full stop too
        } else {
            QCOMPARE(heard.value(0).audio.frames(), qint64(3));
            QCOMPARE(heard.value(0).words.size(), 1);
        }

        // Gone, the server is replaced by this computer's voice.
        host.reset();
        heard.clear();
        QVERIFY(remote.start(options, lines));
        QTRY_COMPARE_WITH_TIMEOUT(finished, 2, 15000);
        QVERIFY(lastOk);
        QVERIFY(remote.fellBack());
        QCOMPARE(tone->asked.size(), 3);
        QCOMPARE(heard.size(), 3);

        // Not paired at all: the same.
        client.unpair();
        tone->asked.clear();
        QVERIFY(remote.start(options, lines.mid(0, 1)));
        QTRY_COMPARE(finished, 3);
        QCOMPARE(tone->asked.size(), 1);
        QSettings().remove("server");
    }

    void remoteSynthesizerHandsOverWhatTheServerCantSay() {
        QSettings().remove("server");
        QTemporaryDir dir;
        // A server without a voice set up: it refuses, and the laptop reads.
        PreprocessServer host(dir.filePath("server"));
        host.setOverrides(dir.filePath("no-koko"), dir.filePath("no-models"));
        QVERIFY(host.start(0, false));
        MemoryTokenStore tokens;
        AudioCache cache(dir.filePath("audio"));
        RemoteServer client(&cache, &tokens, dir.filePath("client"));
        client.pair("127.0.0.1:" + QString::number(host.port()), host.newPairingCode());
        QTRY_VERIFY(client.paired());
        SynthesisOptions options;
        options.voice = VoiceSettings::recommended(Engine::Kokoro);
        auto *tone = new ToneSynthesizer;
        RemoteSynthesizer remote(std::unique_ptr<Synthesizer>(tone), &client);
        int finished = 0;
        connect(&remote, &Synthesizer::finished, this, [&] { ++finished; });
        QVERIFY(remote.start(options, {{0, "One."}, {1, "Two."}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished, 1, 15000);
        QVERIFY(remote.fellBack());
        QCOMPARE(tone->asked.size(), 2);
        QSettings().remove("server");
    }

    void webImportFetchesOnlyThePage() {
        FakeHttpServer server([](const FakeHttpServer::Request &r) -> FakeHttpServer::Response {
            const QList<QPair<QByteArray, QByteArray>> html{{"Content-Type", "text/html; charset=utf-8"},
                                                            {"Set-Cookie", "visitor=1; Path=/"}};
            if (r.target == "/story")
                return {200, Fixtures::articlePage(), html};
            if (r.target == "/old")
                return {301, {}, {{"Location", "/story"}}};
            if (r.target == "/moved")
                return {200, "<html><head><meta http-equiv=\"refresh\" content=\"0; url=/old\"></head><body></body></html>", html};
            return {404, "missing", {}};
        });
        WebImport web;
        QSignalSpy fetched(&web, &WebImport::fetched);
        QSignalSpy failed(&web, &WebImport::failed);
        web.fetch(server.url() + "/story#comments");
        QVERIFY(web.busy());
        QCOMPARE(web.fetching(), QString("127.0.0.1"));
        QTRY_COMPARE(fetched.count(), 1);
        QCOMPARE(failed.count(), 0);
        QVERIFY(!web.busy());
        QVERIFY(web.hasArticle());
        QVERIFY(web.error().isEmpty());
        QCOMPARE(web.title(), QString("Why Terns Fly So Far"));
        QCOMPARE(web.author(), QString("Ana Ribeiro"));
        QCOMPARE(web.source(), server.url() + "/story");
        QVERIFY(web.text().contains("Following the wind"));
        // The page only: none of its scripts, styles or images.
        QCOMPARE(server.requests.size(), 1);
        QCOMPARE(server.requests.first().method, QByteArray("GET"));
        QVERIFY(server.requests.first().headers.value("user-agent").contains("omareader"));

        // Moved pages are followed, and keep the address they ended up at,
        // and no cookie carries from one fetch to the next.
        web.fetch(server.url() + "/moved");
        QTRY_COMPARE(fetched.count(), 2);
        QCOMPARE(web.source(), server.url() + "/story");
        QCOMPARE(server.requests.size(), 4);
        for (const auto &request : std::as_const(server.requests))
            QVERIFY(!request.headers.contains("cookie"));
        QCOMPARE(failed.count(), 0);
    }

    void webImportExplainsWhatWentWrong() {
        FakeHttpServer server([](const FakeHttpServer::Request &r) -> FakeHttpServer::Response {
            const QList<QPair<QByteArray, QByteArray>> html{{"Content-Type", "text/html"}};
            if (r.target == "/missing")
                return {404, "<p>Not found</p>", html};
            if (r.target == "/private")
                return {403, "<p>Log in</p>", html};
            if (r.target == "/busy")
                return {429, {}, {}};
            if (r.target == "/broken")
                return {500, {}, {}};
            if (r.target == "/paper.pdf")
                return {200, "%PDF-1.4 binary", {{"Content-Type", "application/pdf"}}};
            if (r.target == "/picture")
                return {200, "\x89PNG", {{"Content-Type", "image/png"}}};
            if (r.target == "/unlabelled")
                return {200, QByteArray("PK\x03\x04zipped", 10), {}};
            if (r.target == "/empty")
                return {200, "<html><body><nav><a href=\"/\">Home</a></nav><script>render()</script></body></html>", html};
            if (r.target == "/big")
                return {200, "<p>" + QByteArray(5000, 'a') + "</p>", html};
            if (r.target == "/elsewhere")
                return {302, {}, {{"Location", "ftp://files.example/story"}}};
            return {200, Fixtures::articlePage(), html};
        });
        // A port nothing listens on.
        QTcpServer closed;
        QVERIFY(closed.listen(QHostAddress::LocalHost));
        const QString refused = QString("http://127.0.0.1:%1/").arg(closed.serverPort());
        closed.close();

        WebImport web;
        web.setMaxBytes(4000);
        const QList<QPair<QString, QString>> cases{
            {"hello", "such as https://example.com"},
            {"ftp://example.com/x", "http:// or https://"},
            {server.url() + "/missing", "no page at this address (HTTP 404)"},
            {server.url() + "/private", "login or a paywall"},
            {server.url() + "/busy", "too many requests"},
            {server.url() + "/broken", "(HTTP 500)"},
            {server.url() + "/paper.pdf", "a PDF file"},
            {server.url() + "/picture", "image/png content"},
            {server.url() + "/unlabelled", "leads to a file"},
            {server.url() + "/empty", "No readable text"},
            {server.url() + "/big", "larger than"},
            {server.url() + "/elsewhere", "on to ftp://files.example/story, which isn't a web page"},
            {refused, "couldn't be reached"},
        };
        for (const auto &[address, reason] : cases) {
            QSignalSpy failed(&web, &WebImport::failed);
            QSignalSpy fetched(&web, &WebImport::fetched);
            web.fetch(address);
            QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 10000);
            QVERIFY2(web.error().contains(reason), qPrintable(address + ": " + web.error()));
            QCOMPARE(failed.first().first().toString(), web.error());
            QCOMPARE(fetched.count(), 0);
            QVERIFY(!web.busy());
            QVERIFY(!web.hasArticle());
            QVERIFY(web.text().isEmpty());
        }
        // The next fetch starts clean.
        QSignalSpy fetched(&web, &WebImport::fetched);
        web.fetch(server.url() + "/story");
        QVERIFY(web.error().isEmpty());
        QTRY_COMPARE(fetched.count(), 1);
    }

    void webImportGivesUpOnASilentSiteOrWhenCancelled() {
        // Takes the connection and never answers.
        QTcpServer silent;
        QVERIFY(silent.listen(QHostAddress::LocalHost));
        QList<QTcpSocket *> held;
        connect(&silent, &QTcpServer::newConnection, this, [&] {
            while (QTcpSocket *socket = silent.nextPendingConnection())
                held << socket;
        });
        const QString address = QString("http://127.0.0.1:%1/slow").arg(silent.serverPort());

        WebImport web;
        web.setTimeout(300);
        QSignalSpy failed(&web, &WebImport::failed);
        QSignalSpy fetched(&web, &WebImport::fetched);
        web.fetch(address);
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(web.error(), QString("127.0.0.1 took too long to answer."));
        QVERIFY(!web.busy());

        // Cancelling stops it quietly, leaving no error and no article.
        web.setTimeout(30000);
        QSignalSpy busy(&web, &WebImport::busyChanged);
        web.fetch(address);
        QVERIFY(web.busy());
        QVERIFY(web.error().isEmpty());
        QTRY_COMPARE(held.size(), 2);
        web.cancel();
        QVERIFY(!web.busy());
        QTest::qWait(200);
        QCOMPARE(failed.count(), 1);
        QCOMPARE(fetched.count(), 0);
        QVERIFY(web.error().isEmpty());
        QVERIFY(!web.hasArticle());
        QCOMPARE(busy.count(), 2);

        qDeleteAll(held);
    }

    void webPagesStayInTheLibrary() {
        QTemporaryDir dir;
        const QString file = dir.filePath("library.json");
        const QString text = "# Why Terns Fly\n\nEvery year the tern flies far. It rests on the wind.\n\n"
                             "## Following the wind\n\nIt glides **most** of the way.";
        QString path;
        {
            Library library(file, dir.filePath("covers"));
            Reader reader(&library, nullptr, nullptr);
            QVERIFY(reader.addText(" Why Terns Fly ", text, "https://www.fieldjournal.example/2026/terns", "Ana Ribeiro"));
            QTRY_VERIFY(reader.hasBook());
            path = reader.path();
            QCOMPARE(reader.title(), QString("Why Terns Fly"));
            QCOMPARE(library.entry(path).source, QString("https://www.fieldjournal.example/2026/terns"));
            QCOMPARE(library.entry(path).author, QString("Ana Ribeiro"));
            QCOMPARE(library.entry(path).format, QString("web"));
            const QVariantMap card = library.books().first().toMap();
            QCOMPARE(card.value("site").toString(), QString("fieldjournal.example"));
            QCOMPARE(card.value("source").toString(), QString("https://www.fieldjournal.example/2026/terns"));
            reader.setVisibleParagraph(2);
            const int sentence = reader.sentence();
            QVERIFY(sentence > 0);
            reader.saveNow();
            reader.closeBook();
        }

        // Kept in the app's own folder, read without the network after a
        // restart, from where it was left.
        Library library(file, dir.filePath("covers"));
        QCOMPARE(library.count(), 1);
        QVERIFY(library.isText(path));
        QVERIFY(path.startsWith(library.textDirectory()));
        QCOMPARE(library.entry(path).source, QString("https://www.fieldjournal.example/2026/terns"));
        QString error;
        const auto book = BookLoader::load(path, &error);
        QVERIFY2(book, qPrintable(error));
        QCOMPARE(book->source, QString("https://www.fieldjournal.example/2026/terns"));
        QCOMPARE(book->author, QString("Ana Ribeiro"));
        QCOMPARE(book->format, QString("web"));
        const int saved = library.entry(path).sentence;
        QVERIFY(saved > 0);
        Reader reader(&library, nullptr, nullptr);
        reader.open(path);
        QTRY_VERIFY(reader.hasBook());
        QCOMPARE(reader.sentence(), saved);
        QCOMPARE(library.entry(path).source, QString("https://www.fieldjournal.example/2026/terns"));
    }

    // Reading the screen.

    void screenRegionsAreFoundOnTheirOutput() {
        QCOMPARE(ScreenGeometry::parse("-1500,40 600x20\n"), QRect(-1500, 40, 600, 20));
        for (const char *bad : {"", "12,13", "1,2 0x5", "monitor:eDP-1", "1,2 3x4 5"})
            QVERIFY2(!ScreenGeometry::parse(bad).isValid(), bad);

        // One at a negative origin, 1280 x 720 at 1.5x, one at 0,0, and one
        // turned on its side.
        const QList<QRect> outputs{{-1280, -200, 1280, 720}, {0, 0, 1920, 1080}, {1920, 0, 1080, 1920}};
        QCOMPARE(ScreenGeometry::outputFor({-1000, 0, 500, 300}, outputs), 0);
        QCOMPARE(ScreenGeometry::outputFor({0, 0, 1920, 1080}, outputs), 1);
        QCOMPARE(ScreenGeometry::outputFor({2000, 1500, 10, 10}, outputs), 2);
        QCOMPARE(ScreenGeometry::outputFor({-10, 10, 100, 100}, outputs), int(ScreenGeometry::Several));
        QCOMPARE(ScreenGeometry::outputFor({-1, 10, 100, 100}, outputs), 1); // a rounding, not a second output
        QCOMPARE(ScreenGeometry::outputFor({5000, 0, 10, 10}, outputs), int(ScreenGeometry::Nowhere));

        QCOMPARE(ScreenGeometry::toPixels({-1000, 0, 500, 300}, outputs.at(0), {1920, 1080}), QRect(420, 300, 750, 450));
        // Between pixels, every pixel it touches; past the edge, up to it.
        QCOMPARE(ScreenGeometry::toPixels({-1279, -199, 3, 3}, outputs.at(0), {1920, 1080}), QRect(1, 1, 5, 5));
        QCOMPARE(ScreenGeometry::toPixels({1900, 1000, 500, 500}, outputs.at(1), {1920, 1080}), QRect(1900, 1000, 20, 80));
        for (const QRect &output : outputs)
            for (const double scale : {1.0, 1.25, 1.5, 2.0}) {
                const QSize image(qRound(output.width() * scale), qRound(output.height() * scale));
                const QRect region(output.x() + 101, output.y() + 67, 333, 211);
                const QRectF back = ScreenGeometry::toLogical(ScreenGeometry::toPixels(region, output, image), output, image)
                                        .translated(output.topLeft());
                QVERIFY(std::abs(back.left() - region.left()) < 1 && std::abs(back.top() - region.top()) < 1
                        && std::abs(back.right() - (region.x() + region.width())) < 1
                        && std::abs(back.bottom() - (region.y() + region.height())) < 1);
            }
    }

    void screenWordsKeepTheirPlaces() {
        ScreenText::Prepared prepared;
        prepared.scale = 2;
        prepared.margin = 16;
        // "The exam-/ple said the rain" and, further down, "the end."
        const QByteArray tsv = "level\tpage\n" + tsvWord(1, 1, 1, 1, {36, 36, 40, 20}, "The")
                               + tsvWord(1, 1, 1, 2, {86, 32, 60, 24}, "exam-") + tsvWord(1, 1, 1, 3, {400, 32, 8, 24}, "|", 20)
                               + tsvWord(1, 1, 2, 1, {36, 72, 30, 24}, "ple") + tsvWord(1, 1, 2, 2, {76, 72, 50, 24}, "said")
                               + tsvWord(1, 1, 2, 3, {136, 72, 40, 24}, "the") + tsvWord(1, 1, 2, 4, {186, 72, 50, 24}, "rain")
                               + tsvWord(2, 1, 1, 1, {36, 200, 40, 24}, "the") + tsvWord(2, 1, 1, 2, {86, 200, 50, 24}, "end.");
        const ScreenText text = ScreenText::fromWords(ScreenText::parse(tsv, prepared));
        const auto book = text.book();
        QCOMPARE(book->chapters.size(), 1);
        QCOMPARE(book->chapters.at(0).paragraphs.size(), 2);
        QCOMPARE(book->chapters.at(0).paragraphs.at(0).text, QString("The example said the rain"));
        QCOMPARE(book->sentenceWords(0), QStringList({"The", "example", "said", "the", "rain"}));

        auto boxes = [&](int sentence, int word) {
            const Sentence &s = book->sentences.at(sentence);
            const WordSpan &w = s.words.at(word);
            return text.wordBoxes(s.paragraph, w.start, w.start + w.length);
        };
        QCOMPARE(boxes(0, 0), QList<QRectF>{QRectF(10, 8, 20, 12)}); // as tall as its line
        // A word split across lines is lit in both places.
        QCOMPARE(boxes(0, 1), (QList<QRectF>{QRectF(35, 8, 30, 12), QRectF(10, 28, 15, 12)}));
        // The same word twice, each where it is.
        QCOMPARE(boxes(0, 3), QList<QRectF>{QRectF(60, 28, 20, 12)});
        QCOMPARE(boxes(1, 0), QList<QRectF>{QRectF(10, 92, 20, 12)});
        const Sentence &first = book->sentences.at(0);
        QCOMPARE(text.lineBoxes(0, first.start, first.end),
                 (QList<QRectF>{QRectF(10, 8, 55, 12), QRectF(10, 28, 100, 12)}));

        // A bar before an ordinary word is the word I; in a table it isn't.
        auto read = [&](const QList<QByteArray> &words) {
            QByteArray row;
            for (int i = 0; i < words.size(); ++i)
                row += tsvWord(1, 1, 1, i + 1, {20 + i * 60, 20, 50, 24}, words.at(i), words.at(i) == "|" ? 40 : 95);
            const ScreenText t = ScreenText::fromWords(ScreenText::parse(row, prepared));
            return t.isEmpty() ? QString() : t.book()->chapters.at(0).paragraphs.at(0).text;
        };
        QCOMPARE(read({"|", "will", "go"}), QString("I will go"));
        QCOMPARE(read({"name", "|", "size", "|", "date"}), QString("name size date"));
        // Accents, whichever way they were spelt, and ligatures.
        QCOMPARE(read({"cafe\u0301", "\uFB01m"}), QString::fromUtf8("caf\u00E9 fim"));
        QVERIFY(ScreenText::fromWords({}).isEmpty());
    }

    // The rules for books that leave links and citations unread must not eat
    // into what a terminal shows.
    void screenTerminalTextIsReadWhole() {
        ScreenText::Prepared prepared;
        auto read = [&](const QStringList &words) {
            QByteArray row;
            for (int i = 0; i < words.size(); ++i)
                row += tsvWord(1, 1, 1, i + 1, {20 + i * 60, 20, 50, 24}, words.at(i).toUtf8());
            const ScreenText text = ScreenText::fromWords(ScreenText::parse(row, prepared));
            QStringList said;
            for (int i = 0; i < text.book()->sentenceCount(); ++i)
                said << text.book()->sentenceText(i);
            return said.join(' ');
        };
        for (const QString line : {"error: argv[2] is out of range [0, 1]", "modified: src/reader.cpp (12 lines)",
                                   "[3/7] Compiling reader.cpp", "drwxr-xr-x 2 root root 4096 bin"})
            QCOMPARE(read(line.split(' ')), line);
        QCOMPARE(read(QString("See https://example.com/a/b now.").split(' ')), QString("See now."));
    }

    void screenFixturesAreRecognised_data() {
        QTest::addColumn<int>("index");
        const auto fixtures = screenFixtures();
        for (int i = 0; i < fixtures.size(); ++i)
            QTest::newRow(qPrintable(fixtures.at(i).name)) << i;
    }
    void screenFixturesAreRecognised() {
        if (!PdfOcr::installedLanguages(PdfOcr::tesseract()).contains("eng"))
            QSKIP("tesseract or its English data is not installed");
        QFETCH(int, index);
        const ScreenFixture fixture = screenFixtures().at(index);
        const ScreenText::Prepared prepared = ScreenText::prepare(fixture.picture, fixture.pixelRatio);
        QProcess process;
        process.start(PdfOcr::tesseract(), ScreenText::arguments("eng", prepared));
        process.write(prepared.image);
        process.closeWriteChannel();
        QVERIFY(process.waitForFinished(30000));
        const ScreenText text = ScreenText::fromWords(ScreenText::parse(process.readAllStandardOutput(), prepared));
        QStringList read;
        if (!text.book()->chapters.isEmpty())
            for (const Paragraph &paragraph : text.book()->chapters.at(0).paragraphs)
                read << paragraph.text;
        const double accuracy = wordAccuracy(fixture.text, read.join(' '));
        qInfo("%s: %.1f%% of words", qPrintable(fixture.name), accuracy * 100);
        QVERIFY2(accuracy >= (fixture.cleanProse ? 0.95 : 0.85), qPrintable(read.join('\n')));

        // Every word's box holds ink, inside the picture: none has drifted
        // onto bare page.
        const QImage picture = fixture.picture.convertToFormat(QImage::Format_Grayscale8);
        for (const Sentence &sentence : text.book()->sentences)
            for (const WordSpan &word : sentence.words)
                for (const QRectF &box : text.wordBoxes(sentence.paragraph, word.start, word.start + word.length)) {
                    const QRect area = box.toAlignedRect();
                    QVERIFY(picture.rect().adjusted(-2, -2, 2, 2).contains(area));
                    int low = 255, high = 0;
                    for (int y = qMax(0, area.top()); y <= qMin(picture.height() - 1, area.bottom()); ++y)
                        for (int x = qMax(0, area.left()); x <= qMin(picture.width() - 1, area.right()); ++x) {
                            low = qMin(low, qGray(picture.pixel(x, y)));
                            high = qMax(high, qGray(picture.pixel(x, y)));
                        }
                    QVERIFY(high - low > 40);
                }
    }

    void scrolledPicturesJoinIntoThePage_data() {
        QTest::addColumn<int>("index");
        const auto fixtures = scrollFixtures();
        for (int i = 0; i < fixtures.size(); ++i)
            QTest::addRow("%d %s", i, qPrintable(fixtures.at(i).name)) << i;
    }

    // Every row of the page once, in its place, and nothing of the app.
    void scrolledPicturesJoinIntoThePage() {
        QFETCH(int, index);
        const ScrollFixture fixture = scrollFixtures().at(index);
        ScreenStitcher stitcher;
        QCOMPARE(stitcher.add(fixture.view(0)), ScreenStitcher::First);
        int y = 0;
        while (y < fixture.end()) {
            const int next = qMin(fixture.end(), y + fixture.step);
            QCOMPARE(stitcher.add(fixture.view(next)), ScreenStitcher::Joined);
            QCOMPARE(stitcher.shift(), next - y);
            y = next;
        }
        QCOMPARE(stitcher.add(fixture.view(y)), ScreenStitcher::Still);
        stitcher.finish();
        const QRect area = stitcher.area();
        QVERIFY2(area.left() <= fixture.column.left() && area.right() >= fixture.column.right(),
                 qPrintable(QString("%1..%2").arg(area.left()).arg(area.right())));
        QVERIFY2(area.top() <= fixture.header + 1 && (fixture.header == 0) == (area.top() == 0),
                 qPrintable(QString::number(area.top())));
        const bool footer = fixture.name.contains("footer");
        const int last = fixture.page.height() - (footer ? 36 : 0);
        QVERIFY2(std::abs(area.top() + stitcher.page().height() - last) <= (footer ? 12 : 0),
                 qPrintable(QString::number(stitcher.page().height())));
        const QImage page = stitcher.page().copy(QRect(QPoint(), stitcher.page().size()));
        for (int row = qMax(fixture.header, area.top()); row < qMin(last, area.top() + page.height()); ++row)
            for (int x = fixture.column.left(); x <= fixture.column.right(); ++x)
                if (page.pixel(x - area.left(), row - area.top()) != fixture.page.pixel(x, row))
                    QFAIL(qPrintable(QString("row %1 of the page is not itself, at %2").arg(row).arg(x)));
    }

    void scrolledPicturesAreNeverGuessedAt() {
        using Move = ScreenStitcher::Move;
        const ScrollFixture prose = scrollFixtures().first();
        const QImage top = prose.view(0);
        QCOMPARE(ScreenStitcher::between(top, prose.view(150)).rows, 150);
        QCOMPARE(ScreenStitcher::between(prose.view(150), top).rows, -150);
        QCOMPARE(ScreenStitcher::between(top, top).kind, Move::None);
        // Nothing in common, or nothing there to tell by.
        QCOMPARE(ScreenStitcher::between(top, prose.view(1500)).kind, Move::Unknown);
        QImage blank(top.size(), QImage::Format_RGB32);
        blank.fill(Qt::white);
        QCOMPARE(ScreenStitcher::between(blank, blank).kind, Move::Unknown);
        QCOMPARE(ScreenStitcher::between(top, blank).kind, Move::Unknown);
        // Rows that are all the same could have gone any number of them, and
        // rows that differ in their numbers couldn't.
        auto rows = [&](int y, bool numbered) {
            QImage image(top.size(), QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            for (int row = y / 24; row * 24 < y + image.height(); ++row) {
                painter.drawText(40, row * 24 - y + 16, "Copper kettle, in stock, second shelf");
                painter.drawText(400, row * 24 - y + 16, numbered ? QString::number(row * 7919 % 10000) : QString("0000"));
            }
            return image;
        };
        QCOMPARE(ScreenStitcher::between(rows(0, false), rows(100, false)).kind, Move::Unknown);
        QCOMPARE(ScreenStitcher::between(rows(0, true), rows(100, true)).rows, 100);
        // A caret, or a clock, is not a page that moved.
        QImage caret = top;
        QPainter painter(&caret);
        painter.fillRect(200, 300, 2, 16, Qt::black);
        painter.end();
        QCOMPARE(ScreenStitcher::between(top, caret).kind, Move::None);

        // One that can't be placed adds nothing, and the next that can goes on.
        ScreenStitcher stitcher;
        stitcher.add(top);
        QCOMPARE(stitcher.add(prose.view(1500)), ScreenStitcher::Uncertain);
        QCOMPARE(stitcher.page().height(), 0);
        QCOMPARE(stitcher.add(prose.view(200)), ScreenStitcher::Joined);
        QCOMPARE(stitcher.add(prose.view(100)), ScreenStitcher::Uncertain);
        QCOMPARE(stitcher.shift(), -100);
        QCOMPARE(stitcher.position(), 200);
    }

    void pagesAreCutBetweenLines() {
        const ScrollFixture fixture = scrollFixtures().first();
        ScreenPage page;
        page.append(fixture.page, 0, fixture.page.height());
        QCOMPARE(page.size(), fixture.page.size());
        QVERIFY(page.bytes() < fixture.page.sizeInBytes() / 4);
        QCOMPARE(page.stripCount(), (fixture.page.height() + 255) / 256);
        QCOMPARE(page.strip(1), fixture.page.copy(0, 256, fixture.page.width(), 256));
        QCOMPARE(page.copy(QRect(33, 200, 300, 700)), fixture.page.copy(33, 200, 300, 700));
        for (int from = 100; from < 3000; from += 311) {
            const int cut = page.gap(from, from + 200);
            QVERIFY(cut > from && cut < from + 200);
            for (int x = 0; x < page.width() - 12; ++x)
                QCOMPARE(fixture.page.pixel(x, cut), fixture.page.pixel(0, cut));
        }
    }

    void scrollingTakesTheWholePageAndGoesBack_data() {
        QTest::addColumn<int>("from");
        QTest::addColumn<int>("notch");
        QTest::addColumn<bool>("covered");
        QTest::newRow("from the top") << 0 << 57 << false;
        QTest::newRow("from the middle") << 1231 << 57 << false;
        QTest::newRow("from the end") << 100000 << 57 << true;
        QTest::newRow("turned the other way round") << 700 << -57 << false;
        QTest::newRow("a coarse wheel") << 900 << 180 << true;
        QTest::newRow("short of a long turn") << 1500 << 58 << false;
    }

    void scrollingTakesTheWholePageAndGoesBack() {
        QFETCH(int, from);
        QFETCH(int, notch);
        QFETCH(bool, covered);
        // With blanks, a header and a scroll bar.
        const auto fixtures = scrollFixtures();
        const ScrollFixture fixture = *std::find_if(fixtures.cbegin(), fixtures.cend(), [](const ScrollFixture &f) {
            return f.header && f.name.contains("blanks") && !f.name.contains("footer") && f.name.contains("scrollbar");
        });
        FakePlace place(fixture, qMin(from, fixture.end()));
        const int found = place.y;
        place.notch = notch;
        if (notch == 58)
            place.mostNotches = 12;
        if (covered)
            place.covered = QRect(200, ScrollFixture::ViewHeight - 60, 300, 46);
        ScreenScroll scroll(&place);
        scroll.hurryForTests(15);
        QSignalSpy finished(&scroll, &ScreenScroll::finished);
        scroll.start(covered ? 66 : 0, 0, {});
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 40000);
        QCOMPARE(finished.first().first().value<ScreenScroll::End>(), ScreenScroll::Bottom);
        QVERIFY(scroll.fromTop());
        QVERIFY(scroll.restored());
        QVERIFY2(std::abs(place.y - found) <= std::abs(notch) / 2, qPrintable(QString("%1 from %2").arg(place.y).arg(found)));
        const QRect area = scroll.area();
        QCOMPARE(area.top() + scroll.page().height(), fixture.page.height());
        const QImage page = scroll.page().copy(QRect(QPoint(), scroll.page().size()));
        for (int row = fixture.header; row < fixture.page.height(); ++row)
            for (int x = fixture.column.left(); x <= fixture.column.right(); x += 3)
                if (page.pixel(x - area.left(), row - area.top()) != fixture.page.pixel(x, row))
                    QFAIL(qPrintable(QString("row %1 of the page is not itself, at %2").arg(row).arg(x)));
    }

    // An outline beside the page that scrolls a little by itself, as Google
    // Docs has: it is not the page coming back.
    void scrollingIsNotFooledByASidePanel() {
        ScrollFixture fixture = scrollFixtures().first();
        fixture.view = [page = fixture.page](int y) {
            QImage view(ScrollFixture::ViewWidth, ScrollFixture::ViewHeight, QImage::Format_RGB32);
            view.fill(Qt::white);
            QPainter painter(&view);
            painter.drawImage(270, 0, page, 40, y, 440, ScrollFixture::ViewHeight);
            QFont font("DejaVu Sans");
            font.setPixelSize(13);
            painter.setFont(font);
            const int gone = y > 1500 ? 40 : 0;
            for (int i = 0; i < 40; ++i)
                painter.drawText(8, 20 + i * 22 - gone, QString("Section %1 of the outline, at length").arg(i * 7919 % 1000));
            return view;
        };
        FakePlace place(fixture, 1100);
        place.notch = 100; // more than the panel goes
        ScreenScroll scroll(&place);
        scroll.hurryForTests(15);
        QSignalSpy finished(&scroll, &ScreenScroll::finished);
        scroll.start(0, 0, {});
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 30000);
        QCOMPARE(finished.first().first().value<ScreenScroll::End>(), ScreenScroll::Bottom);
        QVERIFY2(scroll.area().left() > 120, qPrintable(QString::number(scroll.area().left())));
        QCOMPARE(scroll.page().height(), fixture.page.height());
        QVERIFY2(std::abs(place.y - 1100) <= 55, qPrintable(QString::number(place.y)));
        QVERIFY(scroll.restored());
    }

    void scrollingStopsWhereItShould() {
        const ScrollFixture fixture = scrollFixtures().first();
        auto run = [&](FakePlace &place, const ScreenScroll::Limits &limits, int askAfter = -1) {
            ScreenScroll scroll(&place);
            scroll.hurryForTests(15);
            QSignalSpy finished(&scroll, &ScreenScroll::finished);
            int grown = 0;
            connect(&scroll, &ScreenScroll::grown, &scroll, [&] {
                if (++grown == askAfter)
                    scroll.readNow();
            });
            scroll.start(0, 0, limits);
            if (!QTest::qWaitFor([&] { return finished.count() == 1; }, 30000))
                return std::tuple(-1, 0, false);
            return std::tuple(int(finished.first().first().value<ScreenScroll::End>()), scroll.page().height(), scroll.restored());
        };
        // It doesn't scroll: what shows is what there is.
        FakePlace fixed(fixture);
        fixed.notch = 0;
        QCOMPARE(run(fixed, {}), std::tuple(int(ScreenScroll::Unmoved), int(ScrollFixture::ViewHeight), true));
        // As many screens as are allowed, and back.
        FakePlace endless(fixture);
        const auto [limited, some, back] = run(endless, {2, 60000, 1 << 30});
        QCOMPARE(limited, int(ScreenScroll::Limit));
        QVERIFY(some >= 2 * ScrollFixture::ViewHeight && some < 4 * ScrollFixture::ViewHeight && back);
        QCOMPARE(endless.y, 0);
        // Enter: what there is, and back to where it was, further down.
        FakePlace asked(fixture, 2000);
        const auto [why, taken, again] = run(asked, {}, 2);
        QCOMPARE(why, int(ScreenScroll::Asked));
        QVERIFY(taken < 2000 && again);
        QVERIFY(std::abs(asked.y - 2000) <= 28);
        // Another window came: nothing more is turned, not even back.
        FakePlace gone(fixture);
        gone.mostTurns = 6;
        const auto [stopped, until, left] = run(gone, {});
        QCOMPARE(stopped, int(ScreenScroll::Stopped));
        QVERIFY(until > ScrollFixture::ViewHeight && !left);
        QCOMPARE(gone.turns, 7);
        // A stretch with nothing on it, taller than the window.
        ScrollFixture bare = fixture;
        QPainter painter(&bare.page);
        painter.fillRect(0, 1500, bare.page.width(), 900, Qt::white);
        painter.end();
        bare.view = [page = bare.page](int y) { return page.copy(0, y, ScrollFixture::ViewWidth, ScrollFixture::ViewHeight); };
        FakePlace lost(bare);
        const auto [unsure, known, found] = run(lost, {});
        QCOMPARE(unsure, int(ScreenScroll::Lost));
        QVERIFY(known > 1400 && known <= 2400 && found);
        QCOMPARE(lost.y, 0);

        // Esc: not one turn more, and not a word.
        FakePlace place(fixture);
        ScreenScroll scroll(&place);
        scroll.hurryForTests(15);
        QSignalSpy finished(&scroll, &ScreenScroll::finished);
        scroll.start(0, 0, {});
        QTRY_VERIFY_WITH_TIMEOUT(place.turns >= 4, 10000);
        scroll.cancel();
        const int turns = place.turns;
        QTest::qWait(500);
        QCOMPARE(place.turns, turns);
        QCOMPARE(finished.count(), 0);
    }

    void windowTitlesNameThePage() {
        const struct { const char *window, *text; bool document, browser; } cases[] = {
            {"Harbour meeting - Google Docs - Google Chrome", "Harbour meeting", true, true},
            {"Notes - May - Google Docs — Mozilla Firefox", "Notes - May", true, true},
            {"Google Docs - Harbour meeting", "Harbour meeting", true, false},
            {"The harbour gets a new crane | The Coast Times - Google Chrome", "The harbour gets a new crane", false, true},
            {"(3) Lighthouse - Wikipedia - Chromium", "Lighthouse", false, true},
            {"Farol – Wikipédia, a enciclopédia livre — Mozilla Firefox", "Farol", false, true},
            // No title at all.
            {"Untitled document - Google Docs - Google Chrome", "", true, true},
            {"paper.pdf - Google Chrome", "", false, true},
            {"localhost:8000/page.html - Google Chrome", "", false, true},
            {"Report for May.docx - Word - Google Chrome", "Report for May", true, true},
            {"", "", false, false},
        };
        for (const auto &one : cases) {
            const auto title = ScreenContent::title(QString::fromUtf8(one.window));
            QCOMPARE(title.text, QString::fromUtf8(one.text));
            QCOMPARE(title.document, one.document);
            QCOMPARE(title.browser, one.browser);
        }
    }

    // The words of a window as they come from Tesseract, written here piece
    // by piece: what is read of them, a line for each paragraph.
    void pagesAreReadWithoutWhatIsAroundThem() {
        QList<RecognisedWord> words;
        int line = 0;
        auto put = [&](double x, double y, double size, const QString &text, int block = 1) {
            ++line;
            for (const QString &word : text.split(' ')) {
                const double width = word.size() * size * 0.55;
                words << RecognisedWord{word, QRectF(x, y, width, size), 95, block, block, line};
                x += width + size * 0.4;
            }
        };
        auto row = [&](double y, double size, const QList<std::pair<double, QString>> &items) {
            for (const auto &[x, text] : items)
                put(x, y, size, text);
        };
        auto browser = [&](const QString &tab) {
            row(12, 12, {{40, tab}, {300, "Mail"}, {540, "Calendar"}});
            put(100, 50, 12, "example.com/harbour/crane?id=1");
        };
        auto read = [&](const QString &window) {
            const auto text = ScreenText::fromWords(ScreenText::withoutSheets(
                ScreenContent::pick(std::exchange(words, {}), ScreenContent::title(window)), 1));
            QStringList said;
            for (const Paragraph &paragraph : text.book()->chapters.first().paragraphs)
                said << paragraph.text;
            return said;
        };
        const QString met = "The committee met on Tuesday to agree on the plan for the old harbour.";
        const QString crane = "The first question was the crane, which has not lifted a thing since spring.";
        const QString lamp = "Two boats reported that the lamp goes out when it rains, so it will be replaced.";

        // An editor whose document is too short to scroll: all of its window
        // was taken. Its name is said, as it isn't written on the page.
        auto editor = [&] {
            browser("Harbour meeting - G");
            row(100, 17, {{60, "Harbour meeting"}, {1500, "Share"}});
            row(130, 11, {{60, "File"}, {100, "Edit"}, {140, "View"}, {180, "Insert"}, {230, "Format"}, {290, "Tools"}});
            row(165, 11, {{50, "100%"}, {110, "Normal text"}, {210, "Arial"}, {270, "11"}, {1400, "Editing"}});
            row(195, 9, {{560, "1"}, {660, "2"}, {760, "3"}, {860, "4"}, {960, "5"}});
            row(240, 11, {{20, "Document tabs"}});
            row(270, 11, {{20, "Tab 1"}});
        };
        editor();
        row(301, 11, {{20, "Decisions"}});
        put(560, 300, 20, "Decisions");
        put(560, 350, 14, met);
        put(560, 390, 14, crane);
        QCOMPARE(read("Harbour meeting - Google Docs - Google Chrome"), QStringList({"Harbour meeting", "Decisions", met, crane}));
        // The same with nothing but a list on it.
        editor();
        put(560, 300, 14, "Milk");
        put(560, 330, 14, "Two lemons");
        put(560, 360, 14, "Bread");
        const QString list = read("Harbour meeting - Google Docs - Google Chrome").join(' ');
        QCOMPARE(list, QString("Harbour meeting Milk Two lemons Bread"));
        // A name the document begins with is said once.
        put(560, 300, 20, "Harbour meeting");
        put(560, 350, 14, met);
        QCOMPARE(read("Harbour meeting - Google Docs - Google Chrome"), QStringList({"Harbour meeting", met}));

        // A long name in the editor's bar is over the text, and still not in it.
        const QString name = "Everything we agreed on for the old harbour and its crane in the spring of this year";
        browser("Everything we agreed");
        put(60, 100, 17, name);
        row(130, 11, {{60, "File"}, {100, "Edit"}, {140, "View"}, {180, "Insert"}, {230, "Format"}, {290, "Tools"}});
        put(560, 300, 14, met);
        put(560, 340, 14, crane);
        QCOMPARE(read(name + " - Google Docs - Google Chrome").join('\n'), QStringList({name, met, crane}).join('\n'));

        // A newspaper: its sections, a panel beside the text, buttons, a
        // caption the text runs around, and what is at its foot.
        auto news = [&] {
            row(20, 14, {{40, "The Coast Times"}, {240, "News"}, {320, "Sport"}, {400, "Weather"}, {490, "Culture"}});
            put(300, 90, 12, "Home > News > The harbour gets a new crane");
            put(300, 130, 36, "The harbour gets");
            put(300, 172, 36, "a new crane");
            row(230, 13, {{300, "By Ana Prado"}, {480, "Share"}, {560, "Save"}, {640, "12 comments"}});
            const QStringList panel{"Most read", "Five boats for beginners", "Why the ferry is late", "The best fish soup"};
            for (int i = 0; i < panel.size(); ++i)
                put(1100, 134 + i * 31, 14, panel.at(i), 7);
            put(300, 280, 16, met);
            put(300, 306, 16, "Nobody objected.");
            put(300, 350, 16, "The new machine is a smaller one,");
            put(300, 376, 16, "and the pier stays open while it is");
            put(300, 402, 16, "Assembled by its makers in the spring.");
            put(670, 357, 12, "The pier seen from the", 9);
            put(670, 373, 12, "north side at low tide", 9);
            put(670, 389, 12, "on a clear day", 9);
            put(300, 450, 16, crane);
            put(300, 500, 24, "What comes next");
            put(300, 540, 16, lamp);
        };
        const QStringList article{"The harbour gets a new crane", met + " Nobody objected.",
                                  "The new machine is a smaller one, and the pier stays open while it is Assembled by its makers in the spring.",
                                  crane, "What comes next", lamp};
        news();
        put(300, 700, 12, "About us");
        row(720, 12, {{300, "Contact"}, {420, "Privacy"}, {540, "Terms"}});
        put(300, 750, 12, "© 2026 The Coast Times and its owners in the city");
        // One to a line, so a difference shows where it is.
        QCOMPARE(read("The harbour gets a new crane | The Coast Times - Google Chrome").join('\n'), article.join('\n'));
        // With no title to go by, from under the last bar.
        news();
        const QStringList untitled = read("");
        QVERIFY2(untitled.contains(met + " Nobody objected.") && untitled.last() == lamp, qPrintable(untitled.join('/')));
        QVERIFY2(untitled.filter("Sport").isEmpty() && untitled.filter("ferry").isEmpty() && untitled.filter("tide").isEmpty(),
                 qPrintable(untitled.join('/')));

        // What is the text's own stays: a table, code with a remark beside
        // it, and a short line at the end.
        put(300, 100, 24, "Prices of the harbour");
        put(300, 150, 16, met);
        row(200, 16, {{300, "Boat"}, {500, "Day"}, {640, "Month"}});
        row(226, 16, {{300, "Small"}, {500, "12"}, {640, "200"}});
        row(252, 16, {{300, "Large"}, {500, "30"}, {640, "480"}});
        put(300, 300, 16, crane);
        put(300, 340, 16, "bool open = true;");
        put(560, 340, 16, "// the pier is open for all of the boats now");
        put(300, 380, 16, lamp);
        put(300, 420, 16, "The end");
        const QString prices = read("Prices of the harbour - Google Chrome").join(' ');
        QCOMPARE(prices, QString("Prices of the harbour %1 Boat Day Month Small 12 200 Large 30 480 %2 bool open = true; "
                                 "// the pier is open for all of the boats now %3 The end").arg(met, crane, lamp));

        // Two columns of a paper are both its text.
        for (int i = 0; i < 6; ++i)
            put(100, 100 + i * 24, 14, met.left(60), 1);
        for (int i = 0; i < 6; ++i)
            put(700, 100 + i * 24, 14, lamp.left(60), 2);
        const QString paper = read("paper.pdf").join(' ');
        QCOMPARE(paper.count("committee"), 6);
        QCOMPARE(paper.count("boats"), 6);
        QVERIFY(paper.lastIndexOf("committee") < paper.indexOf("boats"));

        // Not a sentence in it and not a browser's: all of it, as it was.
        row(100, 14, {{40, "Volume"}, {200, "Bass"}, {360, "Treble"}});
        QCOMPARE(read("Mixer").join(' '), QString("Volume Bass Treble"));
        QVERIFY(ScreenContent::pick({}, {}).isEmpty());
    }

    // A site's banner scrolls away, and only then do its menu and the panels
    // on both sides stay where they are: most of what there is to see moves
    // less than the text does.
    void scrollingFollowsTheTextAndNotThePanels() {
        ScrollFixture fixture = scrollFixtures().first();
        const QImage page = fixture.page;
        const int banner = 91, wide = 1100, left = 330;
        fixture.page = QImage(wide, page.height() + banner + 40, QImage::Format_RGB32);
        fixture.view = [=](int y) {
            QImage view(wide, ScrollFixture::ViewHeight, QImage::Format_RGB32);
            view.fill(Qt::white);
            QPainter painter(&view);
            QFont font("DejaVu Sans");
            font.setPixelSize(14);
            painter.setFont(font);
            painter.drawImage(left, banner + 40 - y, page.copy(40, 0, 440, page.height()));
            const int stuck = qMax(0, banner - y);
            painter.fillRect(0, stuck - banner, wide, banner, QColor("#e8eef8"));
            painter.drawText(400, stuck - 40, "Learn from our partner");
            painter.fillRect(0, stuck, wide, 40, QColor("#f4f4f4"));
            for (int i = 0; i < 9; ++i)
                painter.drawText(20 + i * 118, stuck + 26, QString("Menu %1").arg(i * 7));
            for (int i = 0; i < 22; ++i) {
                painter.drawText(14, stuck + 70 + i * 24, QString("Guide to part %1 of all").arg(i * 13));
                painter.drawText(820, stuck + 70 + i * 24, QString("In this article, step %1").arg(i * 17));
            }
            return view;
        };
        FakePlace place(fixture, 0);
        ScreenScroll scroll(&place);
        scroll.hurryForTests(15);
        QSignalSpy finished(&scroll, &ScreenScroll::finished);
        scroll.start(0, 0, {});
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 60000);
        QCOMPARE(finished.first().first().value<ScreenScroll::End>(), ScreenScroll::Bottom);
        QVERIFY2(scroll.area().left() > 170 && scroll.area().right() < 900,
                 qPrintable(QString("%1 to %2").arg(scroll.area().left()).arg(scroll.area().right())));
        QCOMPARE(scroll.area().top() + scroll.page().height(), fixture.page.height());
        QVERIFY(scroll.restored());
    }

    // A document whose last sheet has an empty table and nothing else: how
    // far it went there can't be told, and nothing is missing all the same.
    void aBlankLastSheetIsTheEnd_data() {
        QTest::addColumn<bool>("covered");
        QTest::addColumn<bool>("words");
        QTest::addColumn<int>("height");
        QTest::newRow("blank") << false << false << 2700;
        QTest::newRow("blank, under the bar") << true << false << 2700;
        // With words that came into sight, or blank for longer than the
        // window is tall, it can't be sure, and says so.
        QTest::newRow("words") << false << true << 2700;
        QTest::newRow("a long blank") << false << false << 3400;
    }
    void aBlankLastSheetIsTheEnd() {
        QFETCH(bool, covered);
        QFETCH(bool, words);
        QFETCH(int, height);
        const bool sure = !words && height < 3000;
        ScrollFixture fixture = scrollFixtures().first();
        QImage page(720, height, QImage::Format_RGB32);
        page.fill(Qt::white);
        {
            QPainter painter(&page);
            painter.drawImage(0, 0, fixture.page.copy(0, 0, 720, 2000));
            QFont font("DejaVu Sans");
            font.setPixelSize(15);
            painter.setFont(font);
            for (int row = 0; row <= (words ? 17 : 3); ++row) {
                painter.drawLine(60, 2100 + row * 32, 660, 2100 + row * 32);
                if (words && row < 17)
                    painter.drawText(70, 2121 + row * 32, "Copper kettle");
            }
        }
        fixture.page = page;
        fixture.view = [page](int y) { return page.copy(0, y, 720, ScrollFixture::ViewHeight); };
        FakePlace place(fixture, 300);
        if (covered)
            place.covered = QRect(160, 540, 400, 46);
        ScreenScroll scroll(&place);
        scroll.hurryForTests(15);
        QSignalSpy finished(&scroll, &ScreenScroll::finished);
        scroll.start(covered ? 66 : 0, 0, {});
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 60000);
        QCOMPARE(finished.first().first().value<ScreenScroll::End>(), sure ? ScreenScroll::Bottom : ScreenScroll::Lost);
        // All that is written is there, and each row where it was.
        const QImage taken = scroll.page().copy(QRect(QPoint(), scroll.page().size()));
        QVERIFY(taken.height() >= 2200);
        QCOMPARE(taken.copy(0, 0, taken.width(), 2200), page.copy(scroll.area().left(), 0, taken.width(), 2200));
        if (sure)
            QVERIFY(place.turns < 40);
    }

    // A browser's window that doesn't scroll, read from its picture.
    void windowsAreReadWithoutTheirMenus() {
        QTemporaryDir tools, runtime("/dev/shm/omareader-tests-XXXXXX");
        ScreenSession::Problem problem;
        auto session = ScreenSession::open(&problem, runtime.path());
        if (!session || !PdfOcr::installedLanguages(PdfOcr::tesseract()).contains("eng"))
            QSKIP("There is no directory in memory, or no tesseract, to test with.");
        fakeKoko(tools);
        const QStringList lines{"The committee met on Tuesday to agree on the plan for the harbour.",
                                "Everyone who works on the pier was invited, and most of them came.",
                                "The old crane has not lifted anything since the spring."};
        auto draw = [&](bool heading) {
            QImage screen(1200, 700, QImage::Format_RGB888);
            screen.fill(QColor("#f9fbfd"));
            QPainter painter(&screen);
            auto put = [&](int x, int y, int size, const QString &text, const QColor &ink = Qt::black) {
                QFont font("DejaVu Sans");
                font.setPixelSize(size);
                painter.setFont(font);
                painter.setPen(ink);
                painter.drawText(x, y, text);
            };
            painter.fillRect(0, 0, 1200, 84, QColor("#dee1e6"));
            put(40, 26, 13, "Harbour meeting");
            put(290, 26, 13, "Mailbox");
            put(520, 26, 13, "Calendar");
            put(120, 66, 14, "docs.example.com/document/crane");
            for (int i = 0; i < 6; ++i)
                put(60 + i * 70, 116, 14, QString("File Edit View Insert Format Tools").split(' ').at(i));
            put(20, 180, 14, "Document tabs");
            put(20, 210, 14, "Outline");
            painter.fillRect(330, 140, 760, 560, Qt::white);
            // Much larger than the text, as a document's title is.
            if (heading)
                put(400, 196, 42, "Harbour meeting");
            for (int i = 0; i < lines.size(); ++i)
                put(400, 230 + i * 26, 16, lines.at(i));
            painter.end();
            QVERIFY(screen.save(tools.filePath("screen.ppm"), "PPM"));
        };
        draw(false);
        for (const auto &[name, script] : QList<std::pair<QString, QByteArray>>{
                 {"grim", "#!/bin/sh\ncat '" + tools.filePath("screen.ppm").toUtf8() + "'\n"}, {"slurp", "#!/bin/sh\nexit 1\n"}}) {
            write(tools.filePath(name), script);
            QFile::setPermissions(tools.filePath(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
        const PathPrefix path(tools.path());
        QSettings().setValue("voice/koko", tools.filePath("koko"));
        QSettings().setValue("voice/models", tools.path());
        FakeDesk desk;
        desk.list = {{"FAKE-1", QRect(0, 0, 1200, 700)}};
        desk.target.title = "Harbour meeting - Google Docs - Google Chrome";
        ScreenReader reader(session->directory(), &desk, nullptr);
        reader.keepQuietForTests();
        reader.begin(QRect(0, 0, 1200, 700), true);
        QTRY_VERIFY_WITH_TIMEOUT(!reader.text().isEmpty(), 30000);
        QStringList said;
        for (const Paragraph &paragraph : reader.text().book()->chapters.first().paragraphs)
            said << paragraph.text;
        QCOMPARE(said.join(' '), "Harbour meeting " + lines.join(' '));
        // The title is said and nothing lit; the text is lit where it is.
        reader.narrator()->showForTests(Narrator::Paused, 0, 0);
        QVERIFY(reader.sentence().isEmpty() && reader.word().isEmpty());
        reader.narrator()->showForTests(Narrator::Paused, 1, 0);
        QCOMPARE(reader.word().size(), 1);
        const QRectF lit = reader.word().first().toMap().value("rect").toRectF();
        QVERIFY(lit.contains(QPointF(410, 224)));

        // Without its whole page, a window that was clicked is read in the
        // same way, from the title when that is in sight.
        const auto read = [&](const QRect &region) {
            ScreenReader plain(session->directory(), &desk, nullptr);
            plain.keepQuietForTests();
            plain.begin(region);
            [&] { QTRY_VERIFY_WITH_TIMEOUT(!plain.text().isEmpty(), 30000); }();
            QStringList text;
            if (!plain.text().isEmpty())
                for (const Paragraph &paragraph : plain.text().book()->chapters.first().paragraphs)
                    text << paragraph.text;
            return text.join(' ');
        };
        const QRect all(0, 0, 1200, 700);
        desk.target.area = all;
        QCOMPARE(read(all), lines.join(' '));
        draw(true);
        QCOMPARE(read(all), "Harbour meeting " + lines.join(' '));
        // The desktop's bar over a window on the whole monitor isn't its.
        desk.target.area = QRect(0, 34, 1200, 666);
        QCOMPARE(read(all), "Harbour meeting " + lines.join(' '));
        // Of a part that was drawn, all of it, whatever it is.
        desk.target.area = all;
        const QString menus = read(QRect(0, 0, 1200, 130));
        QVERIFY2(menus.contains("Mailbox") && menus.contains("Format"), qPrintable(menus));
        // A terminal's window is its text.
        desk.target.terminal = true;
        QVERIFY(read(all).contains("Mailbox"));
    }

    void scrolledTextIsOneText() {
        auto line = [](int block, int paragraph, int number, double y, const QString &text) {
            QList<RecognisedWord> words;
            double x = 40;
            for (const QString &word : text.split(' ')) {
                words << RecognisedWord{word, QRectF(x, y, word.size() * 9.0, 18), 95, block, paragraph, number};
                x += (word.size() + 1) * 9.0;
            }
            return words;
        };
        // Cut between two lines of a paragraph, whose numbers start again.
        const auto joined = ScreenText::joined({line(1, 1, 1, 100, "The rain stopped just before the dawn and then the") ,
                                                line(1, 1, 1, 126, "Omarchy train crossed the river.") + line(1, 2, 1, 200, "Lunch is at noon.")});
        const ScreenText text = ScreenText::fromWords(joined);
        QCOMPARE(text.book()->chapters.first().paragraphs.size(), 2);
        QCOMPARE(text.book()->chapters.first().paragraphs.first().text,
                 QString("The rain stopped just before the dawn and then the Omarchy train crossed the river."));

        // Five sheets of 1100 rows: their header is read once, their numbers
        // never, and a sentence goes on from one sheet to the next.
        QList<QList<RecognisedWord>> sheets;
        for (int sheet = 0; sheet < 5; ++sheet) {
            const double top = sheet * 1100;
            sheets << line(1, 1, 1, top + 30, "Annual report of the harbour")
                          + line(2, 1, 1, top + 200, QString("Sheet %1 opens with a line that fills its width").arg(QChar('A' + sheet)))
                          + line(2, 2, 1, top + 900, "and then it ends with a line that also fills it")
                          + line(3, 1, 1, top + 1050, QString::number(sheet + 1));
        }
        QList<RecognisedWord> second = line(2, 1, 1, 1100 + 200, "which goes on here to the end of its sentence.");
        sheets[1] = line(1, 1, 1, 1100 + 30, "Annual report of the harbour") + second + line(3, 1, 1, 1100 + 1050, "2");
        const auto words = ScreenText::withoutSheets(ScreenText::joined(sheets), 1);
        QStringList paragraphs;
        const ScreenText report = ScreenText::fromWords(words);
        for (const Paragraph &paragraph : report.book()->chapters.first().paragraphs)
            paragraphs << paragraph.text;
        QCOMPARE(paragraphs.filter("Annual report").size(), 1);
        QVERIFY2(!paragraphs.contains("1") && !paragraphs.contains("4"), qPrintable(paragraphs.join('/')));
        QCOMPARE(paragraphs.filter("fills it which goes on here").size(), 1);
        // The same line three times at uneven places is what the page says.
        const auto refrain = line(1, 1, 1, 0, "Sing it again") + line(2, 1, 1, 700, "Sing it again") + line(3, 1, 1, 1900, "Sing it again");
        QCOMPARE(ScreenText::withoutSheets(refrain, 1).size(), 9);
    }

    void screenSessionsKeepToAPrivateDirectoryInMemory() {
        QTemporaryDir runtime("/dev/shm/omareader-tests-XXXXXX");
        if (!runtime.isValid() || !ScreenSession::isPrivate(runtime.path()))
            QSKIP("There is no directory in memory to test with.");
        ScreenSession::Problem problem;
        // Anything the least bit public, or not a directory of its own, is
        // refused, with no second choice.
        ::chmod(runtime.path().toUtf8().constData(), 0750);
        QVERIFY(!ScreenSession::open(&problem, runtime.path()));
        QCOMPARE(problem, ScreenSession::NoPrivateDirectory);
        ::chmod(runtime.path().toUtf8().constData(), 0700);
        QTemporaryDir plain;
        const QString link = plain.filePath("link");
        QVERIFY(QFile::link(runtime.path(), link));
        for (const QString &bad : {link, QString("/dev/shm"), QString("/proc"), runtime.filePath("nothing"), QString("relative")})
            QVERIFY2(!ScreenSession::open(&problem, bad), qPrintable(bad));

        // What a crash left goes; what isn't a session's stays, and so does
        // what a link by that name points to.
        QDir().mkpath(runtime.filePath("omareader-screen-old/voice"));
        write(runtime.filePath("omareader-screen-old/voice/sentences.txt"), "left behind");
        QDir().mkpath(runtime.filePath("other"));
        write(plain.filePath("kept"), "kept");
        QVERIFY(QFile::link(plain.path(), runtime.filePath("omareader-screen-link")));
        QString directory;
        {
            const auto session = ScreenSession::open(&problem, runtime.path());
            QVERIFY(session);
            directory = session->directory();
            QVERIFY(ScreenSession::isPrivate(directory));
            QVERIFY(!QFileInfo::exists(runtime.filePath("omareader-screen-old")));
            QVERIFY(QFileInfo::exists(runtime.filePath("other")) && QFileInfo::exists(plain.filePath("kept")));
            write(directory + "/something", "private");
            // One at a time, and the second leaves the first's alone.
            QVERIFY(!ScreenSession::open(&problem, runtime.path()));
            QCOMPARE(problem, ScreenSession::AlreadyReading);
            QVERIFY(QFileInfo::exists(directory + "/something"));
        }
        QVERIFY(!QFileInfo::exists(directory));
        QVERIFY(ScreenSession::open(&problem, runtime.path()));
    }

    void screenGuardEndsWhatACrashLeaves() {
        int channel[2];
        QCOMPARE(::pipe(channel), 0);
        // In a process of its own, as the guard changes the one it is in.
        const pid_t outer = ::fork();
        if (outer == 0) {
            const int status = ScreenSession::guard([&] {
                // Something a child of a child started and left running.
                if (::fork() == 0) {
                    ::setsid();
                    if (::fork() == 0) {
                        const pid_t self = ::getpid();
                        [[maybe_unused]] const auto n = ::write(channel[1], &self, sizeof self);
                        for (;;)
                            ::pause();
                    }
                    ::_exit(0);
                }
                ::usleep(100000);
                ::raise(SIGKILL);
                return 0;
            });
            ::_exit(status == ScreenSession::Crashed && ScreenSession::guard([] { return 7; }) == 7 ? 0 : 1);
        }
        pid_t left = 0;
        QCOMPARE(::read(channel[0], &left, sizeof left), ssize_t(sizeof left));
        int status = -1;
        QCOMPARE(::waitpid(outer, &status, 0), outer);
        QVERIFY(WIFEXITED(status) && WEXITSTATUS(status) == 0);
        QVERIFY(left > 1);
        QVERIFY(::kill(left, 0) != 0);
        ::close(channel[0]);
        ::close(channel[1]);
    }

    void sessionSynthesizerRemembersWhatWasSaid() {
        auto owned = std::make_unique<ToneSynthesizer>();
        ToneSynthesizer *voice = owned.get();
        SessionSynthesizer synth(std::move(owned));
        QList<int> heard;
        connect(&synth, &Synthesizer::sentenceReady, &synth, [&](int id) { heard << id; });
        QSignalSpy finished(&synth, &Synthesizer::finished);
        const QList<Synthesizer::Line> lines{{0, "One two."}, {1, "Three."}, {2, "Four five."}};
        synth.start({}, lines);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(heard, QList<int>({0, 1, 2}));
        QCOMPARE(voice->asked.size(), 3);
        // Going back asks the voice for nothing.
        synth.stop();
        synth.start({}, lines.mid(1));
        QTRY_COMPARE(finished.size(), 2);
        QCOMPARE(heard, QList<int>({0, 1, 2, 1, 2}));
        QCOMPARE(voice->asked.size(), 3);
        // Held, it waits; let go, it goes on.
        synth.start({}, lines);
        synth.setHeld(true);
        QTest::qWait(30);
        QCOMPARE(heard.size(), 5);
        synth.setHeld(false);
        QTRY_COMPARE(heard.size(), 8);
        // Stopped, it says nothing more.
        synth.start({}, lines);
        synth.stop();
        QTest::qWait(30);
        QCOMPARE(heard.size(), 8);
        QVERIFY(!synth.isRunning());
    }

    // Everything a reading touches, with a phrase to look for afterwards.
    // A long page's speech is hours of it: what is far away is forgotten,
    // and said again when it is asked for.
    void sessionSynthesizerForgetsWhatIsFarAway() {
        auto owned = std::make_unique<ToneSynthesizer>();
        SessionSynthesizer synth(std::move(owned));
        QList<int> ready;
        connect(&synth, &Synthesizer::sentenceReady, &synth, [&](int id, const SpokenSentence &sentence) {
            QVERIFY(!sentence.audio.samples.isEmpty());
            ready << id;
        });
        QSignalSpy finished(&synth, &Synthesizer::finished);
        QList<Synthesizer::Line> lines;
        for (int i = 0; i < 30; ++i)
            lines.append({i, QString("Sentence number %1.").arg(i)});
        QVERIFY(synth.start({}, lines.mid(0, 1)));
        QTRY_COMPARE(finished.count(), 1);
        const qint64 one = synth.bytes();
        QVERIFY(one > 0);
        synth.setMostBytesForTests(one * 6);
        QVERIFY(synth.start({}, lines));
        QTRY_COMPARE(finished.count(), 2);
        QCOMPARE(ready.size(), 31);
        QVERIFY2(synth.bytes() <= one * 7, qPrintable(QString("%1 of %2").arg(synth.bytes()).arg(one)));
        // Back at the start, which has gone from memory.
        ready.clear();
        QVERIFY(synth.start({}, lines.mid(0, 4)));
        QTRY_COMPARE(finished.count(), 3);
        QCOMPARE(ready, (QList<int>{0, 1, 2, 3}));
        QVERIFY(synth.bytes() <= one * 7);
    }

    void screenReadingLeavesNoTrace_data() {
        QTest::addColumn<QByteArray>("line");
        QTest::addColumn<bool>("early");
        QTest::newRow("read or refused") << QByteArray("Zanzibarquokka") << false;
        QTest::newRow("cancelled early") << QByteArray("Zanzibarquokka") << true;
    }
    void screenReadingLeavesNoTrace() {
        QFETCH(QByteArray, line);
        QFETCH(bool, early);
        QTemporaryDir tools, temporary, runtime("/dev/shm/omareader-tests-XXXXXX");
        ScreenSession::Problem problem;
        auto session = ScreenSession::open(&problem, runtime.path());
        if (!session)
            QSKIP("There is no directory in memory to test with.");
        fakeKoko(tools);
        QImage screen(1200, 900, QImage::Format_RGB888); // 800 x 600 at 1.5x
        screen.fill(Qt::white);
        QVERIFY(screen.save(tools.filePath("screen.ppm"), "PPM"));
        auto tool = [&](const QString &name, const QByteArray &script) {
            write(tools.filePath(name), "#!/bin/sh\n" + script);
            QFile::setPermissions(tools.filePath(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        };
        tool("omarchy-capture-region", "echo \"$*\" > '" + tools.filePath("picker").toUtf8()
                                           + "'\nsleep 60 >/dev/null 2>&1 &\necho $! | tee '"
                                           + tools.filePath("freeze").toUtf8() + "'\necho '200,100 300x200'\n");
        tool("slurp", "exit 9\n");
        tool("hyprpicker", "exit 9\n");
        tool("grim", "echo \"$*\" > '" + tools.filePath("grim-args").toUtf8() + "'\ncat '" + tools.filePath("screen.ppm").toUtf8() + "'\n");
        tool("tesseract", "if [ \"$1\" = --list-langs ]; then echo eng; exit 0; fi\n"
                          "echo \"$*\" > '" + tools.filePath("tesseract-args").toUtf8() + "'\nhead -c 2 > '"
                              + tools.filePath("tesseract-in").toUtf8() + "'\ncat > /dev/null\necho '" + line + "' >&2\n"
                          "printf '5\\t1\\t1\\t1\\t1\\t1\\t40\\t40\\t200\\t40\\t95\\t" + line + "\\n5\\t1\\t1\\t1\\t1\\t2\\t260\\t40\\t90\\t40\\t95\\tends.\\n'\n");
        const PathPrefix path(tools.path());
        const auto restore = qScopeGuard([saved = qgetenv("TMPDIR"), had = qEnvironmentVariableIsSet("TMPDIR")] {
            had ? qputenv("TMPDIR", saved) : qunsetenv("TMPDIR");
            QSettings().remove("voice");
        });
        qputenv("TMPDIR", temporary.path().toUtf8());
        QSettings().setValue("voice/koko", tools.filePath("koko"));
        QSettings().setValue("voice/models", tools.path());
        QSettings().setValue("voice/engine", "qwen");
        QSettings().sync();
        QGuiApplication::clipboard()->setText("mine");
        QStringList keptBefore;
        QDirIterator before(m_home.path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (before.hasNext())
            if (const QString file = before.next().mid(m_home.path().size()); file.contains("omareader"))
                keptBefore << file;

        FakeDesk desk;
        Theme theme(tools.path());
        {
            ScreenReader reader(session->directory(), &desk, &theme);
            QSignalSpy closed(&reader, &ScreenReader::closed);
            bool written = false; // whether the voice was given its file, where it should be
            connect(reader.narrator(), &Narrator::stateChanged, &reader, [&] {
                written = written || !filesHolding(session->directory(), line).isEmpty();
            });
            QSize size;
            QRectF region;
            connect(&reader, &ScreenReader::stateChanged, &reader, [&] {
                if (reader.state() != ScreenReader::Recognising)
                    return;
                size = reader.picture().size();
                region = reader.region();
                if (early)
                    QMetaObject::invokeMethod(&reader, &ScreenReader::close, Qt::QueuedConnection);
            });
            reader.begin();
            QTRY_VERIFY(!size.isEmpty());
            // The freeze is let go as soon as the picture is taken.
            QFile freeze(tools.filePath("freeze"));
            QVERIFY(freeze.open(QIODevice::ReadOnly));
            const pid_t frozen = freeze.readAll().trimmed().toInt();
            QVERIFY(frozen > 1);
            QTRY_VERIFY(::kill(frozen, 0) != 0 || QFileInfo("/proc/" + QString::number(frozen) + "/exe").symLinkTarget().isEmpty());
            QVERIFY(!desk.hidden);
            // The picture is only what was picked, at its place on the output.
            QCOMPARE(size, QSize(450, 300));
            QCOMPARE(region, QRectF(100, 50, 300, 200));
            if (early) {
                QTRY_COMPARE(closed.size(), 1);
                QCOMPARE(closed.first().first().toInt(), 0);
                QVERIFY(!written);
            } else {
                // Read to the end, or, with nothing to play it on, refused.
                QTRY_VERIFY_WITH_TIMEOUT(!closed.isEmpty() || reader.state() == ScreenReader::Failed, 10000);
                if (reader.state() == ScreenReader::Failed) {
                    QCOMPARE(reader.message(), QString("There is no audio output device to read aloud through."));
                    reader.close();
                    QCOMPARE(closed.first().first().toInt(), 1);
                } else {
                    QCOMPARE(closed.first().first().toInt(), 0);
                    QVERIFY(written);
                }
            }
            QVERIFY(reader.picture().isNull() && reader.text().isEmpty() && reader.word().isEmpty());
            QVERIFY(!reader.message().contains(line));
        }
        QFile given(tools.filePath("picker")), captured(tools.filePath("grim-args"));
        QVERIFY(given.open(QIODevice::ReadOnly) && captured.open(QIODevice::ReadOnly));
        QCOMPARE(given.readAll().trimmed(), QByteArray("smart --keep-freeze"));
        QCOMPARE(captured.readAll().trimmed(), QByteArray("-o FAKE-1 -t ppm -"));

        // Nothing in the user's files, settings, temporary files or
        // clipboard, and once the session goes, nothing in memory either.
        QSettings().sync();
        QCOMPARE(QSettings().value("voice/engine").toString(), QString("qwen"));
        QCOMPARE(filesHolding(m_home.path(), line), QStringList());
        QCOMPARE(filesHolding(m_settings.path(), line), QStringList());
        // Nor any file of its own, such as a cache or a library; graphics
        // drivers keep theirs there as they please.
        QStringList made;
        QDirIterator it(m_home.path(), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext())
            if (const QString file = it.next().mid(m_home.path().size()); file.contains("omareader"))
                made << file;
        QVERIFY2(made == keptBefore, qPrintable(made.join(' ')));
        QCOMPARE(QDir(temporary.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList());
        QCOMPARE(QGuiApplication::clipboard()->text(), QString("mine"));
        session.reset();
        QCOMPARE(QDir(runtime.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
                 QStringList{"omareader-screen.lock"});
    }

    // Without Omarchy's picker, slurp's own, which reads its input to the
    // end before it shows anything.
    void screenPicksWithPlainSlurp() {
        QTemporaryDir dir;
        auto tool = [&](const QString &name, const QByteArray &script) {
            write(dir.filePath(name), "#!/bin/sh\n" + script);
            QFile::setPermissions(dir.filePath(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        };
        tool("slurp", "while read -r line; do :; done\n[ $# = 0 ] && echo '-5,6 70x80'\n");
        const PathPrefix path(dir.path(), true);
        ScreenCapture::Tools tools = ScreenCapture::Tools::find();
        QCOMPARE(tools.missing, QStringList{"grim"});
        QVERIFY(!tools.freezes);
        ScreenCapture capture;
        QSignalSpy picked(&capture, &ScreenCapture::picked), cancelled(&capture, &ScreenCapture::cancelled),
            failed(&capture, &ScreenCapture::failed);
        capture.pick(tools);
        QTRY_COMPARE(picked.size(), 1);
        QCOMPARE(picked.first().first().toRect(), QRect(-5, 6, 70, 80));
        tool("slurp", "exit 1\n");
        capture.pick(tools);
        QTRY_COMPARE(cancelled.size(), 1);
        tool("grim", "exit 3\n");
        capture.capture(ScreenCapture::Tools::find(), "FAKE-1");
        QTRY_COMPARE(failed.size(), 1);
    }

    // What Kokoros prints can quote the text it failed on.
    void privateVoiceErrorsNeverQuote() {
        QTemporaryDir dir, runs;
        KokoroRunner runner;
        KokoroRunner::Options options;
        options.setup = fakeKoko(dir);
        options.voice = "af_heart";
        QString said;
        connect(&runner, &KokoroRunner::sentenceFailed, &runner, [&](int, const QString &message) { said += message; });
        QSignalSpy finished(&runner, &KokoroRunner::finished);
        runner.start(options, {{0, "FAIL"}});
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(said, QString("boom"));
        said.clear();
        options.privateDirectory = runs.path();
        runner.start(options, {{0, "FAIL"}, {1, "CRASH"}});
        QCOMPARE(QDir(runs.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 1);
        QTRY_COMPARE(finished.size(), 2);
        QCOMPARE(said, QString());
        QCOMPARE(finished.last().at(1).toString(), QString("Kokoros stopped unexpectedly (exit code 3)."));
        runner.stop();
        QCOMPARE(QDir(runs.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).size(), 0);
        // No private directory, no voice: never the usual one instead.
        options.privateDirectory = runs.filePath("gone");
        QVERIFY(!runner.start(options, {{0, "Hello"}}));
    }

    void transientNarratorSavesNothing() {
        QTemporaryDir dir;
        VoiceSettings voice = VoiceSettings::recommended(Engine::Kokoro);
        AudioCache cache(dir.filePath("audio"));
        Narrator narrator;
        narrator.setAudioCache(&cache);
        narrator.setTransient(voice, dir.filePath("private"));
        auto book = std::make_shared<Book>(sampleBook(dir.filePath("book.txt")));
        narrator.setBook(book);
        narrator.setSpeed(1.7);
        narrator.setVoice("bf_emma");
        narrator.setEngine(Engine::Qwen);
        narrator.resetTuning();
        QCOMPARE(narrator.engine(), QString(Engine::Kokoro));
        QCOMPARE(narrator.speed(), 1.7);
        QCOMPARE(VoiceSettings::load(Engine::Kokoro).speed, voice.speed);
        QCOMPARE(VoiceSettings::load(Engine::Kokoro).voice, voice.voice);
        QVERIFY(!QFileInfo::exists(dir.filePath("audio")));
        QCOMPARE(narrator.synthesisOptions().privateDirectory, dir.filePath("private"));
    }

    void screenHighlightKeepsLettersReadable() {
        QImage piece(60, 20, QImage::Format_RGB32);
        piece.fill(QColor("#101014"));
        for (int y = 5; y < 15; ++y)
            for (int x = 10; x < 14; ++x)
                piece.setPixelColor(x, y, QColor("#c0c0c8"));
        const QImage lit = ScreenImage::recoloured(piece, QColor("#ffd60a"), Qt::black);
        QCOMPARE(lit.pixelColor(2, 2), QColor("#ffd60a"));
        QCOMPARE(lit.pixelColor(11, 8), QColor(Qt::black));
        const QImage tinted = ScreenImage::tinted(piece, QColor("#ffd60a"), 0.25);
        QCOMPARE(tinted.pixelColor(11, 8), QColor("#c0c0c8")); // the letter as it was
        QVERIFY(tinted.pixelColor(2, 2).red() > 60 && tinted.pixelColor(2, 2).blue() < 20);
        // Bare page stays bare rather than its noise turning into marks.
        QImage bare(20, 20, QImage::Format_RGB32);
        bare.fill(Qt::white);
        bare.setPixelColor(5, 5, QColor(252, 252, 252));
        QVERIFY(ScreenImage::recoloured(bare, Qt::blue, Qt::white).pixelColor(5, 5).blue() > 240);
        QVERIFY(ScreenImage::recoloured(bare, Qt::blue, Qt::white).pixelColor(5, 5).red() < 60);
        QCOMPARE(ScreenImage::recoloured(piece, Qt::blue, Qt::white, 5).pixelColor(0, 0).alpha(), 0);
    }

    // The view as it is drawn: the frozen picture exactly where it was
    // taken, the word lit on it, and nothing over the rest of the screen.
    void screenViewDrawsTheWordWhereItIs() {
        QTemporaryDir tools, runtime("/dev/shm/omareader-tests-XXXXXX");
        ScreenSession::Problem problem;
        auto session = ScreenSession::open(&problem, runtime.path());
        if (!session || !PdfOcr::installedLanguages(PdfOcr::tesseract()).contains("eng"))
            QSKIP("There is no directory in memory, or no tesseract, to test with.");
        fakeKoko(tools);
        // An 800 x 600 output at 0,0 with a page of prose on it.
        QImage screen(800, 600, QImage::Format_RGB888);
        screen.fill(QColor("#dfe6e9"));
        const QImage page = screenFixtures().first().picture;
        QPainter painter(&screen);
        painter.drawImage(60, 40, page);
        painter.end();
        QVERIFY(screen.save(tools.filePath("screen.ppm"), "PPM"));
        for (const auto &[name, script] : QList<std::pair<QString, QByteArray>>{
                 {"grim", "#!/bin/sh\ncat '" + tools.filePath("screen.ppm").toUtf8() + "'\n"}, {"slurp", "#!/bin/sh\nexit 1\n"}}) {
            write(tools.filePath(name), script);
            QFile::setPermissions(tools.filePath(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
        const PathPrefix path(tools.path());
        QSettings().setValue("voice/koko", tools.filePath("koko"));
        QSettings().setValue("voice/models", tools.path());
        FakeDesk desk;
        desk.list = {{"FAKE-1", QRect(0, 0, 800, 600)}};
        QDir(tools.path()).mkpath("theme");
        write(tools.filePath("theme/colors.toml"), "accent = \"#1e66f5\"\n");
        Theme theme(tools.path());
        ScreenReader reader(session->directory(), &desk, &theme);
        ScreenWindow window(&reader, &theme, {800, 600});
        QVERIFY(window.view && QTest::qWaitForWindowExposed(&window.window));

        const QRect region(80, 50, 640, 300);
        reader.keepQuietForTests();
        reader.begin(region);
        QTRY_VERIFY_WITH_TIMEOUT(!reader.text().isEmpty(), 15000);
        // Held on the fifth word of the first sentence: "before".
        reader.narrator()->showForTests(Narrator::Paused, 0, 4);
        const QImage image = window.grab("screen-word");
        QCOMPARE(image.size(), QSize(800, 600));
        const QColor accent("#1e66f5");
        QRect lit;
        int wrong = 0;
        const QVariantMap word = reader.word().value(0).toMap();
        const QRect box = word.value("rect").toRectF().toRect();
        QList<QRect> tints;
        for (const QVariant &part : reader.sentence())
            tints << part.toMap().value("rect").toRectF().toRect();
        for (int y = region.top(); y <= region.bottom(); ++y)
            for (int x = region.left(); x <= region.right(); ++x) {
                const QColor c = image.pixelColor(x, y);
                if (c == accent)
                    lit |= QRect(x, y, 1, 1);
                const bool covered = std::any_of(tints.cbegin(), tints.cend(), [&](const QRect &r) { return r.contains(x, y); });
                if (!covered)
                    wrong += c != screen.pixelColor(x, y);
            }
        QCOMPARE(wrong, 0);
        QCOMPARE(lit, box);
        // That is where "before" is drawn: its letters are inside the box,
        // and the pixels just outside it are page.
        QCOMPARE(reader.text().book()->sentenceWords(0).at(4), QString("before"));
        QFont font("DejaVu Sans");
        font.setPixelSize(16);
        const QFontMetricsF metrics(font);
        const double left = 60 + 40 + metrics.horizontalAdvance("The rain stopped just ");
        const double right = left + metrics.horizontalAdvance("before");
        QVERIFY2(std::abs(box.left() + 2 - left) <= 2.5 && std::abs(box.right() - 1 - right) <= 2.5,
                 qPrintable(QString("%1..%2 against %3..%4").arg(box.left()).arg(box.right()).arg(left).arg(right)));
        // Off the picture and the bar, the desktop shows through.
        QCOMPARE(image.pixelColor(20, 20), QColor(Qt::red));
        QCOMPARE(image.pixelColor(780, 590), QColor(Qt::red));
        const QVariantList blocked = window.view->property("blocked").toList();
        QCOMPARE(blocked.size(), 2);
        QCOMPARE(blocked.first().toRectF(), QRectF(region));
        QVERIFY(blocked.last().toRectF().top() > region.bottom());

        // The keys: Space goes on, Esc closes.
        QTest::keyClick(&window.window, Qt::Key_Space);
        QVERIFY(reader.narrator()->state() != Narrator::Paused);
        QSignalSpy closed(&reader, &ScreenReader::closed);
        QTest::keyClick(&window.window, Qt::Key_Escape);
        QCOMPARE(closed.size(), 1);
        QCOMPARE(window.grab("screen-closed").pixelColor(400, 200), QColor(Qt::red));
        QSettings().remove("voice");
    }

    // A whole page, from the region to the word lit on it, in the window it
    // is drawn in: pages of the app before it, then of the page as it reads.
    void wholePagesAreReadAndFollowed() {
        QTemporaryDir tools, runtime("/dev/shm/omareader-tests-XXXXXX");
        ScreenSession::Problem problem;
        auto session = ScreenSession::open(&problem, runtime.path());
        if (!session || !PdfOcr::installedLanguages(PdfOcr::tesseract()).contains("eng"))
            QSKIP("There is no directory in memory, or no tesseract, to test with.");
        fakeKoko(tools);
        const auto fixtures = scrollFixtures();
        // A toolbar, a side panel and a scroll bar, in dark.
        const ScrollFixture fixture = *std::find_if(fixtures.cbegin(), fixtures.cend(), [](const ScrollFixture &f) {
            return f.name.startsWith("dark 16") && f.name.contains("header 3") && !f.name.contains("side 0") && !f.name.contains("footer")
                   && !f.name.contains("table") && !f.name.contains("pictures");
        });
        // An output of 760 x 720 with the app at 20,40 on it.
        int y = 700;
        auto show = [&] {
            QImage screen(760, 720, QImage::Format_RGB888);
            screen.fill(QColor("#dfe6e9"));
            QPainter painter(&screen);
            painter.drawImage(20, 40, fixture.view(y));
            painter.end();
            QSaveFile file(tools.filePath("screen.ppm"));
            QVERIFY(file.open(QIODevice::WriteOnly) && screen.save(&file, "PPM") && file.commit());
        };
        show();
        for (const auto &[name, script] : QList<std::pair<QString, QByteArray>>{
                 {"grim", "#!/bin/sh\ncat '" + tools.filePath("screen.ppm").toUtf8() + "'\n"}, {"slurp", "#!/bin/sh\nexit 1\n"}}) {
            write(tools.filePath(name), script);
            QFile::setPermissions(tools.filePath(name), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
        const PathPrefix path(tools.path());
        QSettings().setValue("voice/koko", tools.filePath("koko"));
        QSettings().setValue("voice/models", tools.path());
        FakeDesk desk;
        desk.list = {{"FAKE-1", QRect(0, 0, 760, 720)}};
        desk.scroll = [&](int notches) {
            y = qBound(0, y + notches * 60, fixture.end());
            show();
        };
        QDir(tools.path()).mkpath("theme");
        write(tools.filePath("theme/colors.toml"), "accent = \"#1e66f5\"\n");
        Theme theme(tools.path());
        ScreenReader reader(session->directory(), &desk, &theme);
        ScreenWindow window(&reader, &theme, {760, 720});
        QVERIFY(window.view && QTest::qWaitForWindowExposed(&window.window));
        reader.keepQuietForTests();
        const QRect region(20, 40, ScrollFixture::ViewWidth, ScrollFixture::ViewHeight);

        // First what shows, and from there the whole page with W.
        reader.begin(region);
        QTRY_VERIFY_WITH_TIMEOUT(!reader.text().isEmpty(), 15000);
        QVERIFY(!reader.whole());
        QVERIFY(desk.turned.isEmpty());
        QTest::keyClick(&window.window, Qt::Key_W);
        QCOMPARE(reader.state(), ScreenReader::Capturing);
        QVERIFY(reader.text().isEmpty());
        // While it is taken the page is left as it is, with the bar beside it.
        const QImage taking = window.grab("whole-taking");
        QCOMPARE(taking.pixelColor(400, 300), QColor(Qt::red));
        QVERIFY(window.view->findChild<QQuickItem *>("screenBar")->isVisible());
        QVERIFY(window.view->findChild<QQuickItem *>("screenBar")->y() >= region.bottom());
        QCOMPARE(window.view->property("blocked").toList().first().toRectF(), QRectF(0, 0, 760, 720));
        QTRY_VERIFY_WITH_TIMEOUT(!reader.text().isEmpty(), 60000);
        QVERIFY(reader.whole());
        QCOMPARE(reader.notice(), QString());
        QVERIFY(std::abs(y - 700) <= 30);
        // Below the letters in the toolbar, at least.
        QVERIFY2(reader.region().top() >= 40 + 34 && reader.region().left() >= 20,
                 qPrintable(QString("%1,%2 %3").arg(reader.region().left()).arg(reader.region().top()).arg(fixture.name)));
        // Every numbered line, once and in order.
        QString said;
        for (const Paragraph &paragraph : reader.text().book()->chapters.first().paragraphs)
            said += paragraph.text + ' ';
        QList<int> numbers;
        static const QRegularExpression number(R"(\b(\d{1,3})\b)");
        for (auto it = number.globalMatch(said); it.hasNext();)
            numbers << it.next().captured(1).toInt();
        QVERIFY(numbers.size() > 80);
        QVERIFY2(std::is_sorted(numbers.cbegin(), numbers.cend()), qPrintable(said.left(2000)));
        QVERIFY(!said.contains("Fixture") && !said.contains("Tools"));

        // The page is drawn as it was, with the word lit where it is, and
        // moves along with the reading.
        auto *pages = window.view->findChild<QQuickItem *>("screenPages");
        const QColor accent("#1e66f5");
        const int left = int(reader.region().left()), top = int(reader.region().top());
        for (const int sentence : {0, reader.text().book()->sentenceCount() - 1}) {
            reader.narrator()->showForTests(Narrator::Paused, sentence, 0);
            QTRY_COMPARE(pages->property("contentY").toDouble(), pages->property("target").toDouble());
            const int down = int(pages->property("contentY").toDouble());
            const QImage image = window.grab(sentence ? "whole-end" : "whole-start");
            QRect lit;
            int wrong = 0;
            QList<QRect> tints;
            for (const QVariant &part : reader.sentence())
                tints << part.toMap().value("rect").toRectF().toRect().translated(0, top - down);
            const QImage page = reader.scroll().page().copy(QRect(QPoint(), reader.scroll().page().size()));
            for (int row = top + 4; row < top + 540; ++row)
                for (int x = left + 4; x < left + page.width() - 12; ++x) {
                    const QColor c = image.pixelColor(x, row);
                    if (c == accent)
                        lit |= QRect(x, row, 1, 1);
                    else if (std::none_of(tints.cbegin(), tints.cend(), [&](const QRect &r) { return r.contains(x, row); }))
                        wrong += c != page.pixelColor(x - left, row - top + down);
                }
            QCOMPARE(wrong, 0);
            QCOMPARE(lit, reader.word().first().toMap().value("rect").toRectF().toRect().translated(0, top - down));
            QCOMPARE(down > 0, sentence > 0);
        }
        // The listener's own wheel looks elsewhere, and the next sentence
        // out of sight doesn't take them away from it.
        const double here = pages->property("contentY").toDouble();
        QTest::keyClick(&window.window, Qt::Key_PageUp);
        QTest::keyClick(&window.window, Qt::Key_PageUp);
        const double away = pages->property("contentY").toDouble();
        QVERIFY(away < here - 500);
        reader.narrator()->showForTests(Narrator::Paused, reader.text().book()->sentenceCount() - 1, 1);
        QTest::qWait(350);
        QCOMPARE(pages->property("contentY").toDouble(), away);
        QTest::keyClick(&window.window, Qt::Key_Escape);
        QCOMPARE(reader.state(), ScreenReader::Closed);
        QVERIFY(reader.scroll().page().isEmpty());
        QVERIFY(QDir(session->directory()).isEmpty());

        // Nothing is turned over a terminal, or where there is no window.
        for (const auto &[target, words] : QList<std::pair<ScreenDesk::Target, QString>>{
                 {{"foot", true, {}}, "terminal"}, {{"", false, {}}, "no window"}}) {
            desk.target = target;
            desk.turned.clear();
            ScreenReader refused(session->directory(), &desk, &theme);
            refused.begin(region, true);
            QCOMPARE(refused.state(), ScreenReader::Failed);
            QVERIFY2(refused.message().contains(words), qPrintable(refused.message()));
            QVERIFY(desk.turned.isEmpty());
        }
        // A part of the page in the middle of its window still brings all of
        // it, first line and last, at the width of the part.
        desk.target = {"window", false, region};
        y = 0;
        show();
        {
            ScreenReader part(session->directory(), &desk, &theme);
            part.keepQuietForTests();
            part.begin(QRect(region.left() + fixture.column.left() - 6, region.top() + 200, 460, 220), true);
            QTRY_VERIFY_WITH_TIMEOUT(!part.text().isEmpty(), 60000);
            QCOMPARE(part.scroll().area().top() + part.scroll().page().height(), fixture.page.height());
            QVERIFY(part.region().width() <= 460);
            QCOMPARE(part.text().book()->sentenceWords(0).first(), QString("1"));
        }
        // Another window comes up while it is taken: nothing more is turned,
        // and what there is of the page is read, and said to be short.
        desk.target = {"window", false, {}};
        y = 0;
        show();
        desk.turned.clear();
        desk.scroll = [&](int notches) {
            y = qBound(0, y + notches * 60, fixture.end());
            show();
            if (desk.turned.size() == 5)
                desk.target.id = "another";
        };
        ScreenReader stopped(session->directory(), &desk, &theme);
        stopped.keepQuietForTests();
        stopped.begin(region, true);
        QTRY_VERIFY_WITH_TIMEOUT(!stopped.text().isEmpty(), 30000);
        QCOMPARE(desk.turned.size(), 5);
        QVERIFY(stopped.notice().contains("changed"));
    }

    void screenProblemsAreShownInACard() {
        QTemporaryDir dir;
        FakeDesk desk;
        Theme theme(dir.path());
        ScreenReader reader(dir.path(), &desk, &theme);
        ScreenWindow window(&reader, &theme, {800, 600});
        QVERIFY(window.view && QTest::qWaitForWindowExposed(&window.window));
        // Without a voice it says so before asking for anything.
        QSettings().setValue("voice/koko", dir.filePath("nothing"));
        reader.begin();
        QCOMPARE(reader.state(), ScreenReader::Failed);
        QVERIFY(reader.message().contains("koko"));
        QVERIFY(!reader.canRetry());
        const QImage image = window.grab("screen-message");
        const QVariantList blocked = window.view->property("blocked").toList();
        QCOMPARE(blocked.size(), 1);
        const QRect card = blocked.first().toRectF().toRect();
        QVERIFY(brightPixels(image, card.adjusted(8, 8, -8, -8), 180) > 200);
        QCOMPARE(image.pixelColor(card.left() - 5, card.top() - 5), QColor(Qt::red));
        QSignalSpy closed(&reader, &ScreenReader::closed);
        QTest::keyClick(&window.window, Qt::Key_Return); // nothing to choose again
        QCOMPARE(closed.size(), 0);
        QTest::keyClick(&window.window, Qt::Key_Escape);
        QCOMPARE(closed.size(), 1);
        QCOMPARE(closed.first().first().toInt(), 1);
        QSettings().remove("voice");
    }

    void everyScreenStringHasAPortugueseTranslation() {
        QFile file(QString(OMAREADER_SOURCE) + "/src/i18n/pt-BR.json");
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject catalog = QJsonDocument::fromJson(file.readAll()).object();
        static const QRegularExpression call("\\b(?:qsTr|tr)\\(\\s*((?:\"(?:[^\"\\\\]|\\\\.)*\"\\s*)+)");
        static const QRegularExpression joint("\"\\s*\"");
        int found = 0;
        for (const QString name : {"src/ScreenView.qml", "src/ScreenMessageWindow.qml", "src/screenreader.cpp", "src/screenapp.cpp"}) {
            QFile source(QString(OMAREADER_SOURCE) + "/" + name);
            QVERIFY(source.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(source.readAll());
            for (auto it = call.globalMatch(text); it.hasNext();) {
                const QString key = it.next().captured(1).trimmed().remove(joint).chopped(1).mid(1);
                ++found;
                QVERIFY2(catalog.contains(key), qPrintable(name + ": no pt-BR entry for: " + key));
            }
        }
        QVERIFY(found > 20);
    }

    // The web page dialog and its messages are new; check each of their
    // strings so none ships in English to a Portuguese reader.
    void everyWebPageStringHasAPortugueseTranslation() {
        QFile file(QString(OMAREADER_SOURCE) + "/src/i18n/pt-BR.json");
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject catalog = QJsonDocument::fromJson(file.readAll()).object();
        static const QRegularExpression call("\\b(?:qsTr|tr)\\(\\s*\"((?:[^\"\\\\]|\\\\.)*)\"");
        int found = 0;
        for (const QString name : {"src/UrlDialog.qml", "src/webimport.cpp", "src/LibraryView.qml", "src/HelpOverlay.qml"}) {
            QFile source(QString(OMAREADER_SOURCE) + "/" + name);
            QVERIFY(source.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(source.readAll());
            for (auto it = call.globalMatch(text); it.hasNext();) {
                QString key = it.next().captured(1);
                key.replace("\\\"", "\"").replace("\\n", "\n");
                ++found;
                QVERIFY2(catalog.contains(key), qPrintable(name + ": no pt-BR entry for: " + key));
            }
        }
        QVERIFY(found > 40);
    }

    void titleAgentPrefersOmarchysDefault() {
        QTemporaryDir dir;
        const QString defaults = dir.filePath("agent");
        QVERIFY(!TitleAgent::find(defaults, {dir.path()}).isValid());
        fakeAgent(dir, "claude", "echo Claude");
        fakeAgent(dir, "codex", "echo Codex");
        fakeAgent(dir, "pi", "echo Pi");
        QCOMPARE(TitleAgent::find(defaults, {dir.path()}).id, QString("claude"));
        write(defaults, "codex\n");
        QCOMPARE(TitleAgent::find(defaults, {dir.path()}).id, QString("codex"));
        QCOMPARE(TitleAgent::find(defaults, {dir.path()}).name, QString("Codex"));
        // An agent without a safe headless mode is passed over.
        write(defaults, "pi\n");
        QCOMPARE(TitleAgent::find(defaults, {dir.path()}).id, QString("claude"));

        // Every supported agent gets a read-only, one-turn command line.
        for (const QString &id : TitleAgent::supportedAgents()) {
            const QStringList arguments = TitleAgent::arguments(id, "PROMPT");
            QCOMPARE(arguments.last(), QString("PROMPT"));
        }
        QVERIFY(TitleAgent::arguments("codex", "x").join(' ').contains("--sandbox read-only"));
        QCOMPARE(TitleAgent::arguments("claude", "x").at(TitleAgent::arguments("claude", "x").indexOf("--tools") + 1), QString());
        QVERIFY(TitleAgent::prompt(QString(10000, 'a')).size() < 4500);
    }

    void titleAgentSuggestsOnlyWhenAllowed() {
        QTemporaryDir dir;
        const QString defaults = dir.filePath("agent");
        write(defaults, "codex\n");
        fakeAgent(dir, "codex",
                  "printf '%s\\n' \"$@\" > '" + dir.filePath("arguments").toUtf8() + "'\n"
                  "pwd > '" + dir.filePath("cwd").toUtf8() + "'\n"
                  "echo 'Title: \"Arctic Terns\"'\n");
        TitleAgent agent(defaults, {dir.path()});
        agent.setEnabled(false);
        QVERIFY(agent.available());
        QSignalSpy suggested(&agent, &TitleAgent::suggested);
        QSignalSpy failed(&agent, &TitleAgent::failed);

        // Off by default: nothing is sent anywhere.
        agent.suggest("Terns fly from pole to pole.");
        QVERIFY(!agent.busy());
        QVERIFY(!QFileInfo::exists(dir.filePath("arguments")));

        agent.setEnabled(true);
        QVERIFY(QSettings().value("titles/useAgent").toBool());
        agent.suggest("   ");
        QVERIFY(!agent.busy());
        agent.suggest("Terns fly from pole to pole.");
        QVERIFY(agent.busy());
        QTRY_COMPARE(suggested.size(), 1);
        QCOMPARE(suggested.first().first().toString(), QString("Arctic Terns"));
        QVERIFY(!agent.busy());
        QVERIFY(failed.isEmpty());
        QFile arguments(dir.filePath("arguments"));
        QVERIFY(arguments.open(QIODevice::ReadOnly));
        const QString passed = QString::fromUtf8(arguments.readAll());
        QVERIFY(passed.startsWith("exec\n"));
        QVERIFY(passed.contains("Terns fly from pole to pole."));
        // It runs in an empty directory of its own, removed afterwards.
        QFile cwd(dir.filePath("cwd"));
        QVERIFY(cwd.open(QIODevice::ReadOnly));
        const QString workDirectory = QString::fromUtf8(cwd.readAll()).trimmed();
        QVERIFY(workDirectory != dir.path());
        QVERIFY(!QFileInfo::exists(workDirectory));
        agent.setEnabled(false);
    }

    void titleAgentFailuresFallBack() {
        QTemporaryDir dir;
        const QString defaults = dir.filePath("agent");
        write(defaults, "claude\n");
        const QString script = dir.filePath("claude");
        fakeAgent(dir, "claude", "echo 'not logged in' >&2\nexit 1\n");
        TitleAgent agent(defaults, {dir.path()});
        agent.setEnabled(true);
        QSignalSpy suggested(&agent, &TitleAgent::suggested);
        QSignalSpy failed(&agent, &TitleAgent::failed);

        agent.suggest("Some text.");
        QTRY_COMPARE(failed.size(), 1);
        QVERIFY(failed.first().first().toString().contains("Claude Code"));

        // An empty answer is no title.
        fakeAgent(dir, "claude", "printf '\\n\\n'\n");
        agent.suggest("Some text.");
        QTRY_COMPARE(failed.size(), 2);

        // One that never answers is stopped.
        fakeAgent(dir, "claude", "sleep 30\n");
        agent.setTimeout(300);
        QElapsedTimer timer;
        timer.start();
        agent.suggest("Some text.");
        QTRY_COMPARE(failed.size(), 3);
        QVERIFY(timer.elapsed() < 5000);
        QVERIFY(!agent.busy());

        // A request dropped part way through reports nothing.
        agent.suggest("Some text.");
        QVERIFY(agent.busy());
        agent.cancel();
        QVERIFY(!agent.busy());
        QTest::qWait(500);
        QCOMPARE(failed.size(), 3);
        QVERIFY(suggested.isEmpty());

        // An agent removed since it was found fails rather than hangs.
        QFile::remove(script);
        agent.suggest("Some text.");
        QTRY_COMPARE(failed.size(), 4);
        agent.refresh();
        QVERIFY(!agent.available());
        agent.setEnabled(false);
    }

    void readerAppearanceIsBounded() {
        Reader reader(nullptr, nullptr, nullptr);
        reader.setFontSize(200);
        QCOMPARE(reader.fontSize(), 48);
        reader.setLineHeight(0.2);
        QCOMPARE(reader.lineHeight(), 1.0);
    }

    void readerFocusSettingsAreCheckedAndRemembered() {
        QSettings().remove("reader");
        {
            Reader reader(nullptr, nullptr, nullptr);
            // Focus mode starts off; what it turns on is ready for when it is.
            QVERIFY(!reader.focusMode());
            QCOMPARE(reader.spotlight(), QString("paragraph"));
            QVERIFY(reader.fadeRead());
            QVERIFY(reader.steadyLine());
            QVERIFY(reader.hideControls());
            QCOMPARE(reader.highlight(), QString("glass"));
            QCOMPARE(reader.highlightStrength(), QString("normal"));

            QSignalSpy changed(&reader, &Reader::focusChanged);
            reader.setSpotlight("everything");
            reader.setHighlight("none");
            reader.setHighlightStrength("blinding");
            QCOMPARE(reader.spotlight(), QString("paragraph"));
            QCOMPARE(reader.highlight(), QString("glass"));
            QCOMPARE(reader.highlightStrength(), QString("normal"));
            QCOMPARE(changed.size(), 0);

            reader.setFocusMode(true);
            reader.setSpotlight("sentence");
            reader.setFadeRead(false);
            reader.setSteadyLine(false);
            reader.setHideControls(false);
            reader.setHighlight("word");
            reader.setHighlightStrength("strong");
            QCOMPARE(changed.size(), 7);
        }
        Reader again(nullptr, nullptr, nullptr);
        QVERIFY(again.focusMode());
        QCOMPARE(again.spotlight(), QString("sentence"));
        QVERIFY(!again.fadeRead());
        QVERIFY(!again.steadyLine());
        QVERIFY(!again.hideControls());
        QCOMPARE(again.highlight(), QString("word"));
        QCOMPARE(again.highlightStrength(), QString("strong"));
        QSettings().remove("reader");
    }

    // Dictionaries.

    void starDictLooksWordsUpIgnoringCase() {
        QTemporaryDir dir;
        // Compressed as FreeDict ships them, in chunks small enough that an
        // article spans several.
        writeStarDict(dir.filePath("eng-por"), "English-Portuguese",
                      {{"house", "<div>/<font color=\"gray\">haus</font>/<br><ol><li><div>casa</div></li>"
                                 "<li><div>lar</div></li></ol></div>"},
                       {"House", "<div>a family line</div>"},
                       {"run", "<ol><li><ol><li>correr</li><li>executar</li></ol></li><li>corrida</li></ol>"},
                       {"são", "<div>sound &amp; healthy</div>"}},
                      "sametypesequence=h\n", true, {{"ran", 2}});
        const auto dictionary = Dictionary::open(dir.filePath("eng-por/eng-por.ifo"));
        QVERIFY(dictionary);
        QCOMPARE(dictionary->name(), QString("English-Portuguese"));
        QCOMPARE(dictionary->format(), Dictionary::StarDict);
        QCOMPARE(dictionary->wordCount(), 4);

        const QList<DictionaryEntry> house = dictionary->lookup("HOUSE");
        QCOMPARE(house.size(), 2);
        QCOMPARE(house.at(0).headword, QString("house"));
        QCOMPARE(house.at(0).text, QString("/haus/\n1. casa\n2. lar"));
        QCOMPARE(house.at(0).dictionary, QString("English-Portuguese"));
        QCOMPARE(house.at(1).text, QString("a family line"));
        QCOMPARE(dictionary->lookup("house", 1).size(), 1);

        // A synonym leads to its entry; a group of senses keeps to one line.
        const QList<DictionaryEntry> ran = dictionary->lookup("ran");
        QCOMPARE(ran.size(), 1);
        QCOMPARE(ran.at(0).headword, QString("run"));
        QCOMPARE(ran.at(0).text, QString("1. correr; executar\n2. corrida"));

        // Case folds beyond ASCII too.
        QCOMPARE(dictionary->lookup("SÃO").value(0).text, QString("sound & healthy"));
        QVERIFY(dictionary->lookup("missing").isEmpty());
        QVERIFY(dictionary->lookup("").isEmpty());
    }

    void starDictReadsEachTypedField() {
        QTemporaryDir dir;
        // Without a sametypesequence each field carries its type: here a
        // phonetic, a text and a sound, which is skipped.
        QByteArray article = QByteArray("t") + "kat" + '\0' + "m" + "cat\na small feline" + '\0' + "W";
        article += QByteArray::fromHex("00000003") + "RIF";
        writeStarDict(dir.filePath("plain"), "Plain", {{"cat", article}}, "", false);
        const auto dictionary = Dictionary::open(dir.filePath("plain/plain.ifo"));
        QVERIFY(dictionary);
        // The text's first line only repeated the headword.
        QCOMPARE(dictionary->lookup("Cat").value(0).text, QString("/kat/\na small feline"));

        // Anything that isn't a StarDict .ifo is no dictionary.
        write(dir.filePath("other.ifo"), "not a dictionary\n");
        QVERIFY(!Dictionary::open(dir.filePath("other.ifo")));
        QVERIFY(!Dictionary::open(dir.filePath("plain/plain.dict")));
    }

    void dictdDictionaryReadsItsIndexAndName() {
        QTemporaryDir dir;
        const QByteArray name = "00-database-short\n     Test WordNet\n";
        const QByteArray dog = "dog\n     n 1: a member of the genus {Canis}\n          that barks\n";
        const QByteArray house = "house /haus/\ncasa, lar\n";
        const QByteArray dict = name + dog + house;
        auto number = [](qsizetype value) {
            static const QByteArray digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            QByteArray out;
            do {
                out.prepend(digits.at(value % 64));
                value /= 64;
            } while (value > 0);
            return out;
        };
        const QByteArray index = "00-database-short\t" + number(0) + "\t" + number(name.size()) + "\n" + "dog\t"
                                 + number(name.size()) + "\t" + number(dog.size()) + "\n" + "house\t"
                                 + number(name.size() + dog.size()) + "\t" + number(house.size()) + "\n";
        // Once plain, once gzipped whole (no dictzip chunk table).
        for (const bool zipped : {false, true}) {
            const QString base = dir.filePath(zipped ? "zipped/wn" : "plain/wn");
            QDir().mkpath(QFileInfo(base).path());
            write(base + ".index", index);
            write(base + (zipped ? ".dict.dz" : ".dict"), zipped ? gzipped(dict) : dict);
            const auto dictionary = Dictionary::open(base + ".index");
            QVERIFY(dictionary);
            QCOMPARE(dictionary->name(), QString("Test WordNet"));
            QCOMPARE(dictionary->format(), Dictionary::Dictd);
            // The headword line goes, the indent goes, the braces go.
            QCOMPARE(dictionary->lookup("Dog").value(0).text, QString("n 1: a member of the genus Canis\n     that barks"));
            // The pronunciation on the headword's line stays.
            QCOMPARE(dictionary->lookup("house").value(0).text, QString("/haus/\ncasa, lar"));
        }
        // A dictd index without its data is no dictionary.
        write(dir.filePath("lonely.index"), index);
        QVERIFY(!Dictionary::open(dir.filePath("lonely.index")));
    }

    void dictionaryMarkupBecomesPlainText() {
        QCOMPARE(Dictionary::plainText("<b>bold</b> and <i>it</i>&nbsp;&lt;tag&gt; &#233;&#xE9; &bogus; a&b", true),
                 QString("bold and it <tag> éé &bogus; a&b"));
        QCOMPARE(Dictionary::plainText("<ul><li>one</li><li>two<ol><li>deep</li></ol></li></ul>", true),
                 QString("• one\n• two\n   1. deep"));
        QCOMPARE(Dictionary::plainText("line<br>next<p>para</p><script>alert(1)</script><style>p{}</style>end", true),
                 QString("line\nnext\npara\nend"));
        QCOMPARE(Dictionary::plainText("<div>\n  <a href=\"#a\">Haus</a>\n  <a href=\"#b\">frei Haus</a>\n</div>", true),
                 QString("Haus · frei Haus"));
        // HTML's spacing collapses; other markup keeps its lines.
        QCOMPARE(Dictionary::plainText("a\n\n   b", true), QString("a b"));
        QCOMPARE(Dictionary::plainText("<k>word</k>\n<tr>wɜːd</tr>\na <ex>unit</ex>", false), QString("word\nwɜːd\na unit"));
        QCOMPARE(Dictionary::plainText("<!-- note -->x <unclosed", true), QString("x <unclosed"));
    }

    void dictionaryFormsTryTheBaseWord() {
        auto has = [](const QString &word, const QString &form) { return Dictionary::forms(word).contains(form); };
        QCOMPARE(Dictionary::forms("Running").first(), QString("Running"));
        QVERIFY(has("Running", "run"));
        QVERIFY(has("houses", "house"));
        QVERIFY(has("stories", "story"));
        QVERIFY(has("wolves", "wolf"));
        QVERIFY(has("stopped", "stop"));
        QVERIFY(has("used", "use"));
        QVERIFY(has("making", "make"));
        QVERIFY(has("bigger", "big"));
        QVERIFY(has("happily", "happy"));
        QVERIFY(has("children", "child"));
        QVERIFY(has("women", "woman"));
        QVERIFY(has("Alice’s", "alice"));
        QVERIFY(has("animais", "animal"));
        QVERIFY(has("canções", "canção"));
        QVERIFY(has("homens", "homem"));
        QVERIFY(has("bonitas", "bonito"));
        QVERIFY(has("chevaux", "cheval"));
        // The page's punctuation goes; the word itself comes first.
        QCOMPARE(Dictionary::forms("“Well,").first(), QString("Well"));
        QVERIFY(Dictionary::forms("…").isEmpty());
        // Short words are left alone.
        QCOMPARE(Dictionary::forms("is"), QStringList{"is"});
    }

    void dictionaryShelfAsksEachDictionaryForAFormItHas() {
        QTemporaryDir dir;
        const QString mine = dir.filePath("mine"), stardict = dir.filePath("stardict");
        writeStarDict(mine + "/eng-por", "English-Portuguese", {{"run", "<div>correr</div>"}}, "sametypesequence=h\n", true);
        writeStarDict(stardict + "/nested/en", "English", {{"running", "the act of running"}, {"run", "to go fast"}},
                      "sametypesequence=m\n", false);
        write(stardict + "/broken.ifo", "garbage");
        DictionaryShelf shelf({mine, stardict, dir.filePath("missing")});
        QCOMPARE(shelf.dictionaries().size(), 2);

        // Each dictionary answers with the first form it has.
        DictionaryShelf::Result result = shelf.lookup("Running");
        QCOMPARE(result.word, QString("Running"));
        QCOMPARE(result.dictionaries, 2);
        QCOMPARE(result.entries.size(), 2);
        QCOMPARE(result.entries.at(0).dictionary, QString("English-Portuguese"));
        QCOMPARE(result.entries.at(0).headword, QString("run"));
        QCOMPARE(result.entries.at(1).headword, QString("running"));

        // A dictionary added later turns up at the next lookup, and one
        // taken away goes.
        writeStarDict(mine + "/eng-spa", "English-Spanish", {{"run", "<div>correr</div>"}}, "sametypesequence=h\n", false);
        QCOMPARE(shelf.lookup("run").entries.size(), 3);
        QVERIFY(QDir(stardict + "/nested").removeRecursively());
        result = shelf.lookup("run");
        QCOMPARE(result.dictionaries, 2);
        QCOMPARE(result.entries.size(), 2);

        // omareader's own folder comes first, under the data home.
        QCOMPARE(DictionaryShelf::defaultDirectories().first(), DictionaryShelf::installDirectory());
        QVERIFY(DictionaryShelf::installDirectory().startsWith(qEnvironmentVariable("XDG_DATA_HOME")));
    }

    void wordLookupFindsTheWordAndLooksItUpInTheBackground() {
        QCOMPARE(WordLookup::wordAt("The house, stood.", 5).value("text").toString(), QString("house"));
        QCOMPARE(WordLookup::wordAt("The house, stood.", 4).value("start").toInt(), 4);
        // Just past a word's last letter still counts as the word.
        QCOMPARE(WordLookup::wordAt("The house, stood.", 9).value("text").toString(), QString("house"));
        QCOMPARE(WordLookup::wordAt("The house, stood.", 9).value("length").toInt(), 5);
        QCOMPARE(WordLookup::wordAt("don't", 2).value("text").toString(), QString("don't"));
        QVERIFY(WordLookup::wordAt("a  —  b", 3).isEmpty());

        QTemporaryDir dir;
        writeStarDict(dir.filePath("eng-por"), "English-Portuguese", {{"house", "<div>casa</div>"}},
                      "sametypesequence=h\n", true);
        WordLookup lookup({dir.path()});
        QSignalSpy changed(&lookup, &WordLookup::changed);
        lookup.lookUp(" Houses ");
        QCOMPARE(lookup.word(), QString("Houses"));
        QVERIFY(lookup.busy());
        QTRY_VERIFY(!lookup.busy());
        QCOMPARE(lookup.dictionaryCount(), 1);
        QCOMPARE(lookup.entries().size(), 1);
        const QVariantMap entry = lookup.entries().first().toMap();
        QCOMPARE(entry.value("headword").toString(), QString("house"));
        QCOMPARE(entry.value("text").toString(), QString("casa"));
        QVERIFY(entry.value("firstOfDictionary").toBool());
        QVERIFY(changed.size() >= 2);
        lookup.clear();
        QVERIFY(lookup.word().isEmpty() && lookup.entries().isEmpty());
    }

    void dictionaryCatalogPinsFreeDictReleases() {
        const QList<CatalogDictionary> all = DictionaryCatalog::all();
        QVERIFY(all.size() > 300);
        static const QRegularExpression sha512("^[0-9a-f]{128}$");
        for (const CatalogDictionary &d : all) {
            QVERIFY2(sha512.match(d.sha512).hasMatch(), qPrintable(d.name));
            QVERIFY2(d.url.startsWith("https://download.freedict.org/dictionaries/" + d.name + "/"), qPrintable(d.url));
            QVERIFY2(d.url.endsWith(".stardict.tar.xz") && d.bytes > 0, qPrintable(d.name));
        }
        QCOMPARE(DictionaryCatalog::find("eng-por").name, QString("eng-por"));
        QCOMPARE(DictionaryCatalog::find("EN-pt").name, QString("eng-por"));
        QCOMPARE(DictionaryCatalog::find("de-en").title(), QString("German → English"));
        QVERIFY(DictionaryCatalog::find("eng-xxx").name.isEmpty());
        QVERIFY(DictionaryCatalog::find("eng").name.isEmpty());
        QCOMPARE(DictionaryCatalog::languageCode("pt-BR"), QString("por"));
        QCOMPARE(DictionaryCatalog::languageCode("zh_CN"), QString("zho"));
        // The window suggests a dictionary into its own language.
        QCOMPARE(WordLookup::setupCommand("pt-BR"), QString("omareader setup --dictionary eng-por"));
        QCOMPARE(WordLookup::setupCommand("es"), QString("omareader setup --dictionary eng-spa"));
        QCOMPARE(WordLookup::setupCommand("en"), QString("omareader dictionaries --available"));
    }

    void setupInstallsAVerifiedDictionary() {
        for (const char *tool : {"curl", "tar", "xz", "sha512sum"})
            if (QStandardPaths::findExecutable(tool).isEmpty())
                QSKIP(qPrintable(QString("%1 is not installed").arg(tool)));
        QTemporaryDir dir;
        // A release as FreeDict packs one: a folder named after the dictionary.
        writeStarDict(dir.filePath("release/eng-tst"), "Test", {{"word", "<div>palavra</div>"}}, "sametypesequence=h\n", true);
        const QString tarball = dir.filePath("eng-tst.tar.xz");
        QCOMPARE(QProcess::execute("tar", {"-cJf", tarball, "-C", dir.filePath("release"), "eng-tst"}), 0);
        QFile packed(tarball);
        QVERIFY(packed.open(QIODevice::ReadOnly));
        const QString sum = QCryptographicHash::hash(packed.readAll(), QCryptographicHash::Sha512).toHex();
        const QString data = dir.filePath("data");
        auto setup = [&](const QStringList &arguments, QString *output) {
            QProcess process;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("XDG_DATA_HOME", data);
            process.setProcessEnvironment(env);
            process.setProcessChannelMode(QProcess::MergedChannels);
            process.start("sh", QStringList{QString(OMAREADER_SOURCE) + "/src/setup-dictionary.sh"} + arguments);
            process.waitForFinished(60000);
            *output = QString::fromUtf8(process.readAll());
            return process.exitCode();
        };
        const QString url = QUrl::fromLocalFile(tarball).toString();
        const QString installed = data + "/omareader/dictionaries/eng-tst";
        QString output;

        // A dry run changes nothing.
        QCOMPARE(setup({"--dry-run", "eng-tst", url, sum}, &output), 0);
        QVERIFY2(output.contains("would download"), qPrintable(output));
        QVERIFY(!QFileInfo::exists(installed));

        // A download that doesn't match its checksum installs nothing.
        QCOMPARE(setup({"eng-tst", url, QString(128, 'a')}, &output), 1);
        QVERIFY2(output.contains("did not match"), qPrintable(output));
        QVERIFY(!QFileInfo::exists(installed));

        QCOMPARE(setup({"eng-tst", url, sum}, &output), 0);
        QVERIFY2(QFileInfo::exists(installed + "/eng-tst.ifo"), qPrintable(output));
        QCOMPARE(DictionaryShelf(QStringList{data + "/omareader/dictionaries"}).lookup("word").entries.value(0).text,
                 QString("palavra"));
        // Nothing is left behind beside it, and a second run leaves it be.
        QCOMPARE(QDir(data + "/omareader").entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
                 QStringList{"dictionaries"});
        QCOMPARE(setup({"eng-tst", url, sum}, &output), 0);
        QVERIFY2(output.contains("already in place"), qPrintable(output));
        QCOMPARE(setup({"../evil", url, sum}, &output), 1);
    }

    // The real window, offscreen.

    // RSVP in the window: R swaps the page for the flash, whose recognition
    // point is drawn in the accent on the same spot whatever the word.
    void rsvpPinsTheRecognitionPointInOnePlace() {
        QSettings().remove("rsvp");
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        QVERIFY(app.reader.addText("Flashes", "I read extraordinarily wonderful books. Then a second sentence follows it."));
        QTRY_COMPARE(app.items("bookParagraph").size(), 1);
        QTest::mouseMove(app.window, QPoint(550, 600));
        QTest::keyClick(app.window, Qt::Key_R);
        QTRY_VERIFY(app.rsvp.active());
        QTRY_COMPARE(app.items("rsvpView").size(), 1);
        QCOMPARE(app.items("chapterList").size(), 0);
        QCOMPARE(app.items("rsvpContext").size(), 1);
        QQuickItem *flash = app.items("rsvpFlash").first();

        const QColor accent(app.theme.accent());
        // The box of the accent's pixels in the flash, in window pixels.
        auto pivotBox = [&](const QString &name) {
            const QImage shot = app.grab(name);
            const QRect area = app.area(shot, flash);
            QRect box;
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.right(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    if (qAbs(c.red() - accent.red()) + qAbs(c.green() - accent.green()) + qAbs(c.blue() - accent.blue()) < 60)
                        box |= QRect(x, y, 1, 1);
                }
            return box;
        };
        auto brightBetween = [&](const QImage &shot, int from, int to) {
            const QRect area = app.area(shot, flash);
            int count = 0;
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = qMax(0, from); x < qMin(to, shot.width()); ++x)
                    count += qGray(shot.pixel(x, y)) > 150;
            return count;
        };

        QCOMPARE(app.rsvp.text(), QString("I"));
        const QRect one = pivotBox("rsvp-short");
        QVERIFY2(one.isValid(), "no recognition point drawn");
        app.rsvp.step(2);
        QCOMPARE(app.rsvp.text(), QString("extraordinarily"));
        const QImage longShot = app.grab("rsvp-long");
        const QRect two = pivotBox("rsvp-long");
        QVERIFY(two.isValid());
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
            longShot.copy(app.area(longShot, flash)).save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/rsvp-long-flash.png");
        const double drift = QRectF(one).center().x() - QRectF(two).center().x();
        QVERIFY2(qAbs(drift) <= 3, qPrintable(QString("the point moved %1 px between words").arg(drift)));
        // The rest of the word sits either side of it.
        QVERIFY(brightBetween(longShot, two.left() - 200, two.left() - 2) > 100);
        QVERIFY(brightBetween(longShot, two.right() + 2, two.right() + 400) > 100);

        // Space reads on silently, hiding the sentence, and pauses again.
        QTest::keyClick(app.window, Qt::Key_Space);
        QVERIFY(app.rsvp.running());
        QTRY_COMPARE(app.items("rsvpContext").size(), 0);
        QTRY_VERIFY(app.rsvp.index() > 3);
        QTest::keyClick(app.window, Qt::Key_Space);
        QVERIFY(!app.rsvp.running());
        QTRY_COMPARE(app.items("rsvpContext").size(), 1);
        // The bar shows the rate in place of the voice's speed, and [ ] change it.
        QCOMPARE(app.items("speedLabel").first()->property("text").toString(), QString("300 wpm"));
        QTest::keyClick(app.window, Qt::Key_BracketRight);
        QCOMPARE(app.rsvp.wpm(), 325);
        app.rsvp.setWpm(300);
        QCOMPARE(app.items("sleepButton").size(), 0);
        // Up and down step through the flashes.
        const int at = app.rsvp.index();
        QTest::keyClick(app.window, Qt::Key_Up);
        QCOMPARE(app.rsvp.index(), at - 1);

        // Esc puts the settings away first, then goes back to the page.
        QTest::keyClick(app.window, Qt::Key_A);
        QObject *settings = app.window->findChild<QObject *>("settingsPanel");
        QTRY_VERIFY(settings->property("opened").toBool());
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!settings->property("opened").toBool());
        QVERIFY(app.rsvp.active());
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!app.rsvp.active());
        QTRY_COMPARE(app.items("chapterList").size(), 1);
        app.reader.closeBook();
        QSettings().remove("rsvp");
    }

    void errorBannerCopiesItsTextOnDoubleClick() {
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        QGuiApplication::clipboard()->clear();
        app.reader.open(dir.filePath("missing.epub"));
        QTRY_VERIFY(!app.reader.error().isEmpty());
        QTRY_COMPARE(app.items("messageBanner").size(), 1);
        QQuickItem *banner = app.items("messageBanner").first();
        QCOMPARE(app.items("messageCopied").size(), 0);
        const QPoint middle = banner->mapToScene(QPointF(banner->width() / 3, banner->height() / 2)).toPoint();
        QTest::mouseDClick(app.window, Qt::LeftButton, {}, middle);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), app.reader.error());
        // It says so beside the cross, in the banner's light text.
        QTRY_COMPARE(app.items("messageCopied").size(), 1);
        const QImage shot = app.grab("error-copied");
        QVERIFY(brightPixels(shot, app.area(shot, app.items("messageCopied").first()), 150) > 10);
        // A new message isn't shown as copied.
        app.reader.clearError();
        QTRY_COMPARE(app.items("messageBanner").size(), 0);
        app.reader.open(dir.filePath("other.epub"));
        QTRY_COMPARE(app.items("messageBanner").size(), 1);
        QCOMPARE(app.items("messageCopied").size(), 0);
    }

    void libraryRemoveButtonDrawsItsCrossCentred() {
        QTemporaryDir dir;
        AppWindow app(dir.path());
        app.library.addText("Dialog, Narration, and Agent Title Testing", "Some text to read.");
        QVERIFY(app.show());
        // The button shows on the card the keyboard is on, the first one.
        QTRY_COMPARE(app.items("removeBookButton").size(), 1);
        QQuickItem *button = app.items("removeBookButton").first();
        const QImage shot = app.grab("library-remove-button");
        const QRect area = app.area(shot, button);
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
            shot.copy(area.adjusted(-8, -8, 8, 8)).scaled(area.width() * 8, area.height() * 8)
                .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/library-remove-button-zoom.png");
        const QRect cross = brightBoxInCircle(shot, area);
        QVERIFY2(cross.isValid(), "no cross drawn on the button");
        const QPointF offset = QRectF(cross).center() - QRectF(area).center();
        QVERIFY2(qAbs(offset.x()) <= 1.0 && qAbs(offset.y()) <= 1.0,
                 qPrintable(QString("the cross is %1, %2 px off the button's centre").arg(offset.x()).arg(offset.y())));
        // And it is a cross, not a dot: about 12 px each way.
        QVERIFY2(cross.width() >= 7 && cross.height() >= 7, qPrintable(QString("cross is %1x%2").arg(cross.width()).arg(cross.height())));
    }

    // The shelves above the books: picking collections for a book, moving
    // between collections, filtering and sorting, all from the keyboard.
    void libraryShelvesFilterAndSortBooks() {
        QTemporaryDir dir;
        AppWindow app(dir.path());
        // A moment apart, so the most recent is never in doubt.
        const QString dune = app.library.addText("Dune", "A text.", {}, "Kim Herbert");
        QTest::qWait(5);
        app.library.addText("Emma", "A text.", {}, "Jane Austen");
        QTest::qWait(5);
        app.library.addText("Persuasion", "A text.", {}, "Jane Austen");
        QVERIFY(app.show());
        QTRY_COMPARE(app.items("shelfTab").size(), 1);
        auto shelf = [&] {
            QStringList titles;
            for (const QVariant &book : app.library.shelf())
                titles << book.toMap().value("title").toString();
            return titles;
        };
        QCOMPARE(shelf(), (QStringList{"Persuasion", "Emma", "Dune"}));

        // C opens the picker for the selected book, the first one; a name
        // there starts a collection with it.
        QTest::keyClick(app.window, Qt::Key_Right);
        QTest::keyClick(app.window, Qt::Key_Right);
        QTest::keyClick(app.window, Qt::Key_C);
        QObject *picker = app.window->findChild<QObject *>("collectionPicker");
        QVERIFY(picker);
        QTRY_VERIFY(picker->property("opened").toBool());
        QCOMPARE(picker->property("path").toString(), dune);
        for (const char c : QByteArray("Science fiction"))
            QTest::keyClick(app.window, c);
        QTest::keyClick(app.window, Qt::Key_Return);
        QTRY_COMPARE(app.library.entry(dune).collections, QStringList{"Science fiction"});
        QCOMPARE(app.items("collectionChoice").size(), 1);
        app.grab("library-collection-picker");
        // Up goes back to the list, where space ticks and unticks.
        QTest::keyClick(app.window, Qt::Key_Up);
        QTest::keyClick(app.window, Qt::Key_Space);
        QTRY_VERIFY(app.library.entry(dune).collections.isEmpty());
        QTest::keyClick(app.window, Qt::Key_Space);
        QTRY_COMPARE(app.library.entry(dune).collections, QStringList{"Science fiction"});
        QTest::keyClick(app.window, Qt::Key_Escape);
        // Gone, not only closing: a modal popup holds the keys until then.
        QTRY_VERIFY(!picker->property("visible").toBool());
        QTRY_COMPARE(app.items("shelfTab").size(), 2);

        // ] shows the next collection, drawn filled in the accent.
        QTest::keyClick(app.window, ']');
        QTRY_COMPARE(app.library.collection(), QString("Science fiction"));
        QCOMPARE(shelf(), QStringList{"Dune"});
        const QImage shot = app.grab("library-collection");
        const QList<QQuickItem *> tabs = app.items("shelfTab");
        QCOMPARE(tabs.size(), 2);
        auto accent = [&](const QRect &r) {
            int count = 0;
            for (int y = r.top(); y <= r.bottom(); ++y)
                for (int x = r.left(); x <= r.right(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    count += c.red() > 200 && c.green() > 170 && c.blue() < 80;
                }
            return count;
        };
        const QRect all = app.area(shot, tabs.at(0)), chosen = app.area(shot, tabs.at(1));
        QVERIFY2(accent(chosen) > chosen.width() * chosen.height() / 2, "the shown collection isn't filled in the accent");
        QCOMPARE(accent(all), 0);
        // Its name is written in dark letters across the middle of the tab.
        QRect letters;
        for (int y = chosen.top() + 3; y <= chosen.bottom() - 3; ++y)
            for (int x = chosen.left() + 3; x <= chosen.right() - 3; ++x)
                if (qGray(shot.pixel(x, y)) < 80)
                    letters |= QRect(x, y, 1, 1);
        QVERIFY2(letters.isValid(), "no name drawn on the tab");
        const QPointF offset = QRectF(letters).center() - QRectF(chosen).center();
        QVERIFY2(qAbs(offset.x()) <= 2.5 && qAbs(offset.y()) <= 2.5,
                 qPrintable(QString("the name is %1, %2 px off the tab's centre").arg(offset.x()).arg(offset.y())));
        QVERIFY(letters.width() > chosen.width() / 2);
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
            shot.copy(chosen.adjusted(-8, -8, 8, 8)).scaled(chosen.width() * 4, chosen.height() * 4)
                .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/library-collection-tab-zoom.png");
        // Round the ends, back to every book.
        QTest::keyClick(app.window, ']');
        QTRY_COMPARE(app.library.collection(), QString());

        // / filters; the letters go to the field, not to the shortcuts.
        QTest::keyClick(app.window, Qt::Key_Slash);
        for (const char c : QByteArray("jane pers"))
            QTest::keyClick(app.window, c);
        QTRY_COMPARE(app.library.filter(), QString("jane pers"));
        QCOMPARE(app.library.sortOrder(), QString("recent"));
        QCOMPARE(shelf(), QStringList{"Persuasion"});
        QTest::keyClick(app.window, 'x');
        QTRY_COMPARE(app.items("emptyShelfTitle").size(), 1);
        QCOMPARE(app.items("emptyShelfTitle").first()->property("text").toString(), QString("Nothing matches “jane persx”"));
        app.grab("library-nothing-matches");
        // Esc clears it and goes back to the books.
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_COMPARE(app.library.filter(), QString());
        QCOMPARE(shelf().size(), 3);

        // S steps through the orders, and the library keeps the choice.
        QTest::keyClick(app.window, Qt::Key_S);
        QTRY_COMPARE(app.library.sortOrder(), QString("title"));
        QCOMPARE(shelf(), (QStringList{"Dune", "Emma", "Persuasion"}));
        QTest::keyClick(app.window, Qt::Key_S);
        QTRY_COMPARE(app.library.sortOrder(), QString("author"));
        QCOMPARE(shelf(), (QStringList{"Emma", "Persuasion", "Dune"}));
        app.grab("library-sorted");
        // The filter and the order sit level with the tabs, and a narrow
        // window still leaves the tabs room.
        QQuickItem *filter = app.items("libraryFilter").value(0), *sort = app.items("librarySort").value(0);
        QVERIFY(filter && sort);
        const QList<QQuickItem *> level = app.items("shelfTab");
        QCOMPARE(filter->height(), level.first()->height());
        QCOMPARE(sort->height(), level.first()->height());
        QCOMPARE(filter->mapToScene({0, 0}).y(), level.first()->mapToScene({0, 0}).y());
        app.window->resize(800, 600);
        app.grab("library-narrow");
        QVERIFY(app.items("shelfTabs").first()->width() >= 120);
        QVERIFY(sort->mapToScene({sort->width(), 0}).x() <= 800 - 32);
        QQuickItem *newButton = app.items("newCollectionButton").value(0);
        QVERIFY(newButton);
        QVERIFY(newButton->mapToScene({0, 0}).x() >= app.items("shelfTabs").first()->mapToScene({app.items("shelfTabs").first()->width(), 0}).x());
        QVERIFY(newButton->mapToScene({newButton->width(), 0}).x() <= filter->mapToScene({0, 0}).x());

        // A name is shown as written, never read as markup that could load
        // something.
        QVERIFY(app.library.setInCollection(dune, "<img src=\"http://127.0.0.1:9/x.png\">Odd", true));
        QTRY_COMPARE(app.items("shelfTabLabel").size(), 3);
        for (QQuickItem *label : app.items("shelfTabLabel"))
            QCOMPARE(label->property("textFormat").toInt(), 0); // Text.PlainText
        // In the picker too.
        QTest::keyClick(app.window, Qt::Key_C);
        QTRY_VERIFY(picker->property("opened").toBool());
        QTRY_COMPARE(app.items("collectionChoice").size(), 2);
        for (QQuickItem *choice : app.items("collectionChoice"))
            QCOMPARE(choice->property("contentItem").value<QObject *>()->property("textFormat").toInt(), 0);
        app.grab("library-collection-picker-plain");
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(app.library.removeCollection("<img src=\"http://127.0.0.1:9/x.png\">Odd"));

        // New collection asks for a name.
        auto centre = [](QQuickItem *item) { return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint(); };
        QTest::mouseClick(app.window, Qt::LeftButton, {}, centre(newButton));
        QObject *dialog = app.window->findChild<QObject *>("collectionDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        for (const char c : QByteArray("Classics"))
            QTest::keyClick(app.window, c);
        QTest::keyClick(app.window, Qt::Key_Return);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(app.library.collectionNames(), (QStringList{"Classics", "Science fiction"}));
        // A right-click on its tab offers to rename or delete it; Esc closes that.
        QTRY_COMPARE(app.items("shelfTab").size(), 3);
        QTest::mouseClick(app.window, Qt::RightButton, {}, centre(app.items("shelfTab").at(1)));
        QObject *menu = app.window->findChild<QObject *>("collectionMenu");
        QTRY_VERIFY(menu->property("opened").toBool());
        QCOMPARE(menu->property("name").toString(), QString("Classics"));
        QCOMPARE(app.library.collection(), QString("Classics"));
        // Under the pointer, on its tab.
        QQuickItem *menuItem = qobject_cast<QQuickItem *>(menu->property("contentItem").value<QObject *>());
        QVERIFY(menuItem);
        const QPointF menuAt = menuItem->mapToScene({0, 0});
        const QPointF tabAt = app.items("shelfTab").at(1)->mapToScene({0, 0});
        QVERIFY2(menuAt.y() >= tabAt.y() && menuAt.x() >= tabAt.x() - 20,
                 qPrintable(QString("the menu is at %1, %2").arg(menuAt.x()).arg(menuAt.y())));
        app.grab("library-collection-menu");
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!menu->property("visible").toBool());
        // Deleting asks first, and keeps the books.
        QVERIFY(QMetaObject::invokeMethod(dialog, "startDelete", Q_ARG(QVariant, QString("Science fiction"))));
        QTRY_VERIFY(dialog->property("opened").toBool());
        app.grab("library-delete-collection");
        QTest::keyClick(app.window, Qt::Key_Return);
        QTRY_VERIFY(!dialog->property("visible").toBool());
        QCOMPARE(app.library.collectionNames(), QStringList{"Classics"});
        QCOMPARE(app.library.count(), 3);
        Library reloaded(dir.path() + "/library.json", dir.path() + "/covers");
        QCOMPARE(reloaded.sortOrder(), QString("author"));
        QCOMPARE(reloaded.collectionNames(), QStringList{"Classics"});
        QVERIFY(reloaded.entry(dune).collections.isEmpty());
    }

    void statsPanelShowsTimeSpentAndLeft() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        write(dir.path() + "/stats.json", R"({"version": 1, "books": [],
            "days": {"2026-11-21": {"reading": 900000, "listening": 0},
                     "2026-11-22": {"reading": 300000, "listening": 1500000}}})");
        // Before the window, so it outlives the statistics that read it.
        QDateTime clock(QDate(2026, 11, 23), QTime(18, 0));
        AppWindow app(dir.path());
        // Installed, as main() does, so counted strings take their English forms.
        QCoreApplication::installTranslator(&app.translator);
        const auto uninstall = qScopeGuard([&] { QCoreApplication::removeTranslator(&app.translator); });
        app.stats.setClock([&] { return clock; });
        app.stats.setActive(true);
        QVERIFY(app.show());
        QVERIFY(app.reader.addText("Habits", QString("Some words to read every day. ").repeated(400)));
        QTRY_VERIFY(app.reader.hasBook());
        app.stats.noteActivity();
        // Twenty minutes read, then forty heard.
        for (int i = 0; i < 5; ++i) {
            clock = clock.addSecs(240);
            app.stats.noteActivity();
        }
        app.narrator.showForTests(Narrator::Playing, 0, 0);
        for (int i = 0; i < 10; ++i) {
            clock = clock.addSecs(240);
            emit app.narrator.heard(240000);
            app.stats.checkpoint();
        }
        app.narrator.showForTests(Narrator::Stopped, 0, 0);
        QTRY_COMPARE(app.items("statsButton").size(), 1);
        QQuickItem *button = app.items("statsButton").first();
        QTest::mouseMove(app.window, QPoint(20, 300));

        // The title bar's icon: bars centred on their button.
        QImage shot = app.grab("stats-button");
        QRect area = app.area(shot, button);
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
            shot.copy(area.adjusted(-8, -8, 8, 8)).scaled(area.width() * 8, area.height() * 8)
                .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/stats-button-zoom.png");
        const QRect bars = brightBoxInCircle(shot, area, 150);
        QVERIFY2(bars.isValid(), "no bars drawn on the button");
        const QPointF offset = QRectF(bars).center() - QRectF(area).center();
        QVERIFY2(qAbs(offset.x()) <= 1.5 && qAbs(offset.y()) <= 1.5,
                 qPrintable(QString("the bars are %1, %2 px off the button's centre").arg(offset.x()).arg(offset.y())));
        QVERIFY2(bars.width() >= 10 && bars.height() >= 10, qPrintable(QString("bars are %1x%2").arg(bars.width()).arg(bars.height())));

        QTest::keyClick(app.window, Qt::Key_I);
        QObject *panel = app.window->findChild<QObject *>("statsPanel");
        QVERIFY(panel);
        QTRY_VERIFY(panel->property("opened").toBool());
        auto value = [&](const QString &name) {
            const QList<QQuickItem *> found = app.items(name);
            return found.isEmpty() ? QString("<none>") : found.first()->property("value").toString();
        };
        QTRY_COMPARE(value("statsBookTotal"), QString("1 h"));
        QCOMPARE(value("statsTimeLeft"), ReadingStats::duration(app.reader.minutesLeft() * 60));
        QVERIFY(app.reader.minutesLeft() > 0);
        QCOMPARE(value("statsToday"), QString("1 h"));
        QCOMPARE(value("statsStreak"), QString("3 days"));
        QCOMPARE(app.items("statsBookDays").size(), 1);
        QCOMPARE(app.items("statsBookDays").first()->property("text").toString(),
                 "Read on 1 day since " + QLocale().toString(QDate(2026, 11, 23), QLocale::ShortFormat));

        // Today's bar: heard in the full accent twice as tall as read in
        // the faded one, and the tallest of the week.
        shot = app.grab("stats-panel");
        const QList<QQuickItem *> heard = app.items("statsListeningBar");
        const QList<QQuickItem *> read = app.items("statsReadingBar");
        QCOMPARE(heard.size(), 7);
        QCOMPARE(read.size(), 7);
        QCOMPARE(heard.last()->height(), heard.last()->parentItem()->height() * 40 / 60);
        QCOMPARE(read.last()->height(), heard.last()->height() / 2);
        QCOMPARE(heard.at(4)->height(), 0.0);
        auto accent = [&](const QRect &r) {
            int count = 0;
            for (int y = r.top(); y <= r.bottom(); ++y)
                for (int x = r.left(); x <= r.right(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    count += c.red() > 200 && c.green() > 170 && c.blue() < 80;
                }
            return count;
        };
        const QRect heardArea = app.area(shot, heard.last()).adjusted(2, 2, -2, -2);
        QVERIFY2(accent(heardArea) > heardArea.width() * heardArea.height() * 9 / 10,
                 "today's listening isn't drawn in the accent");
        const QRect readArea = app.area(shot, read.last()).adjusted(2, 2, -2, -2);
        QCOMPARE(accent(readArea), 0); // faded, not the full accent
        QVERIFY(brightPixels(shot, readArea, 60) > readArea.width() * readArea.height() / 2);
        // A day with nothing has no bar.
        QCOMPARE(accent(app.area(shot, heard.at(4)->parentItem())), 0);

        // I again closes it; the library shows every book and where the time went.
        QTest::keyClick(app.window, Qt::Key_I);
        QTRY_VERIFY(!panel->property("opened").toBool());
        app.reader.closeBook();
        QTRY_COMPARE(app.items("libraryStatsButton").size(), 1);
        QQuickItem *libraryButton = app.items("libraryStatsButton").first();
        app.grab("stats-library"); // waits for the library to settle where it is clicked
        QTest::mouseClick(app.window, Qt::LeftButton, {},
                          libraryButton->mapToScene(QPointF(libraryButton->width() / 2, libraryButton->height() / 2)).toPoint());
        QTRY_VERIFY(panel->property("opened").toBool());
        QTRY_VERIFY(app.items("statsBook").isEmpty());
        QCOMPARE(value("statsToday"), QString("1 h"));
        app.grab("stats-panel-library");
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!panel->property("opened").toBool());
    }

    void languageNoticeOffersAVoiceAboveTheNarrationBar() {
        QSettings().remove("reader");
        QSettings().remove("voice");
        const auto cleanup = qScopeGuard([] { QSettings().remove("voice"); });
        QTemporaryDir dir;
        AppWindow app(dir.path());
        app.narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        app.narrator.setVoice("af_heart");
        QVERIFY(app.show());
        QVERIFY(app.items("languageNotice").isEmpty());
        // Pasted text has no metadata: its words say it is Portuguese.
        QVERIFY(app.reader.addText("O farol", QStringList(3, storyIn("pt")).join("\n\n")));
        QTRY_COMPARE(app.items("languageNotice").size(), 1);
        QQuickItem *notice = app.items("languageNotice").first();
        QQuickItem *text = app.items("languageNoticeText").value(0);
        QQuickItem *accept = app.items("languageNoticeAccept").value(0);
        QQuickItem *dismiss = app.items("languageNoticeDismiss").value(0);
        QQuickItem *bar = app.items("narrationBar").value(0);
        QVERIFY(text && accept && dismiss && bar);
        QCOMPARE(text->property("text").toString(),
                 QString("This book seems to be written in Portuguese, but Heart reads in English."));
        QCOMPARE(accept->property("text").toString(), QString("Read with Dora"));
        QTest::mouseMove(app.window, QPoint(20, 300));

        auto check = [&](const QString &name) {
            const QImage shot = app.grab(name);
            const QRect area = app.area(shot, notice);
            if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
                shot.copy(area.adjusted(-8, -8, 8, 8)).scaled(area.width() * 2, area.height() * 2)
                    .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/" + name + "-zoom.png");
            // Inside the window and clear of the narration bar.
            QVERIFY2(QRect(QPoint(0, 0), shot.size()).contains(area), qPrintable(name));
            const QRect barArea = app.area(shot, bar);
            QVERIFY2(area.bottom() < barArea.top(),
                     qPrintable(QString("%1: notice ends at %2, the bar starts at %3").arg(name).arg(area.bottom()).arg(barArea.top())));
            // Its text is drawn, and the button and the cross sit inside it,
            // the text clear of them.
            const QRect textArea = app.area(shot, text);
            QVERIFY2(brightPixels(shot, textArea) > 100, qPrintable(name));
            const QRect acceptArea = app.area(shot, accept), dismissArea = app.area(shot, dismiss);
            QVERIFY(area.contains(acceptArea) && area.contains(dismissArea) && area.contains(textArea));
            QVERIFY(textArea.right() < acceptArea.left() && acceptArea.right() < dismissArea.left());
            // The button is filled with the accent, its label on it.
            int accentFill = 0;
            for (int y = acceptArea.top(); y <= acceptArea.bottom(); ++y)
                for (int x = acceptArea.left(); x <= acceptArea.right(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    accentFill += c.red() > 200 && c.green() > 170 && c.blue() < 80;
                }
            QVERIFY2(accentFill > acceptArea.width() * acceptArea.height() / 3, qPrintable(QString::number(accentFill)));
            // The cross is centred on its button.
            const QRect cross = brightBoxInCircle(shot, dismissArea, 150);
            QVERIFY2(cross.isValid(), "no cross drawn");
            const QPointF offset = QRectF(cross).center() - QRectF(dismissArea).center();
            QVERIFY2(qAbs(offset.x()) <= 1.5 && qAbs(offset.y()) <= 1.5,
                     qPrintable(QString("the cross is %1, %2 px off centre").arg(offset.x()).arg(offset.y())));
        };
        check("language-notice");
        // In the narrowest window the text wraps rather than running under the button.
        app.window->resize(640, 720);
        QTRY_COMPARE(app.window->width(), 640);
        check("language-notice-narrow");
        app.window->resize(1100, 720);
        QTRY_COMPARE(app.window->width(), 1100);

        // Taking it switches the voice, and the notice goes.
        QTest::mouseClick(app.window, Qt::LeftButton, {},
                          accept->mapToScene(QPointF(accept->width() / 2, accept->height() / 2)).toPoint());
        QTRY_COMPARE(app.narrator.voice(), QString("pf_dora"));
        QTRY_VERIFY(app.items("languageNotice").isEmpty());

        // Dismissed, it doesn't come back for the book.
        app.narrator.setVoice("af_heart");
        QTRY_COMPARE(app.items("languageNotice").size(), 1);
        QTest::mouseClick(app.window, Qt::LeftButton, {},
                          dismiss->mapToScene(QPointF(dismiss->width() / 2, dismiss->height() / 2)).toPoint());
        QTRY_VERIFY(app.items("languageNotice").isEmpty());
        QCOMPARE(app.narrator.voice(), QString("af_heart"));
        app.narrator.setOverrides({}, {});
    }

    void languageNoticeNamesAVoiceToInstall() {
        QSettings().remove("reader");
        QSettings().remove("voice");
        const auto cleanup = qScopeGuard([] { QSettings().remove("voice"); });
        QTemporaryDir dir;
        AppWindow app(dir.path());
        app.narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        app.narrator.setVoice("af_heart");
        QVERIFY(app.show());
        QVERIFY(app.reader.addText("Der Leuchtturm", QStringList(3, storyIn("de")).join("\n\n")));
        QTRY_COMPARE(app.items("languageNotice").size(), 1);
        QCOMPARE(app.items("languageNoticeText").value(0)->property("text").toString(),
                 QString("This book seems to be written in German, and no installed voice reads it."));
        // Nothing to switch to, so no button; only how to get a voice.
        QVERIFY(app.items("languageNoticeAccept").isEmpty());
        QQuickItem *notice = app.items("languageNotice").first();
        bool hint = false;
        for (QQuickItem *item : notice->findChildren<QQuickItem *>())
            hint |= item->isVisible()
                    && item->property("text").toString() == "Qwen3-TTS reads it once installed: omareader setup --engine qwen";
        QVERIFY(hint);
        app.grab("language-notice-install");
        app.narrator.setOverrides({}, {});
    }

    void narrationBarShowsTheSleepTimer() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        QVERIFY(app.reader.addText("Bedtime", "Some words to hear before sleeping.\n\nAnd a few more of them."));
        QTRY_COMPARE(app.items("sleepButton").size(), 1);
        QQuickItem *button = app.items("sleepButton").first();
        QTest::mouseMove(app.window, QPoint(20, 300));

        auto zoom = [&](const QImage &shot, const QRect &area, const QString &name) {
            if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
                shot.copy(area.adjusted(-8, -8, 8, 8)).scaled(area.width() * 8, area.height() * 8)
                    .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/" + name + ".png");
        };
        auto accent = [](const QImage &shot, const QRect &area) {
            int count = 0;
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.right(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    count += c.red() > 200 && c.green() > 170 && c.blue() < 80;
                }
            return count;
        };

        // Off: a moon in the text's colour, centred on its button, and no
        // time beside it.
        QImage shot = app.grab("sleep-timer-off");
        QRect area = app.area(shot, button);
        zoom(shot, area, "sleep-timer-off-zoom");
        const QRect moon = brightBoxInCircle(shot, area, 150);
        QVERIFY2(moon.isValid(), "no moon drawn on the button");
        const QPointF offset = QRectF(moon).center() - QRectF(area).center();
        QVERIFY2(qAbs(offset.x()) <= 1.5 && qAbs(offset.y()) <= 1.5,
                 qPrintable(QString("the moon is %1, %2 px off the button's centre").arg(offset.x()).arg(offset.y())));
        QVERIFY2(moon.width() >= 9 && moon.height() >= 12, qPrintable(QString("moon is %1x%2").arg(moon.width()).arg(moon.height())));
        // A crescent, not a disc: its middle, right of centre, is empty.
        QVERIFY(qGray(shot.pixel(moon.right() - 1, moon.center().y())) < 150);
        QCOMPARE(accent(shot, area), 0);
        QVERIFY(app.items("sleepLabel").isEmpty());

        // On: the moon lights up in the accent, with the time left beside it.
        app.narrator.sleepAfter(30);
        QTRY_COMPARE(app.items("sleepLabel").size(), 1);
        QQuickItem *label = app.items("sleepLabel").first();
        QCOMPARE(label->property("text").toString(), QString("30:00"));
        shot = app.grab("sleep-timer-on");
        area = app.area(shot, button);
        zoom(shot, area.united(app.area(shot, label)), "sleep-timer-on-zoom");
        QVERIFY2(accent(shot, area) > 30, qPrintable(QString::number(accent(shot, area))));
        QVERIFY2(accent(shot, app.area(shot, label)) > 20, qPrintable(QString::number(accent(shot, app.area(shot, label)))));
        // It sits inside the bar, clear of the speed buttons.
        QQuickItem *bar = app.items("narrationBar").value(0);
        QVERIFY(bar);
        const QRectF inBar = label->mapRectToItem(bar, QRectF(0, 0, label->width(), label->height()));
        QVERIFY(inBar.left() > 0 && inBar.right() < bar->width());

        app.narrator.sleepAtEndOfChapter();
        QTRY_COMPARE(label->property("text").toString(), QString("End of chapter"));
        app.grab("sleep-timer-chapter");
        // The play button stays in the middle of the bar.
        QQuickItem *play = nullptr;
        for (QQuickItem *item : bar->findChildren<QQuickItem *>())
            if (item->width() == 60 && item->height() == 60 && QString(item->metaObject()->className()).startsWith("AbstractButton"))
                play = item;
        QVERIFY(play);
        const qreal playCentre = play->mapRectToItem(bar, QRectF(0, 0, 60, 60)).center().x();
        QVERIFY2(qAbs(playCentre - bar->width() / 2) <= 1, qPrintable(QString("%1 in %2").arg(playCentre).arg(bar->width())));
        // Even in the narrowest window, the longest of them stays clear of
        // the speed and the transport buttons.
        app.window->resize(640, 720);
        QTRY_COMPARE(app.window->width(), 640);
        app.grab("sleep-timer-narrow");
        const QRectF narrow = label->mapRectToItem(bar, QRectF(0, 0, label->width(), label->height()));
        // Past the play button and the next-sentence one beside it.
        const qreal transportEnd = play->mapRectToItem(bar, QRectF(0, 0, 60, 60)).right() + 8 + 44;
        QVERIFY2(narrow.left() > transportEnd && narrow.right() < bar->width(),
                 qPrintable(QString("%1 to %2 in %3, the buttons end at %4").arg(narrow.left()).arg(narrow.right()).arg(bar->width()).arg(transportEnd)));
        QQuickItem *faster = app.items("fasterButton").value(0);
        QVERIFY(faster);
        const QRectF fasterInBar = faster->mapRectToItem(bar, QRectF(0, 0, faster->width(), faster->height()));
        QVERIFY2(fasterInBar.right() <= bar->width() - 8 && fasterInBar.left() > narrow.right(),
                 qPrintable(QString("+ from %1 to %2 in %3").arg(fasterInBar.left()).arg(fasterInBar.right()).arg(bar->width())));
        // The voice's name gives way to it, and comes back with room.
        QVERIFY(app.items("voiceName").isEmpty());
        app.window->resize(1100, 720);
        QTRY_COMPARE(app.items("voiceName").size(), 1);

        // C opens the menu; the first choice is ten minutes.
        QObject *menu = app.window->findChild<QObject *>("sleepMenu");
        QVERIFY(menu);
        QTest::keyClick(app.window, Qt::Key_C);
        QTRY_VERIFY(menu->property("opened").toBool());
        app.grab("sleep-timer-menu");
        // It opens above the bar, not over it.
        QQuickItem *menuBox = qvariant_cast<QQuickItem *>(menu->property("background"));
        QVERIFY(menuBox);
        QVERIFY2(menuBox->mapToItem(bar, QPointF(0, menuBox->height())).y() <= 0,
                 qPrintable(QString::number(menuBox->mapToItem(bar, QPointF(0, menuBox->height())).y())));
        QTest::keyClick(app.window, Qt::Key_Down);
        QTest::keyClick(app.window, Qt::Key_Return);
        QTRY_COMPARE(app.narrator.sleepMinutes(), 10);
        QTRY_VERIFY(!menu->property("opened").toBool());
        QTRY_COMPARE(label->property("text").toString(), QString("10:00"));
        app.narrator.cancelSleep();
        QTRY_VERIFY(app.items("sleepLabel").isEmpty());
    }

    void readerDrawsFootnotesSmallerAndQuieter() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString path = dir.filePath("notes.txt");
        write(path, "notes");
        Book book;
        book.path = path;
        book.title = "Footnoted";
        book.format = "pdf";
        const QString words = "Hollow hills hold old halls";
        book.chapters = {{"One", {{words, 0}, {words, 0, {}, true}}}};
        book.segment();
        app.reader.openBook(std::make_shared<Book>(book));
        QTRY_COMPARE(app.items("bookParagraph").size(), 2);
        QTest::mouseMove(app.window, QPoint(1050, 650));

        // The rows the text's ink covers, and its brightest pixel.
        const QImage shot = app.grab("footnote");
        struct Ink { int top = -1, bottom = -1, brightest = 0; };
        auto ink = [&](QQuickItem *item) {
            Ink found;
            const QRect area = app.area(shot, item).intersected(shot.rect());
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.right(); ++x) {
                    const int light = qGray(shot.pixel(x, y));
                    if (light > 90) {
                        found.top = found.top < 0 ? y : found.top;
                        found.bottom = y;
                    }
                    found.brightest = qMax(found.brightest, light);
                }
            return found;
        };
        Ink body, note;
        for (QQuickItem *item : app.items("bookParagraph"))
            (item->property("index").toInt() == 0 ? body : note) = ink(item);
        QVERIFY2(body.top >= 0 && note.top >= 0, "a paragraph isn't drawn");
        const int bodyHeight = body.bottom - body.top, noteHeight = note.bottom - note.top;
        QVERIFY2(noteHeight < bodyHeight * 0.9,
                 qPrintable(QString("the note is %1 px tall, the text %2 px").arg(noteHeight).arg(bodyHeight)));
        // Drawn in the muted colour (#8b8b94), the text in the body's (#d6d6da).
        QVERIFY2(body.brightest > 190, qPrintable(QString::number(body.brightest)));
        QVERIFY2(note.brightest < 160, qPrintable(QString::number(note.brightest)));
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS")) {
            const QRect both = app.area(shot, app.items("bookParagraph").first())
                                   .united(app.area(shot, app.items("bookParagraph").last()));
            shot.copy(QRect(both.left() + both.width() / 4, both.top(), both.width() / 2, both.height()))
                .scaled(both.width(), both.height() * 2).save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/footnote-zoom.png");
        }
    }

    void readerDrawsHighlightsNotesAndBookmarks() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString words = " has plain words in it, enough of them to wrap across a few lines of the column.";
        QVERIFY(app.reader.addText("Notes", "First" + words + "\n\nSecond" + words + "\n\nThird" + words));
        QTRY_COMPARE(app.items("bookParagraph").size(), 3);
        QTest::mouseMove(app.window, QPoint(1050, 650));

        // Pixels tinted with the accent, and filled with it, in each paragraph.
        auto marks = [&](const QString &name) {
            const QImage shot = app.grab(name);
            QList<int> tint(3), solid(3);
            for (QQuickItem *item : app.items("bookParagraph")) {
                const int index = item->property("index").toInt();
                const QRect area = app.area(shot, item).intersected(shot.rect());
                for (int y = area.top(); y <= area.bottom(); ++y)
                    for (int x = area.left(); x <= area.right(); ++x) {
                        const QColor c = shot.pixelColor(x, y);
                        tint[index] += c.red() > 50 && c.red() < 140 && c.red() > c.blue() + 30;
                        solid[index] += c.red() > 200 && c.green() > 170 && c.blue() < 80;
                    }
            }
            return std::pair{tint, solid};
        };
        const auto [plainTint, plainSolid] = marks("notes-plain");
        for (int i = 0; i < 3; ++i)
            QVERIFY2(plainTint[i] < 50 && plainSolid[i] < 10, qPrintable(QString("%1: %2, %3").arg(i).arg(plainTint[i]).arg(plainSolid[i])));

        // A highlight tints its passage, and only that.
        const QString id = app.annotations.addHighlight(1, 0, 1, 30);
        QVERIFY(!id.isEmpty());
        const auto [tint, solid] = marks("notes-highlight");
        QVERIFY2(tint[1] > 2000, qPrintable(QString::number(tint[1])));
        QVERIFY(tint[0] < 50 && tint[2] < 50);
        QVERIFY2(solid[1] < 10, qPrintable(QString::number(solid[1])));

        // A note underlines it in the accent.
        app.annotations.setNote(id, "Worth rereading.");
        const auto [notedTint, notedSolid] = marks("notes-note");
        QVERIFY2(notedSolid[1] > 40, qPrintable(QString::number(notedSolid[1])));
        QVERIFY(notedTint[1] > 2000);

        // A bookmark shows as a ribbon beside its paragraph, and fills the title bar's.
        QQuickItem *button = app.items("bookmarkButton").value(0);
        QVERIFY(button);
        auto accentIn = [&](const QImage &shot, QQuickItem *item) {
            const QRect area = app.area(shot, item).intersected(shot.rect());
            int count = 0;
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.right(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    count += c.red() > 200 && c.green() > 170 && c.blue() < 80;
                }
            return count;
        };
        QImage shot = app.grab("notes-no-bookmark");
        QVERIFY(app.items("paragraphBookmark").isEmpty());
        QCOMPARE(accentIn(shot, button), 0);
        app.reader.goTo(0, 2, 0);
        app.reader.toggleBookmark();
        QVERIFY(app.reader.bookmarked());
        QTRY_COMPARE(app.items("paragraphBookmark").size(), 1);
        QQuickItem *ribbon = app.items("paragraphBookmark").first();
        QQuickItem *third = nullptr;
        for (QQuickItem *item : app.items("bookParagraph"))
            if (item->property("index").toInt() == 2)
                third = item;
        QVERIFY(third && third->isAncestorOf(ribbon));
        shot = app.grab("notes-bookmark");
        QVERIFY2(accentIn(shot, ribbon) > 60, qPrintable(QString::number(accentIn(shot, ribbon))));
        QVERIFY2(accentIn(shot, button) > 60, qPrintable(QString::number(accentIn(shot, button))));
        // The ribbon is drawn in the middle of its button.
        QRect drawn;
        const QRect area = app.area(shot, button);
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x) {
                const QColor c = shot.pixelColor(x, y);
                if (c.red() > 200 && c.green() > 170 && c.blue() < 80)
                    drawn |= QRect(x, y, 1, 1);
            }
        const QPointF offset = QRectF(drawn).center() - QRectF(area).center();
        QVERIFY2(qAbs(offset.x()) <= 1.0 && qAbs(offset.y()) <= 1.0,
                 qPrintable(QString("the ribbon is %1, %2 px off the button's centre").arg(offset.x()).arg(offset.y())));
        // The ribbon sits in the margin, clear of the text.
        QVariant first;
        QMetaObject::invokeMethod(third, "rectFor", Q_RETURN_ARG(QVariant, first), Q_ARG(QVariant, 0));
        QVERIFY(ribbon->mapRectToScene(QRectF(0, 0, ribbon->width(), ribbon->height())).right()
                < third->mapToScene(first.toRectF().topLeft()).x() - 4);
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void readerHighlightsWhatIsDraggedOver() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString first = "First has plain words in it, enough of them to wrap across a few lines.";
        const QString second = "Second has more words in it, enough of them to wrap across a few lines.";
        QVERIFY(app.reader.addText("Drag", first + "\n\n" + second));
        QTRY_COMPARE(app.items("bookParagraph").size(), 2);
        auto paragraph = [&](int index) -> QQuickItem * {
            for (QQuickItem *item : app.items("bookParagraph"))
                if (item->property("index").toInt() == index)
                    return item;
            return nullptr;
        };
        // Where a character is on screen.
        auto point = [&](int index, int position) {
            QQuickItem *item = paragraph(index);
            QVariant r;
            QMetaObject::invokeMethod(item, "rectFor", Q_RETURN_ARG(QVariant, r), Q_ARG(QVariant, position));
            return item->mapToScene(r.toRectF().center()).toPoint();
        };

        // From inside "plain" in the first paragraph to inside "more" in the second.
        const QPoint from = point(0, int(first.indexOf("plain")) + 2);
        const QPoint to = point(1, int(second.indexOf("more")) + 2);
        QTest::mousePress(app.window, Qt::LeftButton, {}, from);
        QTest::mouseMove(app.window, from + QPoint(20, 0));
        QTest::mouseMove(app.window, (from + to) / 2);
        QTest::mouseMove(app.window, to);
        QTest::mouseRelease(app.window, Qt::LeftButton, {}, to);
        QObject *menu = app.window->findChild<QObject *>("selectionMenu");
        QVERIFY(menu);
        QTRY_VERIFY(menu->property("opened").toBool());
        QObject *list = app.window->findChild<QObject *>("chapterList");
        QVERIFY(list->property("hasSelection").toBool());
        QCOMPARE(list->property("selectionStartParagraph").toInt(), 0);
        QCOMPARE(list->property("selectionEndParagraph").toInt(), 1);
        app.grab("notes-selection");

        QQuickItem *highlight = app.items("highlightSelection").value(0);
        QVERIFY(highlight);
        QTest::mouseClick(app.window, Qt::LeftButton, {},
                          highlight->mapToScene(QPointF(highlight->width() / 2, highlight->height() / 2)).toPoint());
        QTRY_COMPARE(app.annotations.count(), 1);
        QCOMPARE(app.annotations.items().first().toMap().value("text").toString(),
                 first.mid(first.indexOf("plain")) + "\nSecond has more");
        QTRY_VERIFY(!menu->property("opened").toBool());
        QVERIFY(!list->property("hasSelection").toBool());

        // A click on the highlight opens its note, kept as it closes.
        QObject *editor = app.window->findChild<QObject *>("noteEditor");
        QVERIFY(editor);
        QTest::mouseClick(app.window, Qt::LeftButton, {}, point(1, 2));
        QTRY_VERIFY(editor->property("opened").toBool());
        QQuickItem *note = app.items("noteText").value(0);
        QTRY_VERIFY(note && note->hasActiveFocus());
        for (const char c : QByteArray("mind the tern."))
            QTest::keyClick(app.window, c);
        app.grab("notes-editor");
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("opened").toBool());
        QCOMPARE(app.annotations.items().first().toMap().value("note").toString(), QString("mind the tern."));
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void notesPanelListsWhatWasMarked() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        QVERIFY(app.reader.addText("Panel", "First paragraph to mark.\n\nSecond paragraph to bookmark."));
        QTRY_COMPARE(app.items("bookParagraph").size(), 2);
        const QString id = app.annotations.addHighlight(0, 0, 0, 5);
        app.annotations.setNote(id, "A note on it.");
        app.reader.goTo(0, 1, 0);
        app.reader.toggleBookmark();

        // N opens the drawer on the notes, listed in reading order.
        QObject *panel = app.window->findChild<QObject *>("contentsPanel");
        QVERIFY(panel);
        QTest::keyClick(app.window, Qt::Key_N);
        QTRY_VERIFY(panel->property("opened").toBool());
        QCOMPARE(panel->property("tab").toInt(), 1);
        QTRY_COMPARE(app.items("removeAnnotation").size(), 2);
        app.grab("notes-panel");

        // Removing one from the list removes it everywhere.
        QQuickItem *remove = app.items("removeAnnotation").last();
        QTest::mouseClick(app.window, Qt::LeftButton, {},
                          remove->mapToScene(QPointF(remove->width() / 2, remove->height() / 2)).toPoint());
        QTRY_COMPARE(app.annotations.count(), 1);
        QVERIFY(!app.reader.bookmarked());

        // T shows the contents in the same drawer, and T again closes it.
        QTest::keyClick(app.window, Qt::Key_T);
        QTRY_COMPARE(panel->property("tab").toInt(), 0);
        QVERIFY(panel->property("opened").toBool());
        QTest::keyClick(app.window, Qt::Key_T);
        QTRY_VERIFY(!panel->property("opened").toBool());
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void searchPanelFindsAMatchAndMarksIt() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString path = dir.filePath("search.txt");
        write(path, "search");
        Book book;
        book.path = path;
        book.title = "Search";
        book.format = "txt";
        QList<Paragraph> filler;
        for (int i = 0; i < 30; ++i)
            filler.append({"Plain words that fill the page and go on for a while, so the chapter is longer than "
                           "the window.", 0, {}});
        QList<Paragraph> second = filler;
        second.append({"At last the lighthouse keeper climbed the stairs.", 0, {}});
        book.chapters = {{"Shore", filler}, {"Tower", second}};
        book.segment();
        app.reader.openBook(std::make_shared<Book>(book));
        QTRY_VERIFY(!app.items("bookParagraph").isEmpty());

        // The button in the title bar draws its glass inside its circle.
        QQuickItem *button = app.items("searchButton").value(0);
        QVERIFY(button);
        const QImage bar = app.grab("search-button");
        const QRect glass = brightBoxInCircle(bar, app.area(bar, button), 150);
        QVERIFY2(!glass.isEmpty(), "the magnifying glass isn't drawn");
        const QPointF centre = QRectF(app.area(bar, button)).center();
        QVERIFY2(qAbs(QRectF(glass).center().x() - centre.x()) <= 2 && qAbs(QRectF(glass).center().y() - centre.y()) <= 2,
                 qPrintable(QString("the glass is off centre: %1,%2 in a button centred on %3,%4")
                                .arg(QRectF(glass).center().x()).arg(QRectF(glass).center().y())
                                .arg(centre.x()).arg(centre.y())));
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
            bar.copy(app.area(bar, button)).scaled(app.area(bar, button).size() * 8)
                .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/search-button-zoom.png");

        // / opens the drawer on the search, with the words to type in focus.
        QObject *panel = app.window->findChild<QObject *>("contentsPanel");
        QVERIFY(panel);
        QTest::keyClick(app.window, Qt::Key_Slash);
        QTRY_VERIFY(panel->property("opened").toBool());
        QCOMPARE(panel->property("tab").toInt(), 2);
        QQuickItem *field = app.items("searchField").value(0);
        QTRY_VERIFY(field && field->hasActiveFocus());
        app.grab("search-empty");
        // Letters that are shortcuts elsewhere go into the field.
        for (const char c : QByteArray("lighthouse"))
            QTest::keyClick(app.window, c);
        QCOMPARE(field->property("text").toString(), QString("lighthouse"));
        QVERIFY(panel->property("opened").toBool());
        QTRY_COMPARE(app.reader.searchCount(), 1);
        QTRY_COMPARE(app.items("searchResult").size(), 1);
        app.grab("search-results");

        // Return goes to it and marks it in the text, in view.
        QTest::keyClick(app.window, Qt::Key_Return);
        QTRY_VERIFY(!panel->property("opened").toBool());
        QCOMPARE(app.reader.chapter(), 1);
        QCOMPARE(app.reader.match().value("paragraph").toInt(), 30);
        QQuickItem *found = nullptr;
        QTRY_VERIFY((found = [&]() -> QQuickItem * {
            for (QQuickItem *item : app.items("bookParagraph"))
                if (item->property("index").toInt() == 30)
                    return item;
            return nullptr;
        }()));
        QQuickItem *list = app.window->findChild<QQuickItem *>("chapterList");
        QVERIFY(list);
        const QImage marked = app.grab("search-match");
        QVariant rect;
        QMetaObject::invokeMethod(found, "rectFor", Q_RETURN_ARG(QVariant, rect), Q_ARG(QVariant, 9));
        const QRectF start = rect.toRectF();
        QMetaObject::invokeMethod(found, "rectFor", Q_RETURN_ARG(QVariant, rect), Q_ARG(QVariant, 19));
        const QRectF end = rect.toRectF();
        const QRectF word = found->mapRectToScene(QRectF(start.x(), start.y(), end.x() - start.x(), start.height()));
        const QRectF view = list->mapRectToScene(QRectF(0, 0, list->width(), list->height()));
        QVERIFY2(view.contains(word), "the match isn't in view");
        // The match is tinted; the words before it aren't. Compared with the
        // same text once the mark is put away.
        app.reader.hideMatch();
        const QImage plain = app.grab("search-match-hidden");
        auto changed = [&](const QRectF &r) {
            const qreal ratio = marked.devicePixelRatio();
            int count = 0;
            for (int y = qRound(r.top() * ratio); y < qRound(r.bottom() * ratio); ++y)
                for (int x = qRound(r.left() * ratio); x < qRound(r.right() * ratio); ++x) {
                    const QColor a = marked.pixelColor(x, y), b = plain.pixelColor(x, y);
                    count += qAbs(a.red() - b.red()) + qAbs(a.green() - b.green()) + qAbs(a.blue() - b.blue()) > 30;
                }
            return count;
        };
        const int inside = changed(word);
        const int before = changed(word.translated(-word.width() - 4, 0));
        QVERIFY2(inside > word.width() * word.height() * 0.5,
                 qPrintable(QString("only %1 pixels changed on the match").arg(inside)));
        QCOMPARE(before, 0);
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
            marked.copy(word.adjusted(-80, -20, 80, 20).toRect()).scaled(word.adjusted(-80, -20, 80, 20).size().toSize() * 3)
                .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/search-match-zoom.png");

        // The view settling there leaves the reading place on the match.
        QTest::qWait(600);
        QCOMPARE(app.reader.sentence(), book.sentenceAt(1, 30, 9));
        // Moved away without a key or a flick, as the scroll bar does, the
        // reading place follows the view again.
        list->setProperty("contentY", list->property("originY").toReal());
        QTRY_VERIFY(app.reader.sentence() < book.sentenceAt(1, 5, 0));
        app.reader.showMatch(0);
        QTest::qWait(600);
        QCOMPARE(app.reader.sentence(), book.sentenceAt(1, 30, 9));

        // F3 brings the mark back on the same match, the only one, and
        // Escape takes it away.
        QTest::keyClick(app.window, Qt::Key_F3);
        QTRY_COMPARE(app.reader.match().value("paragraph").toInt(), 30);
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(app.reader.match().isEmpty());
        QTest::keyClick(app.window, Qt::Key_F3);
        QTRY_COMPARE(app.reader.match().value("paragraph").toInt(), 30);

        // Shift+Return in the field reads aloud from the match. The tests'
        // home has no voice, so it only gets as far as saying so.
        QTest::keyClick(app.window, Qt::Key_Slash);
        QTRY_VERIFY(panel->property("opened").toBool());
        QTRY_VERIFY(field->hasActiveFocus());
        app.reader.goToChapter(0);
        QTest::keyClick(app.window, Qt::Key_Return, Qt::ShiftModifier);
        QTRY_VERIFY(!panel->property("opened").toBool());
        QCOMPARE(app.reader.chapter(), 1);
        QCOMPARE(app.reader.sentence(), book.sentenceAt(1, 30, 9));
        app.narrator.stop();
        app.narrator.clearError();
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void searchResultsShowChapterTitlesAsText() {
        // A heading that looks like markup must not load anything when its
        // chapter turns up in the search results.
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString path = dir.filePath("markup.txt");
        write(path, "markup");
        Book book;
        book.path = path;
        book.title = "Markup";
        book.format = "txt";
        const QString title = QString("<img src=\"http://127.0.0.1:%1/x.png\">Tower").arg(server.serverPort());
        book.chapters = {{"Shore", {{"Nothing here.", 0, {}}}}, {title, {{"The lighthouse stands.", 0, {}}}}};
        book.segment();
        app.reader.openBook(std::make_shared<Book>(book));
        QObject *panel = app.window->findChild<QObject *>("contentsPanel");
        QVERIFY(panel);
        QTest::keyClick(app.window, Qt::Key_Slash);
        QTRY_VERIFY(panel->property("opened").toBool());
        app.reader.search("lighthouse");
        QTRY_COMPARE(app.items("searchResult").size(), 1);
        bool shown = false;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
            if (item->property("text").toString() == title)
                shown = true;
            for (QQuickItem *child : item->childItems())
                walk(child);
        };
        walk(app.items("searchResult").first());
        QVERIFY2(shown, "the title isn't shown as it is written");
        QTest::keyClick(app.window, Qt::Key_T); // the contents list the title too
        // The event loop runs meanwhile, as an image request needs it to.
        QTest::qWait(1000);
        QVERIFY2(!server.hasPendingConnections(), "a chapter title loaded something from the network");
        app.reader.closeBook();
    }

    void helpShowsEveryShortcutOnScreen() {
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        app.window->setProperty("helpVisible", true);
        QTRY_VERIFY(!app.items("helpOverlay").isEmpty());
        QQuickItem *overlay = app.items("helpOverlay").first();
        // Every row, the last included, is inside the window with room to
        // spare, and no two overlap.
        auto check = [&](const QString &name) {
            app.grab(name);
            QList<QRectF> labels;
            std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
                if (item->isVisible() && QByteArray(item->metaObject()->className()).contains("Label")) {
                    const QRectF r = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
                    QVERIFY2(r.top() >= 16 && r.bottom() <= app.window->height() - 16 && r.left() >= 16
                                 && r.right() <= app.window->width() - 16,
                             qPrintable(item->property("text").toString() + " is off the window"));
                    for (const QRectF &other : std::as_const(labels))
                        QVERIFY2(!other.intersects(r), qPrintable(item->property("text").toString() + " overlaps another row"));
                    labels.append(r);
                }
                for (QQuickItem *child : item->childItems())
                    walk(child);
            };
            walk(overlay);
            QVERIFY(labels.size() > 50);
        };
        check("help");
        // A narrower window that is tall enough still shows them all, in one list.
        app.window->resize(900, 1100);
        check("help-narrow");
    }

    void everyNotesStringHasAPortugueseTranslation() {
        QFile file(QString(OMAREADER_SOURCE) + "/src/i18n/pt-BR.json");
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QJsonObject catalog = QJsonDocument::fromJson(file.readAll()).object();
        static const QRegularExpression call("\\b(?:qsTr|tr)\\(\\s*\"((?:[^\"\\\\]|\\\\.)*)\"");
        int found = 0;
        for (const QString name : {"src/ContentsPanel.qml", "src/NoteEditor.qml", "src/portalfilepicker.cpp",
                                   "src/ReaderView.qml", "src/HelpOverlay.qml"}) {
            QFile source(QString(OMAREADER_SOURCE) + "/" + name);
            QVERIFY(source.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(source.readAll());
            for (auto it = call.globalMatch(text); it.hasNext();) {
                QString key = it.next().captured(1);
                key.replace("\\\"", "\"").replace("\\n", "\n");
                ++found;
                QVERIFY2(catalog.contains(key), qPrintable(name + ": no pt-BR entry for: " + key));
            }
        }
        QVERIFY(found > 20);
    }

    void focusModeDimsAllButTheVoice() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        // The colour highlight, whose marks the counts below allow for.
        app.reader.setHighlight("both");
        QVERIFY(app.show());
        // Three paragraphs; the middle one has two sentences.
        const QString words = " has plain words in it, enough of them to wrap across a few lines of the column.";
        QVERIFY(app.reader.addText("Focus", "First" + words + "\n\nSecond" + words + " Third" + words + "\n\nFourth" + words));
        QTRY_VERIFY(app.reader.hasBook());
        QTRY_COMPARE(app.items("bookParagraph").size(), 3);
        // The mouse waits below the text, where it raises no tooltip over it.
        QTest::mouseMove(app.window, QPoint(550, 500));
        // The voice is on the fifth word of the second paragraph's first sentence.
        app.narrator.showForTests(Narrator::Paused, 1, 4);
        QCOMPARE(app.narrator.paragraph(), 1);

        auto light = [&](const QString &name) {
            const QImage shot = app.grab(name);
            QList<int> counts(3);
            for (QQuickItem *item : app.items("bookParagraph"))
                counts[item->property("index").toInt()] = brightPixels(shot, app.area(shot, item));
            return counts;
        };
        const QList<int> plain = light("focus-off");
        for (int count : plain)
            QVERIFY(count > 500);

        app.reader.setFocusMode(true);
        app.reader.setFadeRead(false);
        const QList<int> paragraph = light("focus-spotlight-paragraph");
        QVERIFY2(paragraph[0] < plain[0] / 10 && paragraph[2] < plain[2] / 10,
                 qPrintable(QString("around the voice: %1 and %2 of %3 and %4").arg(paragraph[0]).arg(paragraph[2]).arg(plain[0]).arg(plain[2])));
        QVERIFY2(paragraph[1] > plain[1] * 0.95, qPrintable(QString("%1 of %2").arg(paragraph[1]).arg(plain[1])));

        // The sentence spotlight quiets the paragraph's second sentence too.
        app.reader.setSpotlight("sentence");
        const QList<int> sentence = light("focus-spotlight-sentence");
        QVERIFY2(sentence[1] < paragraph[1] * 0.75 && sentence[1] > paragraph[1] * 0.25,
                 qPrintable(QString("%1 of %2").arg(sentence[1]).arg(paragraph[1])));

        // The trail fades what was read, and leaves what is to come.
        app.reader.setSpotlight("off");
        app.reader.setFadeRead(true);
        const QList<int> trail = light("focus-trail");
        QVERIFY(trail[0] < plain[0] / 10);
        QVERIFY(trail[2] > plain[2] * 0.95);
        QVERIFY2(trail[1] < plain[1] * 0.95 && trail[1] > plain[1] * 0.6,
                 qPrintable(QString("%1 of %2").arg(trail[1]).arg(plain[1])));

        // Without narration, nothing dims (and the highlight goes too).
        app.narrator.stop();
        const QList<int> stopped = light("focus-stopped");
        QVERIFY(stopped[0] > plain[0] * 0.95);
        QVERIFY(stopped[1] > plain[1] * 0.7);
        QVERIFY(stopped[2] > plain[2] * 0.95);
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void highlightStylesChangeWhatIsMarked() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        app.reader.setHighlight("both");
        QVERIFY(app.show());
        QVERIFY(app.reader.addText("Styles", "One sentence with plain words in it to read aloud. And a second one after it."));
        QTRY_COMPARE(app.items("bookParagraph").size(), 1);
        app.narrator.showForTests(Narrator::Paused, 0, 3);
        QQuickItem *paragraph = app.items("bookParagraph").first();

        // How many pixels are filled with the accent, and how many are tinted with it.
        auto marks = [&](const QString &name) {
            const QImage shot = app.grab(name);
            const QRect area = app.area(shot, paragraph);
            int solid = 0, tint = 0;
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.right(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    solid += c.red() > 200 && c.green() > 170 && c.blue() < 80;
                    tint += c.red() > 25 && c.red() < 120 && c.red() > c.blue() + 12;
                }
            return std::pair{solid, tint};
        };
        const auto [boxed, tinted] = marks("highlight-both");
        QVERIFY(boxed > 300);
        QVERIFY(tinted > 1000);

        app.reader.setHighlight("sentence");
        const auto [sentenceSolid, sentenceTint] = marks("highlight-sentence");
        QVERIFY2(sentenceSolid < 20, qPrintable(QString::number(sentenceSolid)));
        QVERIFY(sentenceTint > 1000);

        app.reader.setHighlight("word");
        const auto [wordSolid, wordTint] = marks("highlight-word");
        QVERIFY(wordSolid > 300);
        QVERIFY2(wordTint < tinted / 4, qPrintable(QString("%1 of %2").arg(wordTint).arg(tinted)));

        // A subtle word is written in the accent, not boxed in it.
        app.reader.setHighlightStrength("subtle");
        const auto [subtleSolid, subtleTint] = marks("highlight-word-subtle");
        Q_UNUSED(subtleTint);
        QVERIFY2(subtleSolid > 10 && subtleSolid < boxed / 3, qPrintable(QString("%1 of %2").arg(subtleSolid).arg(boxed)));

        // A strong sentence is tinted more deeply than a normal one.
        auto sentenceShade = [&](const QString &strength) {
            app.reader.setHighlight("sentence");
            app.reader.setHighlightStrength(strength);
            const QImage shot = app.grab("highlight-sentence-" + strength);
            const QRect area = app.area(shot, paragraph);
            int deepest = 0;
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.left() + area.width() / 2; ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    if (c.red() < 120)
                        deepest = qMax(deepest, c.red() - c.blue());
                }
            return deepest;
        };
        const int subtle = sentenceShade("subtle"), normal = sentenceShade("normal"), strong = sentenceShade("strong");
        QVERIFY2(subtle < normal && normal < strong, qPrintable(QString("%1 %2 %3").arg(subtle).arg(normal).arg(strong)));
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void glassWindowGlidesOverTheSpokenWord() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString text = "The voice reads these plain words aloud while a glass window glides along the line over "
                             "each one of them in turn, and a long word like pneumonoultramicroscopicsilicovolcanoconiosis stretches it, and "
                             "then the reading goes on across many more lines of the column until it comes to an end";
        QVERIFY(app.reader.addText("Glass", text));
        QTRY_COMPARE(app.items("bookParagraph").size(), 1);
        QCOMPARE(app.reader.highlight(), QString("glass"));
        QTest::mouseMove(app.window, QPoint(550, 700));

        // The glass sits on the paragraph's text, so its rect is the text's.
        auto glass = [&]() { return app.items("readingGlass").value(0); };
        auto speak = [&](int word) {
            app.narrator.showForTests(Narrator::Paused, 0, word);
            QTRY_VERIFY(glass() && glass()->property("settled").toBool());
        };
        auto panes = [&]() {
            QList<QRectF> rects;
            for (QQuickItem *pane : app.items("readingGlassPane"))
                rects << pane->mapRectToScene(QRectF(0, 0, pane->width(), pane->height()));
            std::sort(rects.begin(), rects.end(), [](const QRectF &a, const QRectF &b) { return a.y() < b.y(); });
            return rects;
        };
        auto spoken = [&]() { return text.mid(app.narrator.wordStart(), app.narrator.wordEnd() - app.narrator.wordStart()); };

        // Over an ordinary word, one pane centred on it, wide enough for it
        // and two words either side.
        speak(4);
        QCOMPARE(spoken(), QString("plain"));
        QList<QRectF> one = panes();
        QCOMPARE(one.size(), 1);
        const qreal width = one.first().width();
        // Centred on the word: the spoken word is halfway across.
        auto across = [&]() {
            QQuickItem *g = glass();
            const qreal w = g->property("paneWidth").toReal();
            return (g->property("targetU").toReal() - (g->property("u").toReal() - w / 2)) / w;
        };
        QVERIFY2(qAbs(across() - 0.5) < 0.02, qPrintable(QString::number(across())));
        const QRectF text4 = glass()->mapRectToScene(QRectF(0, 0, glass()->width(), glass()->height()));
        QVERIFY2(width > app.reader.fontSize() * 10 && width < app.reader.fontSize() * 18, qPrintable(QString::number(width)));

        // The colour highlight is gone: no accent box, and the words in the
        // pane are drawn bright.
        QImage shot = app.grab("glass-plain");
        QQuickItem *paragraph = app.items("bookParagraph").first();
        const QRect area = app.area(shot, paragraph);
        int accent = 0;
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x) {
                const QColor c = shot.pixelColor(x, y);
                accent += c.red() > 200 && c.green() > 170 && c.blue() < 80;
            }
        QVERIFY2(accent < 20, qPrintable(QString::number(accent)));
        const qreal ratio = shot.devicePixelRatio();
        const QRectF paneRect = one.first();
        const QRect inPane(qRound(paneRect.x() * ratio), qRound(paneRect.y() * ratio), qRound(paneRect.width() * ratio), qRound(paneRect.height() * ratio));
        QVERIFY2(brightPixels(shot, inPane, 200) > 60, qPrintable(QString::number(brightPixels(shot, inPane, 200))));
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
            shot.copy(inPane.adjusted(-40, -30, 40, 30)).scaled(inPane.width() * 3 + 240, inPane.height() * 3 + 180)
                .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/glass-plain-zoom.png");

        // It keeps its size from word to word, and glides to the next one
        // rather than jumping there.
        const qreal from = one.first().center().x();
        app.narrator.showForTests(Narrator::Paused, 0, 5);
        QList<qreal> path;
        QElapsedTimer clock;
        clock.start();
        while (clock.elapsed() < 1500 && !(glass()->property("settled").toBool() && path.size() > 1)) {
            QTest::qWait(10);
            if (!panes().isEmpty())
                path << panes().first().center().x();
        }
        const qreal to = panes().first().center().x();
        QVERIFY(to > from + 10);
        QVERIFY2(std::any_of(path.begin(), path.end(), [&](qreal x) { return x > from + 3 && x < to - 3; }),
                 "the pane never passed between the two words");
        QCOMPARE(panes().first().width(), width);

        // While the voice plays, it moves on with the voice, toward the next
        // word before that word has even started, and has it inside once it
        // is spoken.
        speak(4);
        const qreal still = panes().first().center().x();
        app.narrator.showForTests(Narrator::Playing, 0, 4, 2.0);
        QTest::qWait(1000);
        const qreal halfway = panes().first().center().x();
        QVERIFY2(halfway > still + 10 && halfway < to - 5,
                 qPrintable(QString("from %1 toward %2, at %3 after half the word").arg(still).arg(to).arg(halfway)));
        QTest::qWait(1200);
        const QRectF later = panes().first();
        QVERIFY2(later.left() < to - app.reader.fontSize() && later.right() > to + app.reader.fontSize(),
                 qPrintable(QString("the next word at %1, the pane from %2 to %3").arg(to).arg(later.left()).arg(later.right())));
        app.narrator.showForTests(Narrator::Paused, 0, 4);

        // Only a word too long for it stretches it.
        int word = 0;
        for (; word < 60; ++word) {
            app.narrator.showForTests(Narrator::Paused, 0, word);
            if (spoken() == "pneumonoultramicroscopicsilicovolcanoconiosis")
                break;
        }
        QCOMPARE(spoken(), QString("pneumonoultramicroscopicsilicovolcanoconiosis"));
        speak(word);
        QVERIFY2(panes().first().width() > width + 10, qPrintable(QString("%1 and %2").arg(panes().first().width()).arg(width)));
        app.grab("glass-long-word");

        // On the first word of a line, the pane is still partly on the end
        // of the line before: it slides out of one line into the next.
        bool straddled = false;
        for (int w = 1; w < 50 && !straddled; ++w) {
            app.narrator.showForTests(Narrator::Paused, 0, w);
            if (app.narrator.wordStart() < 0)
                break;
            speak(w);
            const QList<QRectF> two = panes();
            if (two.size() != 2)
                continue;
            straddled = true;
            app.grab("glass-line-break");
            // The upper part runs past the end of its line, the lower one in
            // from before the start of its own, a line apart.
            QVERIFY2(two[0].right() > text4.right(), qPrintable(QString("%1 and %2").arg(two[0].right()).arg(text4.right())));
            QVERIFY2(two[1].left() < text4.left(), qPrintable(QString("%1 and %2").arg(two[1].left()).arg(text4.left())));
            QVERIFY(two[1].y() - two[0].y() > app.reader.fontSize());
        }
        QVERIFY2(straddled, "the pane never crossed a line break");

        // The colour highlight is still there for those who want it.
        app.reader.setHighlight("both");
        QTRY_VERIFY(app.items("readingGlass").isEmpty());
        app.narrator.stop();
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void glassWindowKeepsASteadyPace() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        const QString text = "The voice reads these plain words aloud at its own pace, quick over the short ones and slow "
                             "over others, and it stops for a moment at each comma. Then it goes on again across the "
                             "lines of the column, word after word, while the eyes follow the glass along. It pauses "
                             "at the end of every sentence, and starts the next one a little later than the last.";
        QVERIFY(app.reader.addText("Pace", text));
        QTRY_COMPARE(app.items("bookParagraph").size(), 1);
        QTest::mouseMove(app.window, QPoint(550, 700));
        auto glass = [&]() { return app.items("readingGlass").value(0); };

        // Speech is uneven: some words go by quickly, others take three or
        // four times as long, and a comma or a full stop holds the voice.
        const QList<double> pattern = {0.12, 0.14, 0.45, 0.12, 0.3, 0.16, 0.12, 0.6, 0.15, 0.25};
        struct Sample { qint64 ms; qreal u, spoken, width, half; };
        QList<Sample> samples;
        QElapsedTimer clock;
        clock.start();
        int sentence = 0, word = 0, step = 0;
        while (clock.elapsed() < 7000) {
            app.narrator.showForTests(Narrator::Playing, sentence, word, pattern.at(step % pattern.size()));
            if (app.narrator.wordStart() < 0) {
                ++sentence;
                word = 0;
                if (sentence > 3)
                    break;
                continue;
            }
            QElapsedTimer wordClock;
            wordClock.start();
            while (wordClock.elapsed() < qint64(pattern.at(step % pattern.size()) * 1000)) {
                QTest::qWait(20);
                if (QQuickItem *g = glass())
                    samples << Sample{clock.elapsed(), g->property("u").toReal(), g->property("targetU").toReal(),
                                      g->property("paneWidth").toReal(), g->property("targetHalf").toReal()};
            }
            ++word;
            ++step;
        }
        app.narrator.showForTests(Narrator::Paused, 0, 0);
        QVERIFY(samples.size() > 150);

        // The spoken word is always well inside the pane, never at or past its edge.
        for (const Sample &s : samples)
            QVERIFY2(qAbs(s.spoken - s.u) + s.half < s.width / 2 - 4,
                     qPrintable(QString("at %1 ms the word at %2 (half %3) and the pane at %4, %5 wide")
                                    .arg(s.ms).arg(s.spoken).arg(s.half).arg(s.u).arg(s.width)));

        // After the first second, the pane moves on at an even pace while the
        // voice's own pace swings from word to word, and never goes back.
        auto speeds = [&](auto value) {
            QList<qreal> out;
            int from = 0;
            while (from < samples.size() && samples[from].ms < 1500)
                ++from;
            for (int i = from; i < samples.size(); ++i) {
                int j = i;
                while (j < samples.size() && samples[j].ms - samples[i].ms < 250)
                    ++j;
                if (j >= samples.size())
                    break;
                out << (value(samples[j]) - value(samples[i])) * 1000.0 / (samples[j].ms - samples[i].ms);
                i = j - 1;
            }
            return out;
        };
        auto spread = [](const QList<qreal> &values) {
            qreal mean = 0, var = 0;
            for (qreal v : values) mean += v;
            mean /= values.size();
            for (qreal v : values) var += (v - mean) * (v - mean);
            return std::sqrt(var / values.size()) / mean;
        };
        const QList<qreal> pane = speeds([](const Sample &s) { return s.u; });
        const QList<qreal> voice = speeds([](const Sample &s) { return s.spoken; });
        QVERIFY(pane.size() >= 15);
        for (int i = 1; i < samples.size(); ++i)
            QVERIFY2(samples[i].u >= samples[i - 1].u - 0.5, qPrintable(QString("went back at %1 ms").arg(samples[i].ms)));
        QVERIFY2(spread(pane) < 0.3 && spread(pane) < spread(voice) / 2,
                 qPrintable(QString("the pane's pace varies by %1, the voice's by %2").arg(spread(pane)).arg(spread(voice))));
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void glassWindowSitsOnTheLineItCovers() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        // The paragraph opens with a mark drawn from a taller fallback font,
        // as checklists in some books do, so its first line is taller than
        // the others.
        const QString text = QString::fromUtf8(
            "✓ Executive functions operate together but can cause impairments separately. Other scientists and I "
            "have divided executive functioning into seven separate abilities to understand them better. But we "
            "humans don’t experience them as separate, nor do we use them one at a time as adults. The executive "
            "functions operate like the sections of a symphony orchestra, playing simultaneously to produce seamlessly "
            "beautiful music. When ADHD enters the picture, so do deficits in executive functions.");
        QVERIFY(app.reader.addText("Lines", text));
        QTRY_COMPARE(app.items("bookParagraph").size(), 1);
        QTest::mouseMove(app.window, QPoint(550, 700));
        auto glass = [&]() { return app.items("readingGlass").value(0); };

        QSet<int> tops;
        QList<qreal> firstLines;
        for (int sentence = 0; sentence < 5; ++sentence) {
            // A word whose pane sits on one line; where the lines break
            // depends on the fonts installed, so near a line's end the next
            // word is tried.
            QList<QQuickItem *> panes;
            for (int word = 2; word < 12 && panes.size() != 1; ++word) {
                app.narrator.showForTests(Narrator::Paused, sentence, word);
                QTRY_VERIFY(glass() && glass()->property("settled").toBool());
                panes = app.items("readingGlassPane");
            }
            QCOMPARE(panes.size(), 1);
            // The page's lines keep their places as the voice moves on: the
            // highlight changes colours, never where a line is.
            QList<qreal> lines;
            for (const QVariant &line : glass()->property("lines").toList())
                lines << line.toMap().value("y").toReal();
            QVERIFY(lines.size() >= 5);
            if (sentence == 0)
                firstLines = lines;
            auto join = [](const QList<qreal> &values) {
                QStringList out;
                for (qreal v : values)
                    out << QString::number(v);
                return out.join(",");
            };
            QVERIFY2(lines == firstLines, qPrintable(QString("sentence %1: lines at %2, were at %3").arg(sentence).arg(join(lines)).arg(join(firstLines))));
            const QImage shot = app.grab(QString("glass-line-%1").arg(sentence));
            const QRect pane = app.area(shot, panes.first());
            tops << pane.top();
            // A pane about as tall as a line of letters, not the taller first line.
            QVERIFY2(pane.height() < app.reader.fontSize() * 2.2 * shot.devicePixelRatio(),
                     qPrintable(QString("sentence %1: the pane is %2 px tall").arg(sentence).arg(pane.height())));
            // The words in it sit inside it, not cut off by its top or bottom edge.
            int textTop = -1, textBottom = -1;
            for (int y = pane.top(); y <= pane.bottom(); ++y)
                for (int x = pane.left() + 12; x <= pane.right() - 12; ++x)
                    if (qGray(shot.pixel(x, y)) > 200) {
                        if (textTop < 0)
                            textTop = y;
                        textBottom = y;
                        break;
                    }
            QVERIFY2(textTop >= 0, qPrintable(QString("sentence %1: no words in the pane").arg(sentence)));
            QVERIFY2(textTop - pane.top() >= 2 && pane.bottom() - textBottom >= 2,
                     qPrintable(QString("sentence %1: pane %2 to %3, words %4 to %5").arg(sentence)
                                    .arg(pane.top()).arg(pane.bottom()).arg(textTop).arg(textBottom)));
        }
        QVERIFY(tops.size() >= 3);
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void focusModeHoldsTheSpokenLineSteady() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        // The word's accent box marks where the spoken line is drawn.
        app.reader.setHighlight("both");
        QVERIFY(app.show());
        QStringList paragraphs;
        for (int i = 0; i < 40; ++i)
            paragraphs << QString("Paragraph %1 has plain words in it, enough of them to wrap across a few lines.").arg(i + 1);
        QVERIFY(app.reader.addText("Steady", paragraphs.join("\n\n")));
        QTRY_VERIFY(!app.items("bookParagraph").isEmpty());
        QQuickItem *list = app.items("chapterList").value(0);
        QVERIFY(list);

        // Where the spoken word's box is drawn, from the top of the text.
        auto wordTop = [&](int sentence, const QString &name) {
            app.narrator.showForTests(Narrator::Paused, sentence, 2);
            QTest::qWait(600);
            const QImage shot = app.grab(name);
            const QRect area = app.area(shot, list);
            for (int y = area.top(); y <= area.bottom(); ++y)
                for (int x = area.left(); x <= area.right(); ++x) {
                    const QColor c = shot.pixelColor(x, y);
                    if (c.red() > 200 && c.green() > 170 && c.blue() < 80)
                        return (y - area.top()) / shot.devicePixelRatio();
                }
            return -1.0;
        };
        // Without it, the view jumps when the voice nears the edge, so the
        // word lands at different heights.
        const qreal jumpA = wordTop(12, "steady-off-a"), jumpB = wordTop(14, "steady-off-b");
        QVERIFY(jumpA >= 0 && jumpB >= 0);
        QVERIFY2(qAbs(jumpA - jumpB) > 20, qPrintable(QString("%1 and %2").arg(jumpA).arg(jumpB)));

        app.reader.setFocusMode(true);
        const qreal line = list->height() * 0.33;
        for (int sentence : {12, 14, 21, 22}) {
            const qreal top = wordTop(sentence, QString("steady-%1").arg(sentence));
            QVERIFY2(qAbs(top - line) < app.reader.fontSize() * 2,
                     qPrintable(QString("sentence %1 at %2, the line is at %3").arg(sentence).arg(top).arg(line)));
        }
        app.narrator.stop();
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void focusModeHidesTheBarsWhileTheVoicePlays() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        // The glass would draw into the corner where a stray tooltip is looked for.
        app.reader.setHighlight("both");
        QVERIFY(app.show());
        QVERIFY(app.reader.addText("Quiet", "Words to read aloud while the bars step away."));
        QTRY_COMPARE(app.items("bookParagraph").size(), 1);
        QQuickItem *title = app.items("titleBar").value(0);
        QQuickItem *bar = app.items("narrationBar").value(0);
        QVERIFY(title && bar);
        auto shows = [&](QQuickItem *item, const QString &name) {
            const QImage shot = app.grab(name);
            return brightPixels(shot, app.area(shot, item), 100);
        };
        const int titleShown = shows(title, "bars-shown"), barShown = shows(bar, "bars-shown");
        QVERIFY(titleShown > 50 && barShown > 50);

        // Off, they stay, even while the voice plays.
        app.narrator.showForTests(Narrator::Playing, 0, 1);
        QTest::qWait(3000);
        QCOMPARE(title->opacity(), 1.0);

        // On, they go once the mouse and keys have been still a moment...
        app.reader.setFocusMode(true);
        QTRY_COMPARE_WITH_TIMEOUT(title->opacity(), 0.0, 5000);
        QTRY_COMPARE(bar->opacity(), 0.0);
        QVERIFY(shows(title, "bars-hidden") < 5);
        QVERIFY(shows(bar, "bars-hidden") < 5);
        // A tooltip the resting mouse raised goes with them.
        const QImage hidden = app.grab("bars-hidden");
        QVERIFY(brightPixels(hidden, QRect(0, 0, 200 * hidden.devicePixelRatio(), 140 * hidden.devicePixelRatio()), 100) < 5);
        // ...without moving the text.
        QCOMPARE(bar->height(), 88.0);

        // A mouse movement brings them back, and so does a key.
        QTest::mouseMove(app.window, QPoint(300, 300));
        QTest::mouseMove(app.window, QPoint(340, 320));
        QTRY_COMPARE(title->opacity(), 1.0);
        QTRY_COMPARE_WITH_TIMEOUT(title->opacity(), 0.0, 5000);
        QTest::keyClick(app.window, Qt::Key_Shift);
        QTRY_COMPARE(title->opacity(), 1.0);

        // Paused, they stay.
        app.narrator.showForTests(Narrator::Paused, 0, 1);
        QTest::qWait(3000);
        QCOMPARE(title->opacity(), 1.0);

        // Z turns focus mode off and on again.
        QTest::keyClick(app.window, Qt::Key_Z);
        QVERIFY(!app.reader.focusMode());
        QTest::keyClick(app.window, Qt::Key_Z);
        QVERIFY(app.reader.focusMode());
        app.narrator.stop();
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void settingsPanelOffersTheFocusAids() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        // Tall enough for the whole panel to show at once.
        QVERIFY(app.show({1100, 1900}));
        QVERIFY(app.reader.addText("Settings", "Some text to read."));
        QTRY_VERIFY(app.reader.hasBook());
        QObject *panel = app.window->findChild<QObject *>("settingsPanel");
        QVERIFY(panel);
        QMetaObject::invokeMethod(panel, "open");
        QTRY_VERIFY(panel->property("opened").toBool());
        QTRY_COMPARE(app.items("focusModeSwitch").size(), 1);
        QQuickItem *toggle = app.items("focusModeSwitch").first();
        QVERIFY(!toggle->property("checked").toBool());
        app.reader.setFocusMode(true);
        QVERIFY(toggle->property("checked").toBool());

        // Every switch's label fits the panel.
        QQuickItem *drawer = toggle;
        while (drawer->parentItem() && drawer->parentItem() != app.window->contentItem())
            drawer = drawer->parentItem();
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
            if (item->isVisible() && QByteArray(item->metaObject()->className()).contains("Switch")) {
                const QRectF r = item->mapRectToScene(QRectF(0, 0, item->implicitWidth(), item->height()));
                const QRectF bounds = drawer->mapRectToScene(QRectF(0, 0, drawer->width(), drawer->height()));
                QVERIFY2(r.right() <= bounds.right() + 1,
                         qPrintable(item->property("text").toString() + " runs past the panel's edge"));
            }
            for (QQuickItem *child : item->childItems())
                walk(child);
        };
        walk(drawer);
        app.grab("settings-focus");
        app.reader.closeBook();
        QSettings().remove("reader");
    }

    void settingsPanelDrawsEveryPause() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show({1100, 2600}));
        QVERIFY(app.reader.addText("Settings", "Some text to read."));
        QTRY_VERIFY(app.reader.hasBook());
        QObject *panel = app.window->findChild<QObject *>("settingsPanel");
        QVERIFY(panel);
        QMetaObject::invokeMethod(panel, "open");
        QTRY_VERIFY(panel->property("opened").toBool());

        QQuickItem *advanced = nullptr;
        std::function<void(QQuickItem *)> findToggle = [&](QQuickItem *item) {
            if (item->isVisible() && item->metaObject()->indexOfProperty("expanded") >= 0
                && item->property("text").toString().endsWith("Advanced"))
                advanced = item;
            for (QQuickItem *child : item->childItems())
                findToggle(child);
        };
        findToggle(app.window->contentItem());
        QVERIFY(advanced);
        advanced->setProperty("expanded", true);

        // The four pauses, in the order a listener meets them growing longer,
        // each drawn with its value inside the panel.
        const QStringList pauses{"Pause after a sentence", "Pause after a paragraph", "Pause after a heading",
                                 "Pause after a chapter"};
        QHash<QString, QQuickItem *> labels;
        QTRY_VERIFY([&] {
            labels.clear();
            std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
                if (item->isVisible() && pauses.contains(item->property("text").toString()))
                    labels.insert(item->property("text").toString(), item);
                for (QQuickItem *child : item->childItems())
                    walk(child);
            };
            walk(app.window->contentItem());
            return labels.size() == pauses.size();
        }());
        const QImage image = app.grab("settings-pauses");
        const QRect window(QPoint(0, 0), image.size());
        qreal previous = -1;
        for (const QString &pause : pauses) {
            QQuickItem *label = labels.value(pause);
            const qreal y = label->mapToScene(QPointF(0, 0)).y();
            QVERIFY2(y > previous, qPrintable(pause + " is out of order"));
            previous = y;
            const QRect area = app.area(image, label);
            QVERIFY2(window.contains(area), qPrintable(pause + " is off screen"));
            QVERIFY2(brightPixels(image, area, 110) > 20, qPrintable(pause + " is not drawn"));
            // Its value sits on the same row, at the right.
            QQuickItem *row = label->parentItem();
            QStringList texts;
            for (QQuickItem *child : row->childItems())
                if (child != label && child->isVisible())
                    texts << child->property("text").toString();
            QCOMPARE(texts.size(), 1);
            QVERIFY2(texts.first().endsWith(" s"), qPrintable(texts.first()));
        }
        app.reader.closeBook();
        QSettings().remove("voice");
    }

    void exportDialogOffersAudioFilesOnly() {
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        QObject *dialog = app.window->findChild<QObject *>("exportDialog");
        QVERIFY(dialog);
        QMetaObject::invokeMethod(dialog, "open");
        QTRY_VERIFY(dialog->property("opened").toBool());

        // Every choice on screen, in order: the two formats, then the files.
        QStringList choices;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *item) {
            if (item->isVisible() && QByteArray(item->metaObject()->className()).contains("RadioButton"))
                choices << item->property("text").toString();
            for (QQuickItem *child : item->childItems())
                walk(child);
        };
        walk(app.window->contentItem());
        QCOMPARE(choices, QStringList({"MP3, plays everywhere", "M4B audiobook (AAC)", "One file with chapter markers",
                                       "A folder with one file per chapter"}));
        app.grab("export-dialog");
    }

    void libraryAddsAWebPageFromItsAddress() {
        FakeHttpServer server([](const FakeHttpServer::Request &r) -> FakeHttpServer::Response {
            if (r.target == "/missing")
                return {404, {}, {}};
            return {200, Fixtures::articlePage(), {{"Content-Type", "text/html; charset=utf-8"}}};
        });
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        QObject *dialog = app.window->findChild<QObject *>("urlDialog");
        QVERIFY(dialog);

        // U opens it, from the keyboard alone.
        QTest::keyClick(app.window, Qt::Key_U);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QQuickItem *address = app.items("urlAddress").value(0);
        QVERIFY(address);
        QTRY_VERIFY(address->hasActiveFocus());

        // A failed fetch says why on screen and adds nothing.
        address->setProperty("text", server.url() + "/missing");
        QTest::keyClick(app.window, Qt::Key_Return);
        QTRY_VERIFY(!app.items("urlError").isEmpty());
        QImage shot = app.grab("url-dialog-error");
        QVERIFY(redPixels(shot, app.area(shot, app.items("urlError").first())) > 50);
        QCOMPARE(app.library.count(), 0);

        // The article comes back to check, with its title ready to edit.
        address->setProperty("text", server.url() + "/story");
        QTest::keyClick(app.window, Qt::Key_Return);
        QQuickItem *title = nullptr;
        QTRY_VERIFY((title = app.items("urlTitle").value(0)) && title->hasActiveFocus());
        QCOMPARE(title->property("text").toString(), QString("Why Terns Fly So Far"));
        QQuickItem *text = app.items("urlText").value(0);
        QVERIFY(text->property("text").toString().startsWith("Every year the Arctic tern"));
        QVERIFY(app.items("urlError").isEmpty());
        shot = app.grab("url-dialog-review");
        // The text is drawn in its box, light on dark.
        const QRect box = app.area(shot, text).intersected(shot.rect());
        QVERIFY2(brightPixels(shot, box) > 500, qPrintable(QString::number(brightPixels(shot, box))));
        QCOMPARE(app.library.count(), 0);

        // Editing the title and pressing Enter adds it and opens it.
        title->setProperty("text", "Terns");
        QTest::keyClick(app.window, Qt::Key_Return);
        QTRY_VERIFY(app.reader.hasBook());
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QCOMPARE(app.library.count(), 1);
        QCOMPARE(app.reader.title(), QString("Terns"));
        QCOMPARE(app.library.entry(app.reader.path()).source, server.url() + "/story");
        QCOMPARE(app.library.entry(app.reader.path()).author, QString("Ana Ribeiro"));
        QCOMPARE(server.requests.size(), 2);
        app.grab("url-dialog-added");
        QVERIFY(!app.webImport.hasArticle());

        // Back in the library, a copied link opens the dialog with it filled in.
        app.reader.closeBook();
        QTRY_VERIFY(!app.reader.hasBook());
        QGuiApplication::clipboard()->setText(server.url() + "/other");
        QTest::keyClick(app.window, Qt::Key_V, Qt::ControlModifier);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QCOMPARE(app.items("urlAddress").value(0)->property("text").toString(), server.url() + "/other");
        QCOMPARE(server.requests.size(), 2);
        app.grab("url-dialog-pasted");
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QCOMPARE(app.library.count(), 1);
    }

    void pronunciationIsFixedFromThePageAndListedInTheVoicePanel() {
        QSettings().remove("reader");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show({1100, 600}));
        QVERIFY(app.reader.addText("Names", "Hermione waved at the crowd from the steps of the old library."));
        QTRY_COMPARE(app.items("bookParagraph").size(), 1);
        QQuickItem *paragraph = app.items("bookParagraph").first();
        auto at = [&](int position) {
            QVariant rect;
            QMetaObject::invokeMethod(paragraph, "rectFor", Q_RETURN_ARG(QVariant, rect), Q_ARG(QVariant, position));
            const QRectF r = paragraph->mapRectToScene(rect.toRectF());
            return QPoint(int(r.center().x()), int(r.center().y()));
        };
        QObject *editor = app.window->findChild<QObject *>("pronunciationEditor");
        QVERIFY(editor);

        // P on the word under the mouse opens it for that word, ready for
        // how it sounds.
        QTest::mouseMove(app.window, at(3));
        QTest::qWait(100);
        QTest::keyClick(app.window, Qt::Key_P);
        QTRY_VERIFY(editor->property("opened").toBool());
        QQuickItem *written = app.items("pronunciationWritten").value(0);
        QQuickItem *spoken = app.items("pronunciationSpoken").value(0);
        QVERIFY(written && spoken);
        QCOMPARE(written->property("text").toString(), QString("Hermione"));
        QTRY_VERIFY(spoken->hasActiveFocus());
        QVERIFY(app.items("removePronunciation").isEmpty());
        for (const char c : QByteArray("Her-my-oh-nee"))
            QTest::keyClick(app.window, c);
        QImage shot = app.grab("pronunciation-editor");
        // Both fields are drawn with their text, light on dark.
        QVERIFY2(brightPixels(shot, app.area(shot, written)) > 80, "the written form isn't drawn");
        QVERIFY2(brightPixels(shot, app.area(shot, spoken)) > 80, "the respelling isn't drawn");
        // Typing in it doesn't reach the reader's keys: S didn't stop, A didn't open the panel.
        QObject *settings = app.window->findChild<QObject *>("settingsPanel");
        QVERIFY(!settings->property("opened").toBool());
        QTest::keyClick(app.window, Qt::Key_Return);
        QTRY_VERIFY(!editor->property("opened").toBool());
        QCOMPARE(app.pronunciations.spokenFor("hermione"), QString("Her-my-oh-nee"));
        QTRY_VERIFY(!editor->property("visible").toBool());

        // The voice panel lists it, the respelling in the accent.
        QTest::keyClick(app.window, Qt::Key_A);
        QTRY_VERIFY(settings->property("opened").toBool());
        QTRY_COMPARE(app.items("pronunciationRow").size(), 1);
        QQuickItem *row = app.items("pronunciationRow").first();
        // The panel scrolls it into view, as a reader would on a short window.
        QQuickItem *flick = row->parentItem();
        while (flick && !flick->inherits("QQuickFlickable"))
            flick = flick->parentItem();
        QVERIFY(flick);
        QQuickItem *content = flick->property("contentItem").value<QQuickItem *>();
        QVERIFY(content);
        flick->setProperty("contentY", qMax(0.0, row->mapToItem(content, QPointF(0, 0)).y() - 100));
        QTRY_VERIFY(row->mapToScene(QPointF(0, row->height())).y() < app.window->height());
        shot = app.grab("pronunciation-list");
        QQuickItem *saidLabel = app.items("pronunciationSpokenLabel").first();
        QQuickItem *writtenLabel = app.items("pronunciationWrittenLabel").first();
        const QRect said = app.area(shot, saidLabel).intersected(shot.rect());
        int accent = 0;
        for (int y = said.top(); y <= said.bottom(); ++y)
            for (int x = said.left(); x <= said.right(); ++x) {
                const QColor c = shot.pixelColor(x, y);
                accent += c.red() > 200 && c.green() > 170 && c.blue() < 80;
            }
        QVERIFY2(accent > 30, qPrintable(QString("%1 accent pixels in the respelling").arg(accent)));
        QVERIFY2(brightPixels(shot, app.area(shot, writtenLabel).intersected(shot.rect())) > 30,
                 "the written form isn't drawn in the list");

        // Clicking it opens it again, now with a way to remove it.
        const QPointF centre = row->mapToScene(QPointF(row->width() / 2, row->height() / 2));
        QTest::mouseClick(app.window, Qt::LeftButton, {}, centre.toPoint());
        QTRY_VERIFY(editor->property("opened").toBool());
        QCOMPARE(app.items("pronunciationSpoken").first()->property("text").toString(), QString("Her-my-oh-nee"));
        QTRY_COMPARE(app.items("removePronunciation").size(), 1);
        app.grab("pronunciation-editor-existing");
        QQuickItem *remove = app.items("removePronunciation").first();
        QTest::mouseClick(app.window, Qt::LeftButton, {},
                          remove->mapToScene(QPointF(remove->width() / 2, remove->height() / 2)).toPoint());
        QTRY_VERIFY(!editor->property("opened").toBool());
        QCOMPARE(app.pronunciations.count(), 0);
        QTRY_COMPARE(app.items("pronunciationRow").size(), 0);
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!settings->property("visible").toBool());

        // The word card offers it too, for the word looked up.
        QTest::mouseClick(app.window, Qt::RightButton, {}, at(3));
        QObject *card = app.window->findChild<QObject *>("wordCard");
        QTRY_VERIFY(card->property("opened").toBool());
        QTRY_COMPARE(app.items("wordCardPronounce").size(), 1);
        QQuickItem *fix = app.items("wordCardPronounce").first();
        shot = app.grab("word-card-pronounce");
        QVERIFY2(brightPixels(shot, app.area(shot, fix).intersected(shot.rect()), 120) > 30, "the button isn't drawn");
        QTest::mouseClick(app.window, Qt::LeftButton, {},
                          fix->mapToScene(QPointF(fix->width() / 2, fix->height() / 2)).toPoint());
        QTRY_VERIFY(editor->property("opened").toBool());
        QTRY_VERIFY(!card->property("opened").toBool());
        QCOMPARE(app.items("pronunciationWritten").first()->property("text").toString().toLower(), QString("hermione"));
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!editor->property("opened").toBool());
        QCOMPARE(app.pronunciations.count(), 0);
    }

    void wordCardShowsWhatTheDictionariesSay() {
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show());
        QVERIFY(app.reader.addText("Hill", "The houses stood on the hill above the river, and the road ran past them."));
        QTRY_COMPARE(app.items("bookParagraph").size(), 1);
        QQuickItem *paragraph = app.items("bookParagraph").first();
        QObject *card = app.window->findChild<QObject *>("wordCard");
        QVERIFY(card);
        // Where a character of the paragraph is on screen.
        auto at = [&](int position) {
            QVariant rect;
            QMetaObject::invokeMethod(paragraph, "rectFor", Q_RETURN_ARG(QVariant, rect), Q_ARG(QVariant, position));
            return paragraph->mapRectToScene(rect.toRectF());
        };
        const QRectF houses = at(4).united(at(10));
        const QPoint onHouses = QPoint(int(at(6).center().x()), int(at(6).center().y()));

        // Without a dictionary, the card says how to install one.
        QTest::mouseClick(app.window, Qt::RightButton, {}, onHouses);
        QTRY_VERIFY(card->property("opened").toBool());
        QTRY_VERIFY(!app.lookup.busy());
        QCOMPARE(app.lookup.word(), QString("houses"));
        QTRY_VERIFY(!app.items("wordCardCommand").isEmpty());
        QCOMPARE(app.items("wordCardCommand").first()->property("text").toString(),
                 QString("omareader dictionaries --available"));
        app.grab("word-card-no-dictionary");
        // A right-click doesn't start the voice.
        QCOMPARE(app.narrator.state(), Narrator::Stopped);
        QTest::keyClick(app.window, Qt::Key_Escape);
        QTRY_VERIFY(!card->property("opened").toBool());

        writeStarDict(dir.filePath("dictionaries/eng-por"), "English-Portuguese FreeDict Dictionary",
                      {{"house", "<div>/<font color=\"gray\">haus</font>/<br><ol><li><div>casa</div></li>"
                                 "<li><div>habitação</div></li><li><div>vivenda</div></li></ol></div>"},
                       {"run", "<div>/rʌn/<br><ol><li>correr</li><li>corrida</li></ol></div>"}},
                      "sametypesequence=h\n", true, {{"ran", 1}});
        QTest::mouseClick(app.window, Qt::RightButton, {}, onHouses);
        QTRY_VERIFY(card->property("opened").toBool());
        QTRY_COMPARE(app.items("wordCardEntry").size(), 1);
        QQuickItem *text = app.items("wordCardText").first();
        QCOMPARE(text->property("text").toString(), QString("/haus/\n1. casa\n2. habitação\n3. vivenda"));
        QVERIFY(app.items("wordCardCommand").isEmpty());
        const QImage shot = app.grab("word-card");

        // The card sits just below the word, and its text is drawn, light on dark.
        QQuickItem *cardItem = app.items("wordCardWord").first()->parentItem()->parentItem();
        const QRectF cardArea = cardItem->mapRectToScene(QRectF(0, 0, cardItem->width(), cardItem->height()));
        QVERIFY2(cardArea.top() > houses.bottom() && cardArea.top() < houses.bottom() + 24,
                 qPrintable(QString("card at %1, word ends at %2").arg(cardArea.top()).arg(houses.bottom())));
        QVERIFY(cardArea.left() <= houses.left() && cardArea.right() >= houses.right());
        const QRect drawn = app.area(shot, text).intersected(shot.rect());
        QVERIFY2(brightPixels(shot, drawn) > 150, qPrintable(QString::number(brightPixels(shot, drawn))));
        // The word itself is outlined in the accent while its card is open.
        QQuickItem *mark = app.items("lookedUpWord").value(0);
        QVERIFY(mark);
        const QRectF marked = mark->mapRectToScene(QRectF(0, 0, mark->width(), mark->height()));
        QVERIFY2(marked.contains(houses.center()) && marked.width() < houses.width() + 12,
                 qPrintable(QString("mark %1 wide at %2, word %3 wide at %4").arg(marked.width()).arg(marked.left())
                                .arg(houses.width()).arg(houses.left())));
        int accent = 0;
        const QRect markArea = app.area(shot, mark);
        for (int y = markArea.top(); y <= markArea.bottom(); ++y)
            for (int x = markArea.left(); x <= markArea.right(); ++x) {
                const QColor c = shot.pixelColor(x, y);
                accent += c.red() > 200 && c.green() > 170 && c.blue() < 80;
            }
        QVERIFY2(accent > 20, qPrintable(QString::number(accent)));
        if (!qEnvironmentVariableIsEmpty("OMAREADER_SCREENSHOTS"))
            shot.copy(app.area(shot, cardItem).united(markArea).adjusted(-8, -8, 8, 8))
                .save(qEnvironmentVariable("OMAREADER_SCREENSHOTS") + "/word-card-crop.png");

        // D closes it again.
        QTest::keyClick(app.window, Qt::Key_D);
        QTRY_VERIFY(!card->property("opened").toBool());
        QTRY_VERIFY(!mark->isVisible());

        // D looks up the word being read, pausing the voice, and closing the
        // card lets it go on. "ran" is the twelfth word.
        app.narrator.showForTests(Narrator::Playing, 0, 12);
        QTest::keyClick(app.window, Qt::Key_D);
        QTRY_VERIFY(card->property("opened").toBool());
        QCOMPARE(app.lookup.word(), QString("ran"));
        QCOMPARE(app.narrator.state(), Narrator::Paused);
        QTRY_COMPARE(app.items("wordCardEntry").size(), 1);
        QCOMPARE(app.items("wordCardText").first()->property("text").toString(), QString("/rʌn/\n1. correr\n2. corrida"));
        app.grab("word-card-spoken");
        QTest::keyClick(app.window, Qt::Key_D);
        QTRY_VERIFY(!card->property("opened").toBool());
        QTRY_VERIFY(app.narrator.state() != Narrator::Paused);
        app.narrator.stop();
        app.reader.closeBook();
    }

    // Dialogue in a voice of its own.

    void dialogueFindsQuotationMarks() {
        QCOMPARE(speechIn(bodyParagraphs({"“Hello,” said Tom. “Come here.”"})),
                 (QStringList{"0:“Hello,”", "0:“Come here.”"}));
        QCOMPARE(speechIn(bodyParagraphs({"\"Hi,\" she said, \"it's late.\""})),
                 (QStringList{"0:\"Hi,\"", "0:\"it's late.\""}));
        QCOMPARE(speechIn(bodyParagraphs({"« Bonjour », dit-il."})), QStringList{"0:« Bonjour »"});
        QCOMPARE(speechIn(bodyParagraphs({"„Komm her“, sagte er."})), QStringList{"0:„Komm her“"});
        QCOMPARE(speechIn(bodyParagraphs({"»Komm her«, sagte er."})), QStringList{"0:»Komm her«"});
        // Closed the way TeX writes it.
        QCOMPARE(speechIn(bodyParagraphs({"A “just the facts'' briefing. Others chat."})),
                 QStringList{"0:“just the facts''"});
        // Inches and feet aren't speech.
        QCOMPARE(speechIn(bodyParagraphs({"He was 6' 2\" tall and wore a 12\" hat."})), QStringList{});
        QCOMPARE(speechIn(bodyParagraphs({"The 12\" record. \"Play it,\" he said."})), QStringList{"0:\"Play it,\""});
        QCOMPARE(speechIn(bodyParagraphs({"No one said a word.", ""})), QStringList{});
    }

    void dialogueRunsOverParagraphs() {
        // A long speech reopens its quotation on each paragraph and closes
        // it only on the last.
        QCOMPARE(speechIn(bodyParagraphs({"“The first part of a long speech.",
                                          "“And the second,” he said, “ends here.”", "Narration after."})),
                 (QStringList{"0:“The first part of a long speech.", "1:“And the second,”", "1:“ends here.”"}));
        // A paragraph a page break split in two still closes it.
        QCOMPARE(speechIn(bodyParagraphs({"“Split across", "a page break,” he said. “Then more.”"})),
                 (QStringList{"0:“Split across", "1:a page break,”", "1:“Then more.”"}));
        // A curly quotation never closed is speech to its paragraph's end,
        // and no further.
        QCOMPARE(speechIn(bodyParagraphs({"“Never closed", "Plain narration."})), QStringList{"0:“Never closed"});
        // A heading ends it too.
        QList<Paragraph> chapter = bodyParagraphs({"“Open", "Two", "“Next,” she said."});
        chapter[1].level = 2;
        QCOMPARE(speechIn(chapter), (QStringList{"0:“Open", "2:“Next,”"}));
        // A footnote in between is passed over.
        chapter = bodyParagraphs({"“Still", "1 A note.", "“talking,” she said."});
        chapter[1].note = true;
        QCOMPARE(speechIn(chapter), (QStringList{"0:“Still", "2:“talking,”"}));
    }

    void dialogueFollowsTheDash() {
        QCOMPARE(speechIn(bodyParagraphs({"— Olá — disse ele. — Tudo bem?"})),
                 (QStringList{"0:— Olá ", "0:— Tudo bem?"}));
        QCOMPARE(speechIn(bodyParagraphs({"—Hola —dijo él—. ¿Qué tal?"})), (QStringList{"0:—Hola ", "0:—. ¿Qué tal?"}));
        QCOMPARE(speechIn(bodyParagraphs({"– Bonjour, dit-il."})), QStringList{"0:– Bonjour, dit-il."});
        // Dashes inside words and numbers don't hand over.
        QCOMPARE(speechIn(bodyParagraphs({"— Foi em 1990–2000, bem—feito."})),
                 QStringList{"0:— Foi em 1990–2000, bem—feito."});
        // A paragraph that doesn't open with one is narration, dashes or not.
        QCOMPARE(speechIn(bodyParagraphs({"He paused—then left — quietly."})), QStringList{});
    }

    void dialogueTellsQuotesFromApostrophes() {
        QCOMPARE(speechIn(bodyParagraphs({"‘Don’t go,’ said Alice. ‘It’s late.’"})),
                 (QStringList{"0:‘Don’t go,’", "0:‘It’s late.’"}));
        // Books quoting speech in single marks put quotes within it in double ones.
        QCOMPARE(speechIn(bodyParagraphs({"‘He said “never”, and left,’ she said.", "‘Again,’ she said."})),
                 (QStringList{"0:‘He said “never”, and left,’", "1:‘Again,’"}));
        // A plural possessive inside the speech doesn't end it, but a quoted
        // word with no punctuation before its closing mark still closes.
        QCOMPARE(speechIn(bodyParagraphs({"‘The dogs’ bowls are empty,’ she said."})),
                 QStringList{"0:‘The dogs’ bowls are empty,’"});
        QCOMPARE(speechIn(bodyParagraphs({"He called it ‘art’ and left. ‘Fine,’ she said."})),
                 (QStringList{"0:‘art’", "0:‘Fine,’"}));
        // An apostrophe that looks like an opening quote opens nothing.
        QCOMPARE(speechIn(bodyParagraphs({"The dogs’ bowls were ‘em all empty."})), QStringList{});
        QCOMPARE(speechIn(bodyParagraphs({"'Tis the season, he thought."})), QStringList{});
    }

    void dialogueCutsSentencesWhereSpeechStarts() {
        Book book;
        book.chapters = {{"One",
                          {{"“Come here,” she said. He said, “Go.” “All of it is speech.” Tom nodded.", 0, {}},
                           {"— Olá — disse ele.", 0, {}}}}};
        book.segment();
        SynthesisOptions options;
        options.voice = VoiceSettings::recommended(Engine::Kokoro);
        QList<int> all;
        for (int i = 0; i < book.sentenceCount(); ++i)
            all << i;
        // Off, as it is by default: whole sentences, as before.
        for (const auto &line : Synthesis::lines(book, all, options))
            QVERIFY(line.pieces.isEmpty());

        QVERIFY(options.voice.set("dialogueVoice", "am_adam"));
        options.lexicon.set("Tom", "Tahm");
        const QList<Synthesizer::Line> lines = Synthesis::lines(book, all, options);
        QCOMPARE(lines.size(), 5);
        QCOMPARE(lines.at(0).text, QString("“Come here,” she said."));
        QCOMPARE(piecesOf(lines.at(0)), (QStringList{"D:“Come here,”", "she said."}));
        QCOMPARE(piecesOf(lines.at(1)), (QStringList{"He said,", "D:“Go.”"}));
        QCOMPARE(piecesOf(lines.at(2)), QStringList{"D:“All of it is speech.”"});
        // Narration alone is a line like any other, respelled as ever.
        QCOMPARE(lines.at(3).text, QString("Tahm nodded."));
        QVERIFY(lines.at(3).pieces.isEmpty());
        QCOMPARE(piecesOf(lines.at(4)), (QStringList{"D:— Olá", "— disse ele."}));

        // Every word of a sentence is in exactly one of its parts.
        const QList<Dialogue::Range> speech = Dialogue::find(book.chapters.first().paragraphs).first();
        for (int i = 0; i < 4; ++i) {
            const Sentence &sentence = book.sentences.at(i);
            int words = 0, at = sentence.start;
            for (const Dialogue::Part &part : Dialogue::parts(sentence, speech)) {
                QCOMPARE(part.start, at);
                at = part.end;
                words += Dialogue::slice(sentence, part.start, part.end).words.size();
            }
            QCOMPARE(at, sentence.end);
            QCOMPARE(words, sentence.words.size());
        }
    }

    void voiceSettingsKeepADialogueVoicePerEngine() {
        QSettings().remove("voice");
        VoiceSettings kokoro = VoiceSettings::load(Engine::Kokoro);
        QVERIFY(kokoro.dialogueVoice.isEmpty());
        QVERIFY(kokoro.dialogue().isEmpty());
        QVERIFY(!Synthesizer::forVoice(kokoro)->readsDialogue());
        QVERIFY(!kokoro.toMap().contains("dialogueVoice"));

        QString error;
        QVERIFY(!kokoro.set("dialogueVoice", "ryan", &error)); // a Qwen3-TTS speaker
        QVERIFY(error.contains("ryan"));
        QVERIFY(kokoro.set("dialogueVoice", "bm_george"));
        QCOMPARE(kokoro.dialogue(), QString("bm_george"));
        QVERIFY(Synthesizer::forVoice(kokoro)->readsDialogue());
        QCOMPARE(kokoro.toMap().value("dialogueVoice").toString(), QString("bm_george"));
        kokoro.save();
        QCOMPARE(VoiceSettings::load(Engine::Kokoro).dialogueVoice, QString("bm_george"));
        QVERIFY(VoiceSettings::load(Engine::Qwen).dialogueVoice.isEmpty());
        // Resetting the tuning keeps the voices.
        VoiceSettings::reset(Engine::Kokoro);
        QCOMPARE(VoiceSettings::load(Engine::Kokoro).dialogueVoice, QString("bm_george"));
        // The narration's own voice reads dialogue as it reads the rest.
        kokoro.voice = "bm_george";
        QVERIFY(kokoro.dialogue().isEmpty());
        QVERIFY(kokoro.set("dialogueVoice", "off"));
        QVERIFY(kokoro.dialogueVoice.isEmpty());
        kokoro.save();
        QVERIFY(VoiceSettings::load(Engine::Kokoro).dialogueVoice.isEmpty());
        QSettings().remove("voice");
    }

    void dialogueSynthesizerReadsEachPieceInItsVoice() {
        QTemporaryDir dir;
        const QString log = dir.filePath("koko.log");
        qputenv("FAKE_KOKO_LOG", log.toUtf8());
        SynthesisOptions options;
        options.voice = VoiceSettings::recommended(Engine::Kokoro);
        QVERIFY(options.voice.set("blend", "af_bella"));
        QVERIFY(options.voice.set("dialogueVoice", "bm_george"));
        options.kokoro = fakeKoko(dir);
        const auto synth = Synthesizer::forVoice(options.voice);
        QVERIFY(synth->readsDialogue());
        QList<QPair<int, SpokenSentence>> ready;
        QList<int> failed;
        connect(synth.get(), &Synthesizer::sentenceReady, this,
                [&](int id, const SpokenSentence &sentence) { ready.append({id, sentence}); });
        connect(synth.get(), &Synthesizer::sentenceFailed, this, [&](int id) { failed.append(id); });
        QSignalSpy finished(synth.get(), &Synthesizer::finished);
        QVERIFY(synth->start(options, {{7, "“Hi,” she said.", {{"“Hi,”", true}, {"she said.", false}}},
                                       {8, "Plain.", {}},
                                       {9, "Broken.", {{"FAIL", true}, {"after.", false}}},
                                       {10, "“Bye.”", {{"“Bye.”", true}}}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
        unsetenv("FAKE_KOKO_LOG");
        QVERIFY(finished.first().at(0).toBool());
        QCOMPARE(failed, QList<int>{9});
        QCOMPARE(ready.size(), 3);
        QCOMPARE(ready.at(0).first, 7);
        QCOMPARE(ready.at(1).first, 8);
        QCOMPARE(ready.at(2).first, 10);
        // Line 7 is both pieces' audio, one after the other, and the words
        // of the second start where its audio does.
        const SpokenSentence &both = ready.at(0).second;
        QCOMPARE(both.audio.sampleRate, Synthesizer::SampleRate);
        QCOMPARE(both.audio.frames(), qint64(6));
        QCOMPARE(both.words.size(), 2);
        QCOMPARE(both.words.at(0).start, 0.0);
        QVERIFY(qFuzzyCompare(both.words.at(1).start, 3.0 / Synthesizer::SampleRate));
        QCOMPARE(ready.at(1).second.audio.frames(), qint64(3));

        // Two runs: the narration in the blended voice, the dialogue in its
        // own voice, plain, in the narration's language.
        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QStringList runs = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
        QCOMPARE(runs.size(), 2);
        const QString narration = runs.filter("af_heart").value(0), dialogue = runs.filter("bm_george").value(0);
        QVERIFY2(narration.contains("--style af_heart.7+af_bella.3 --lan en-us"), qPrintable(narration));
        QVERIFY2(dialogue.contains("--style bm_george --lan en-us"), qPrintable(dialogue));
    }

    void dialogueSynthesizerJoinsPiecesWithoutLongSilences() {
        // Each piece: half a second of silence, a tenth of sound, and half
        // a second of silence, as an engine run starts and ends.
        auto piece = [](const QString &word) {
            SpokenSentence s;
            s.audio.sampleRate = Synthesizer::SampleRate;
            QList<float> samples(Synthesizer::SampleRate * 11 / 10, 0.0f);
            for (int i = Synthesizer::SampleRate / 2; i < Synthesizer::SampleRate * 6 / 10; ++i)
                samples[i] = 0.5f;
            s.audio.samples = QByteArray(reinterpret_cast<const char *>(samples.constData()),
                                         samples.size() * qsizetype(sizeof(float)));
            s.words = {{word, 0.5, 0.6}};
            return s;
        };
        const SpokenSentence whole = DialogueSynthesizer::join({piece("one"), piece("two"), piece("three")}, true);
        const double rate = Synthesizer::SampleRate;
        // The first keeps its start and the last its end; where they meet,
        // only a short pause is left.
        const double first = 0.6 + DialogueSynthesizer::KeptAfter;
        const double middle = DialogueSynthesizer::KeptBefore + 0.1 + DialogueSynthesizer::KeptAfter;
        const double last = DialogueSynthesizer::KeptBefore + 0.6;
        QCOMPARE(whole.audio.frames(), qint64(std::lround((first + middle + last) * rate)));
        // Each piece's word, timed across the whole of its run as engines
        // time them, keeps its place in what is left of that run, with
        // time of its own to be lit.
        QCOMPARE(whole.words.size(), 3);
        const double spans[3][2] = {{0, first}, {first, first + middle}, {first + middle, first + middle + last}};
        const double lengths[3] = {first, middle, last};
        for (int i = 0; i < 3; ++i) {
            const SpokenWord &word = whole.words.at(i);
            QVERIFY(qAbs(word.start - (spans[i][0] + 0.5 / 1.1 * lengths[i])) < 1e-3);
            QVERIFY(qAbs(word.end - (spans[i][0] + 0.6 / 1.1 * lengths[i])) < 1e-3);
            QVERIFY(word.end > word.start + 0.01);
        }
        // Times taken where the words are heard, as Qwen3-TTS's aligner
        // gives them, move back by exactly what was cut before them, so each
        // word still starts with its sound.
        const SpokenSentence heard = DialogueSynthesizer::join({piece("one"), piece("two"), piece("three")}, false);
        QCOMPARE(heard.audio.frames(), whole.audio.frames());
        const auto *audio = reinterpret_cast<const float *>(heard.audio.samples.constData());
        for (const SpokenWord &word : heard.words) {
            const qint64 at = std::lround(word.start * rate);
            QVERIFY2(audio[at] > 0.4f && audio[at - 2] == 0.0f, qPrintable(word.word));
            QVERIFY(qAbs(word.end - word.start - 0.1) < 1e-3);
        }
        QVERIFY(qAbs(heard.words.at(0).start - 0.5) < 1e-3);
        // The sound itself is all there.
        const auto *samples = reinterpret_cast<const float *>(whole.audio.samples.constData());
        int loud = 0;
        for (qint64 i = 0; i < whole.audio.frames(); ++i)
            loud += samples[i] > 0.4f;
        QCOMPARE(loud, 3 * Synthesizer::SampleRate / 10);
    }

    void dialogueSynthesizerFailsALineWhoseVoiceGaveNoReason() {
        QTemporaryDir dir;
        SynthesisOptions options;
        options.voice = VoiceSettings::recommended(Engine::Kokoro);
        QVERIFY(options.voice.set("dialogueVoice", "am_adam"));
        options.kokoro = fakeKoko(dir);
        DialogueSynthesizer synth(Engine::Kokoro);
        QList<int> ready;
        QList<QPair<int, QString>> failed;
        connect(&synth, &Synthesizer::sentenceReady, this, [&](int id) { ready.append(id); });
        connect(&synth, &Synthesizer::sentenceFailed, this,
                [&](int id, const QString &message) { failed.append({id, message}); });
        QSignalSpy finished(&synth, &Synthesizer::finished);
        // Kokoros says "No audio produced for line 1" with no reason: the
        // whole line fails, rather than playing its narration alone.
        QVERIFY(synth.start(options, {{0, "x", {{"SILENT", true}, {"she said.", false}}}, {1, "Fine.", {}}}));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
        QCOMPARE(ready, QList<int>{1});
        QCOMPARE(failed.size(), 1);
        QCOMPARE(failed.first().first, 0);
        QVERIFY(!failed.first().second.isEmpty());
    }

    void dialogueSynthesizerStartsAfreshAfterAHold() {
        QTemporaryDir dir;
        SynthesisOptions options;
        options.voice = VoiceSettings::recommended(Engine::Kokoro);
        QVERIFY(options.voice.set("dialogueVoice", "am_adam"));
        options.kokoro = fakeKoko(dir);
        DialogueSynthesizer synth(Engine::Kokoro);
        QList<int> ready;
        connect(&synth, &Synthesizer::sentenceReady, this, [&](int id) { ready.append(id); });
        QSignalSpy finished(&synth, &Synthesizer::finished);
        QVERIFY(synth.start(options, {{0, "x", {{"“Hi,”", true}, {"she said.", false}}}}));
        // The narrator holds a run with plenty buffered, then seeks: the
        // new run must not inherit the hold, or neither voice would speak.
        synth.setHeld(true);
        QVERIFY(synth.isHeld());
        QVERIFY(synth.start(options, {{5, "x", {{"“Bye,”", true}, {"he said.", false}}}, {6, "Gone.", {}}}));
        QVERIFY(!synth.isHeld());
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
        QVERIFY(finished.first().at(0).toBool());
        QCOMPARE(ready, (QList<int>{5, 6}));
    }

    void runnerKeepsAnOldRunsEndToItself() {
        // Kokoros' last report arrives with its exit, with no newline after
        // it, and the consumer starts another run as it hears it.
        QTemporaryDir dir;
        KokoroSetup setup = fakeKoko(dir);
        const QString koko = dir.filePath("koko-tail");
        write(koko, "#!/bin/sh\n"
                    "while [ $# -gt 0 ]; do case \"$1\" in file) input=\"$2\"; shift;; --output) pattern=\"$2\"; shift;; esac; shift; done\n"
                    "out=$(printf '%s' \"$pattern\" | sed 's/{line}/0/'); tsv=\"${out%.wav}.tsv\"\n"
                    "cp '" + dir.filePath("sample.wav").toUtf8() + "' \"$out\"; printf 'word\\tstart_sec\\tend_sec\\n' > \"$tsv\"\n"
                    "case \"$(cat \"$input\")\" in *slow*) sleep 1;; esac\n"
                    "printf 'Timestamps saved to %s' \"$tsv\" >&2\n");
        QFile::setPermissions(koko, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        setup.binary = koko;
        KokoroRunner runner;
        QList<int> ready;
        QList<bool> finished;
        connect(&runner, &KokoroRunner::sentenceReady, this, [&](int id) {
            ready.append(id);
            if (id == 1)
                runner.start({setup, "af_heart", 1.0}, {{2, "slow"}});
        });
        connect(&runner, &KokoroRunner::finished, this, [&](bool ok) { finished.append(ok); });
        QVERIFY(runner.start({setup, "af_heart", 1.0}, {{1, "first"}}));
        // The first run's end is not taken for the second's, which ends
        // only once its own sentence is in.
        QTRY_COMPARE_WITH_TIMEOUT(ready, (QList<int>{1, 2}), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
        QTest::qWait(200);
        QCOMPARE(finished, QList<bool>{true});
    }

    void narratorStopsWhenTheVoiceGivesUp() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        Narrator narrator;
        narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        narrator.setTuning("paragraphPause", 0.2);
        Book book;
        book.chapters = {{"One", {{"Hello there.", 0}, {"CRASH", 0}, {"Never said.", 0}}}};
        book.segment();
        narrator.setBook(std::make_shared<Book>(book));
        QSignalSpy finished(&narrator, &Narrator::finishedBook);
        narrator.play(0);
        const bool playing = narrator.state() != Narrator::Stopped; // no audio output here otherwise
        // What it said plays out, then it stops with the error instead of
        // waiting for sentences that will never come.
        if (playing)
            QTRY_COMPARE_WITH_TIMEOUT(narrator.state(), Narrator::Stopped, 10000);
        const QString error = narrator.error();
        narrator.stop();
        narrator.setOverrides({}, {});
        QSettings().remove("voice");
        if (!playing)
            QSKIP("There is no audio output to read aloud through.");
        QVERIFY2(error.contains("Kokoros"), qPrintable(error));
        QCOMPARE(finished.size(), 0);
    }

    void dialogueSynthesizerSaysWhyItCannotStart() {
        SynthesisOptions options;
        options.voice = VoiceSettings::recommended(Engine::Kokoro);
        QVERIFY(options.voice.set("dialogueVoice", "am_adam"));
        DialogueSynthesizer synth(Engine::Kokoro);
        QSignalSpy finished(&synth, &Synthesizer::finished);
        QVERIFY(!synth.start(options, {{0, "Hi.", {{"“Hi.”", true}}}}));
        QCOMPARE(finished.size(), 1);
        QVERIFY(!finished.first().at(0).toBool());
        QVERIFY(finished.first().at(1).toString().contains("omareader setup"));
        QVERIFY(!synth.isRunning());
    }

    void narratorPreviewsTheDialogueVoice() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        const QString log = dir.filePath("koko.log"), spoken = dir.filePath("spoken.txt");
        qputenv("FAKE_KOKO_LOG", log.toUtf8());
        qputenv("FAKE_KOKO_TEXT", spoken.toUtf8());
        Narrator narrator;
        narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        QSignalSpy changed(&narrator, &Narrator::voiceChanged);
        narrator.setDialogueVoice("not-a-voice");
        QVERIFY(narrator.dialogueVoice().isEmpty());
        narrator.setDialogueVoice("am_adam");
        QCOMPARE(narrator.dialogueVoice(), QString("am_adam"));
        QCOMPARE(changed.size(), 1);
        // Exports get it with the rest of the voice.
        QCOMPARE(narrator.synthesisOptions().voice.dialogue(), QString("am_adam"));
        narrator.preview();
        auto read = [](const QString &path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        QTRY_VERIFY_WITH_TIMEOUT(read(spoken).contains("Would you like") && read(spoken).contains("Once upon"), 10000);
        narrator.stopPreview();
        unsetenv("FAKE_KOKO_LOG");
        unsetenv("FAKE_KOKO_TEXT");
        QFile said(spoken);
        QVERIFY(said.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(said.readAll()).trimmed().split('\n');
        // The sample's closing question is asked in the dialogue voice.
        QVERIFY2(lines.contains("Would you like to hear it?"), qPrintable(lines.join(" | ")));
        QVERIFY2(lines.filter("Once upon a time").size() == 1, qPrintable(lines.join(" | ")));
        QFile runs(log);
        QVERIFY(runs.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(runs.readAll()).contains("--style am_adam"));
        narrator.setDialogueVoice({});
        QVERIFY(VoiceSettings::load(Engine::Kokoro).dialogueVoice.isEmpty());
        narrator.setOverrides({}, {});
        QSettings().remove("voice");
    }

    void narratorReadsDialogueInItsOwnVoice() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        const QString log = dir.filePath("koko.log");
        qputenv("FAKE_KOKO_LOG", log.toUtf8());
        Narrator narrator;
        narrator.setOverrides(fakeKoko(dir).binary, dir.path());
        narrator.setTuning("paragraphPause", 0.0);
        // Long enough that the book is still playing when it is checked.
        narrator.setTuning("chapterPause", 1.5);
        narrator.setDialogueVoice("am_adam");
        Book book;
        book.chapters = {{"One", {{"“Hi,” she said. Then she left.", 0}}}};
        book.segment();
        narrator.setBook(std::make_shared<Book>(book));
        narrator.play(0);
        const bool playing = narrator.state() != Narrator::Stopped; // no audio output here otherwise
        // Each piece the fake voice says is three samples long: two for the
        // first sentence, one for the second, then the chapter's pause.
        if (playing)
            QTRY_COMPARE_WITH_TIMEOUT(narrator.queuedFramesForTests(), 9 + qint64(1.5 * Synthesizer::SampleRate), 10000);
        narrator.stop();
        unsetenv("FAKE_KOKO_LOG");
        narrator.setOverrides({}, {});
        QSettings().remove("voice");
        if (!playing)
            QSKIP("There is no audio output to read aloud through.");
        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString runs = QString::fromUtf8(file.readAll());
        QVERIFY2(runs.contains("--style af_heart") && runs.contains("--style am_adam"), qPrintable(runs));
    }

    void exportReadsDialogueInItsOwnVoice() {
        if (Exporter::findFfmpeg().isEmpty())
            QSKIP("ffmpeg is not installed");
        QTemporaryDir dir;
        const QString log = dir.filePath("koko.log"), spoken = dir.filePath("spoken.txt");
        qputenv("FAKE_KOKO_LOG", log.toUtf8());
        qputenv("FAKE_KOKO_TEXT", spoken.toUtf8());
        write(dir.filePath("a.txt"), "dialogue");
        Book book;
        book.path = dir.filePath("a.txt");
        book.title = "Dialogue";
        book.chapters = {{"One", {{"“Hi,” she said.", 0}, {"The end.", 0}}}};
        book.segment();
        Exporter exporter;
        QSignalSpy finished(&exporter, &Exporter::finished);
        Exporter::Options options;
        options.synthesis.kokoro = fakeKoko(dir);
        QVERIFY(options.synthesis.voice.set("dialogueVoice", "bf_emma"));
        options.folder = dir.filePath("out");
        QVERIFY(exporter.start(std::make_shared<Book>(book), options));
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 20000);
        unsetenv("FAKE_KOKO_LOG");
        unsetenv("FAKE_KOKO_TEXT");
        QVERIFY2(finished.first().at(0).toBool(), qPrintable(finished.first().at(1).toString()));
        QFile file(log);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QString runs = QString::fromUtf8(file.readAll());
        QVERIFY2(runs.contains("--style bf_emma --lan en-us"), qPrintable(runs));
        QFile said(spoken);
        QVERIFY(said.open(QIODevice::ReadOnly));
        QStringList lines = QString::fromUtf8(said.readAll()).trimmed().split('\n');
        lines.sort();
        QCOMPARE(lines, (QStringList{"The end.", "she said.", "“Hi,”"}));
    }

    void settingsPanelOffersADialogueVoice() {
        QSettings().remove("voice");
        QTemporaryDir dir;
        AppWindow app(dir.path());
        QVERIFY(app.show({1100, 1900}));
        QVERIFY(app.reader.addText("Settings", "“Some text,” she said."));
        QTRY_VERIFY(app.reader.hasBook());
        QObject *panel = app.window->findChild<QObject *>("settingsPanel");
        QVERIFY(panel);
        QMetaObject::invokeMethod(panel, "open");
        QTRY_VERIFY(panel->property("opened").toBool());
        QTRY_COMPARE(app.items("dialogueVoice").size(), 1);
        QQuickItem *box = app.items("dialogueVoice").first();
        // Off by default, and the narration's own voice isn't offered.
        QCOMPARE(box->property("displayText").toString(), QString("Same as narration"));
        const QVariantList model = box->property("model").toList();
        QVERIFY(model.size() > 2);
        for (const QVariant &entry : model)
            QVERIFY(entry.toMap().value("id").toString() != app.narrator.voice());
        // Picking one sets it.
        QMetaObject::invokeMethod(box, "chosen", Q_ARG(QVariant, QVariant(QString("bm_george"))));
        QCOMPARE(app.narrator.dialogueVoice(), QString("bm_george"));
        QTRY_VERIFY(box->property("displayText").toString().startsWith("George"));

        // It sits under the voice, inside the panel, with its name drawn.
        const QImage image = app.grab("settings-dialogue-voice");
        const QRect area = app.area(image, box);
        QVERIFY(QRect(QPoint(0, 0), image.size()).contains(area));
        QVERIFY2(brightPixels(image, area, 110) > 40, "the dialogue voice is not drawn");
        QQuickItem *voice = nullptr;
        for (QQuickItem *child : box->parentItem()->childItems())
            if (child->property("selected").toString() == app.narrator.voice()
                && child->metaObject()->indexOfSignal("chosen(QVariant)") >= 0)
                voice = child;
        QVERIFY(voice);
        QVERIFY(voice->mapToScene(QPointF(0, 0)).y() < box->mapToScene(QPointF(0, 0)).y());
        app.narrator.setDialogueVoice({});
        app.reader.closeBook();
        QSettings().remove("voice");
    }

private:
    QTemporaryDir m_settings;
    QTemporaryDir m_home;

    static void write(const QString &path, const QByteArray &contents) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }

    // gzip of data, as gzip(1) writes it.
    static QByteArray gzipped(const QByteArray &data) {
        z_stream stream{};
        deflateInit2(&stream, 9, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
        QByteArray out(qsizetype(deflateBound(&stream, uLong(data.size()))) + 64, '\0');
        stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.constData()));
        stream.avail_in = uInt(data.size());
        stream.next_out = reinterpret_cast<Bytef *>(out.data());
        stream.avail_out = uInt(out.size());
        deflate(&stream, Z_FINISH);
        out.resize(out.size() - stream.avail_out);
        deflateEnd(&stream);
        return out;
    }

    // data as dictzip writes it: gzip with a table of chunks in its extra
    // field, each compressed to inflate on its own.
    static QByteArray dictzipped(const QByteArray &data, int chunkLength) {
        z_stream stream{};
        deflateInit2(&stream, 9, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
        QByteArray body;
        QList<quint16> sizes;
        for (qsizetype at = 0; at < data.size(); at += chunkLength) {
            const QByteArray chunk = data.mid(at, chunkLength);
            QByteArray buffer(chunkLength * 2 + 64, '\0');
            stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(chunk.constData()));
            stream.avail_in = uInt(chunk.size());
            stream.next_out = reinterpret_cast<Bytef *>(buffer.data());
            stream.avail_out = uInt(buffer.size());
            deflate(&stream, at + chunkLength >= data.size() ? Z_FINISH : Z_FULL_FLUSH);
            const qsizetype size = buffer.size() - stream.avail_out;
            body += buffer.left(size);
            sizes.append(quint16(size));
        }
        deflateEnd(&stream);
        auto le16 = [](QByteArray &to, quint16 v) {
            to.append(char(v & 0xff));
            to.append(char(v >> 8));
        };
        QByteArray extra("RA");
        le16(extra, quint16(6 + 2 * sizes.size()));
        le16(extra, 1);
        le16(extra, quint16(chunkLength));
        le16(extra, quint16(sizes.size()));
        for (const quint16 size : std::as_const(sizes))
            le16(extra, size);
        QByteArray out = QByteArray::fromHex("1f8b0804000000000203");
        le16(out, quint16(extra.size()));
        const quint32 crc = quint32(crc32(0, reinterpret_cast<const Bytef *>(data.constData()), uInt(data.size())));
        const quint32 length = quint32(data.size());
        out += extra + body;
        out.append(reinterpret_cast<const char *>(&crc), 4);
        out.append(reinterpret_cast<const char *>(&length), 4);
        return out;
    }

    // A StarDict dictionary in folder, named after it: the articles in the
    // order given, synonyms pointing at them by number, and the .idx and
    // .dict compressed (gzip and dictzip) when asked.
    static void writeStarDict(const QString &folder, const QString &name, const QList<QPair<QByteArray, QByteArray>> &articles,
                              const QByteArray &ifoLines, bool compressed,
                              const QList<QPair<QByteArray, quint32>> &synonyms = {}) {
        QDir().mkpath(folder);
        const QString base = folder + "/" + QFileInfo(folder).fileName();
        QByteArray dict, idx, syn;
        auto be32 = [](QByteArray &to, quint32 v) {
            v = qToBigEndian(v);
            to.append(reinterpret_cast<const char *>(&v), 4);
        };
        for (const auto &[word, article] : articles) {
            idx += word + '\0';
            be32(idx, quint32(dict.size()));
            be32(idx, quint32(article.size()));
            dict += article;
        }
        for (const auto &[word, entry] : synonyms) {
            syn += word + '\0';
            be32(syn, entry);
        }
        write(base + ".ifo", "StarDict's dict ifo file\nversion=2.4.2\nbookname=" + name.toUtf8() + "\nwordcount="
                                 + QByteArray::number(articles.size()) + "\nidxfilesize=" + QByteArray::number(idx.size())
                                 + "\n" + ifoLines);
        write(base + (compressed ? ".idx.gz" : ".idx"), compressed ? gzipped(idx) : idx);
        write(base + (compressed ? ".dict.dz" : ".dict"), compressed ? dictzipped(dict, 16) : dict);
        if (!synonyms.isEmpty())
            write(base + ".syn", syn);
    }

    // A stand-in agent CLI: a shell script with the given body.
    static void fakeAgent(QTemporaryDir &dir, const QString &name, const QByteArray &body) {
        const QString path = dir.filePath(name);
        write(path, "#!/bin/sh\n" + body);
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }

    static QByteArray wavHeader(quint16 format, quint16 channels, quint32 rate, quint16 bits, quint32 dataSize) {
        QByteArray h;
        auto u32 = [&](quint32 v) { v = qToLittleEndian(v); h.append(reinterpret_cast<const char *>(&v), 4); };
        auto u16 = [&](quint16 v) { v = qToLittleEndian(v); h.append(reinterpret_cast<const char *>(&v), 2); };
        h.append("RIFF");
        u32(36 + dataSize);
        h.append("WAVEfmt ");
        u32(16);
        u16(format);
        u16(channels);
        u32(rate);
        u32(rate * channels * bits / 8);
        u16(channels * bits / 8);
        u16(bits);
        h.append("data");
        u32(dataSize);
        return h;
    }

    static QByteArray wav(quint32 rate, quint16 channels, const QList<float> &samples) {
        QByteArray data(reinterpret_cast<const char *>(samples.constData()), samples.size() * 4);
        return wavHeader(3, channels, rate, 32, quint32(data.size())) + data;
    }

    // A stand-in for koko that writes a tiny WAV and TSV per line and
    // reports them the way Kokoros does; a line reading FAIL errors.
    KokoroSetup fakeKoko(QTemporaryDir &dir) {
        const QString sample = dir.filePath("sample.wav");
        write(sample, wav(24000, 1, {0.1f, 0.2f, 0.3f}));
        const QString koko = dir.filePath("koko");
        write(koko, QByteArray("#!/bin/sh\n"
                               "[ -n \"${FAKE_KOKO_LOG:-}\" ] && echo \"$*\" >> \"$FAKE_KOKO_LOG\"\n"
                               "while [ $# -gt 0 ]; do case \"$1\" in file) input=\"$2\"; shift;; --output) pattern=\"$2\"; shift;; esac; shift; done\n"
                               "[ -n \"${FAKE_KOKO_TEXT:-}\" ] && cat \"$input\" >> \"$FAKE_KOKO_TEXT\"\n"
                               "i=0\n"
                               "while IFS= read -r line; do\n"
                               "  out=$(printf '%s' \"$pattern\" | sed \"s/{line}/$i/\")\n"
                               "  tsv=\"${out%.wav}.tsv\"\n"
                               "  if [ \"$line\" = CRASH ]; then exit 3; fi\n"
                               "  if [ \"$line\" = SILENT ]; then echo \"No audio produced for line $((i+1))\" >&2\n"
                               "  elif [ \"$line\" = FAIL ]; then echo \"Error processing line $((i+1)): boom\" >&2\n"
                               "  else cp '") + sample.toUtf8() + QByteArray("' \"$out\"; printf 'word\\tstart_sec\\tend_sec\\nHello\\t0.000\\t0.100\\n' > \"$tsv\"\n"
                               "    echo \"Audio saved to $out\" >&2; echo \"Timestamps saved to $tsv\" >&2; fi\n"
                               "  i=$((i+1))\n"
                               "done < \"$input\"\n"));
        QFile::setPermissions(koko, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        write(dir.filePath("kokoro-v1.0.onnx"), "x");
        write(dir.filePath("voices-v1.0.bin"), "x");
        return KokoroSetup::find(koko, dir.path());
    }

    // The fake worker, run by a stand-in "python" that ignores the real
    // worker script it is handed, with verified folders for the models.
    QwenSetup fakeQwen(QTemporaryDir &dir, const QString &modelName = "Qwen3-TTS-12Hz-0.6B-CustomVoice") {
        const QString script = dir.filePath("fake-worker.py");
        write(script, Fixtures::fakeQwenWorker());
        const QString python = dir.filePath("python");
        write(python, "#!/bin/sh\nshift 2\nexec python3 -I '" + script.toUtf8() + "' \"$@\"\n");
        QFile::setPermissions(python, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QwenSetup setup;
        setup.python = python;
        setup.model = dir.filePath(modelName);
        setup.aligner = dir.filePath("Qwen3-ForcedAligner-0.6B");
        QDir().mkpath(setup.model);
        QDir().mkpath(setup.aligner);
        return setup;
    }

    // A book of whole sentences to highlight and bookmark, written to path
    // so it has a file to be known by.
    static Book notedBook(const QString &path) {
        write(path, "noted");
        Book book;
        book.path = path;
        book.title = "Noted";
        book.format = "txt";
        book.chapters = {{"One",
                          {{"It was a bright cold day in April. The clocks were striking thirteen.", 0, {}},
                           {"Another paragraph, with words that don't end soon.", 0, {}}}},
                         {"Two", {{"Far away in another chapter. The end.", 0, {}}}}};
        book.segment();
        return book;
    }

    static Book sampleBook(const QString &path) {
        write(path, "sample");
        Book book;
        book.path = path;
        book.title = "Sample";
        book.format = "txt";
        book.chapters = {{"One", {{"First. Second.", 0}, {"Third.", 0}}}, {"Two", {{"Fourth.", 0}}}};
        book.segment();
        return book;
    }
};

QTEST_MAIN(OmareaderTests)
#include "omareader_tests.moc"

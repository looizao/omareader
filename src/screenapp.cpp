#include "screenapp.h"

#include "screenimage.h"
#include "screenreader.h"
#include "screensession.h"
#include "screenwheel.h"
#include "theme.h"
#include "translator.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QElapsedTimer>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QScreen>
#include <QSocketNotifier>
#include <QTextStream>
#include <algorithm>
#include <memory>
#include <tuple>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

namespace {
QString tr(const char *text) { return QCoreApplication::translate("ScreenApp", text); }

void say(const QString &message) { QTextStream(stderr) << "omareader: " << message << Qt::endl; }

// Hyprland answers in a millisecond or two, or not at all.
constexpr int AnswerMs = 300;

int wake[2] = {-1, -1};
void onSignal(int) {
    const char byte = 1;
    [[maybe_unused]] const auto written = ::write(wake[1], &byte, 1);
}

// Hyprland's own list of what is open, asked for on its socket. Nothing in
// the answer is kept but where the windows are, what kind they are and, of
// the one being read, its title.
QJsonArray hyprland(const QByteArray &question) {
    const QString signature = qEnvironmentVariable("HYPRLAND_INSTANCE_SIGNATURE");
    if (signature.isEmpty())
        return {};
    QLocalSocket socket;
    socket.connectToServer(qEnvironmentVariable("XDG_RUNTIME_DIR") + "/hypr/" + signature + "/.socket.sock");
    if (!socket.waitForConnected(AnswerMs))
        return {};
    socket.write("j/" + question);
    QByteArray answer;
    while (socket.waitForReadyRead(AnswerMs))
        answer += socket.readAll();
    return QJsonDocument::fromJson(answer + socket.readAll()).array();
}

QScreen *screenNamed(const QString &name) {
    for (QScreen *screen : QGuiApplication::screens())
        if (screen->name() == name)
            return screen;
    return nullptr;
}

// The compositor's outputs, and a sheet over each to hide the pointer with.
class Desk : public QObject, public ScreenDesk {
public:
    explicit Desk(QQmlEngine *engine) : m_sheet(engine, QUrl("qrc:/ScreenShield.qml")) {
        m_wait.setSingleShot(true);
        QObject::connect(&m_wait, &QTimer::timeout, this, [this] {
            if (const auto done = std::exchange(m_done, nullptr))
                done();
        });
    }
    ~Desk() override { qDeleteAll(m_sheets); }

    QList<Output> outputs() const override {
        QList<Output> list;
        for (const QScreen *screen : QGuiApplication::screens())
            list.append({screen->name(), screen->geometry()});
        return list;
    }

    void hidePointer(const std::function<void()> &done) override {
        // New sheets, as the newest goes on top; the old ones stay until
        // they are up.
        const QList<QObject *> before = std::exchange(m_sheets, {});
        m_done = done;
        for (QScreen *screen : QGuiApplication::screens()) {
            QObject *object = m_sheet.beginCreate(m_sheet.engine()->rootContext());
            auto *window = qobject_cast<QQuickWindow *>(object);
            if (!window) {
                delete object;
                continue;
            }
            window->setScreen(screen);
            window->setProperty("output", QVariant::fromValue(screen));
            m_sheet.completeCreate();
            m_sheets.append(window);
            QObject::connect(window, SIGNAL(coveringChanged()), &m_covered, SLOT(start()));
            window->show();
        }
        m_covered.setSingleShot(true);
        m_covered.disconnect(this);
        m_covered.setInterval(0);
        // Covered, it is gone from the next frame on; a touchscreen, with no
        // pointer to cover, goes on without.
        QObject::connect(&m_covered, &QTimer::timeout, this, [this] {
            const bool covered = std::any_of(m_sheets.cbegin(), m_sheets.cend(),
                                             [](QObject *sheet) { return sheet->property("covering").toBool(); });
            if (m_done && covered)
                m_wait.start(FrameMs);
        });
        m_wait.start(LongestMs);
        for (QObject *sheet : before) {
            sheet->disconnect(&m_covered);
            sheet->deleteLater();
        }
    }

    void showPointer() override {
        m_done = nullptr;
        m_wait.stop();
        for (QObject *sheet : std::exchange(m_sheets, {})) {
            static_cast<QWindow *>(sheet)->hide();
            sheet->deleteLater();
        }
    }

    Target under(const QPoint &place) const override {
        QSet<int> showing; // the workspaces on the screens
        const QJsonArray monitors = hyprland("monitors");
        for (const QJsonValue &monitor : monitors) {
            showing.insert(monitor["activeWorkspace"]["id"].toInt());
            if (const int special = monitor["specialWorkspace"]["id"].toInt())
                showing.insert(special);
        }
        QJsonObject top;
        // The one on top: a special workspace's, then a full screen one,
        // then a floating one, and of those alike the last one used.
        auto rank = [](const QJsonObject &window) {
            return std::tuple(window["workspace"].toObject()["id"].toInt() < 0, window["fullscreen"].toInt() > 0,
                              window["floating"].toBool(), -window["focusHistoryID"].toInt());
        };
        const QJsonArray clients = hyprland("clients");
        for (const QJsonValue &client : clients) {
            const QJsonObject window = client.toObject();
            const QRect area(window["at"].toArray().at(0).toInt(), window["at"].toArray().at(1).toInt(), window["size"].toArray().at(0).toInt(),
                             window["size"].toArray().at(1).toInt());
            if (window["mapped"].toBool() && !window["hidden"].toBool() && area.contains(place)
                && (showing.contains(window["workspace"].toObject()["id"].toInt()) || window["pinned"].toBool())
                && (top.isEmpty() || rank(window) > rank(top)))
                top = window;
        }
        if (top.isEmpty())
            return {};
        static const QRegularExpression terminal(
            "alacritty|foot|ghostty|kitty|wezterm|konsole|xterm|terminal|^org\\.omarchy\\.|^tui\\.",
            QRegularExpression::CaseInsensitiveOption);
        const QJsonArray at = top["at"].toArray(), size = top["size"].toArray();
        return {QString("%1 %2,%3 %4x%5 %6")
                    .arg(top["address"].toString())
                    .arg(at.at(0).toInt()).arg(at.at(1).toInt()).arg(size.at(0).toInt()).arg(size.at(1).toInt())
                    .arg(top["workspace"].toObject()["id"].toInt()),
                terminal.match(top["class"].toString()).hasMatch(),
                QRect(at.at(0).toInt(), at.at(1).toInt(), size.at(0).toInt(), size.at(1).toInt()),
                top["title"].toString()};
    }

    // The reader's window, which takes the mouse and the keyboard while a
    // page is scrolled under it.
    void setWindow(QQuickWindow *window) {
        m_window = window;
        window->installEventFilter(this);
    }

    // Coming back into the window, the pointer had left it for the spot; only
    // moving in it, it hadn't.
    bool eventFilter(QObject *object, QEvent *event) override {
        const bool entered = event->type() == QEvent::Enter;
        if (object == m_window && m_heard && (entered || event->type() == QEvent::MouseMove)) {
            const QPointF away = static_cast<QSinglePointEvent *>(event)->position() - m_end;
            if (std::abs(away.x()) < 1 && std::abs(away.y()) < 1)
                QTimer::singleShot(0, this, [heard = std::exchange(m_heard, nullptr), entered] { heard(entered); });
        }
        return false;
    }

    void turn(const QPointF &place, int notches, const std::function<void(bool)> &done) override {
        stopTurning();
        if (!m_window || !m_window->screen()) {
            done(false);
            return;
        }
        if (!m_wheel || m_wheelScreen != m_window->screen()) {
            m_wheelScreen = m_window->screen();
            m_wheel = ScreenWheel::create(m_wheelScreen);
        }
        m_turned = done;
        m_place = place;
        m_notches = notches;
        m_letGo.start();
        if (m_wheel)
            whenLetGo();
        else
            finish(false);
    }

    void stopTurning() override {
        ++m_turn;
        m_turned = nullptr;
        m_heard = nullptr;
        if (m_open)
            letThrough(false);
    }

private:
    // With Ctrl held the wheel zooms, and with Super it is the desktop's.
    void whenLetGo() {
        if (QGuiApplication::queryKeyboardModifiers() == Qt::NoModifier) {
            open();
        } else if (m_letGo.elapsed() > LetGoMs) {
            finish(false);
        } else {
            QTimer::singleShot(30, this, [this, turn = m_turn] {
                if (turn == m_turn)
                    whenLetGo();
            });
        }
    }

    // The window takes the mouse everywhere but at the one spot the wheel is
    // turned over, and there only while it is. The pointer is never left on
    // that spot: it is put there, the wheel turned and it is taken away
    // again in one go, so a click of the user's own has no moment to land
    // there. Each change of the window counts once the compositor shows it
    // does, by whether the pointer leaves the window on such a visit.
    void open() {
        letThrough(true);
        untilOpen(true, [this] {
            visit(m_notches);
            letThrough(false);
            untilOpen(false, [this] { finish(true); });
        });
    }

    // Each visit ends somewhere else, so what the window hears of it can't be
    // taken for an earlier one or for the user's own hand.
    void visit(int notches) {
        m_end = m_place + QPointF(0, Away + 3 * (++m_visits % 6));
        m_wheel->point(m_place);
        if (notches)
            m_wheel->turn(notches);
        m_wheel->point(m_end);
        ScreenWheel::settle();
    }

    void letThrough(bool open) {
        m_open = open;
        if (!m_window)
            return;
        QRegion region(QRect(QPoint(), m_window->size()));
        if (open)
            region -= QRect(m_place.toPoint() - QPoint(Spot / 2, Spot / 2), QSize(Spot, Spot));
        m_window->setMask(region);
        m_window->requestUpdate();
    }

    void untilOpen(bool open, const std::function<void()> &then) {
        m_waited.start();
        tryOut(open, then);
    }

    void tryOut(bool open, const std::function<void()> &then) {
        auto heard = [this, turn = m_turn, open, then](bool isOpen) {
            if (turn != m_turn)
                return;
            if (isOpen == open)
                then();
            else if (m_waited.elapsed() > AnsweredMs)
                finish(false);
            else
                QTimer::singleShot(4, this, [this, turn, open, then] {
                    if (turn == m_turn)
                        tryOut(open, then);
                });
        };
        visit(0);
        m_heard = heard;
        // With no answer, such as when a menu came over it, it is asked again.
        QTimer::singleShot(AnswerInMs, this, [this, visit = m_visits, heard, open] {
            if (visit == m_visits && std::exchange(m_heard, nullptr))
                heard(!open);
        });
    }

    void finish(bool turned) {
        const auto done = m_turned;
        stopTurning();
        if (done)
            QTimer::singleShot(0, this, [this, turn = m_turn, done, turned] {
                if (turn == m_turn)
                    done(turned);
            });
    }

    static constexpr int Spot = 4;
    static constexpr int LetGoMs = 5000;
    static constexpr int Away = 24;
    static constexpr int AnswerInMs = 120;
    static constexpr int AnsweredMs = 1000;
    QPointer<QQuickWindow> m_window;
    std::unique_ptr<ScreenWheel> m_wheel;
    QPointer<QScreen> m_wheelScreen;
    std::function<void(bool)> m_turned;
    QPointF m_place;
    int m_notches = 0;
    quint64 m_turn = 0;
    bool m_open = false;
    QPointF m_end; // of the last visit
    int m_visits = 0;
    std::function<void(bool)> m_heard; // whether that spot was open
    QElapsedTimer m_letGo, m_waited;

    static constexpr int FrameMs = 40;
    static constexpr int LongestMs = 200;
    QQmlComponent m_sheet;
    QList<QObject *> m_sheets;
    std::function<void()> m_done;
    QTimer m_wait, m_covered;
};

// The window over the output being read, or the small one a message is
// shown in. A layer surface can't move to another output, so each showing
// has a window of its own.
class Overlay : public QObject {
public:
    Overlay(QQmlEngine *engine, ScreenReader *reader, Desk *desk)
        : m_reader(reader), m_desk(desk), m_component(std::make_unique<QQmlComponent>(engine, QUrl("qrc:/ScreenWindow.qml"))) {
        // Without the layer shell there is still a way to say so.
        m_layered = !m_component->isError();
        if (!m_layered)
            m_component = std::make_unique<QQmlComponent>(engine, QUrl("qrc:/ScreenMessageWindow.qml"));
        QObject::connect(reader, &ScreenReader::stateChanged, this, [this] { follow(); });
    }
    ~Overlay() override { delete m_window; }
    bool layered() const { return m_layered; }

private:
    void follow() {
        const auto state = m_reader->state();
        if (state == ScreenReader::Picking || state == ScreenReader::Closed) {
            hide();
            return;
        }
        // The same window goes from the picture to its message.
        if (!m_window)
            show();
    }

    void hide() {
        if (!m_window)
            return;
        m_window->hide();
        m_window->deleteLater();
        m_window = nullptr;
    }

    void show() {
        QScreen *screen = screenNamed(m_reader->output());
        QObject *object = m_component->beginCreate(m_component->engine()->rootContext());
        m_window = qobject_cast<QQuickWindow *>(object);
        if (!m_window) {
            qWarning() << m_component->errorString();
            delete object;
            // From inside a state change: end once it is over.
            QTimer::singleShot(0, m_reader, &ScreenReader::close);
            return;
        }
        if (screen) {
            m_window->setScreen(screen);
            QObject::connect(screen, &QScreen::geometryChanged, m_window, [this] { m_reader->displayChanged(); });
            QObject::connect(qGuiApp, &QGuiApplication::screenRemoved, m_window, [this, screen](QScreen *gone) {
                if (gone == screen)
                    m_reader->displayChanged();
            });
        }
        m_window->setProperty("output", QVariant::fromValue(screen));
        m_component->completeCreate();
        m_desk->setWindow(m_window);
        // Only the picture and the controls take the mouse; the rest of the
        // screen stays usable.
        if (auto *view = m_window->findChild<QQuickItem *>("screenView")) {
            auto block = [this, view] {
                QRegion region;
                for (const QVariant &area : view->property("blocked").toList())
                    region += area.toRectF().toAlignedRect();
                // While a page is taken, the desk says what takes it.
                if (m_window && m_layered && !region.isEmpty() && m_reader->state() != ScreenReader::Capturing)
                    m_window->setMask(region);
            };
            QObject::connect(view, SIGNAL(blockedChanged()), &m_relay, SLOT(start()));
            m_relay.disconnect(m_window);
            m_relay.setSingleShot(true);
            m_relay.setInterval(0);
            QObject::connect(&m_relay, &QTimer::timeout, m_window, block);
            block();
        }
        m_window->show();
    }

    ScreenReader *m_reader;
    Desk *m_desk;
    std::unique_ptr<QQmlComponent> m_component;
    QPointer<QQuickWindow> m_window;
    QTimer m_relay;
    bool m_layered = false;
};

struct Wanted {
    QRect region;
    bool whole = false;
    bool timings = false;
};

int read(int argc, char *argv[], const Wanted &wanted, ScreenSession *session, ScreenSession::Problem problem) {
    if (::pipe2(wake, O_CLOEXEC | O_NONBLOCK) == 0)
        for (const int signal : {SIGTERM, SIGINT, SIGHUP})
            ::signal(signal, onSignal);

    // The picture is matched to the output in the compositor's own
    // coordinates, which a scale of Qt's on top would stretch.
    for (const char *name : {"QT_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS", "QT_FONT_DPI"})
        qunsetenv(name);
    qputenv("QT_QPA_PLATFORM", "wayland");
    // Qt keeps the shaders it compiled in the app's cache; harmless, but a
    // reading writes nothing outside its own directory.
    qputenv("QSG_RHI_DISABLE_DISK_CACHE", "1");
    qputenv("QML_DISABLE_DISK_CACHE", "1");
    QCoreApplication::setAttribute(Qt::AA_DisableShaderDiskCache);
    QGuiApplication app(argc, argv);
    app.setOrganizationName("omareader");
    app.setApplicationName("omareader");
    app.setDesktopFileName("omareader");
    app.setQuitOnLastWindowClosed(false);
    Translator translator;
    app.installTranslator(&translator);

    if (problem == ScreenSession::AlreadyReading) {
        say(tr("omareader is already reading the screen."));
        return 1;
    }

    Theme theme;
    qmlRegisterType<ScreenImage>("Omareader", 1, 0, "ScreenImage");
    qmlRegisterUncreatableType<ScreenReader>("Omareader", 1, 0, "ScreenReader", "Use the screenReader context property.");
    QQmlEngine engine;
    Desk desk(&engine);
    ScreenReader reader(session ? session->directory() : QString(), &desk, &theme);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("screenReader", &reader);

    int status = 0;
    QObject::connect(&reader, &ScreenReader::closed, &app, [&](int code) {
        status = code;
        app.quit();
    }, Qt::QueuedConnection);
    // Launched from a shortcut there is nobody to read this, but from a
    // terminal there is. The messages never quote the screen.
    QObject::connect(&reader, &ScreenReader::stateChanged, &app, [&] {
        if (reader.state() == ScreenReader::Failed)
            say(reader.message());
        if (wanted.timings && reader.state() == ScreenReader::Playing && !reader.timings().isEmpty()) {
            QStringList stages;
            for (const auto &[stage, ms] : reader.timings())
                stages << QString("%1 %2 ms").arg(stage).arg(ms);
            say(stages.join(", "));
        }
    });
    QSocketNotifier signalled(wake[0], QSocketNotifier::Read);
    QObject::connect(&signalled, &QSocketNotifier::activated, &reader, [&] {
        signalled.setEnabled(false);
        reader.close();
    });

    Overlay overlay(&engine, &reader, &desk);
    QTimer::singleShot(0, &reader, [&] {
        if (!session)
            reader.fail(tr("Reading the screen needs a private directory in memory (XDG_RUNTIME_DIR), "
                           "and there isn't one."));
        else if (!overlay.layered())
            reader.fail(tr("Reading the screen needs more packages. Install them with: omarchy-pkg-add %1")
                            .arg("layer-shell-qt"));
        else
            reader.begin(wanted.region, wanted.whole);
    });
    app.exec();
    return status;
}
}

int ScreenApp::run(int argc, char *argv[]) {
    QStringList arguments;
    for (int i = 0; i < argc; ++i)
        if (i != 1)
            arguments.append(QString::fromLocal8Bit(argv[i]));
    QCommandLineParser parser;
    parser.setApplicationDescription(
        "Read aloud the text in a part of the screen, each word lighting up over a frozen picture of it.\n"
        "Drag over a region, click or press Enter for a window, or Ctrl+Enter for the whole monitor.\n"
        "Space pauses, Left and Right move by sentence, W reads the whole page, Esc closes.\n"
        "Nothing is saved or sent anywhere.");
    parser.addOption({{"h", "help"}, "Show this help"});
    parser.addOption({"region", "Read this region instead of asking, in the compositor's coordinates", "X,Y WxH"});
    parser.addOption({"whole", "Read the whole page or document that scrolls there, by scrolling it"});
    parser.addOption({"timings", "Print how long each stage took"});
    if (!parser.parse(arguments)) {
        say(parser.errorText());
        return 1;
    }
    if (parser.isSet("help")) {
        QTextStream(stdout) << QString(parser.helpText()).replace("<executable_name> [options]", "omareader screen [options]") << Qt::flush;
        return 0;
    }
    Wanted wanted;
    wanted.whole = parser.isSet("whole");
    wanted.timings = parser.isSet("timings");
    if (parser.isSet("region")) {
        wanted.region = ScreenGeometry::parse(parser.value("region"));
        if (!wanted.region.isValid()) {
            say("Give the region as \"X,Y WxH\", such as \"100,200 640x480\".");
            return 1;
        }
    }
    if (!parser.positionalArguments().isEmpty()) {
        say("Use: omareader screen [--whole] [--region \"X,Y WxH\"] [--timings]");
        return 1;
    }
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        say("Reading the screen needs a Wayland desktop.");
        return 1;
    }

    // The session outlives the process that reads, so its directory goes
    // even when that one crashes.
    ScreenSession::Problem problem;
    const auto session = ScreenSession::open(&problem);
    const int status = ScreenSession::guard([&] {
        const int result = read(argc, argv, wanted, session.get(), problem);
        // Here too, in case the guard was killed and won't.
        if (session)
            session->clear();
        return result;
    });
    if (status == ScreenSession::Crashed) {
        say("Reading the screen stopped unexpectedly. Everything it had open was closed.");
        return 1;
    }
    return status;
}

#include "webreader.h"

#include "kokoro.h"
#include "language.h"
#include "pronunciation.h"
#include "secrets.h"
#include "voicesettings.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMessageAuthenticationCode>
#include <QUrl>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace {

constexpr qint64 MaxBody = 4 * 1024 * 1024;
constexpr int MaxTitle = 300;
// How many sentences a run of the voice is given, how far it may get ahead of
// the player before it is held, and where it is let go again.
constexpr int RunLength = 60;
constexpr int HoldAhead = 8;
constexpr int ReleaseAhead = 4;
// A sentence this far past the one being made is quicker to start at than to
// wait for.
constexpr int Reach = 4;
constexpr int KeepBehind = 4;
constexpr int WaitMs = 25000;

QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

// On everything it sends: only omareader's own files run, nothing may show a
// page of it inside another, and no other site may read an answer.
QList<std::pair<QByteArray, QByteArray>> headers() {
    return {{"Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; "
                                        "base-uri 'none'; form-action 'none'; frame-ancestors 'none'"},
            {"X-Frame-Options", "DENY"},
            {"X-Content-Type-Options", "nosniff"},
            {"Referrer-Policy", "same-origin"},
            {"Cross-Origin-Resource-Policy", "same-origin"}};
}

void send(const std::shared_ptr<HttpResponder> &response, int status, const QByteArray &body,
          const QByteArray &type = "application/json") {
    response->send(status, body, type, headers());
}

void refuse(const std::shared_ptr<HttpResponder> &response, int status, const QString &what) {
    send(response, status, json({{"error", what}}));
}

QByteArray resource(const QString &name) {
    QFile file(":/web/" + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The audio as the player takes it: 16-bit little-endian samples.
QByteArray pcm16(const Audio &audio) {
    const auto *samples = reinterpret_cast<const float *>(audio.samples.constData());
    QByteArray out(audio.frames() * 2, Qt::Uninitialized);
    for (qint64 i = 0; i < audio.frames(); ++i)
        qToLittleEndian(qint16(std::lround(qBound(-1.0f, samples[i], 1.0f) * 32767)), out.data() + i * 2);
    return out;
}

}

WebReader::WebReader(QObject *parent) : QObject(parent), m_key(Secrets::randomBytes(32)) {
    m_sweep.setInterval(500);
    connect(&m_sweep, &QTimer::timeout, this, &WebReader::sweep);
}

WebReader::~WebReader() {
    for (const QString &id : m_sessions.keys())
        endSession(id);
}

bool WebReader::start(quint16 port, QString *error) {
    m_http = std::make_unique<HttpServer>(
        [this](const HttpRequest &request, const Response &response) { handle(request, response); });
    m_http->setMaxBody(MaxBody);
    // Never any other address: there is no option for it.
    return m_http->listen(QHostAddress::LocalHost, port, true, error);
}

QString WebReader::origin() const { return "http://127.0.0.1:" + QString::number(port()); }

void WebReader::setOverrides(const QString &kokoBinary, const QString &modelDirectory) {
    m_kokoBinary = kokoBinary;
    m_modelDirectory = modelDirectory;
}

QString WebReader::bookmarklet() const {
    const QJsonObject strings{
        {"name", "omareader"},
        {"nothing", tr("No text was found here. Select some and click the bookmark again.")},
        {"blocked", tr("The browser stopped omareader's window from opening.")},
        {"open", tr("Open omareader")},
        {"waiting", tr("Opening omareader…")},
        {"confirm", tr("Press Read aloud in the omareader window.")},
        {"unanswered", tr("This page couldn't reach omareader. If its window opened, copy the text and paste it "
                          "there. If not, start it with: omareader serve --web")},
        {"copy", tr("Copy the text")},
        {"copied", tr("Copied. Paste it in the omareader window.")},
        {"uncopied", tr("The page didn't allow copying. Select the text and press Ctrl+C.")},
        {"preparing", tr("Preparing the voice…")},
        {"playing", tr("Reading aloud. Click a word to read from there.")},
        {"paused", tr("Paused")},
        {"stopped", tr("Stopped")},
        {"play", tr("Play")},
        {"pause", tr("Pause")},
        {"stop", tr("Stop")},
        {"close", tr("Close")},
    };
    // Comments and indentation are for people reading the source, and a
    // bookmark has only so much room.
    QByteArray script;
    for (const QByteArray &line : resource("bookmarklet.js").split('\n')) {
        const QByteArray code = line.trimmed();
        if (!code.isEmpty() && !code.startsWith("//"))
            script += code + "\n";
    }
    script.replace("__ORIGIN__", "\"" + origin().toUtf8() + "\"");
    script.replace("__STRINGS__", json(strings));
    return "javascript:" + QString::fromLatin1(QUrl::toPercentEncoding(QString::fromUtf8(script)));
}

void WebReader::sendPage(const QString &name, const Response &response) {
    const bool player = name == "player.html";
    const QLocale locale;
    QHash<QString, QString> values{
        {"lang", locale.language() == QLocale::C ? QString("en") : locale.name().replace('_', '-')}};
    if (player) {
        values.insert({
            {"token", QString::fromLatin1(newToken())},
            {"accent", m_theme.accent()},
            {"accentText", m_theme.accentForeground()},
            {"title", tr("Read aloud")},
            {"waiting", tr("Waiting for the page's text…")},
            {"asks", tr("This site wants its text read aloud:")},
            {"asksNote", tr("Audio stays on this computer. The site receives playback status, highlight colours "
                            "and word positions. omareader saves nothing to your library.")},
            {"read", tr("Read aloud")},
            {"cancel", tr("Cancel")},
            {"pasteTitle", tr("Paste text to read")},
            {"pasteNote", tr("Some sites keep other windows from working with them. Copy the text there and paste it "
                             "here; the words light up in this window.")},
            {"pasteLabel", tr("The text")},
            {"previous", tr("Previous sentence")},
            {"next", tr("Next sentence")},
            {"play", tr("Play")},
            {"stop", tr("Stop")},
        });
        const QJsonObject strings{
            {"play", tr("Play")},
            {"pause", tr("Pause")},
            {"preparing", tr("Preparing the voice…")},
            {"playing", tr("Reading aloud with %1")},
            {"paused", tr("Paused")},
            {"stopped", tr("Stopped")},
            {"finished", tr("Finished")},
            {"cut", tr("The text is very long: only the first part of it is here.")},
            {"empty", tr("There are no words to read in this text.")},
            {"tooLong", tr("The text is too long to read in one go. Select part of it.")},
            {"unknownSite", tr("A page that doesn't say where it is from")},
            {"oldBookmark", tr("This bookmark is from another version of omareader. Add it again from its page.")},
            {"unanswered", tr("omareader isn't answering. Is omareader serve --web still running?")},
            {"restarted", tr("omareader was restarted. Close this window and click the bookmark again.")},
            {"ended", tr("The reading was put away while it was quiet. Press Play to go on.")},
        };
        values.insert("strings", QString::fromUtf8(json(strings)));
    } else {
        values.insert({
            {"bookmarklet", bookmarklet()},
            {"title", tr("Read web pages aloud")},
            {"intro", tr("Add a bookmark to your browser, and click it on any page to have omareader read it aloud "
                         "there, each word lighting up as it is heard.")},
            {"bookmark", tr("Read with omareader")},
            {"drag", tr("Drag this to the bookmarks bar (Ctrl+Shift+B shows it).")},
            {"step1", tr("Open an article. To hear only part of it, select that part.")},
            {"step2", tr("Click the bookmark. Check the site and text in the omareader window.")},
            {"step3", tr("Press Read aloud. Pause, stop, or click a word to go on from there, in either window.")},
            {"manual", tr("Can't drag it? Make a bookmark by hand and give it this address:")},
            {"copy", tr("Copy the address")},
            {"copied", tr("Copied")},
            {"fallback", tr("Some sites keep the bookmark from working. Their text can still be pasted:")},
            {"paste", tr("Paste text to read")},
            {"privacy", tr("Everything happens on this computer, and only while omareader serve --web runs. The text "
                           "is kept only while it is being read.")},
        });
    }
    QString page = QString::fromUtf8(resource(name));
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        page.replace("{{" + it.key() + "}}", it.value().toHtmlEscaped());
    send(response, 200, page.toUtf8(), "text/html; charset=utf-8");
}

QByteArray WebReader::newToken() const {
    const auto encoding = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;
    const QByteArray nonce = Secrets::randomBytes(16).toBase64(encoding);
    // Signed rather than remembered, so a site opening the player over and
    // over leaves nothing behind.
    return nonce + "." + QMessageAuthenticationCode::hash(nonce, m_key, QCryptographicHash::Sha256).toBase64(encoding);
}

QByteArray WebReader::authorised(const HttpRequest &request) const {
    // The browser says where a request comes from, and a page can't forge it.
    const QByteArray site = request.header("sec-fetch-site");
    if (!site.isEmpty() && site != "same-origin")
        return {};
    const QByteArray from = request.header("origin");
    if (from.isEmpty() ? request.method != "GET" : from != origin().toLatin1())
        return {};
    const QByteArray header = request.header("authorization");
    if (!header.startsWith("Bearer "))
        return {};
    const QByteArray token = header.mid(7).trimmed();
    const qsizetype dot = token.indexOf('.');
    if (dot <= 0)
        return {};
    const QByteArray signature =
        QMessageAuthenticationCode::hash(token.left(dot), m_key, QCryptographicHash::Sha256)
            .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return Secrets::sameBytes(token.mid(dot + 1), signature) ? token : QByteArray();
}

void WebReader::handle(const HttpRequest &request, const Response &response) {
    // The name the browser used must be this address itself. Another site's
    // name pointed at this computer (DNS rebinding) would otherwise pass for
    // omareader's own pages.
    if (!request.peer.isLoopback() || request.header("host") != origin().mid(7).toLatin1()) {
        send(response, 403, "Open " + origin().toUtf8() + "/\n", "text/plain; charset=utf-8");
        return;
    }
    const QStringList &path = request.path;
    const QByteArray &method = request.method;

    if (path.value(0) != "sessions") {
        if (method != "GET") {
            refuse(response, 405, "method");
            return;
        }
        if (path.isEmpty() || path == QStringList{"player"}) {
            // A window of its own, never part of another page.
            const QByteArray destination = request.header("sec-fetch-dest");
            if (!destination.isEmpty() && destination != "document") {
                refuse(response, 403, "forbidden");
                return;
            }
            sendPage(path.isEmpty() ? "install.html" : "player.html", response);
            return;
        }
        const QByteArray site = request.header("sec-fetch-site");
        if (!site.isEmpty() && site != "same-origin") {
            refuse(response, 403, "forbidden");
            return;
        }
        if (path == QStringList{"install.js"} || path == QStringList{"player.js"}) {
            send(response, 200, resource(path.first()), "text/javascript; charset=utf-8");
        } else if (path == QStringList{"style.css"}) {
            send(response, 200,
                 ":root { --accent: " + m_theme.accent().toLatin1() + "; --accent-text: "
                     + m_theme.accentForeground().toLatin1() + "; --radius: "
                     + QByteArray::number(m_theme.radius()) + "px; }\n" + resource("style.css"),
                 "text/css; charset=utf-8");
        } else {
            refuse(response, 404, "unknown");
        }
        return;
    }

    const QByteArray token = authorised(request);
    if (token.isEmpty()) {
        refuse(response, 401, "only omareader's own player may ask");
        return;
    }
    if (path.size() == 1) {
        if (method == "POST")
            postSession(request, token, response);
        else
            refuse(response, 405, "method");
        return;
    }
    // Another player's reading looks the same as one that isn't there.
    const auto found = m_sessions.constFind(path.at(1));
    if (found == m_sessions.constEnd() || !Secrets::sameBytes((*found)->token, token)) {
        refuse(response, 404, "no such session");
        return;
    }
    (*found)->touched.start();
    if (path.size() == 2 && method == "GET") {
        send(response, 200, json({{"session", path.at(1)}}));
    } else if (path.size() == 2 && method == "DELETE") {
        endSession(path.at(1));
        send(response, 200, json({{"ended", path.at(1)}}));
    } else if (path.size() == 4 && path.at(2) == "sentences" && method == "GET") {
        bool ok = false;
        const int sentence = path.at(3).toInt(&ok);
        if (ok)
            getSentence(path.at(1), sentence, response);
        else
            refuse(response, 404, "no such sentence");
    } else {
        refuse(response, 404, "unknown");
    }
}

void WebReader::postSession(const HttpRequest &request, const QByteArray &token, const Response &response) {
    const QJsonObject body = QJsonDocument::fromJson(request.body).object();
    const QJsonArray paragraphs = body.value("paragraphs").toArray();
    auto book = std::make_shared<Book>();
    book->format = "html";
    book->title = body.value("title").toString().simplified().left(MaxTitle);
    book->language = Language::fromTag(body.value("language").toString().left(40));
    Chapter chapter;
    qsizetype characters = 0;
    for (const QJsonValue &value : paragraphs) {
        // The text stays exactly as it came: the player and the page find
        // the words in their own copies by where they are in it.
        Paragraph paragraph;
        paragraph.text = value.toObject().value("text").toString();
        paragraph.level = qBound(0, value.toObject().value("level").toInt(), 6);
        characters += paragraph.text.size();
        if (characters > MaxCharacters)
            break;
        chapter.paragraphs.append(paragraph);
    }
    if (paragraphs.size() > MaxParagraphs || characters > MaxCharacters) {
        refuse(response, 413, tr("The text is too long to read in one go. Select part of it."));
        return;
    }
    book->chapters = {chapter};
    book->segment();
    if (book->wordCount() == 0) {
        refuse(response, 400, tr("There are no words to read in this text."));
        return;
    }
    Language::identify(*book);

    // A player reads one text at a time.
    for (const QString &id : m_sessions.keys())
        if (Secrets::sameBytes(m_sessions.value(id)->token, token))
            endSession(id);
    if (m_sessions.size() >= MaxSessions) {
        refuse(response, 429, tr("Too many pages are being read at once. Close another one first."));
        return;
    }

    // The reader's voice as they set it, or, when it doesn't read the page's
    // language, one of the same engine that does.
    VoiceSettings voice = VoiceSettings::loadSelected();
    const VoiceSuggestion suggestion = VoiceSuggestion::forBook(book->language, voice, {voice.engine});
    if (suggestion.kind == VoiceSuggestion::OtherVoice && !suggestion.voice.isEmpty())
        voice.voice = suggestion.voice;
    else if (suggestion.kind == VoiceSuggestion::SetLanguage && !suggestion.language.isEmpty())
        voice.language = suggestion.language;
    auto session = std::make_shared<Session>();
    session->options = Synthesis::optionsFor(voice);
    if (voice.engine == Engine::Kokoro && !m_kokoBinary.isEmpty())
        session->options.kokoro = KokoroSetup::find(m_kokoBinary, m_modelDirectory);
    // Kokoros would download a missing model by itself, so it is never
    // started without one.
    const QString problem = Synthesizer::problem(session->options);
    if (!problem.isEmpty()) {
        refuse(response, 409, problem);
        return;
    }
    session->token = token;
    session->book = book;
    session->touched.start();
    // The voice itself, without the audio cache around it, so nothing heard
    // on a page is kept on disk.
    session->synth = Synthesizer::forVoice(voice);
    const QString id = QString::fromLatin1(Secrets::randomBytes(16).toHex());
    connect(session->synth.get(), &Synthesizer::sentenceReady, this,
            [this, id](int sentence, const SpokenSentence &spoken) {
                const auto s = m_sessions.value(id);
                if (!s || sentence < 0 || sentence >= s->book->sentenceCount())
                    return;
                QJsonArray words;
                const auto timings =
                    Pronounce::timings(Pronounce::utterance(*s->book, sentence, s->options.lexicon),
                                       s->book->sentenceWords(sentence), spoken.words, spoken.audio.seconds());
                for (const WordTiming &t : timings)
                    words.append(QJsonArray{t.start, t.end});
                deliver(id, sentence,
                        json({{"rate", spoken.audio.sampleRate},
                              {"audio", QString::fromLatin1(pcm16(spoken.audio).toBase64())},
                              {"words", words},
                              {"pause", Synthesis::pauseAfter(*s->book, sentence, s->options.voice)}}));
            });
    connect(session->synth.get(), &Synthesizer::sentenceFailed, this,
            [this, id](int sentence) { deliver(id, sentence, json({{"skipped", true}})); });
    connect(session->synth.get(), &Synthesizer::finished, this,
            [this, id](bool ok, const QString &error) { finishRun(id, ok, error); });
    m_sessions.insert(id, session);
    m_sweep.start();

    // Where the sentences and their words are: [paragraph, start, end,
    // [[start, length], ...]], none for a sentence that isn't read aloud.
    QJsonArray sentences;
    for (const Sentence &s : book->sentences) {
        QJsonArray words;
        for (const WordSpan &w : s.words)
            words.append(QJsonArray{w.start, w.length});
        sentences.append(QJsonArray{s.paragraph, s.start, s.end, words});
    }
    QString name = voice.voice;
    for (const EngineVoice &v : EngineCatalog::voices(voice.engine))
        if (v.id == voice.voice)
            name = v.name;
    send(response, 201, json({{"session", id}, {"voice", name}, {"sentences", sentences}}));
}

void WebReader::getSentence(const QString &id, int sentence, const Response &response) {
    const auto session = m_sessions.value(id);
    if (sentence < 0 || sentence >= session->book->sentenceCount()) {
        refuse(response, 404, "no such sentence");
        return;
    }
    if (!session->book->sentences.at(sentence).speakable()) {
        send(response, 200, json({{"skipped", true}}));
        return;
    }
    session->asked = sentence;
    // Only the audio around what is being heard stays in memory.
    session->ready.removeIf([sentence](const std::pair<const int &, QByteArray &> &entry) {
        return entry.first < sentence - KeepBehind || entry.first > sentence + HoldAhead + ReleaseAhead;
    });
    if (session->ready.contains(sentence)) {
        send(response, 200, session->ready.value(sentence));
        updateHold(*session);
        return;
    }
    Waiter waiter{sentence, response, {}};
    waiter.since.start();
    session->waiters.append(waiter);
    if (!session->running || sentence < session->next || sentence > session->next + Reach)
        startRun(id, sentence);
    else
        updateHold(*session);
}

void WebReader::startRun(const QString &id, int from) {
    const auto session = m_sessions.value(id);
    session->running = true;
    session->next = from;
    session->runEnd = int(qMin<qsizetype>(session->book->sentenceCount(), from + RunLength));
    QList<int> sentences;
    for (int i = from; i < session->runEnd; ++i)
        if (session->book->sentences.at(i).speakable())
            sentences.append(i);
    session->synth->start(session->options, Synthesis::lines(*session->book, sentences, session->options));
}

void WebReader::deliver(const QString &id, int sentence, const QByteArray &answer) {
    const auto session = m_sessions.value(id);
    if (!session)
        return;
    session->ready.insert(sentence, answer);
    session->next = qMax(session->next, sentence + 1);
    for (qsizetype i = session->waiters.size() - 1; i >= 0; --i)
        if (session->waiters.at(i).sentence == sentence)
            send(session->waiters.takeAt(i).response, 200, answer);
    updateHold(*session);
}

void WebReader::finishRun(const QString &id, bool ok, const QString &error) {
    const auto session = m_sessions.value(id);
    if (!session)
        return;
    if (!ok) {
        session->running = false;
        for (const Waiter &waiter : std::as_const(session->waiters))
            refuse(waiter.response, 500, error);
        session->waiters.clear();
        return;
    }
    // What the voice never reported on is passed over rather than waited for.
    for (int i = session->next; i < session->runEnd; ++i)
        if (session->book->sentences.at(i).speakable())
            deliver(id, i, json({{"skipped", true}}));
    if (session->runEnd < session->book->sentenceCount())
        startRun(id, session->runEnd);
    else
        session->running = false;
}

void WebReader::updateHold(Session &session) {
    const int ahead = session.next - 1 - session.asked;
    if (!session.synth->isHeld() && ahead >= HoldAhead)
        session.synth->setHeld(true);
    else if (session.synth->isHeld() && ahead < ReleaseAhead)
        session.synth->setHeld(false);
}

void WebReader::endSession(const QString &id) {
    const auto session = m_sessions.take(id);
    if (!session)
        return;
    session->synth->disconnect(this);
    session->synth->stop();
    for (const Waiter &waiter : std::as_const(session->waiters))
        refuse(waiter.response, 404, "ended");
    if (m_sessions.isEmpty())
        m_sweep.stop();
}

void WebReader::sweep() {
    for (const QString &id : m_sessions.keys()) {
        const auto session = m_sessions.value(id);
        for (qsizetype i = session->waiters.size() - 1; i >= 0; --i) {
            const Waiter &waiter = session->waiters.at(i);
            // The voice can take long to start; the player asks again.
            if (!waiter.response->alive())
                session->waiters.removeAt(i);
            else if (waiter.since.elapsed() > WaitMs)
                send(session->waiters.takeAt(i).response, 202, json({{"waiting", true}}));
        }
        // A player says it is still there now and then, even when paused, so
        // one that went quiet was closed.
        if (session->waiters.isEmpty() && session->touched.elapsed() > m_sessionTimeout)
            endSession(id);
    }
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_webreader.cpp"

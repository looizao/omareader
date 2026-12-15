#include "preprocessserver.h"

#include "annotations.h"
#include "bookloader.h"
#include "kokoro.h"
#include "pronunciation.h"
#include "voicesettings.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryFile>
#include <QtConcurrent>

namespace {

constexpr int Protocol = 1;
constexpr qint64 MaxBook = 512ll * 1024 * 1024;
constexpr int PairingMinutes = 5;
constexpr int PairingAttempts = 5;
constexpr int LongPollSeconds = 10;

QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
QByteArray error(const QString &what) { return json({{"error", what}}); }

bool plainName(const QString &text, int max = 128) {
    static const QRegularExpression plain("^[0-9A-Za-z_-]+$");
    return !text.isEmpty() && text.size() <= max && plain.match(text).hasMatch();
}

QByteArray randomBytes(int count) {
    QByteArray out(count, '\0');
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(out.data()), count / 4);
    return out;
}

// Twelve characters people can read out without mistaking one for another.
QString pairingCode() {
    static const char alphabet[] = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
    QString code;
    for (int i = 0; i < 12; ++i)
        code.append(QChar(alphabet[QRandomGenerator::system()->bounded(int(sizeof alphabet) - 1)]));
    return code.left(4) + "-" + code.mid(4, 4) + "-" + code.mid(8);
}

QString normalisedCode(const QString &code) { return code.toUpper().remove('-').remove(' '); }

QByteArray hashOf(const QByteArray &token) { return QCryptographicHash::hash(token, QCryptographicHash::Sha256); }

// Compares without stopping at the first difference, so how long it takes
// says nothing about how much of a token was right.
bool sameBytes(const QByteArray &a, const QByteArray &b) {
    if (a.size() != b.size())
        return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    return diff == 0;
}

void writePrivate(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return;
    file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    file.write(data);
    file.commit();
}

}

QString PreprocessServer::defaultDirectory() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/server";
}

QString PreprocessServer::runtimeFile(const QString &directory) {
    return (directory.isEmpty() ? defaultDirectory() : directory) + "/runtime.json";
}

QString PreprocessServer::unit(const QString &binary, bool lan, quint16 port) {
    QString exec = "\"" + binary + "\" serve --port " + QString::number(port);
    if (lan)
        exec += " --lan";
    return QStringLiteral("[Unit]\n"
                          "Description=omareader pre-processing server\n"
                          "After=network-online.target\n\n"
                          "[Service]\n"
                          "ExecStart=%1\n"
                          "Restart=on-failure\n"
                          "# Reading books aloud ahead of time yields to anything else.\n"
                          "Nice=10\n\n"
                          "[Install]\n"
                          "WantedBy=default.target\n")
        .arg(exec);
}

PreprocessServer::PreprocessServer(const QString &directory, QObject *parent)
    : QObject(parent), m_directory(directory.isEmpty() ? defaultDirectory() : directory),
      m_cache(m_directory + "/audio") {
    QDir().mkpath(m_directory);
    loadState();
    m_waiterClock.setInterval(500);
    connect(&m_waiterClock, &QTimer::timeout, this, &PreprocessServer::expireWaiters);
    m_waiterClock.start();
    m_saveClock.setSingleShot(true);
    m_saveClock.setInterval(2000);
    connect(&m_saveClock, &QTimer::timeout, this, [this] {
        for (const Job &job : std::as_const(m_jobs))
            saveJob(job);
    });
    connect(&m_loading, &QFutureWatcher<BookPtr>::finished, this, [this] {
        const BookPtr book = m_loading.result();
        if (!m_jobs.contains(m_runningJob))
            return;
        Job &job = m_jobs[m_runningJob];
        EngineState &engine = job.engines[m_runningEngine];
        if (!book) {
            engine.state = "failed";
            engine.error = "The book couldn't be opened.";
            changed(job, true);
            m_runningJob.clear();
            schedule();
            return;
        }
        m_book = book;
        runEngine(m_runningJob, m_runningEngine);
    });
}

PreprocessServer::~PreprocessServer() {
    if (m_synth)
        m_synth->stop();
    m_loading.waitForFinished();
    for (const Job &job : std::as_const(m_jobs))
        saveJob(job);
}

void PreprocessServer::setOverrides(const QString &kokoBinary, const QString &modelDirectory) {
    m_kokoBinary = kokoBinary;
    m_modelDirectory = modelDirectory;
}

void PreprocessServer::loadState() {
    QFile file(m_directory + "/server.json");
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
        m_id = o.value("id").toString();
        for (const QJsonValue &v : o.value("devices").toArray()) {
            const QJsonObject d = v.toObject();
            m_devices.append({d.value("name").toString(), QByteArray::fromBase64(d.value("token").toString().toLatin1()),
                              QDateTime::fromString(d.value("created").toString(), Qt::ISODate),
                              QDateTime::fromString(d.value("seen").toString(), Qt::ISODate)});
        }
    }
    if (m_id.isEmpty()) {
        m_id = QString::fromLatin1(randomBytes(12).toHex());
        saveState();
    }
    QDirIterator it(m_directory + "/jobs", {"*.json"}, QDir::Files);
    QList<Job> jobs;
    while (it.hasNext()) {
        QFile f(it.next());
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        Job job;
        job.id = o.value("id").toString();
        job.book = o.value("book").toString();
        job.format = o.value("format").toString();
        job.from = o.value("from").toInt();
        job.lexicon = QByteArray::fromBase64(o.value("lexicon").toString().toLatin1());
        job.created = QDateTime::fromString(o.value("created").toString(), Qt::ISODate);
        for (const QJsonValue &v : o.value("engines").toArray()) {
            const QJsonObject e = v.toObject();
            EngineState state;
            state.engine = e.value("engine").toString();
            state.voice = e.value("voice").toString();
            state.voiceKey = e.value("voiceKey").toString();
            state.state = e.value("state").toString();
            state.error = e.value("error").toString();
            state.done = e.value("done").toInt();
            state.total = e.value("total").toInt();
            // Work cut off by a restart picks up where it stopped.
            if (state.state == "running")
                state.state = "queued";
            job.engines.append(state);
        }
        if (plainName(job.id) && plainName(job.book))
            jobs.append(job);
    }
    std::sort(jobs.begin(), jobs.end(), [](const Job &a, const Job &b) { return a.created < b.created; });
    for (const Job &job : std::as_const(jobs)) {
        m_jobs.insert(job.id, job);
        m_order.append(job.id);
    }
}

bool PreprocessServer::saveState() const {
    QJsonArray devices;
    for (const Device &d : m_devices)
        devices.append(QJsonObject{{"name", d.name},
                                   {"token", QString::fromLatin1(d.tokenHash.toBase64())},
                                   {"created", d.created.toString(Qt::ISODate)},
                                   {"seen", d.seen.toString(Qt::ISODate)}});
    writePrivate(m_directory + "/server.json", json({{"id", m_id}, {"devices", devices}}));
    return true;
}

bool PreprocessServer::saveJob(const Job &job) const {
    QJsonArray engines;
    for (const EngineState &e : job.engines)
        engines.append(QJsonObject{{"engine", e.engine}, {"voice", e.voice}, {"voiceKey", e.voiceKey},
                                   {"state", e.state},   {"error", e.error}, {"done", e.done}, {"total", e.total}});
    writePrivate(m_directory + "/jobs/" + job.id + ".json",
                 json({{"id", job.id},
                       {"book", job.book},
                       {"format", job.format},
                       {"from", job.from},
                       {"lexicon", QString::fromLatin1(job.lexicon.toBase64())},
                       {"created", job.created.toString(Qt::ISODate)},
                       {"engines", engines}}));
    return true;
}

bool PreprocessServer::start(quint16 port, bool lan, QString *errorText) {
    m_http = std::make_unique<HttpServer>(
        [this](const HttpRequest &request, const std::shared_ptr<HttpResponder> &response) { handle(request, response); });
    m_http->setMaxBody(MaxBook);
    if (!m_http->listen(lan ? QHostAddress::Any : QHostAddress::LocalHost, port, lan, errorText))
        return false;
    m_admin = QString::fromLatin1(randomBytes(24).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    writePrivate(runtimeFile(m_directory), json({{"port", int(m_http->port())}, {"admin", m_admin}}));
    schedule();
    return true;
}

quint16 PreprocessServer::port() const { return m_http ? m_http->port() : 0; }

QString PreprocessServer::newPairingCode() {
    m_pairingCode = pairingCode();
    m_pairingExpires = QDateTime::currentDateTimeUtc().addSecs(PairingMinutes * 60);
    m_pairingFailures = 0;
    return m_pairingCode;
}

QJsonArray PreprocessServer::devices() const {
    QJsonArray out;
    for (const Device &d : m_devices)
        out.append(QJsonObject{{"name", d.name}, {"created", d.created.toString(Qt::ISODate)},
                               {"seen", d.seen.toString(Qt::ISODate)}});
    return out;
}

bool PreprocessServer::revoke(const QString &device) {
    const qsizetype before = m_devices.size();
    m_devices.removeIf([&](const Device &d) { return d.name == device; });
    if (m_devices.size() == before)
        return false;
    saveState();
    return true;
}

bool PreprocessServer::authorised(const HttpRequest &request, QString *device) {
    const QByteArray header = request.header("authorization");
    if (!header.startsWith("Bearer "))
        return false;
    const QByteArray hash = hashOf(header.mid(7).trimmed());
    for (Device &d : m_devices)
        if (sameBytes(d.tokenHash, hash)) {
            if (device)
                *device = d.name;
            // When it was last seen, to the hour, so listing devices says
            // which are still in use without a write on every request.
            const QDateTime now = QDateTime::currentDateTimeUtc();
            if (!d.seen.isValid() || d.seen.secsTo(now) > 3600) {
                d.seen = now;
                saveState();
            }
            return true;
        }
    return false;
}

bool PreprocessServer::adminAllowed(const HttpRequest &request) const {
    const QByteArray header = request.header("authorization");
    return request.peer.isLoopback() && !m_admin.isEmpty() && header.startsWith("Bearer ")
           && sameBytes(header.mid(7).trimmed(), m_admin.toLatin1());
}

void PreprocessServer::handle(const HttpRequest &request, const std::shared_ptr<HttpResponder> &response) {
    const QStringList &path = request.path;
    const QByteArray &method = request.method;

    if (path == QStringList{".well-known", "omareader"} && method == "GET") {
        QJsonArray engines;
        for (const QString &engine : Engine::all()) {
            SynthesisOptions options = Synthesis::optionsFor(VoiceSettings::recommended(engine));
            if (engine == Engine::Kokoro && !m_kokoBinary.isEmpty())
                options.kokoro = KokoroSetup::find(m_kokoBinary, m_modelDirectory);
            const QString problem = Synthesizer::problem(options);
            engines.append(QJsonObject{{"engine", engine}, {"ready", problem.isEmpty()}});
        }
        response->send(200, json({{"server", m_id},
                                  {"name", QSysInfo::machineHostName()},
                                  {"protocol", Protocol},
                                  {"version", QCoreApplication::applicationVersion()},
                                  {"engines", engines}}));
        return;
    }

    if (path == QStringList{"pair"} && method == "POST") {
        const QJsonObject body = QJsonDocument::fromJson(request.body).object();
        const QString code = normalisedCode(body.value("code").toString());
        QString name = body.value("device").toString().simplified().left(64);
        if (name.isEmpty())
            name = "computer";
        if (m_pairingCode.isEmpty() || QDateTime::currentDateTimeUtc() > m_pairingExpires) {
            response->send(403, error("no pairing code is waiting; run omareader pair on the server"));
            return;
        }
        if (!sameBytes(code.toLatin1(), normalisedCode(m_pairingCode).toLatin1())) {
            // A few wrong guesses use the code up.
            if (++m_pairingFailures >= PairingAttempts)
                m_pairingCode.clear();
            response->send(403, error("wrong code"));
            return;
        }
        m_pairingCode.clear();
        // A name already paired gets a number, so each device can be revoked.
        QString unique = name;
        for (int n = 2; std::any_of(m_devices.cbegin(), m_devices.cend(), [&](const Device &d) { return d.name == unique; }); ++n)
            unique = name + " " + QString::number(n);
        const QByteArray token = randomBytes(32).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        const QDateTime now = QDateTime::currentDateTimeUtc();
        m_devices.append({unique, hashOf(token), now, now});
        saveState();
        response->send(200, json({{"token", QString::fromLatin1(token)}, {"server", m_id}, {"device", unique}}));
        return;
    }

    if (!path.isEmpty() && path.first() == "admin") {
        if (!adminAllowed(request)) {
            response->send(403, error("forbidden"));
            return;
        }
        if (path.value(1) == "pairing" && method == "POST") {
            const QString code = newPairingCode();
            response->send(200, json({{"code", code}, {"minutes", PairingMinutes}, {"port", int(port())}}));
        } else if (path.value(1) == "devices" && method == "GET") {
            response->send(200, json({{"devices", devices()}}));
        } else if (path.value(1) == "revoke" && method == "POST") {
            const QString device = QJsonDocument::fromJson(request.body).object().value("device").toString();
            response->send(revoke(device) ? 200 : 404, json({{"revoked", device}}));
        } else {
            response->send(404, error("unknown"));
        }
        return;
    }

    if (!authorised(request)) {
        response->send(401, error("pair this computer first"));
        return;
    }

    if (path.value(0) == "books" && path.size() == 2 && plainName(path.at(1))) {
        if (method == "PUT")
            putBook(request, response);
        else if (method == "GET") {
            bool present = false;
            QDirIterator it(m_directory + "/books", {path.at(1) + ".*"}, QDir::Files);
            present = it.hasNext();
            response->send(200, json({{"present", present}}));
        } else
            response->send(405, error("method"));
        return;
    }
    if (path == QStringList{"jobs"} && method == "POST") {
        postJob(request, response);
        return;
    }
    if (path.value(0) == "jobs" && path.size() == 2) {
        if (method == "GET")
            getJob(path.at(1), request.query.queryItemValue("after").toInt(), response);
        else if (method == "DELETE") {
            const QString id = path.at(1);
            if (m_runningJob == id && m_synth) {
                m_synth->stop();
                m_runningJob.clear();
                m_queue.clear();
            }
            m_jobs.remove(id);
            m_order.removeAll(id);
            QFile::remove(m_directory + "/jobs/" + id + ".json");
            response->send(200, json({{"deleted", id}}));
            schedule();
        } else
            response->send(405, error("method"));
        return;
    }
    if (path == QStringList{"speak"} && method == "POST") {
        postSpeak(request, response);
        return;
    }
    if (path.value(0) == "speak" && path.size() == 2 && plainName(path.at(1), 64)) {
        if (method == "GET")
            getSpeak(path.at(1), request.query.queryItemValue("after").toInt(), response);
        else if (method == "DELETE") {
            endSpeak(path.at(1));
            response->send(200, json({{"ended", path.at(1)}}));
        } else
            response->send(405, error("method"));
        return;
    }
    if (path.value(0) == "audio" && path.size() == 3 && method == "GET" && plainName(path.at(1)) && plainName(path.at(2))) {
        const qint64 from = request.query.queryItemValue("from").toLongLong();
        const QString pack = m_cache.packPath(path.at(1), path.at(2));
        if (!QFileInfo::exists(pack)) {
            response->send(200, QByteArray(), "application/octet-stream");
            return;
        }
        response->sendFile(pack, qMax<qint64>(0, from), "application/octet-stream");
        return;
    }
    response->send(404, error("unknown"));
}

QString PreprocessServer::bookPath(const QString &fingerprint, const QString &format) const {
    return m_directory + "/books/" + fingerprint + "." + format;
}

void PreprocessServer::putBook(const HttpRequest &request, const std::shared_ptr<HttpResponder> &response) {
    const QString fingerprint = request.path.at(1);
    const QString format = request.query.queryItemValue("format").toLower();
    // Pasted text and web pages are kept as JSON, which the loader reads
    // only when it is marked as omareader's own.
    const QStringList formats = BookLoader::nativeExtensions() + BookLoader::convertedExtensions() + QStringList{"json"};
    if (!formats.contains(format) || !plainName(format, 8)) {
        response->send(400, error("format"));
        return;
    }
    // The book is what the reader says it is, or it is refused.
    const QString sum = QString::fromLatin1(
        QCryptographicHash::hash(request.body, QCryptographicHash::Sha256).toHex().left(32));
    if (sum != fingerprint) {
        response->send(400, error("the book doesn't match its fingerprint"));
        return;
    }
    QDir().mkpath(m_directory + "/books");
    QSaveFile file(bookPath(fingerprint, format));
    if (!file.open(QIODevice::WriteOnly) || file.write(request.body) != request.body.size() || !file.commit()) {
        response->send(500, error("the book couldn't be saved"));
        return;
    }
    response->send(201, json({{"book", fingerprint}}));
}

void PreprocessServer::postJob(const HttpRequest &request, const std::shared_ptr<HttpResponder> &response) {
    const QJsonObject body = QJsonDocument::fromJson(request.body).object();
    const QString id = body.value("id").toString();
    if (!plainName(id, 64)) {
        response->send(400, error("id"));
        return;
    }
    // Asking twice, as after a dropped connection, gets the same job back.
    if (m_jobs.contains(id)) {
        response->send(200, json(jobJson(m_jobs.value(id))));
        return;
    }
    Job job;
    job.id = id;
    job.book = body.value("book").toString();
    job.format = body.value("format").toString().toLower();
    job.from = qMax(0, body.value("from").toInt());
    job.lexicon = body.value("lexicon").toString().toUtf8();
    job.created = QDateTime::currentDateTimeUtc();
    if (!plainName(job.book) || !QFileInfo::exists(bookPath(job.book, job.format))) {
        response->send(409, error("send the book first"));
        return;
    }
    // A book already on its way is not read twice: a reader that asks
    // again gets the job that is making it, and follows that.
    for (const QString &other : std::as_const(m_order)) {
        const Job &existing = m_jobs.value(other);
        if (existing.book != job.book)
            continue;
        for (const EngineState &e : existing.engines)
            if (e.state == "queued" || e.state == "running") {
                response->send(200, json(jobJson(existing)));
                return;
            }
    }
    QStringList engines;
    for (const QJsonValue &v : body.value("engines").toArray())
        if (Engine::all().contains(v.toString()) && !engines.contains(v.toString()))
            engines.append(v.toString());
    if (engines.isEmpty())
        engines = Engine::all();
    // Kokoro first: it is the quicker, so the book is ready to hear sooner.
    std::stable_sort(engines.begin(), engines.end(), [](const QString &a, const QString &) { return a == Engine::Kokoro; });
    for (const QString &engine : std::as_const(engines)) {
        EngineState state;
        state.engine = engine;
        job.engines.append(state);
    }
    m_jobs.insert(id, job);
    m_order.append(id);
    saveJob(job);
    response->send(201, json(jobJson(job)));
    schedule();
}

QJsonObject PreprocessServer::jobJson(const Job &job) const {
    QJsonArray engines;
    for (const EngineState &e : job.engines)
        engines.append(QJsonObject{{"engine", e.engine}, {"voice", e.voice}, {"voiceKey", e.voiceKey},
                                   {"state", e.state},   {"error", e.error}, {"done", e.done}, {"total", e.total}});
    return {{"id", job.id}, {"book", job.book}, {"seq", job.seq}, {"engines", engines}};
}

void PreprocessServer::getJob(const QString &id, int after, const std::shared_ptr<HttpResponder> &response) {
    if (!m_jobs.contains(id)) {
        response->send(404, error("no such job"));
        return;
    }
    const Job &job = m_jobs.value(id);
    if (job.seq > after) {
        response->send(200, json(jobJson(job)));
        return;
    }
    // Nothing new yet: the answer waits for news, or ten seconds.
    m_waiters[id].append({after, response, QDateTime::currentDateTimeUtc().addSecs(LongPollSeconds)});
}

void PreprocessServer::changed(Job &job, bool now) {
    ++job.seq;
    if (now) {
        saveJob(job);
        answerWaiters(job.id);
    } else if (!m_saveClock.isActive()) {
        m_saveClock.start();
    }
    emit jobChanged(job.id);
}

void PreprocessServer::answerWaiters(const QString &id) {
    if (!m_waiters.contains(id))
        return;
    const Job job = m_jobs.value(id);
    QList<Waiter> &list = m_waiters[id];
    for (qsizetype i = list.size() - 1; i >= 0; --i)
        if (!m_jobs.contains(id) || job.seq > list.at(i).after) {
            list.at(i).responder->send(200, json(jobJson(job)));
            list.removeAt(i);
        }
    if (list.isEmpty())
        m_waiters.remove(id);
}

void PreprocessServer::expireWaiters() {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    // Streams nobody asked after for a minute were abandoned.
    for (const QString &id : m_speaking.keys()) {
        answerSpeak(id, false);
        if (m_speaking.contains(id) && m_speaking.value(id)->touched.secsTo(now) > 60)
            endSpeak(id);
    }
    const QStringList ids = m_waiters.keys();
    for (const QString &id : ids) {
        answerWaiters(id);
        if (!m_waiters.contains(id))
            continue;
        QList<Waiter> &list = m_waiters[id];
        for (qsizetype i = list.size() - 1; i >= 0; --i)
            if (!list.at(i).responder->alive() || list.at(i).deadline <= now) {
                list.at(i).responder->send(200, json(jobJson(m_jobs.value(id))));
                list.removeAt(i);
            }
        if (list.isEmpty())
            m_waiters.remove(id);
    }
}

void PreprocessServer::schedule() {
    if (!m_runningJob.isEmpty() || !m_http)
        return;
    // Kokoro for every book first, then Qwen3-TTS, oldest job first.
    for (const bool kokoro : {true, false})
        for (const QString &id : std::as_const(m_order)) {
            const Job &job = m_jobs.value(id);
            for (int i = 0; i < job.engines.size(); ++i) {
                const EngineState &e = job.engines.at(i);
                if ((e.engine == Engine::Kokoro) != kokoro || e.state != "queued")
                    continue;
                m_runningJob = id;
                m_runningEngine = i;
                m_book.reset();
                const QString path = bookPath(job.book, job.format);
                m_loading.setFuture(QtConcurrent::run([path] {
                    QString ignored;
                    return BookPtr(BookLoader::load(path, &ignored));
                }));
                return;
            }
        }
}

void PreprocessServer::runEngine(const QString &jobId, int engineIndex) {
    Job &job = m_jobs[jobId];
    EngineState &engine = job.engines[engineIndex];

    // The engine's default voice, or its first voice that reads the book's
    // language when the default doesn't.
    VoiceSettings voice = VoiceSettings::recommended(engine.engine);
    const VoiceSuggestion suggestion = VoiceSuggestion::forBook(m_book->language, voice, {engine.engine});
    if (suggestion.kind == VoiceSuggestion::OtherVoice && !suggestion.voice.isEmpty())
        voice.voice = suggestion.voice;
    else if (suggestion.kind == VoiceSuggestion::SetLanguage && !suggestion.language.isEmpty())
        voice.language = suggestion.language;
    m_options = Synthesis::optionsFor(voice);
    if (engine.engine == Engine::Kokoro && !m_kokoBinary.isEmpty())
        m_options.kokoro = KokoroSetup::find(m_kokoBinary, m_modelDirectory);
    const QString problem = Synthesizer::problem(m_options);
    if (!problem.isEmpty()) {
        engine.state = "unavailable";
        engine.error = problem;
        changed(job, true);
        m_runningJob.clear();
        schedule();
        return;
    }
    // The reader's own pronunciations, so the lines match what the app asks
    // the voice for and the audio is found there.
    if (!job.lexicon.isEmpty()) {
        QTemporaryFile file;
        if (file.open()) {
            file.write(job.lexicon);
            file.close();
            m_options.lexicon = Lexicon::load(file.fileName());
        }
    }
    engine.voice = voice.voice;
    engine.voiceKey = AudioCache::voiceKey(voice, m_options.kokoroLanguage);

    // From where the reader is to the end, then the start.
    QList<int> sentences;
    const int count = m_book->sentenceCount();
    const int from = qBound(0, job.from, qMax(0, count - 1));
    for (int i = 0; i < count; ++i) {
        const int s = (from + i) % qMax(1, count);
        if (m_book->sentences.at(s).speakable())
            sentences.append(s);
    }
    const QList<Synthesizer::Line> lines = Synthesis::lines(*m_book, sentences, m_options);
    m_queue.clear();
    engine.done = 0;
    engine.total = int(lines.size());
    for (const Synthesizer::Line &line : lines) {
        if (m_cache.contains(job.book, engine.voiceKey, AudioCache::lineKey(line)))
            ++engine.done;
        else
            m_queue.append(line);
    }
    engine.state = "running";
    engine.error.clear();
    changed(job, true);

    m_synth = std::make_unique<CachedSynthesizer>(Synthesizer::forVoice(voice), &m_cache);
    m_synth->setBook(job.book);
    connect(m_synth.get(), &Synthesizer::sentenceReady, this, [this, jobId, engineIndex] {
        if (!m_jobs.contains(jobId))
            return;
        Job &j = m_jobs[jobId];
        ++j.engines[engineIndex].done;
        changed(j);
    });
    connect(m_synth.get(), &Synthesizer::sentenceFailed, this, [this, jobId, engineIndex] {
        if (!m_jobs.contains(jobId))
            return;
        // A sentence the voice can't say is passed over; the app reads it
        // with its own voice.
        Job &j = m_jobs[jobId];
        ++j.engines[engineIndex].done;
        changed(j);
    });
    connect(m_synth.get(), &Synthesizer::finished, this, [this, jobId, engineIndex](bool ok, const QString &message) {
        if (!m_jobs.contains(jobId) || m_runningJob != jobId)
            return;
        if (!ok) {
            Job &j = m_jobs[jobId];
            j.engines[engineIndex].state = "failed";
            j.engines[engineIndex].error = message;
            changed(j, true);
            m_queue.clear();
            m_runningJob.clear();
            QTimer::singleShot(0, this, &PreprocessServer::schedule);
            return;
        }
        QTimer::singleShot(0, this, &PreprocessServer::startRun);
    });
    startRun();
}

void PreprocessServer::startRun() {
    if (m_runningJob.isEmpty() || !m_jobs.contains(m_runningJob))
        return;
    Job &job = m_jobs[m_runningJob];
    if (m_queue.isEmpty()) {
        EngineState &engine = job.engines[m_runningEngine];
        engine.state = "done";
        engine.done = engine.total;
        changed(job, true);
        m_runningJob.clear();
        m_synth.reset();
        schedule();
        return;
    }
    const QList<Synthesizer::Line> run = m_queue.mid(0, m_runLength);
    m_queue.remove(0, run.size());
    m_synth->start(m_options, run);
    holdJobs();
}

void PreprocessServer::postSpeak(const HttpRequest &request, const std::shared_ptr<HttpResponder> &response) {
    const QJsonObject body = QJsonDocument::fromJson(request.body).object();
    const QJsonObject voiceMap = body.value("voice").toObject();
    const QString engine = voiceMap.value("engine").toString();
    if (!Engine::isKnown(engine)) {
        response->send(400, error("engine"));
        return;
    }
    // The laptop's voice, as it set it; the volume is its own to apply.
    VoiceSettings voice = VoiceSettings::recommended(engine);
    voice.voice = voiceMap.value("voice").toString(voice.voice);
    voice.language = voiceMap.value("language").toString(voice.language);
    voice.speed = VoiceSettings::clampSpeed(voiceMap.value("speed").toDouble(1.0));
    voice.dialogueVoice = voiceMap.value("dialogueVoice").toString();
    const QJsonObject tuning = voiceMap.value("tuning").toObject();
    for (auto it = tuning.constBegin(); it != tuning.constEnd(); ++it)
        voice.set(it.key(), it.value().toVariant());
    voice.set("volume", 100);
    SynthesisOptions options = Synthesis::optionsFor(voice);
    if (engine == Engine::Kokoro && !m_kokoBinary.isEmpty())
        options.kokoro = KokoroSetup::find(m_kokoBinary, m_modelDirectory);
    options.kokoroLanguage = body.value("kokoroLanguage").toString();
    const QString problem = Synthesizer::problem(options);
    if (!problem.isEmpty()) {
        response->send(409, error(problem));
        return;
    }
    QList<Synthesizer::Line> lines;
    for (const QJsonValue &v : body.value("lines").toArray()) {
        const QJsonObject o = v.toObject();
        Synthesizer::Line line{o.value("id").toInt(), o.value("text").toString()};
        for (const QJsonValue &p : o.value("pieces").toArray())
            line.pieces.append({p.toObject().value("text").toString(), p.toObject().value("dialogue").toBool()});
        if (!line.text.isEmpty())
            lines.append(line);
    }
    if (lines.isEmpty() || lines.size() > 500) {
        response->send(400, error("lines"));
        return;
    }
    const QString book = plainName(body.value("book").toString()) ? body.value("book").toString() : QString("live");
    const QString id = QString::fromLatin1(randomBytes(12).toHex());
    auto speaking = std::make_shared<Speaking>();
    speaking->touched = QDateTime::currentDateTimeUtc();
    for (const Synthesizer::Line &line : std::as_const(lines))
        speaking->keys.insert(line.id, AudioCache::lineKey(line));
    speaking->synth = std::make_unique<CachedSynthesizer>(Synthesizer::forVoice(voice), &m_cache);
    speaking->synth->setBook(book);
    const double speed = voice.speed;
    CachedSynthesizer *synth = speaking->synth.get();
    connect(synth, &Synthesizer::sentenceReady, this, [this, id, speed](int sentence, const SpokenSentence &spoken) {
        const auto it = m_speaking.constFind(id);
        if (it == m_speaking.constEnd())
            return;
        const QByteArray record = AudioCache::encode((*it)->keys.value(sentence), spoken, speed);
        (*it)->items.append(QJsonObject{{"id", sentence}, {"record", QString::fromLatin1(record.toBase64())}});
        answerSpeak(id, false);
    });
    connect(synth, &Synthesizer::sentenceFailed, this, [this, id](int sentence, const QString &message) {
        const auto it = m_speaking.constFind(id);
        if (it == m_speaking.constEnd())
            return;
        (*it)->items.append(QJsonObject{{"id", sentence}, {"failed", message}});
        answerSpeak(id, false);
    });
    connect(synth, &Synthesizer::finished, this, [this, id](bool ok, const QString &message) {
        const auto it = m_speaking.constFind(id);
        if (it == m_speaking.constEnd())
            return;
        (*it)->done = true;
        (*it)->ok = ok;
        (*it)->error = message;
        answerSpeak(id, true);
        holdJobs();
    });
    m_speaking.insert(id, speaking);
    holdJobs();
    if (!synth->start(options, lines)) {
        m_speaking.remove(id);
        holdJobs();
        response->send(500, error("the voice couldn't start"));
        return;
    }
    response->send(201, json({{"stream", id}}));
}

void PreprocessServer::getSpeak(const QString &id, int after, const std::shared_ptr<HttpResponder> &response) {
    const auto it = m_speaking.constFind(id);
    if (it == m_speaking.constEnd()) {
        response->send(404, error("no such stream"));
        return;
    }
    (*it)->touched = QDateTime::currentDateTimeUtc();
    (*it)->waiters.append({after, response, QDateTime::currentDateTimeUtc().addSecs(LongPollSeconds)});
    answerSpeak(id, false);
}

void PreprocessServer::answerSpeak(const QString &id, bool force) {
    const auto it = m_speaking.constFind(id);
    if (it == m_speaking.constEnd())
        return;
    Speaking &s = **it;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    for (qsizetype i = s.waiters.size() - 1; i >= 0; --i) {
        const Waiter &w = s.waiters.at(i);
        const bool fresh = s.items.size() > w.after;
        if (!fresh && !s.done && !force && w.deadline > now && w.responder->alive())
            continue;
        QJsonArray items;
        for (qsizetype n = qMax(0, w.after); n < s.items.size(); ++n)
            items.append(s.items.at(n));
        w.responder->send(200, json({{"items", items},
                                     {"next", int(s.items.size())},
                                     {"done", s.done},
                                     {"ok", s.ok},
                                     {"error", s.error}}));
        s.waiters.removeAt(i);
    }
}

void PreprocessServer::endSpeak(const QString &id) {
    const auto it = m_speaking.find(id);
    if (it == m_speaking.end())
        return;
    (*it)->synth->stop();
    for (const Waiter &w : std::as_const((*it)->waiters))
        w.responder->send(404, error("ended"));
    m_speaking.erase(it);
    holdJobs();
}

void PreprocessServer::holdJobs() {
    // Someone listening comes first: books being pre-processed wait.
    bool listening = false;
    for (const auto &s : std::as_const(m_speaking))
        listening = listening || !s->done;
    if (m_synth)
        m_synth->setHeld(listening);
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_preprocessserver.cpp"

#include "remoteserver.h"

#include "audiocache.h"
#include "pronunciation.h"
#include "tokenstore.h"
#include "voicesettings.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUuid>

namespace {

constexpr int DefaultPort = 7373;
constexpr int Protocol = 1;

QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

QString serviceName(const QString &id) { return "server:" + id; }

// host, host:port, or a URL, as http://host:port with no path.
QString normalisedAddress(const QString &input) {
    QString text = input.trimmed();
    if (text.isEmpty())
        return {};
    if (!text.contains("://"))
        text = "http://" + text;
    QUrl url(text);
    if (!url.isValid() || url.host().isEmpty() || (url.scheme() != "http" && url.scheme() != "https"))
        return {};
    if (url.port() < 0 && url.scheme() == "http")
        url.setPort(DefaultPort);
    return url.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::RemoveUserInfo).toString();
}

}

RemoteServer::RemoteServer(AudioCache *cache, TokenStore *tokens, const QString &directory, QObject *parent)
    : QObject(parent), m_cache(cache), m_tokens(tokens),
      m_directory(directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : directory) {
    if (!m_tokens) {
        m_ownTokens = std::make_unique<KeyringTokenStore>();
        m_tokens = m_ownTokens.get();
    }
    m_network.setCookieJar(nullptr);
    m_network.setCache(nullptr);
    QSettings settings;
    m_address = settings.value("server/address").toString();
    m_serverId = settings.value("server/id").toString();
    m_name = settings.value("server/name").toString();
    m_engines = settings.value("server/engines", Engine::all()).toStringList();
    m_streaming = settings.value("server/streaming", false).toBool();
    m_retry.setInterval(30000);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &RemoteServer::resumeAll);
    load();
    if (paired())
        QTimer::singleShot(0, this, &RemoteServer::resumeAll);
}

RemoteServer::~RemoteServer() {
    for (const QPointer<QNetworkReply> &reply : std::as_const(m_polls))
        if (reply)
            reply->abort();
}

QString RemoteServer::deviceName() {
    const QString host = QSysInfo::machineHostName();
    return host.isEmpty() ? QStringLiteral("omareader") : host;
}

void RemoteServer::setEngines(const QStringList &engines) {
    QStringList clean;
    for (const QString &e : engines)
        if (Engine::isKnown(e) && !clean.contains(e))
            clean.append(e);
    if (clean.isEmpty() || clean == m_engines)
        return;
    m_engines = clean;
    QSettings().setValue("server/engines", m_engines);
    emit enginesChanged();
}

void RemoteServer::setStreaming(bool streaming) {
    if (streaming == m_streaming)
        return;
    m_streaming = streaming;
    QSettings().setValue("server/streaming", m_streaming);
    emit streamingChanged();
}

QNetworkReply *RemoteServer::send(const QByteArray &verb, const QString &path, const QByteArray &body, int timeout) {
    if (!paired())
        return nullptr;
    QNetworkRequest r = request(path);
    r.setTransferTimeout(timeout);
    if (!body.isEmpty())
        r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    return m_network.sendCustomRequest(r, verb, body);
}

void RemoteServer::setError(const QString &error) {
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

void RemoteServer::clearError() { setError({}); }

QString RemoteServer::token() const { return paired() ? m_tokens->read(serviceName(m_serverId)) : QString(); }

QUrl RemoteServer::url(const QString &path) const { return QUrl(m_address + path); }

QNetworkRequest RemoteServer::request(const QString &path) const {
    QNetworkRequest r(url(path));
    // The token goes nowhere else: no redirect is followed.
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    r.setHeader(QNetworkRequest::UserAgentHeader, "omareader/" + QCoreApplication::applicationVersion());
    const QString t = token();
    if (!t.isEmpty())
        r.setRawHeader("Authorization", "Bearer " + t.toLatin1());
    r.setTransferTimeout(30000);
    return r;
}

QString RemoteServer::networkError(QNetworkReply *reply) const {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString said = QJsonDocument::fromJson(reply->readAll()).object().value("error").toString();
    if (status == 401)
        return tr("The server doesn't know this computer any more. Pair it again.");
    if (status == 403 && !said.isEmpty())
        return tr("The server refused: %1.").arg(said);
    if (status >= 400)
        return tr("The server refused the request (HTTP %1).").arg(status);
    switch (reply->error()) {
    case QNetworkReply::HostNotFoundError:
        return tr("The server wasn't found. Check its address.");
    case QNetworkReply::ConnectionRefusedError:
        return tr("Nothing answered there. Is omareader serve running, with --lan when it's on another computer?");
    case QNetworkReply::OperationCanceledError:
    case QNetworkReply::TimeoutError:
        return tr("The server stopped answering.");
    default:
        return tr("The server couldn't be reached.");
    }
}

void RemoteServer::pair(const QString &address, const QString &code) {
    clearError();
    const QString base = normalisedAddress(address);
    if (base.isEmpty()) {
        setError(tr("That isn't a server's address. Use the one omareader pair printed, such as 192.168.1.20:7373."));
        return;
    }
    if (code.trimmed().isEmpty()) {
        setError(tr("Type the code omareader pair printed on the server."));
        return;
    }
    m_pairing = true;
    emit busyChanged();
    QNetworkRequest describe(QUrl(base + "/.well-known/omareader"));
    describe.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    describe.setTransferTimeout(15000);
    QNetworkReply *reply = m_network.get(describe);
    connect(reply, &QNetworkReply::finished, this, [this, reply, base, code] {
        reply->deleteLater();
        const auto done = [this](const QString &error) {
            m_pairing = false;
            setError(error);
            emit busyChanged();
        };
        if (reply->error() != QNetworkReply::NoError) {
            done(networkError(reply));
            return;
        }
        const QJsonObject about = QJsonDocument::fromJson(reply->readAll()).object();
        if (about.value("protocol").toInt() != Protocol || about.value("server").toString().isEmpty()) {
            done(tr("That isn't an omareader server, or it runs a version this one can't talk to."));
            return;
        }
        const QString id = about.value("server").toString();
        const QString name = about.value("name").toString();
        QNetworkRequest r(QUrl(base + "/pair"));
        r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        r.setTransferTimeout(15000);
        QNetworkReply *pairing = m_network.post(r, json({{"code", code.trimmed()}, {"device", deviceName()}}));
        connect(pairing, &QNetworkReply::finished, this, [this, pairing, base, id, name, done] {
            pairing->deleteLater();
            if (pairing->error() != QNetworkReply::NoError) {
                done(networkError(pairing));
                return;
            }
            const QJsonObject answer = QJsonDocument::fromJson(pairing->readAll()).object();
            const QString token = answer.value("token").toString();
            if (token.isEmpty() || answer.value("server").toString() != id) {
                done(tr("The server's answer made no sense. Try again."));
                return;
            }
            QString why;
            if (!m_tokens->write(serviceName(id), token, &why)) {
                done(tr("The keyring couldn't keep the server's token: %1").arg(why));
                return;
            }
            if (!m_serverId.isEmpty() && m_serverId != id)
                m_tokens->clear(serviceName(m_serverId));
            m_address = base;
            m_serverId = id;
            m_name = name;
            QSettings settings;
            settings.setValue("server/address", m_address);
            settings.setValue("server/id", m_serverId);
            settings.setValue("server/name", m_name);
            done({});
            emit pairedChanged();
            resumeAll();
        });
    });
}

void RemoteServer::unpair() {
    for (const QPointer<QNetworkReply> &reply : std::as_const(m_polls))
        if (reply)
            reply->abort();
    m_polls.clear();
    if (!m_serverId.isEmpty())
        m_tokens->clear(serviceName(m_serverId));
    m_address.clear();
    m_serverId.clear();
    m_name.clear();
    QSettings settings;
    settings.remove("server/address");
    settings.remove("server/id");
    settings.remove("server/name");
    m_books.clear();
    save();
    ++m_revision;
    emit pairedChanged();
    emit progressChanged();
}

void RemoteServer::load() {
    QFile file(m_directory + "/remote.json");
    if (!file.open(QIODevice::ReadOnly))
        return;
    for (const QJsonValue &v : QJsonDocument::fromJson(file.readAll()).object().value("books").toArray()) {
        const QJsonObject o = v.toObject();
        Tracked t;
        t.path = o.value("path").toString();
        t.book = o.value("book").toString();
        t.format = o.value("format").toString();
        t.job = o.value("job").toString();
        t.seq = o.value("seq").toInt();
        t.started = o.value("started").toBool();
        t.status = o.value("status").toObject();
        t.state = o.value("state").toString("working");
        if (!t.path.isEmpty() && !t.job.isEmpty())
            m_books.insert(t.path, t);
    }
}

void RemoteServer::save() const {
    QJsonArray books;
    for (const Tracked &t : m_books)
        books.append(QJsonObject{{"path", t.path},   {"book", t.book},       {"format", t.format}, {"job", t.job},
                                 {"seq", t.seq},     {"started", t.started}, {"status", t.status}, {"state", t.state}});
    QDir().mkpath(m_directory);
    QSaveFile file(m_directory + "/remote.json");
    if (file.open(QIODevice::WriteOnly)) {
        file.write(json({{"books", books}}));
        file.commit();
    }
}

void RemoteServer::preprocess(const QString &path, int fromSentence) {
    clearError();
    if (!paired()) {
        setError(tr("Pair a server first: run omareader pair on it."));
        return;
    }
    if (!QFileInfo::exists(path)) {
        setError(tr("The book's file isn't there any more."));
        return;
    }
    // Asked again while the server is still at it, it only keeps following
    // that job: another would wait behind it and show nothing done.
    if (m_books.contains(path)) {
        const QString state = m_books.value(path).state;
        if (state == "sending")
            return;
        if (state == "working") {
            poll(path);
            return;
        }
    }
    Tracked t = m_books.value(path);
    // Otherwise a new job each time it is asked for, so a book changed since
    // is read again; what is kept already isn't made twice.
    t.path = path;
    t.format = QFileInfo(path).suffix().toLower();
    t.job = QUuid::createUuid().toString(QUuid::Id128);
    t.seq = 0;
    t.status = {{"from", fromSentence}};
    t.state = "sending";
    m_books.insert(path, t);
    ++m_revision;
    emit progressChanged();
    upload(path);
}

void RemoteServer::upload(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(tr("The book couldn't be read."));
        return;
    }
    const QByteArray data = file.readAll();
    const QString fingerprint =
        QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(32));
    m_books[path].book = fingerprint;
    m_uploads.insert(path);
    emit busyChanged();
    // Asked first, so a book the server has already is never sent again.
    QNetworkReply *check = m_network.get(request("/books/" + fingerprint));
    connect(check, &QNetworkReply::finished, this, [this, check, path, data, fingerprint] {
        check->deleteLater();
        if (check->error() != QNetworkReply::NoError) {
            m_uploads.remove(path);
            m_books[path].state = "offline";
            setError(networkError(check));
            ++m_revision;
            emit busyChanged();
            emit progressChanged();
            return;
        }
        if (QJsonDocument::fromJson(check->readAll()).object().value("present").toBool()) {
            m_uploads.remove(path);
            emit busyChanged();
            createJob(path);
            return;
        }
        QNetworkRequest r = request("/books/" + fingerprint + "?format=" + m_books.value(path).format);
        r.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
        r.setTransferTimeout(300000);
        QNetworkReply *put = m_network.put(r, data);
        connect(put, &QNetworkReply::finished, this, [this, put, path] {
            put->deleteLater();
            m_uploads.remove(path);
            emit busyChanged();
            if (put->error() != QNetworkReply::NoError) {
                m_books[path].state = "failed";
                setError(networkError(put));
                ++m_revision;
                emit progressChanged();
                return;
            }
            createJob(path);
        });
    });
}

void RemoteServer::createJob(const QString &path) {
    Tracked &t = m_books[path];
    QByteArray lexicon;
    QFile pronunciations(Lexicon::defaultFile());
    if (pronunciations.open(QIODevice::ReadOnly))
        lexicon = pronunciations.readAll();
    QJsonArray engines;
    for (const QString &e : std::as_const(m_engines))
        engines.append(e);
    QNetworkRequest r = request("/jobs");
    r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply *reply = m_network.post(r, json({{"id", t.job},
                                                   {"book", t.book},
                                                   {"format", t.format},
                                                   {"from", t.status.value("from").toInt()},
                                                   {"engines", engines},
                                                   {"lexicon", QString::fromUtf8(lexicon)}}));
    connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
        reply->deleteLater();
        if (!m_books.contains(path))
            return;
        if (reply->error() != QNetworkReply::NoError) {
            m_books[path].state = "failed";
            setError(networkError(reply));
            ++m_revision;
            emit progressChanged();
            return;
        }
        Tracked &t = m_books[path];
        t.status = QJsonDocument::fromJson(reply->readAll()).object();
        t.seq = t.status.value("seq").toInt();
        // The server may answer with the job already making the book.
        if (!t.status.value("id").toString().isEmpty())
            t.job = t.status.value("id").toString();
        t.state = "working";
        save();
        ++m_revision;
        emit progressChanged();
        poll(path);
    });
}

void RemoteServer::poll(const QString &path) {
    if (!paired() || !m_books.contains(path) || (m_polls.value(path) && m_polls.value(path)->isRunning()))
        return;
    const Tracked &t = m_books.value(path);
    QNetworkRequest r = request("/jobs/" + t.job + "?after=" + QString::number(t.seq));
    r.setTransferTimeout(25000);
    QNetworkReply *reply = m_network.get(r);
    m_polls.insert(path, reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
        reply->deleteLater();
        if (m_polls.value(path) == reply)
            m_polls.remove(path);
        if (!m_books.contains(path) || !paired())
            return;
        Tracked &t = m_books[path];
        if (reply->error() != QNetworkReply::NoError) {
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (reply->error() == QNetworkReply::OperationCanceledError && status == 0)
                return;
            // The job is gone (the server was reset): send the book again.
            if (status == 404) {
                t.state = "failed";
            } else {
                t.state = "offline";
                m_offline.insert(path);
                if (!m_retry.isActive())
                    m_retry.start();
            }
            ++m_revision;
            emit progressChanged();
            return;
        }
        m_offline.remove(path);
        t.status = QJsonDocument::fromJson(reply->readAll()).object();
        t.seq = t.status.value("seq").toInt();
        bool working = false, anyDone = false;
        for (const QJsonValue &v : t.status.value("engines").toArray()) {
            const QString state = v.toObject().value("state").toString();
            working = working || state == "queued" || state == "running";
            anyDone = anyDone || state == "done";
        }
        t.state = working ? "working" : anyDone ? "done" : "failed";
        save();
        ++m_revision;
        emit progressChanged();
        if (t.started)
            download(path);
        if (working)
            poll(path);
    });
}

void RemoteServer::download(const QString &path) {
    if (!m_books.contains(path) || !paired())
        return;
    const Tracked t = m_books.value(path);
    for (const QJsonValue &v : t.status.value("engines").toArray()) {
        const QJsonObject e = v.toObject();
        const QString voice = e.value("voiceKey").toString();
        if (voice.isEmpty() || e.value("done").toInt() == 0)
            continue;
        const QString key = t.book + "/" + voice;
        if (m_downloads.contains(key))
            continue;
        const QString local = m_cache->serverPackPath(t.book, voice);
        const qint64 from = QFileInfo(local).size();
        m_downloads.insert(key);
        QNetworkRequest r = request("/audio/" + t.book + "/" + voice + "?from=" + QString::number(from));
        r.setTransferTimeout(120000);
        QNetworkReply *reply = m_network.get(r);
        connect(reply, &QNetworkReply::finished, this, [this, reply, key, local, from, book = t.book, voice, path] {
            reply->deleteLater();
            m_downloads.remove(key);
            if (reply->error() != QNetworkReply::NoError)
                return;
            const QByteArray data = reply->readAll();
            if (data.isEmpty())
                return;
            QDir().mkpath(QFileInfo(local).absolutePath());
            QFile file(local);
            // What came continues the copy exactly where it stopped, or is
            // dropped rather than spliced in the wrong place.
            if (!file.open(QIODevice::ReadWrite) || file.size() != from)
                return;
            file.seek(from);
            file.write(data);
            file.close();
            m_cache->reload(book, voice);
            emit audioArrived(book);
            // The server may have made more meanwhile.
            const Tracked now = m_books.value(path);
            if (now.state == "done" && now.started)
                QTimer::singleShot(0, this, [this, path] { download(path); });
        });
    }
}

void RemoteServer::bookOpened(BookPtr book) {
    if (!book)
        return;
    auto it = m_books.find(book->path);
    if (it == m_books.end())
        return;
    if (!it->started) {
        it->started = true;
        save();
    }
    if (paired())
        download(book->path);
}

void RemoteServer::resumeAll() {
    if (!paired())
        return;
    for (auto it = m_books.cbegin(); it != m_books.cend(); ++it) {
        if (it->state == "working" || it->state == "offline")
            poll(it.key());
        if (it->started)
            download(it.key());
    }
}

QVariantMap RemoteServer::progress(const QString &path) const {
    const auto it = m_books.constFind(path);
    if (it == m_books.constEnd())
        return {{"state", "none"}, {"text", QString()}, {"engines", QVariantList()}};
    QVariantList engines;
    QStringList parts;
    // What the button shows: how far the engine at work has got.
    QString shown;
    for (const QJsonValue &v : it->status.value("engines").toArray()) {
        const QJsonObject e = v.toObject();
        const int total = e.value("total").toInt();
        const int done = e.value("done").toInt();
        const int percent = total > 0 ? int(100.0 * done / total) : 0;
        const QString name = Engine::displayName(e.value("engine").toString());
        const QString state = e.value("state").toString();
        engines.append(QVariantMap{{"engine", e.value("engine").toString()}, {"name", name}, {"percent", percent},
                                   {"state", state}});
        if (state == "unavailable" || state == "failed")
            parts << tr("%1 unavailable").arg(name);
        else if (state == "queued")
            parts << tr("%1 waiting").arg(name);
        else
            parts << tr("%1 %2").arg(name, percentText(done, total));
        if (state == "running" && shown.isEmpty())
            shown = percentText(done, total);
    }
    QString text;
    if (it->state == "sending")
        text = tr("Sending to the server…");
    else if (it->state == "offline")
        text = tr("Server unreachable");
    else
        text = parts.join(" · ");
    if (shown.isEmpty() && (it->state == "working" || it->state == "sending"))
        shown = percentText(0, 0);
    return {{"state", it->state}, {"text", text}, {"engines", engines}, {"percent", shown}};
}

QString RemoteServer::percentText(int done, int total) {
    const double percent = total > 0 ? 100.0 * qBound(0, done, total) / total : 0.0;
    // A long book moves slowly at first: a tenth of a percent shows it has.
    if (percent > 0 && percent < 10)
        return tr("%1%").arg(QLocale().toString(std::floor(percent * 10) / 10, 'f', 1));
    return tr("%1%").arg(int(percent));
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_remoteserver.cpp"

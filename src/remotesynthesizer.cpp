#include "remotesynthesizer.h"

#include "audiocache.h"
#include "remoteserver.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <cmath>

namespace {
// A request whose answer nobody needs, deleted once it is done.
void forget(QNetworkReply *reply) {
    if (reply)
        QObject::connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}
}

RemoteSynthesizer::RemoteSynthesizer(std::unique_ptr<Synthesizer> local, RemoteServer *server, QObject *parent)
    : Synthesizer(parent), m_local(std::move(local)), m_server(server) {
    connect(m_local.get(), &Synthesizer::sentenceReady, this, [this](int id, const SpokenSentence &sentence) {
        m_heard.insert(id);
        emit sentenceReady(id, sentence);
    });
    connect(m_local.get(), &Synthesizer::sentenceFailed, this, [this](int id, const QString &message) {
        m_heard.insert(id);
        emit sentenceFailed(id, message);
    });
    connect(m_local.get(), &Synthesizer::finished, this, [this](bool ok, const QString &error) {
        m_localRunning = false;
        if (!m_running)
            return;
        if (!ok) {
            m_running = false;
            emit finished(false, error);
            return;
        }
        finishIfDone();
    });
}

RemoteSynthesizer::~RemoteSynthesizer() { stop(); }

bool RemoteSynthesizer::start(const SynthesisOptions &options, const QList<Line> &lines) {
    stop();
    ++m_run;
    m_options = options;
    m_lines = lines;
    m_heard.clear();
    m_next = 0;
    m_stream.clear();
    m_running = true;
    m_held = false;
    m_fellBack = false;
    m_remoteDone = false;
    if (lines.isEmpty()) {
        m_running = false;
        emit finished(true, {});
        return true;
    }
    if (!m_server || !m_server->paired()) {
        fallBack();
        return true;
    }
    QJsonArray sent;
    for (const Line &line : lines) {
        QJsonArray pieces;
        for (const Piece &piece : line.pieces)
            pieces.append(QJsonObject{{"text", piece.text}, {"dialogue", piece.dialogue}});
        sent.append(QJsonObject{{"id", line.id}, {"text", line.text}, {"pieces", pieces}});
    }
    const QJsonObject body{{"book", m_book},
                           {"voice", QJsonObject::fromVariantMap(options.voice.toMap())},
                           {"kokoroLanguage", options.kokoroLanguage},
                           {"lines", sent}};
    QNetworkReply *reply = m_server->send("POST", "/speak", QJsonDocument(body).toJson(QJsonDocument::Compact), m_patience);
    m_reply = reply;
    const quint64 run = m_run;
    connect(reply, &QNetworkReply::finished, this, [this, reply, run] {
        reply->deleteLater();
        if (run != m_run || !m_running)
            return;
        m_reply = nullptr;
        if (reply->error() != QNetworkReply::NoError) {
            fallBack();
            return;
        }
        m_stream = QJsonDocument::fromJson(reply->readAll()).object().value("stream").toString();
        if (m_stream.isEmpty()) {
            fallBack();
            return;
        }
        poll();
    });
    return true;
}

void RemoteSynthesizer::poll() {
    if (!m_running || m_fellBack || m_stream.isEmpty() || m_reply || m_held || !m_server)
        return;
    QNetworkReply *reply = m_server->send("GET", "/speak/" + m_stream + "?after=" + QString::number(m_next), {}, m_patience);
    if (!reply) {
        fallBack();
        return;
    }
    m_reply = reply;
    const quint64 run = m_run;
    connect(reply, &QNetworkReply::finished, this, [this, reply, run] {
        reply->deleteLater();
        if (run != m_run || !m_running || m_fellBack)
            return;
        m_reply = nullptr;
        if (reply->error() != QNetworkReply::NoError) {
            fallBack();
            return;
        }
        const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
        const double speed = m_options.voice.speed;
        const double gain = m_options.voice.number("volume") / 100.0;
        for (const QJsonValue &v : answer.value("items").toArray()) {
            const QJsonObject item = v.toObject();
            const int id = item.value("id").toInt();
            if (m_heard.contains(id))
                continue;
            QByteArray key;
            AudioCache::Entry entry;
            // A sentence the server couldn't say is left for this computer's
            // voice, once the server is done.
            if (item.contains("failed")
                || !AudioCache::decode(QByteArray::fromBase64(item.value("record").toString().toLatin1()), &key, &entry))
                continue;
            SpokenSentence sentence = entry.sentence;
            const double stretch = entry.speed > 0 ? speed / entry.speed : 1.0;
            if (std::abs(stretch - 1.0) > 1e-3) {
                sentence.audio = Speech::timeStretch(sentence.audio, stretch);
                for (SpokenWord &word : sentence.words) {
                    word.start /= stretch;
                    word.end /= stretch;
                }
            }
            Speech::applyGain(&sentence.audio, gain);
            m_heard.insert(id);
            emit sentenceReady(id, sentence);
            if (run != m_run)
                return;
        }
        m_next = answer.value("next").toInt(m_next);
        if (answer.value("done").toBool()) {
            m_remoteDone = true;
            forget(m_server->send("DELETE", "/speak/" + m_stream));
            m_stream.clear();
            // Whatever the server left unsaid, this computer says.
            if (m_heard.size() < m_lines.size()) {
                fallBack();
                return;
            }
            finishIfDone();
            return;
        }
        poll();
    });
}

void RemoteSynthesizer::fallBack() {
    if (!m_running)
        return;
    m_fellBack = true;
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
    }
    if (!m_stream.isEmpty() && m_server) {
        forget(m_server->send("DELETE", "/speak/" + m_stream));
        m_stream.clear();
    }
    QList<Line> remaining;
    for (const Line &line : std::as_const(m_lines))
        if (!m_heard.contains(line.id))
            remaining.append(line);
    if (remaining.isEmpty()) {
        finishIfDone();
        return;
    }
    m_localRunning = m_local->start(m_options, remaining);
    if (m_held)
        m_local->setHeld(true);
    if (!m_localRunning) {
        m_running = false;
        emit finished(false, tr("The voice couldn't start."));
    }
}

void RemoteSynthesizer::finishIfDone() {
    if (!m_running || m_localRunning || !(m_remoteDone || m_fellBack))
        return;
    m_running = false;
    emit finished(true, {});
}

void RemoteSynthesizer::stop() {
    ++m_run;
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
    }
    if (!m_stream.isEmpty() && m_server)
        forget(m_server->send("DELETE", "/speak/" + m_stream));
    m_stream.clear();
    if (m_localRunning)
        m_local->stop();
    m_localRunning = false;
    m_running = false;
}

void RemoteSynthesizer::setHeld(bool held) {
    m_held = held;
    m_local->setHeld(held);
    if (!held)
        poll();
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_remotesynthesizer.cpp"

#pragma once

#include "synthesizer.h"

#include <QPointer>
#include <QSet>
#include <memory>

class QNetworkReply;
class RemoteServer;

// Reads aloud through the paired server: the sentences about to be heard go
// to it, and their audio comes back as the server makes it, a few at a time.
// Whatever the server can't do (it isn't reachable, its engine isn't set up,
// it stops answering) this computer's own voice does instead, from the first
// sentence not yet heard, so the reading never stops because of the server.
class RemoteSynthesizer : public Synthesizer {
    Q_OBJECT
public:
    RemoteSynthesizer(std::unique_ptr<Synthesizer> local, RemoteServer *server, QObject *parent = nullptr);
    ~RemoteSynthesizer() override;

    // The book the sentences come from, so the server keeps their audio
    // with it.
    void setBook(const QString &book) { m_book = book; }

    QString engine() const override { return m_local->engine(); }
    bool readsDialogue() const override { return m_local->readsDialogue(); }
    bool start(const SynthesisOptions &options, const QList<Line> &lines) override;
    void stop() override;
    void setHeld(bool held) override;
    bool isRunning() const override { return m_running; }
    bool isHeld() const override { return m_running && m_held; }
    // Whether the last run fell back to this computer's voice.
    bool fellBack() const { return m_fellBack; }
    // For tests: how long the server may stay silent before the local voice
    // takes over.
    void setPatience(int milliseconds) { m_patience = milliseconds; }

private:
    void poll();
    void fallBack();
    void finishIfDone();

    std::unique_ptr<Synthesizer> m_local;
    QPointer<RemoteServer> m_server;
    QString m_book;
    SynthesisOptions m_options;
    QList<Line> m_lines;
    QSet<int> m_heard;
    QString m_stream;
    int m_next = 0;
    QPointer<QNetworkReply> m_reply;
    bool m_running = false;
    bool m_held = false;
    bool m_fellBack = false;
    bool m_localRunning = false;
    bool m_remoteDone = false;
    int m_patience = 20000;
    quint64 m_run = 0;
};

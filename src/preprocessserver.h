#pragma once

#include "audiocache.h"
#include "book.h"
#include "httpserver.h"

#include <QDateTime>
#include <QFutureWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <memory>

// `omareader serve`: a computer of yours that reads books aloud ahead of
// time, so the laptop you read on plays them at once. A paired computer
// sends a book and asks for it to be pre-processed; the server reads the
// whole of it with each engine asked for (Kokoro first, then Qwen3-TTS from
// where the reader is), in each engine's default voice, or the first that
// reads the book's language, and keeps the audio in the same packs the app
// keeps what it heard in. The laptop then downloads the packs of the books
// it reads.
//
// Nobody reaches it without pairing: `omareader pair`, run on the server,
// prints a code that works once, for five minutes, and the app trades it
// for a token the server keeps only a hash of. It listens on this computer
// only unless started with --lan, and then only to private addresses.
class PreprocessServer : public QObject {
    Q_OBJECT
public:
    explicit PreprocessServer(const QString &directory = {}, QObject *parent = nullptr);
    ~PreprocessServer() override;

    bool start(quint16 port, bool lan, QString *error = nullptr);
    quint16 port() const;
    QString id() const { return m_id; }
    QString directory() const { return m_directory; }
    AudioCache *audioCache() { return &m_cache; }

    // A code to pair a computer with, valid once for five minutes.
    QString newPairingCode();
    QJsonArray devices() const;
    bool revoke(const QString &device);

    // Where runtime.json is: the port and the key `omareader pair` uses to
    // reach the running server from this computer.
    static QString runtimeFile(const QString &directory = {});
    static QString defaultDirectory();
    // A systemd user unit that runs `omareader serve`.
    static QString unit(const QString &binary, bool lan, quint16 port);

    // For tests: engines are read from these instead of the user's setup.
    void setOverrides(const QString &kokoBinary, const QString &modelDirectory);
    // For tests: how many sentences go to the voice at a time.
    void setRunLength(int sentences) { m_runLength = sentences; }

signals:
    void jobChanged(const QString &id);

private:
    struct EngineState {
        QString engine;
        QString voiceKey;
        QString voice;
        QString state = "queued"; // queued, running, done, failed, unavailable
        QString error;
        int done = 0;
        int total = 0;
    };
    struct Job {
        QString id;
        QString book; // fingerprint
        QString format;
        int from = 0;
        QByteArray lexicon; // the pronunciations.json the reader sent
        QList<EngineState> engines;
        int seq = 0;
        QDateTime created;
    };
    struct Waiter {
        int after;
        std::shared_ptr<HttpResponder> responder;
        QDateTime deadline;
    };

    void handle(const HttpRequest &request, const std::shared_ptr<HttpResponder> &response);
    bool authorised(const HttpRequest &request, QString *device = nullptr);
    bool adminAllowed(const HttpRequest &request) const;
    void putBook(const HttpRequest &request, const std::shared_ptr<HttpResponder> &response);
    void postJob(const HttpRequest &request, const std::shared_ptr<HttpResponder> &response);
    void getJob(const QString &id, int after, const std::shared_ptr<HttpResponder> &response);
    QJsonObject jobJson(const Job &job) const;
    void changed(Job &job, bool now = false);
    void answerWaiters(const QString &id);
    void expireWaiters();

    void loadState();
    bool saveState() const;
    bool saveJob(const Job &job) const;
    QString bookPath(const QString &fingerprint, const QString &format) const;

    void schedule();
    void runEngine(const QString &jobId, int engineIndex);
    void startRun();

    // Listening now: a laptop asks for sentences it is about to play, which
    // the server says at once, ahead of any book it is pre-processing.
    void postSpeak(const HttpRequest &request, const std::shared_ptr<HttpResponder> &response);
    void getSpeak(const QString &id, int after, const std::shared_ptr<HttpResponder> &response);
    void endSpeak(const QString &id);
    void answerSpeak(const QString &id, bool force);
    void holdJobs();

    QString m_directory;
    QString m_id;
    std::unique_ptr<HttpServer> m_http;
    AudioCache m_cache;
    QString m_admin;
    QString m_kokoBinary;
    QString m_modelDirectory;
    int m_runLength = 200;

    struct Device {
        QString name;
        QByteArray tokenHash;
        QDateTime created;
        QDateTime seen;
    };
    QList<Device> m_devices;
    QString m_pairingCode;
    QDateTime m_pairingExpires;
    int m_pairingFailures = 0;

    QHash<QString, Job> m_jobs;
    QList<QString> m_order;
    QHash<QString, QList<Waiter>> m_waiters;
    QTimer m_waiterClock;
    QTimer m_saveClock;

    // The engine at work: which job and engine, the book it reads, and the
    // lines still to send it.
    QString m_runningJob;
    int m_runningEngine = -1;
    BookPtr m_book;
    std::unique_ptr<CachedSynthesizer> m_synth;
    QList<Synthesizer::Line> m_queue;
    SynthesisOptions m_options;
    QFutureWatcher<BookPtr> m_loading;

    struct Speaking {
        std::unique_ptr<CachedSynthesizer> synth;
        QHash<int, QByteArray> keys; // line keys, by sentence id
        QList<QJsonObject> items;   // what is ready, in the order it came
        bool done = false;
        bool ok = true;
        QString error;
        QDateTime touched;
        QList<Waiter> waiters;
    };
    QHash<QString, std::shared_ptr<Speaking>> m_speaking;
};

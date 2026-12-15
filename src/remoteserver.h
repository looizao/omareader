#pragma once

#include "book.h"

#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <memory>

class AudioCache;
class QNetworkReply;
class TokenStore;

// This computer's side of a pre-processing server (`omareader serve` on a
// computer of yours): pairing with it, sending it a book to read aloud ahead
// of time with each engine, following how far it got, and bringing back the
// audio of the books you start reading, into the same cache the app keeps
// what it heard in, so they play at once and offline. The server is reached
// only once paired, and then only for the books you pre-process; its token
// is kept in the keyring. Exposed to QML as `server`.
class RemoteServer : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool paired READ paired NOTIFY pairedChanged)
    Q_PROPERTY(QString address READ address NOTIFY pairedChanged)
    Q_PROPERTY(QString name READ name NOTIFY pairedChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // Which engines books are pre-processed with; both until one is chosen.
    Q_PROPERTY(QStringList engines READ engines WRITE setEngines NOTIFY enginesChanged)
    // Whether reading aloud asks the server for what isn't kept yet,
    // falling back to this computer's voice when it can't answer.
    Q_PROPERTY(bool streaming READ streaming WRITE setStreaming NOTIFY streamingChanged)
    // Moves on whenever any book's progress does, for bindings to follow.
    Q_PROPERTY(int revision READ revision NOTIFY progressChanged)

public:
    explicit RemoteServer(AudioCache *cache, TokenStore *tokens = nullptr, const QString &directory = {},
                          QObject *parent = nullptr);
    ~RemoteServer() override;

    bool paired() const { return !m_address.isEmpty() && !m_serverId.isEmpty(); }
    QString address() const { return m_address; }
    QString name() const { return m_name; }
    bool busy() const { return m_pairing || !m_uploads.isEmpty(); }
    QString error() const { return m_error; }
    QStringList engines() const { return m_engines; }
    void setEngines(const QStringList &engines);
    int revision() const { return m_revision; }
    bool streaming() const { return m_streaming; }
    void setStreaming(bool streaming);
    // A request to the paired server, its token included; null when none
    // is paired.
    QNetworkReply *send(const QByteArray &verb, const QString &path, const QByteArray &body = {}, int timeout = 30000);

    // Pairs with the server at an address (host:port, or a URL) with the
    // code `omareader pair` printed there.
    Q_INVOKABLE void pair(const QString &address, const QString &code);
    Q_INVOKABLE void unpair();
    Q_INVOKABLE void clearError();
    // Sends the book to the server and asks for it to be read aloud with
    // each engine, starting from the sentence the reader is at.
    Q_INVOKABLE void preprocess(const QString &path, int fromSentence = 0);
    // How far the server got with a book: {state ("none", "sending",
    // "working", "done", "failed", "offline"), text (one line to show),
    // engines: [{engine, name, percent, state}]}.
    Q_INVOKABLE QVariantMap progress(const QString &path) const;
    // "0.8%" or "37%": tenths below ten, so a long book shows it moves.
    static QString percentText(int done, int total);
    // The reader opened a book: a book started is one whose audio is kept.
    void bookOpened(BookPtr book);
    // The device name sent when pairing.
    static QString deviceName();
    // For tests: how long to wait before asking an unreachable server again.
    void setRetryInterval(int milliseconds) { m_retry.setInterval(milliseconds); }

signals:
    void pairedChanged();
    void busyChanged();
    void errorChanged();
    void enginesChanged();
    void streamingChanged();
    void progressChanged();
    // More of a book's audio arrived from the server.
    void audioArrived(const QString &book);

private:
    struct Tracked {
        QString path;
        QString book; // fingerprint
        QString format;
        QString job;
        int seq = 0;
        bool started = false;
        QJsonObject status;
        QString state = "sending";
    };
    QUrl url(const QString &path) const;
    QNetworkRequest request(const QString &path) const;
    QString token() const;
    void load();
    void save() const;
    void setError(const QString &error);
    void upload(const QString &path);
    void createJob(const QString &path);
    void poll(const QString &path);
    void download(const QString &path);
    void resumeAll();
    QString networkError(QNetworkReply *reply) const;

    AudioCache *m_cache;
    TokenStore *m_tokens;
    std::unique_ptr<TokenStore> m_ownTokens;
    QString m_directory;
    QNetworkAccessManager m_network;
    QString m_address;
    QString m_name;
    QString m_serverId;
    QStringList m_engines;
    bool m_pairing = false;
    QString m_error;
    QHash<QString, Tracked> m_books; // by path
    QSet<QString> m_uploads;
    QHash<QString, QPointer<QNetworkReply>> m_polls;
    QSet<QString> m_downloads; // fingerprint/voiceKey being fetched
    QTimer m_retry;
    QSet<QString> m_offline;
    int m_revision = 0;
    bool m_streaming = false;
};

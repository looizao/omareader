#pragma once

#include "book.h"
#include "httpserver.h"
#include "synthesizer.h"
#include "theme.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <memory>

// `omareader serve --web`: reads web pages aloud in the browser, where they
// are, from a bookmark instead of an extension.
//
// The bookmark (a bookmarklet) runs inside the website, so nothing it knows
// can be secret and nothing it says can be trusted. It only finds the page's
// text and opens a window of omareader's own, the player, which the website
// can't look into. The page hands the player its text with postMessage, the
// player shows which site is asking, and only once the reader presses Read
// aloud does the text reach this server, from the player. Back to the page go
// only the places of the words being heard, for it to highlight.
//
// It has nothing to do with the pre-processing server: it has a port of its
// own, shares no pairing, books or tokens with it, and answers this computer
// only, always. The text and its audio are kept only while they are being
// read, in memory and in the voice's own temporary folder, never in the audio
// cache or the library.
class WebReader : public QObject {
    Q_OBJECT
public:
    static constexpr quint16 DefaultPort = 7374;
    static constexpr int MaxSessions = 8;
    static constexpr int MaxParagraphs = 5000;
    static constexpr int MaxCharacters = 500000;

    explicit WebReader(QObject *parent = nullptr);
    ~WebReader() override;

    bool start(quint16 port, QString *error = nullptr);
    quint16 port() const { return m_http ? m_http->port() : 0; }
    // The one address it answers to: http://127.0.0.1:<port>.
    QString origin() const;
    // The bookmark's address: javascript: and the whole script, percent-encoded.
    QString bookmarklet() const;
    int sessionCount() const { return int(m_sessions.size()); }

    // For tests: the voice is run from here instead of the user's setup, and
    // sessions nobody asks after end sooner.
    void setOverrides(const QString &kokoBinary, const QString &modelDirectory);
    void setSessionTimeout(int milliseconds) { m_sessionTimeout = milliseconds; }

private:
    using Response = std::shared_ptr<HttpResponder>;
    struct Waiter {
        int sentence;
        Response response;
        QElapsedTimer since;
    };
    // One text being read. It belongs to the player that sent it.
    struct Session {
        QByteArray token;
        BookPtr book;
        SynthesisOptions options;
        std::unique_ptr<Synthesizer> synth;
        QHash<int, QByteArray> ready; // answers, by sentence
        QList<Waiter> waiters;
        QElapsedTimer touched;
        bool running = false;
        int next = 0;   // the sentence the voice says next
        int runEnd = 0; // where the voice's run ends
        int asked = 0;  // the last sentence the player asked for
    };

    void handle(const HttpRequest &request, const Response &response);
    void sendPage(const QString &resource, const Response &response);
    QByteArray newToken() const;
    // The token of the player asking, or nothing when it isn't one of ours.
    QByteArray authorised(const HttpRequest &request) const;

    void postSession(const HttpRequest &request, const QByteArray &token, const Response &response);
    void getSentence(const QString &id, int sentence, const Response &response);
    void startRun(const QString &id, int from);
    void deliver(const QString &id, int sentence, const QByteArray &answer);
    void finishRun(const QString &id, bool ok, const QString &error);
    void updateHold(Session &session);
    void endSession(const QString &id);
    void sweep();

    std::unique_ptr<HttpServer> m_http;
    QByteArray m_key; // signs the players' tokens; new at every start
    QHash<QString, std::shared_ptr<Session>> m_sessions;
    QTimer m_sweep;
    int m_sessionTimeout = 180000;
    Theme m_theme;
    QString m_kokoBinary;
    QString m_modelDirectory;
};

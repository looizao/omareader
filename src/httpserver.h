#pragma once

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QUrlQuery>
#include <functional>
#include <memory>

class QTcpSocket;

struct HttpRequest {
    QByteArray method;
    // The path's segments, percent-decoded: /jobs/abc is {"jobs", "abc"}.
    QStringList path;
    QUrlQuery query;
    QHash<QByteArray, QByteArray> headers; // names in lower case
    QByteArray body;
    QHostAddress peer;
    QByteArray header(const QByteArray &name) const { return headers.value(name); }
};

// The answer to one request, which a handler may give at once or later, as
// a long poll does. A request whose client has gone answers nothing.
class HttpResponder {
public:
    explicit HttpResponder(QTcpSocket *socket);
    bool alive() const;
    bool sent() const { return m_sent; }
    void send(int status, const QByteArray &body, const QByteArray &contentType = "application/json",
              const QList<std::pair<QByteArray, QByteArray>> &headers = {});
    // Sends a file from an offset to its end, a piece at a time.
    void sendFile(const QString &path, qint64 offset, const QByteArray &contentType);

private:
    QPointer<QTcpSocket> m_socket;
    bool m_sent = false;
};

// A small HTTP/1.1 server for `omareader serve`: one request per connection,
// headers and bodies kept to a size, and a connection that says nothing for
// long dropped. It listens on this computer only, unless told to accept the
// local network, and then still only private addresses (a home network, a
// tailnet), never the internet at large.
class HttpServer : public QObject {
    Q_OBJECT
public:
    using Handler = std::function<void(const HttpRequest &, const std::shared_ptr<HttpResponder> &)>;

    explicit HttpServer(Handler handler, QObject *parent = nullptr);
    bool listen(const QHostAddress &address, quint16 port, bool privateOnly, QString *error = nullptr);
    quint16 port() const { return m_server.serverPort(); }
    void setMaxBody(qint64 bytes) { m_maxBody = bytes; }
    void setIdleTimeout(int milliseconds) { m_idle = milliseconds; }

    // Loopback, private IPv4 (10/8, 172.16/12, 192.168/16), the shared range
    // tailnets use (100.64/10), and IPv6's unique local and link-local ones.
    static bool isPrivate(const QHostAddress &address);

private:
    void accept();
    void read(QTcpSocket *socket);

    Handler m_handler;
    QTcpServer m_server;
    bool m_privateOnly = false;
    qint64 m_maxBody = 64ll * 1024 * 1024;
    int m_idle = 60000;
};

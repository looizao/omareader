#include "httpserver.h"

#include <QFile>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

namespace {

constexpr qint64 MaxHeader = 16 * 1024;
constexpr qint64 FileChunk = 256 * 1024;

QByteArray reason(int status) {
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 206: return "Partial Content";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 416: return "Range Not Satisfiable";
    case 429: return "Too Many Requests";
    default: return status >= 500 ? "Server Error" : "Status";
    }
}

// What a connection has read so far.
struct Pending {
    QByteArray buffer;
    qint64 headerEnd = -1;
    qint64 length = 0;
    HttpRequest request;
    bool handled = false;
};

}

HttpResponder::HttpResponder(QTcpSocket *socket) : m_socket(socket) {}

bool HttpResponder::alive() const { return m_socket && m_socket->state() == QAbstractSocket::ConnectedState; }

void HttpResponder::send(int status, const QByteArray &body, const QByteArray &contentType,
                         const QList<std::pair<QByteArray, QByteArray>> &headers) {
    if (m_sent)
        return;
    m_sent = true;
    if (!alive())
        return;
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + " " + reason(status) + "\r\n";
    if (!body.isEmpty() || status != 204)
        out += "Content-Type: " + contentType + "\r\n";
    for (const auto &[name, value] : headers)
        out += name + ": " + value + "\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    out += "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    m_socket->write(out + body);
    m_socket->disconnectFromHost();
}

void HttpResponder::sendFile(const QString &path, qint64 offset, const QByteArray &contentType) {
    if (m_sent)
        return;
    auto file = std::make_shared<QFile>(path);
    if (!file->open(QIODevice::ReadOnly)) {
        send(404, R"({"error":"missing"})");
        return;
    }
    const qint64 size = file->size();
    if (offset > size) {
        send(416, R"({"error":"range"})");
        return;
    }
    m_sent = true;
    if (!alive())
        return;
    const qint64 length = size - offset;
    file->seek(offset);
    QByteArray head = "HTTP/1.1 " + QByteArray(offset > 0 ? "206 Partial Content" : "200 OK") + "\r\n";
    head += "Content-Type: " + contentType + "\r\n";
    head += "Content-Length: " + QByteArray::number(length) + "\r\n";
    if (offset > 0)
        head += "Content-Range: bytes " + QByteArray::number(offset) + "-" + QByteArray::number(size - 1) + "/"
                + QByteArray::number(size) + "\r\n";
    head += "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    QTcpSocket *socket = m_socket;
    socket->write(head);
    auto left = std::make_shared<qint64>(length);
    // A piece at a time, as the last one goes out, so a large pack never
    // sits in memory whole.
    auto more = [socket, file, left] {
        if (*left <= 0 || socket->bytesToWrite() > FileChunk)
            return;
        const QByteArray chunk = file->read(qMin(FileChunk, *left));
        *left -= chunk.size();
        if (chunk.isEmpty())
            *left = 0;
        socket->write(chunk);
        if (*left <= 0)
            socket->disconnectFromHost();
    };
    QObject::connect(socket, &QTcpSocket::bytesWritten, socket, more);
    more();
    if (length == 0)
        socket->disconnectFromHost();
}

HttpServer::HttpServer(Handler handler, QObject *parent) : QObject(parent), m_handler(std::move(handler)) {
    connect(&m_server, &QTcpServer::newConnection, this, &HttpServer::accept);
}

bool HttpServer::isPrivate(const QHostAddress &address) {
    QHostAddress a = address;
    bool v4 = false;
    const quint32 mapped = a.toIPv4Address(&v4);
    if (v4)
        a = QHostAddress(mapped);
    if (a.isLoopback())
        return true;
    if (a.protocol() == QAbstractSocket::IPv4Protocol) {
        const quint32 ip = a.toIPv4Address();
        return (ip >> 24) == 10 || (ip >> 20) == (172u << 4 | 1) || (ip >> 16) == (192u << 8 | 168)
               || (ip >> 22) == (100u << 2 | 1); // 100.64.0.0/10
    }
    if (a.protocol() == QAbstractSocket::IPv6Protocol) {
        const Q_IPV6ADDR ip = a.toIPv6Address();
        return (ip[0] & 0xfe) == 0xfc || (ip[0] == 0xfe && (ip[1] & 0xc0) == 0x80);
    }
    return false;
}

bool HttpServer::listen(const QHostAddress &address, quint16 port, bool privateOnly, QString *error) {
    m_privateOnly = privateOnly;
    if (m_server.listen(address, port))
        return true;
    if (error)
        *error = m_server.errorString();
    return false;
}

void HttpServer::accept() {
    while (QTcpSocket *socket = m_server.nextPendingConnection()) {
        if (m_privateOnly && !isPrivate(socket->peerAddress())) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        auto pending = std::make_shared<Pending>();
        auto *idle = new QTimer(socket);
        idle->setSingleShot(true);
        idle->start(m_idle);
        connect(idle, &QTimer::timeout, socket, [socket, pending] {
            // A request still being read is dropped; one being answered
            // (a long poll) is left to its handler.
            if (!pending->handled)
                socket->abort();
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, pending, idle] {
            if (pending->handled) {
                socket->readAll();
                return;
            }
            idle->start(m_idle);
            pending->buffer.append(socket->readAll());
            if (pending->headerEnd < 0) {
                const qsizetype end = pending->buffer.indexOf("\r\n\r\n");
                if (end < 0) {
                    if (pending->buffer.size() > MaxHeader)
                        socket->abort();
                    return;
                }
                pending->headerEnd = end;
                const QList<QByteArray> lines = pending->buffer.left(end).split('\n');
                const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
                if (first.size() < 3 || !first.at(2).startsWith("HTTP/1.")) {
                    socket->abort();
                    return;
                }
                HttpRequest &r = pending->request;
                r.method = first.at(0);
                const QUrl url(QString::fromLatin1(first.at(1)));
                for (const QString &segment : url.path(QUrl::FullyDecoded).split('/', Qt::SkipEmptyParts))
                    r.path.append(segment);
                r.query = QUrlQuery(url);
                for (qsizetype i = 1; i < lines.size(); ++i) {
                    const qsizetype colon = lines.at(i).indexOf(':');
                    if (colon > 0)
                        r.headers.insert(lines.at(i).left(colon).trimmed().toLower(), lines.at(i).mid(colon + 1).trimmed());
                }
                r.peer = socket->peerAddress();
                bool ok = true;
                const QByteArray length = r.headers.value("content-length", "0");
                pending->length = length.toLongLong(&ok);
                if (!ok || pending->length < 0 || r.headers.contains("transfer-encoding")) {
                    pending->handled = true;
                    std::make_shared<HttpResponder>(socket)->send(400, R"({"error":"length"})");
                    return;
                }
                if (pending->length > m_maxBody) {
                    pending->handled = true;
                    std::make_shared<HttpResponder>(socket)->send(413, R"({"error":"too large"})");
                    return;
                }
            }
            if (pending->buffer.size() < pending->headerEnd + 4 + pending->length)
                return;
            pending->request.body = pending->buffer.mid(pending->headerEnd + 4, pending->length);
            pending->buffer.clear();
            pending->handled = true;
            idle->stop();
            m_handler(pending->request, std::make_shared<HttpResponder>(socket));
        });
    }
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_httpserver.cpp"

#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

class QTcpServer;

namespace Fixtures {
void writeEpub(const QString &path, const QByteArray &coverPng);
// A one-chapter EPUB whose metadata gives this language (none when empty),
// after a <language> of another vocabulary, with elements inside, when
// otherVocabulary is set.
void writeLanguageEpub(const QString &path, const QString &language, const QStringList &paragraphs,
                       bool otherVocabulary = false);
void writeFb2(const QString &path);
void writeDocx(const QString &path);
void writeOdt(const QString &path);
// A stand-in for qwen-worker.py that speaks the same JSON-lines protocol
// without any model: each sentence becomes half a second of 12 kHz audio per
// word, every word timed. It logs its arguments and requests to
// FAKE_QWEN_LOG, waits FAKE_QWEN_DELAY seconds per request, fails sentences
// reading FAIL, and stops with a fatal error when the model path contains
// "broken".
QByteArray fakeQwenWorker();
// A made-up news page the way sites build them: a header, menus, a cookie
// banner, adverts, a sidebar, share buttons, comments, related stories and
// a footer around one article, with its title and byline in the page's
// metadata.
QByteArray articlePage();
// A page with no title anywhere, only text.
QByteArray untitledPage();
// An OPDS catalogue the way Kavita serves one, under base (its address,
// ending in the key): the first page, with a library to open, a link to
// another site and an OpenSearch description; a library's first page, with
// an EPUB, a PDF, a book offered as both, a comic archive and a next page;
// its second page; and the OpenSearch description.
QByteArray opdsRoot(const QString &base);
QByteArray opdsLibrary(const QString &base);
QByteArray opdsLibraryPage2(const QString &base);
QByteArray openSearchDescription(const QString &base);
// Kavita's own first page: its lists, All Libraries and All Collections;
// the list of libraries (Fiction, as above, and Stories, whose series are an
// EPUB, a comic archive and a two-volume EPUB); a series' feed; and the
// list of collections, with one.
QByteArray kavitaRoot(const QString &base);
QByteArray kavitaLibraries(const QString &base);
QByteArray kavitaStories(const QString &base);
QByteArray kavitaSeries(const QString &base, int number, int books);
QByteArray kavitaCollections(const QString &base);
}

// A tiny HTTP/1.1 server on localhost that answers each request with a
// handler, for testing web page imports without the network.
class FakeHttpServer {
public:
    struct Request {
        QByteArray method;
        QByteArray target; // path and query
        QHash<QByteArray, QByteArray> headers; // names in lower case
        QByteArray body;
    };
    struct Response {
        int status = 200;
        QByteArray body;
        QList<QPair<QByteArray, QByteArray>> headers;
    };
    using Handler = std::function<Response(const Request &)>;

    explicit FakeHttpServer(Handler handler);
    ~FakeHttpServer();
    QString url() const;
    QList<Request> requests;

private:
    Handler m_handler;
    std::unique_ptr<QTcpServer> m_server;
};

#pragma once

#include "book.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

class Catalogs;
class QNetworkReply;

// Keeps the reading position of a book downloaded from a Kavita library in
// step with Kavita, through the KOReader sync protocol Kavita serves with
// the same key as its OPDS catalogue. The book is known to Kavita by
// KOReader's partial MD5 of its file, which the downloaded copy shares with
// the one on the server. Places are told as KOReader tells them: an EPUB's
// spine file (/body/DocFragment[n]) or a PDF's page, so they are only as
// fine as that. omareader sends its place at most once a minute while you
// read, and at once when the voice pauses or the book closes; on opening it
// asks Kavita where you were and, when that is further on, offers to go
// there. It never moves the reading on its own.
class ProgressSync : public QObject {
    Q_OBJECT
    // Where Kavita says you got to, when that is further on than here:
    // {percent (0-100), chapterTitle}. Empty otherwise.
    Q_PROPERTY(QVariantMap offer READ offer NOTIFY offerChanged)

public:
    explicit ProgressSync(Catalogs *catalogs, QObject *parent = nullptr);

    // KOReader's partial MD5 of a file: 1 KiB at 0, then at 1 KiB, 4 KiB,
    // 16 KiB and so on up to 256 MiB, as far as the file goes. Lower case.
    static QString partialMd5(const QString &path);
    // Kavita's KOReader sync address for an OPDS address of Kavita's
    // (.../api/opds/<key>); empty for any other catalogue.
    static QUrl endpoint(const QString &opdsAddress);
    // A sentence's place as KOReader tells it: "/body/DocFragment[n].0" for
    // an EPUB, the 1-based page for a PDF; empty when the book doesn't know
    // where its paragraphs came from.
    static QString position(const Book &book, int sentence);
    // The first sentence at a place KOReader told, or at that fraction of
    // the book when the place can't be found; -1 when neither helps.
    static int sentenceAt(const Book &book, const QString &position, double percentage);

    QVariantMap offer() const { return m_offer; }

    // The reader opened a book at a sentence, or closed it (null).
    void bookOpened(BookPtr book, int sentence);
    // The reading is at this sentence now.
    void reading(int sentence);
    // Sends the place now, if it changed since it was last sent.
    void flush();
    // Waits up to this long for places being sent to arrive, as the app
    // quits; true when none is left.
    bool waitForSent(int milliseconds);
    Q_INVOKABLE void acceptOffer();
    Q_INVOKABLE void dismissOffer();

    void setInterval(int milliseconds) { m_timer.setInterval(milliseconds); }
    QString deviceId() const { return m_deviceId; }

signals:
    void offerChanged();
    // Go to this sentence, the reader having said yes to Kavita's place.
    void jumpRequested(int sentence);

private:
    QNetworkRequest request(const QString &path) const;
    void pull();
    void push();
    void setOffer(const QVariantMap &offer, int sentence);

    QPointer<Catalogs> m_catalogs;
    QNetworkAccessManager m_network;
    QTimer m_timer;
    BookPtr m_book;
    QUrl m_endpoint;
    QString m_hash;
    QString m_deviceId;
    int m_sentence = -1;
    QString m_sent;
    QPointer<QNetworkReply> m_pull;
    int m_sending = 0;
    QVariantMap m_offer;
    int m_offerSentence = -1;
};

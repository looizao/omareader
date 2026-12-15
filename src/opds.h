#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

// One entry of an OPDS catalogue: a book to download, or a folder of more
// entries (a library, a series, a collection) to open.
struct OpdsEntry {
    QString id;
    QString title;
    QString author;
    QString summary;
    // Where the entry's own feed is, for a folder.
    QUrl navigation;
    // Where the book is downloaded from, and as what: "epub" or "pdf". Only
    // those two are kept, since omareader reads nothing else a catalogue
    // offers (comic archives have no text to read aloud).
    QUrl acquisition;
    QString format;
    // The cover's thumbnail, or the cover when there is no thumbnail.
    QUrl cover;
    bool isBook() const { return !acquisition.isEmpty(); }
};

// A page of an OPDS 1.2 catalogue (an Atom feed): its entries, the page
// after it, and where to search.
struct OpdsFeed {
    QString title;
    QList<OpdsEntry> entries;
    QUrl next;
    // An OpenSearch description to read the search template from, or the
    // template itself when the feed gives it directly ({searchTerms}).
    QUrl searchDescription;
    QString searchTemplate;
    QString error;
};

namespace Opds {
// Reads a feed, resolving its links against the address it came from. Links
// to anywhere but that address's own site are dropped: a catalogue's
// address carries its key, and nothing the feed says should send requests,
// or the key, elsewhere.
OpdsFeed parse(const QByteArray &xml, const QUrl &base);
// The search template in an OpenSearch description, resolved against base
// and kept to its site; empty when there is none.
QString searchTemplate(const QByteArray &description, const QUrl &base);
// A template with the words to search for in it.
QUrl searchUrl(const QString &searchTemplate, const QString &terms);
// Whether two addresses are on the same site: scheme, host and port.
bool sameSite(const QUrl &a, const QUrl &b);
// The address without any user name or password, and with a Kavita key cut
// short, for showing it.
QString displayAddress(const QUrl &url);
}

#pragma once

#include "opds.h"

#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QStringList>
#include <QVariantList>

#include <functional>

#include <memory>

class QNetworkReply;
class TokenStore;

// The OPDS catalogues the reader has added, such as a Kavita library, and
// the one being browsed. A catalogue's address carries its key, so it is
// kept in the keyring; catalogs.json names the catalogues and nothing more.
// The network is used only while the reader browses a catalogue or opens one
// of its books, and only on the catalogue's own site. A book is downloaded
// once into remote/<catalogue>/ beside the library and opened from there
// ever after, offline too. Exposed to QML as `catalogs`.
class Catalogs : public QObject {
    Q_OBJECT
    // Every catalogue as {id, name, address}, the address without its key.
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)
    Q_PROPERTY(bool browsing READ browsing NOTIFY browsingChanged)
    Q_PROPERTY(QString current READ current NOTIFY browsingChanged)
    Q_PROPERTY(QString currentName READ currentName NOTIFY browsingChanged)
    // The page shown: its title, and its entries as {title, author, summary,
    // book (bool), format, cover (a local file URL once fetched, or empty),
    // downloaded (bool)}.
    Q_PROPERTY(QString title READ title NOTIFY feedChanged)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY feedChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY feedChanged)
    Q_PROPERTY(bool hasMore READ hasMore NOTIFY feedChanged)
    Q_PROPERTY(bool canSearch READ canSearch NOTIFY feedChanged)
    Q_PROPERTY(QString searching READ searching NOTIFY feedChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    // The title of the book being downloaded, while it is.
    Q_PROPERTY(QString downloading READ downloading NOTIFY busyChanged)
    Q_PROPERTY(double downloadProgress READ downloadProgress NOTIFY progressChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // A catalogue that lists its libraries, as Kavita does, opens on every
    // book in them, with these to narrow it: "All books" first, then each
    // list the catalogue keeps (On Deck, Want to Read, its collections…).
    // Empty for any other catalogue, which opens on its first page.
    Q_PROPERTY(QStringList shelves READ shelves NOTIFY shelvesChanged)
    Q_PROPERTY(int shelf READ shelf NOTIFY shelvesChanged)

public:
    explicit Catalogs(const QString &directory = {}, TokenStore *tokens = nullptr, QObject *parent = nullptr);
    ~Catalogs() override;

    QVariantList list() const;
    bool browsing() const { return !m_current.isEmpty(); }
    QString current() const { return m_current; }
    QString currentName() const;
    QString title() const { return m_feed.title; }
    QVariantList entries() const;
    bool canGoBack() const { return m_history.size() > 1; }
    bool hasMore() const { return !m_feed.next.isEmpty(); }
    bool canSearch() const { return !m_feed.searchTemplate.isEmpty() || !m_searchTemplate.isEmpty(); }
    QString searching() const { return m_searching; }
    bool busy() const { return m_reply || m_download; }
    QString downloading() const { return m_download ? m_downloadTitle : QString(); }
    double downloadProgress() const { return m_downloadProgress; }
    QString error() const { return m_error; }
    QStringList shelves() const;
    int shelf() const { return m_shelf; }

    // Adds a catalogue and returns its id, or an empty string with the
    // reason in error when the address isn't an http(s) one or the keyring
    // can't keep it.
    Q_INVOKABLE QString add(const QString &name, const QString &address);
    Q_INVOKABLE bool remove(const QString &id);
    // The catalogue's full address, key included; empty when it is unknown
    // or the keyring can't be read.
    QString address(const QString &id) const;
    // The folder a catalogue's books are downloaded to.
    QString bookDirectory(const QString &id) const;
    // The catalogue a downloaded book came from, or empty for any other.
    QString catalogOf(const QString &path) const;

    // Opens a catalogue at its first page.
    Q_INVOKABLE void browse(const QString &id);
    // Opens a folder entry, or downloads a book entry (opening it at once
    // when it is downloaded already). Answers with bookReady().
    Q_INVOKABLE void openEntry(int index);
    Q_INVOKABLE void back();
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void search(const QString &terms);
    Q_INVOKABLE void refresh();
    // Stops whatever is being fetched.
    Q_INVOKABLE void cancel();
    // Leaves the catalogue for the library.
    Q_INVOKABLE void close();
    Q_INVOKABLE void clearError();
    // Shows one of the shelves, by its place in shelves.
    Q_INVOKABLE void showShelf(int index);

    void setTimeout(int milliseconds) { m_timeout.setInterval(milliseconds); }
    void setMaxBookBytes(qint64 bytes) { m_maxBookBytes = bytes; }

signals:
    void listChanged();
    void browsingChanged();
    void feedChanged();
    void busyChanged();
    void progressChanged();
    void errorChanged();
    void shelvesChanged();
    // A book is downloaded and ready to open.
    void bookReady(const QString &path);

private:
    struct Catalog {
        QString id;
        QString name;
        QString shown;
    };
    void load();
    bool save() const;
    int indexOf(const QString &id) const;
    QNetworkRequest request(const QUrl &url) const;
    void fetchFeed(const QUrl &url, bool append);
    void feedFinished(QNetworkReply *reply, bool append);
    void fetchSearchDescription();
    void fetchCovers();
    void download(const OpdsEntry &entry);
    void downloadFinished(QNetworkReply *reply, const QString &target, const QString &title);
    QString bookPath(const OpdsEntry &entry) const;
    QString coverPath(const QUrl &url) const;
    void setError(const QString &error);
    bool setUpShelves(const OpdsFeed &root);
    void fetchAside(const QUrl &url, const std::function<void(const OpdsFeed &)> &done);
    void resetShelves();
    void loadSeries();
    void saveSeries() const;
    QString networkError(QNetworkReply *reply) const;

    QString m_directory;
    TokenStore *m_tokens;
    std::unique_ptr<TokenStore> m_ownTokens;
    QList<Catalog> m_catalogs;
    QString m_current;
    QUrl m_base;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QPointer<QNetworkReply> m_download;
    QList<QPointer<QNetworkReply>> m_coverReplies;
    QString m_downloadTitle;
    double m_downloadProgress = 0;
    qint64 m_maxBookBytes = 512ll * 1024 * 1024;
    QTimer m_timeout;
    OpdsFeed m_feed;
    QString m_searchTemplate;
    QString m_searching;
    // The pages opened, so Back returns to the one before.
    QList<QUrl> m_history;
    // Whether the last page opened is a search, which the next one replaces.
    bool m_lastIsSearch = false;
    QSet<QString> m_coverFailed;
    QString m_error;

    struct Shelf {
        QString title;
        QUrl url;
    };
    QList<Shelf> m_shelves;
    int m_shelf = -1;
    // Every library's first page, read one after another as All books.
    QList<QUrl> m_allSources;
    // The libraries All books hasn't reached yet.
    QList<QUrl> m_pending;
    // Whether the page asked for is the catalogue's first.
    bool m_atRoot = false;
    // Whether the page asked for is a folder that may hold one book only,
    // which is then opened in its place.
    bool m_openSingle = false;
    QUrl m_singleFrom;
    // Folders that turned out to hold one book: a hash of the folder's
    // address (which carries the key) and the book's file name.
    QHash<QString, QString> m_seriesBooks;
};

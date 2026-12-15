#include "catalogs.h"

#include "tokenstore.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <memory>
#include <utility>

namespace {

constexpr qint64 MaxFeedBytes = 8 * 1024 * 1024;
constexpr qint64 MaxCoverBytes = 4 * 1024 * 1024;
constexpr int CoversAtOnce = 4;

QString serviceName(const QString &id) { return "catalog:" + id; }

QString hashOf(const QString &text) {
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex());
}

// The last part of a feed's path: "libraries" for Kavita's list of them.
QString lastSegment(const QUrl &url) { return url.path().section('/', -1, -1, QString::SectionSkipEmpty).toLower(); }

// What a folder says its books are, as Kavita says of a series in its
// summary ("Format: Epub"): "epub", "pdf", another, or empty when it
// doesn't say.
QString folderFormat(const OpdsEntry &entry) {
    static const QRegularExpression format("^\\s*Format:\\s*(\\w+)", QRegularExpression::CaseInsensitiveOption);
    return format.match(entry.summary).captured(1).toLower();
}

bool readableFormat(const QString &format) { return format == "epub" || format == "pdf"; }

}

Catalogs::Catalogs(const QString &directory, TokenStore *tokens, QObject *parent)
    : QObject(parent),
      m_directory(directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) : directory),
      m_tokens(tokens) {
    if (!m_tokens) {
        m_ownTokens = std::make_unique<KeyringTokenStore>();
        m_tokens = m_ownTokens.get();
    }
    // Nothing is kept between requests: no cookies, no cache.
    m_network.setCookieJar(nullptr);
    m_network.setCache(nullptr);
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(30000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        setError(tr("The library stopped answering."));
        cancel();
    });
    load();
}

Catalogs::~Catalogs() { cancel(); }

void Catalogs::load() {
    QFile file(m_directory + "/catalogs.json");
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonArray array = QJsonDocument::fromJson(file.readAll()).object().value("catalogs").toArray();
    for (const QJsonValue &value : array) {
        const QJsonObject o = value.toObject();
        Catalog c{o.value("id").toString(), o.value("name").toString(), o.value("address").toString()};
        if (!c.id.isEmpty())
            m_catalogs.append(c);
    }
}

bool Catalogs::save() const {
    QJsonArray array;
    for (const Catalog &c : m_catalogs)
        array.append(QJsonObject{{"id", c.id}, {"name", c.name}, {"address", c.shown}});
    QDir().mkpath(m_directory);
    QSaveFile file(m_directory + "/catalogs.json");
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject{{"catalogs", array}}).toJson());
    return file.commit();
}

int Catalogs::indexOf(const QString &id) const {
    for (int i = 0; i < m_catalogs.size(); ++i)
        if (m_catalogs.at(i).id == id)
            return i;
    return -1;
}

QVariantList Catalogs::list() const {
    QVariantList out;
    for (const Catalog &c : m_catalogs)
        out.append(QVariantMap{{"id", c.id}, {"name", c.name}, {"address", c.shown}});
    return out;
}

QString Catalogs::currentName() const {
    const int i = indexOf(m_current);
    return i < 0 ? QString() : m_catalogs.at(i).name;
}

QString Catalogs::add(const QString &name, const QString &address) {
    clearError();
    QUrl url = QUrl::fromUserInput(address.trimmed());
    if (!url.isValid() || (url.scheme() != "http" && url.scheme() != "https") || url.host().isEmpty()) {
        setError(tr("That isn't a library's web address."));
        return {};
    }
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    QString why;
    if (!m_tokens->write(serviceName(id), url.toString(QUrl::FullyEncoded), &why)) {
        setError(why.isEmpty() ? tr("The keyring couldn't keep the library's address.")
                               : tr("The keyring couldn't keep the library's address: %1").arg(why));
        return {};
    }
    QString shownName = name.simplified();
    if (shownName.isEmpty())
        shownName = url.host();
    m_catalogs.append({id, shownName, Opds::displayAddress(url)});
    if (!save()) {
        m_catalogs.removeLast();
        m_tokens->clear(serviceName(id));
        setError(tr("The list of libraries couldn't be saved."));
        return {};
    }
    emit listChanged();
    return id;
}

bool Catalogs::remove(const QString &id) {
    const int i = indexOf(id);
    if (i < 0)
        return false;
    if (m_current == id)
        close();
    m_catalogs.removeAt(i);
    if (!save()) {
        load();
        return false;
    }
    // Books already downloaded stay, like any other book in the library.
    m_tokens->clear(serviceName(id));
    emit listChanged();
    return true;
}

QString Catalogs::address(const QString &id) const {
    if (indexOf(id) < 0)
        return {};
    return m_tokens->read(serviceName(id));
}

QString Catalogs::bookDirectory(const QString &id) const { return m_directory + "/remote/" + id; }

QString Catalogs::catalogOf(const QString &path) const {
    const QString prefix = QDir::cleanPath(m_directory + "/remote") + "/";
    const QString clean = QDir::cleanPath(path);
    if (!clean.startsWith(prefix))
        return {};
    return clean.mid(prefix.size()).section('/', 0, 0);
}

QNetworkRequest Catalogs::request(const QUrl &url) const {
    QNetworkRequest r(url.adjusted(QUrl::RemoveUserInfo));
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    r.setMaximumRedirectsAllowed(5);
    r.setHeader(QNetworkRequest::UserAgentHeader, "omareader/" + QCoreApplication::applicationVersion());
    // Servers such as Calibre-Web ask for a user name and password, given in
    // the catalogue's address; they go only to the catalogue's own site.
    if (!m_base.userName().isEmpty() && Opds::sameSite(url, m_base)) {
        const QByteArray credentials = (m_base.userName() + ":" + m_base.password()).toUtf8().toBase64();
        r.setRawHeader("Authorization", "Basic " + credentials);
    }
    return r;
}

void Catalogs::browse(const QString &id) {
    cancel();
    clearError();
    const QString full = address(id);
    if (full.isEmpty()) {
        setError(tr("The keyring has no address for this library. Remove it and add it again."));
        return;
    }
    m_current = id;
    m_base = QUrl(full);
    m_history.clear();
    m_lastIsSearch = false;
    m_searching.clear();
    m_searchTemplate.clear();
    m_feed = {};
    resetShelves();
    loadSeries();
    emit browsingChanged();
    emit feedChanged();
    m_history.append(m_base);
    fetchFeed(m_base, false);
    m_atRoot = true;
}

void Catalogs::resetShelves() {
    m_shelves.clear();
    m_shelf = -1;
    m_allSources.clear();
    m_pending.clear();
    m_atRoot = false;
    emit shelvesChanged();
}

QStringList Catalogs::shelves() const {
    QStringList out;
    for (const Shelf &s : m_shelves)
        out.append(s.title);
    return out;
}

void Catalogs::showShelf(int index) {
    if (index < 0 || index >= m_shelves.size() || m_shelves.at(index).url.isEmpty())
        return;
    m_shelf = index;
    emit shelvesChanged();
    m_history = {m_shelves.at(index).url};
    m_lastIsSearch = false;
    m_searching.clear();
    fetchFeed(m_shelves.at(index).url, false);
}

// A catalogue whose first page lists its libraries, as Kavita's does, is
// shown as the books in them rather than as that list: its other lists
// become shelves to narrow them by, and each collection one more.
bool Catalogs::setUpShelves(const OpdsFeed &root) {
    QUrl libraries, collections;
    QList<Shelf> lists;
    for (const OpdsEntry &e : root.entries) {
        if (e.isBook())
            return false;
        const QString segment = lastSegment(e.navigation);
        if (segment == "libraries")
            libraries = e.navigation;
        else if (segment == "collections")
            collections = e.navigation;
        else
            lists.append({e.title, e.navigation});
    }
    if (libraries.isEmpty())
        return false;
    // Where to search, and the catalogue's name, stay from its first page.
    m_feed = {};
    m_feed.title = root.title;
    m_feed.searchTemplate = root.searchTemplate;
    m_feed.searchDescription = root.searchDescription;
    emit feedChanged();
    if (m_feed.searchTemplate.isEmpty() && !m_feed.searchDescription.isEmpty())
        fetchSearchDescription();
    fetchAside(libraries, [this, root, lists, collections](const OpdsFeed &found) {
        QList<Shelf> shelves{{tr("All books"), {}}};
        for (const OpdsEntry &library : found.entries)
            if (!library.isBook() && !library.navigation.isEmpty())
                m_allSources.append(library.navigation);
        if (m_allSources.isEmpty()) {
            // No library to read: the first page as it is, after all.
            m_feed = root;
            emit feedChanged();
            fetchCovers();
            return;
        }
        shelves.first().url = m_allSources.first();
        // Each library is a shelf of its own once there is more than one.
        if (m_allSources.size() > 1)
            for (const OpdsEntry &library : found.entries)
                if (!library.isBook() && !library.navigation.isEmpty())
                    shelves.append({library.title, library.navigation});
        shelves.append(lists);
        m_shelves = shelves;
        showShelf(0);
        if (collections.isEmpty())
            return;
        fetchAside(collections, [this](const OpdsFeed &found) {
            for (const OpdsEntry &collection : found.entries)
                if (!collection.isBook() && !collection.navigation.isEmpty())
                    m_shelves.append({collection.title, collection.navigation});
            emit shelvesChanged();
        });
    });
    return true;
}

// A page fetched beside the one shown, such as the list of libraries.
void Catalogs::fetchAside(const QUrl &url, const std::function<void(const OpdsFeed &)> &done) {
    if (!Opds::sameSite(url, m_base))
        return;
    QNetworkRequest r = request(url);
    r.setRawHeader("Accept", "application/atom+xml, application/xml;q=0.9, */*;q=0.1");
    QNetworkReply *reply = m_network.get(r);
    m_coverReplies.append(reply);
    const QString catalog = m_current;
    connect(reply, &QNetworkReply::finished, this, [this, reply, done, catalog] {
        reply->deleteLater();
        m_coverReplies.removeAll(reply);
        if (catalog != m_current)
            return;
        if (reply->error() != QNetworkReply::NoError) {
            if (reply->error() != QNetworkReply::OperationCanceledError)
                setError(networkError(reply));
            return;
        }
        const OpdsFeed feed = Opds::parse(reply->read(MaxFeedBytes), reply->url());
        if (feed.error.isEmpty())
            done(feed);
    });
}

// Which folders hold a single book is kept beside the books, so a book
// opened once opens again offline, and shows as downloaded.
void Catalogs::loadSeries() {
    m_seriesBooks.clear();
    QFile file(bookDirectory(m_current) + "/folders.json");
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = o.begin(); it != o.end(); ++it)
        m_seriesBooks.insert(it.key(), QFileInfo(it.value().toString()).fileName());
}

void Catalogs::saveSeries() const {
    QJsonObject o;
    for (auto it = m_seriesBooks.cbegin(); it != m_seriesBooks.cend(); ++it)
        o.insert(it.key(), it.value());
    QDir().mkpath(bookDirectory(m_current));
    QSaveFile file(bookDirectory(m_current) + "/folders.json");
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(o).toJson());
        file.commit();
    }
}

void Catalogs::close() {
    cancel();
    resetShelves();
    m_seriesBooks.clear();
    m_current.clear();
    m_base.clear();
    m_history.clear();
    m_feed = {};
    m_searching.clear();
    m_searchTemplate.clear();
    emit browsingChanged();
    emit feedChanged();
}

void Catalogs::refresh() {
    if (!m_history.isEmpty())
        fetchFeed(m_history.last(), false);
}

void Catalogs::back() {
    if (m_history.size() < 2)
        return;
    m_history.removeLast();
    m_lastIsSearch = false;
    m_searching.clear();
    fetchFeed(m_history.last(), false);
}

void Catalogs::loadMore() {
    if (!m_feed.next.isEmpty() && !m_reply)
        fetchFeed(m_feed.next, true);
}

void Catalogs::search(const QString &terms) {
    const QString clean = terms.simplified();
    const QString pattern = !m_feed.searchTemplate.isEmpty() ? m_feed.searchTemplate : m_searchTemplate;
    if (clean.isEmpty() || pattern.isEmpty())
        return;
    const QUrl url = Opds::searchUrl(pattern, clean);
    if (!Opds::sameSite(url, m_base))
        return;
    m_searchTemplate = pattern;
    m_searching = clean;
    // Searches replace one another rather than piling up behind Back.
    if (m_lastIsSearch && m_history.size() > 1)
        m_history.removeLast();
    m_lastIsSearch = true;
    m_history.append(url);
    fetchFeed(url, false);
}

void Catalogs::cancel() {
    m_timeout.stop();
    if (m_reply) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
    if (m_download) {
        QNetworkReply *reply = m_download;
        m_download = nullptr;
        reply->abort();
        reply->deleteLater();
    }
    for (const QPointer<QNetworkReply> &reply : std::as_const(m_coverReplies))
        if (reply) {
            reply->abort();
            reply->deleteLater();
        }
    m_coverReplies.clear();
    emit busyChanged();
}

void Catalogs::clearError() { setError({}); }

void Catalogs::setError(const QString &error) {
    if (m_error == error)
        return;
    m_error = error;
    emit errorChanged();
}

void Catalogs::fetchFeed(const QUrl &url, bool append) {
    if (m_reply) {
        QNetworkReply *old = m_reply;
        m_reply = nullptr;
        old->abort();
        old->deleteLater();
    }
    clearError();
    m_atRoot = false;
    m_openSingle = false;
    // All books reads its libraries one after another; any other page
    // stands alone.
    if (!append)
        m_pending = !m_allSources.isEmpty() && url == m_allSources.first() ? m_allSources.mid(1) : QList<QUrl>();
    QNetworkRequest r = request(url);
    r.setRawHeader("Accept", "application/atom+xml, application/xml;q=0.9, */*;q=0.1");
    QNetworkReply *reply = m_network.get(r);
    m_reply = reply;
    m_timeout.start();
    connect(reply, &QNetworkReply::downloadProgress, this, [this, reply](qint64 received, qint64) {
        m_timeout.start();
        if (received > MaxFeedBytes)
            reply->abort();
    });
    // Read as the request is made, since fetchFeed's caller sets them after.
    connect(reply, &QNetworkReply::finished, this, [this, reply, append] { feedFinished(reply, append); });
    emit busyChanged();
}

void Catalogs::feedFinished(QNetworkReply *reply, bool append) {
    reply->deleteLater();
    if (reply != m_reply)
        return;
    m_reply = nullptr;
    m_timeout.stop();
    emit busyChanged();
    if (reply->error() != QNetworkReply::NoError) {
        if (reply->error() != QNetworkReply::OperationCanceledError)
            setError(networkError(reply));
        return;
    }
    const QUrl at = reply->url();
    OpdsFeed feed = Opds::parse(reply->readAll(), at);
    if (!feed.error.isEmpty()) {
        m_atRoot = m_openSingle = false;
        setError(tr("The library didn't answer with an OPDS catalogue. Check its address."));
        return;
    }
    const bool atRoot = std::exchange(m_atRoot, false);
    const bool single = std::exchange(m_openSingle, false);
    if (atRoot && setUpShelves(feed))
        return;
    // A folder with a single book in it is that book: it opens at once.
    if (single && !append && feed.entries.size() == 1 && feed.entries.first().isBook() && feed.next.isEmpty()) {
        if (m_history.size() > 1)
            m_history.removeLast();
        const OpdsEntry book = feed.entries.first();
        m_seriesBooks.insert(hashOf(m_singleFrom.toString(QUrl::FullyEncoded)), QFileInfo(bookPath(book)).fileName());
        saveSeries();
        emit feedChanged();
        if (QFileInfo::exists(bookPath(book)))
            emit bookReady(bookPath(book));
        else
            download(book);
        return;
    }
    // Folders of books omareader can't read, such as comics, are left out.
    feed.entries.removeIf([](const OpdsEntry &e) {
        const QString format = folderFormat(e);
        return !e.isBook() && !format.isEmpty() && !readableFormat(format);
    });
    // The next library follows the last page of the one before.
    if (feed.next.isEmpty() && !m_pending.isEmpty())
        feed.next = m_pending.takeFirst();
    if (append) {
        m_feed.entries.append(feed.entries);
        m_feed.next = feed.next;
    } else {
        // A search page may not repeat where to search; the first page said.
        if (feed.searchTemplate.isEmpty() && feed.searchDescription.isEmpty()) {
            feed.searchTemplate = m_feed.searchTemplate;
            feed.searchDescription = m_feed.searchDescription;
        }
        m_feed = feed;
    }
    emit feedChanged();
    if (m_feed.searchTemplate.isEmpty() && m_searchTemplate.isEmpty() && !m_feed.searchDescription.isEmpty())
        fetchSearchDescription();
    fetchCovers();
}

void Catalogs::fetchSearchDescription() {
    QNetworkReply *reply = m_network.get(request(m_feed.searchDescription));
    m_coverReplies.append(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_coverReplies.removeAll(reply);
        if (reply->error() != QNetworkReply::NoError)
            return;
        const QString found = Opds::searchTemplate(reply->read(MaxFeedBytes), reply->url());
        if (!found.isEmpty()) {
            m_searchTemplate = found;
            emit feedChanged();
        }
    });
}

QString Catalogs::coverPath(const QUrl &url) const {
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/catalog-covers/"
           + hashOf(url.toString(QUrl::FullyEncoded));
}

void Catalogs::fetchCovers() {
    int inFlight = 0;
    for (const QPointer<QNetworkReply> &r : std::as_const(m_coverReplies))
        inFlight += r ? 1 : 0;
    for (const OpdsEntry &entry : std::as_const(m_feed.entries)) {
        if (inFlight >= CoversAtOnce)
            return;
        const QUrl url = entry.cover;
        if (url.isEmpty() || m_coverFailed.contains(url.toString()) || QFileInfo::exists(coverPath(url)))
            continue;
        bool pending = false;
        for (const QPointer<QNetworkReply> &r : std::as_const(m_coverReplies))
            pending = pending || (r && r->property("cover").toString() == url.toString());
        if (pending)
            continue;
        QNetworkReply *reply = m_network.get(request(url));
        reply->setProperty("cover", url.toString());
        m_coverReplies.append(reply);
        ++inFlight;
        connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
            reply->deleteLater();
            m_coverReplies.removeAll(reply);
            const QByteArray data = reply->read(MaxCoverBytes + 1);
            if (reply->error() != QNetworkReply::NoError || data.isEmpty() || data.size() > MaxCoverBytes) {
                m_coverFailed.insert(url.toString());
            } else {
                const QString target = coverPath(url);
                QDir().mkpath(QFileInfo(target).absolutePath());
                QSaveFile file(target);
                if (file.open(QIODevice::WriteOnly)) {
                    file.write(data);
                    file.commit();
                }
                emit feedChanged();
            }
            fetchCovers();
        });
    }
}

QVariantList Catalogs::entries() const {
    QVariantList out;
    for (const OpdsEntry &e : m_feed.entries) {
        const QString cover = e.cover.isEmpty() ? QString() : coverPath(e.cover);
        // A folder that says it holds an EPUB or a PDF, as a Kavita series
        // does, is shown as the book it is.
        const QString format = e.isBook() ? e.format : folderFormat(e);
        const bool book = e.isBook() || readableFormat(format);
        const QString known = e.isBook() ? QString() : m_seriesBooks.value(hashOf(e.navigation.toString(QUrl::FullyEncoded)));
        const bool downloaded = e.isBook() ? QFileInfo::exists(bookPath(e))
                                           : !known.isEmpty() && QFileInfo::exists(bookDirectory(m_current) + "/" + known);
        out.append(QVariantMap{
            {"title", e.title},
            {"author", e.author},
            {"summary", e.summary},
            {"book", book},
            {"format", book ? format : QString()},
            {"cover", !cover.isEmpty() && QFileInfo::exists(cover) ? QUrl::fromLocalFile(cover).toString() : QString()},
            {"downloaded", downloaded},
        });
    }
    return out;
}

QString Catalogs::bookPath(const OpdsEntry &entry) const {
    return bookDirectory(m_current) + "/" + hashOf(entry.id).left(16) + "." + entry.format;
}

void Catalogs::openEntry(int index) {
    if (index < 0 || index >= m_feed.entries.size())
        return;
    const OpdsEntry entry = m_feed.entries.at(index);
    if (!entry.isBook()) {
        // A folder known to hold one book opens it, offline too.
        const QString known = m_seriesBooks.value(hashOf(entry.navigation.toString(QUrl::FullyEncoded)));
        if (!known.isEmpty() && QFileInfo::exists(bookDirectory(m_current) + "/" + known)) {
            emit bookReady(bookDirectory(m_current) + "/" + known);
            return;
        }
        m_lastIsSearch = false;
        m_history.append(entry.navigation);
        fetchFeed(entry.navigation, false);
        m_openSingle = true;
        m_singleFrom = entry.navigation;
        return;
    }
    const QString path = bookPath(entry);
    if (QFileInfo::exists(path)) {
        emit bookReady(path);
        return;
    }
    download(entry);
}

void Catalogs::download(const OpdsEntry &entry) {
    if (m_download)
        return;
    clearError();
    const QString target = bookPath(entry);
    QDir().mkpath(QFileInfo(target).absolutePath());
    auto file = std::make_shared<QSaveFile>(target);
    // The first bytes, to check that what came is the book.
    auto head = std::make_shared<QByteArray>();
    if (!file->open(QIODevice::WriteOnly)) {
        setError(tr("The book couldn't be saved."));
        return;
    }
    QNetworkReply *reply = m_network.get(request(entry.acquisition));
    m_download = reply;
    m_downloadTitle = entry.title;
    m_downloadProgress = 0;
    m_timeout.start();
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, file, head] {
        m_timeout.start();
        const QByteArray data = reply->readAll();
        if (head->size() < 8)
            head->append(data.left(8 - head->size()));
        file->write(data);
        if (file->size() > m_maxBookBytes) {
            setError(tr("The book is too big to download."));
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        m_downloadProgress = total > 0 ? double(received) / double(total) : 0;
        emit progressChanged();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, head, target, format = entry.format] {
        reply->deleteLater();
        const bool current = reply == m_download;
        m_download = nullptr;
        m_timeout.stop();
        emit busyChanged();
        if (!current || reply->error() != QNetworkReply::NoError) {
            file->cancelWriting();
            if (current && reply->error() != QNetworkReply::OperationCanceledError)
                setError(networkError(reply));
            return;
        }
        const QByteArray rest = reply->readAll();
        if (head->size() < 8)
            head->append(rest.left(8 - head->size()));
        file->write(rest);
        // What came must be the book it said it was, not a sign-in page.
        const bool looksRight = format == "pdf" ? head->startsWith("%PDF") : head->startsWith("PK");
        if (!looksRight) {
            file->cancelWriting();
            setError(tr("The library sent something other than the book."));
            return;
        }
        if (!file->commit()) {
            setError(tr("The book couldn't be saved."));
            return;
        }
        emit feedChanged();
        emit bookReady(target);
    });
    emit busyChanged();
}

QString Catalogs::networkError(QNetworkReply *reply) const {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 401 || status == 403)
        return tr("The library refused the key in its address. Copy the address again from the library.");
    if (status == 404)
        return tr("The library has no page there any more.");
    if (status >= 500)
        return tr("The library had a problem answering (HTTP %1).").arg(status);
    if (status >= 400)
        return tr("The library refused the request (HTTP %1).").arg(status);
    switch (reply->error()) {
    case QNetworkReply::HostNotFoundError:
        return tr("The library's server wasn't found. Check the address and your connection.");
    case QNetworkReply::ConnectionRefusedError:
        return tr("The library's server refused the connection. Is it running?");
    case QNetworkReply::SslHandshakeFailedError:
        return tr("The library's secure connection couldn't be checked.");
    case QNetworkReply::InsecureRedirectError:
    case QNetworkReply::TooManyRedirectsError:
        return tr("The library tried to send the request somewhere else.");
    case QNetworkReply::OperationCanceledError:
        return tr("The library stopped answering.");
    default:
        return tr("The library couldn't be reached.");
    }
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_catalogs.cpp"

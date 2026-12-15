#include "progresssync.h"

#include "catalogs.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QUuid>

ProgressSync::ProgressSync(Catalogs *catalogs, QObject *parent) : QObject(parent), m_catalogs(catalogs) {
    m_network.setCookieJar(nullptr);
    m_network.setCache(nullptr);
    m_timer.setSingleShot(true);
    m_timer.setInterval(60000);
    connect(&m_timer, &QTimer::timeout, this, &ProgressSync::push);
    QSettings settings;
    m_deviceId = settings.value("sync/deviceId").toString();
    if (m_deviceId.isEmpty()) {
        m_deviceId = QUuid::createUuid().toString(QUuid::Id128);
        settings.setValue("sync/deviceId", m_deviceId);
    }
}

QString ProgressSync::partialMd5(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash md5(QCryptographicHash::Md5);
    constexpr qint64 step = 1024, size = 1024;
    for (int i = -1; i < 10; ++i) {
        // KOReader shifts by 2i bits in 32-bit arithmetic, so the first
        // read (i = -1) lands at the start of the file.
        const qint64 offset = i < 0 ? 0 : step << (2 * i);
        if (!file.seek(offset))
            break;
        const QByteArray chunk = file.read(size);
        if (chunk.isEmpty())
            break;
        md5.addData(chunk);
    }
    return QString::fromLatin1(md5.result().toHex());
}

QUrl ProgressSync::endpoint(const QString &opdsAddress) {
    static const QRegularExpression kavita("^(https?://[^?#]*?)/api/opds/([^/?#]+)", QRegularExpression::CaseInsensitiveOption);
    const auto match = kavita.match(opdsAddress);
    if (!match.hasMatch())
        return {};
    return QUrl(match.captured(1) + "/api/koreader/" + match.captured(2));
}

QString ProgressSync::position(const Book &book, int sentence) {
    if (sentence < 0 || sentence >= book.sentenceCount())
        return {};
    const Sentence &s = book.sentences.at(sentence);
    const int part = book.chapters.at(s.chapter).paragraphs.at(s.paragraph).part;
    if (part < 0)
        return {};
    if (book.format == "pdf")
        return QString::number(part + 1);
    return QStringLiteral("/body/DocFragment[%1].0").arg(part + 1);
}

int ProgressSync::sentenceAt(const Book &book, const QString &position, double percentage) {
    int part = -1;
    static const QRegularExpression fragment("DocFragment\\[(\\d+)\\]");
    static const QRegularExpression page("^\\s*(\\d+)\\s*$");
    if (const auto m = fragment.match(position); m.hasMatch() && book.format != "pdf")
        part = m.captured(1).toInt() - 1;
    else if (const auto p = page.match(position); p.hasMatch() && book.format == "pdf")
        part = p.captured(1).toInt() - 1;
    if (part >= 0) {
        // The first paragraph from that part, or the first one after it
        // when that part had nothing to read.
        for (int c = 0; c < book.chapters.size(); ++c) {
            const auto &paragraphs = book.chapters.at(c).paragraphs;
            for (int p = 0; p < paragraphs.size(); ++p)
                if (paragraphs.at(p).part >= part) {
                    const int found = book.sentenceAt(c, p);
                    if (found >= 0)
                        return found;
                }
        }
    }
    if (percentage > 0 && book.sentenceCount() > 0)
        return qBound(0, int(percentage * book.sentenceCount()), book.sentenceCount() - 1);
    return -1;
}

QNetworkRequest ProgressSync::request(const QString &path) const {
    QNetworkRequest r(QUrl(m_endpoint.toString() + path));
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
    r.setHeader(QNetworkRequest::UserAgentHeader, "omareader/" + QCoreApplication::applicationVersion());
    r.setRawHeader("Accept", "application/vnd.koreader.v1+json");
    r.setTransferTimeout(30000);
    return r;
}

void ProgressSync::bookOpened(BookPtr book, int sentence) {
    flush();
    m_timer.stop();
    if (m_pull) {
        m_pull->abort();
        m_pull = nullptr;
    }
    setOffer({}, -1);
    m_book = std::move(book);
    m_endpoint.clear();
    m_hash.clear();
    m_sent.clear();
    m_sentence = sentence;
    if (!m_book || !m_catalogs)
        return;
    const QString catalog = m_catalogs->catalogOf(m_book->path);
    if (catalog.isEmpty())
        return;
    m_endpoint = endpoint(m_catalogs->address(catalog));
    if (m_endpoint.isEmpty())
        return;
    m_hash = partialMd5(m_book->path);
    m_sent = position(*m_book, sentence);
    pull();
}

void ProgressSync::reading(int sentence) {
    if (!m_book || m_endpoint.isEmpty() || sentence == m_sentence)
        return;
    m_sentence = sentence;
    // A place further on than Kavita's makes its offer moot.
    if (m_offerSentence >= 0 && sentence >= m_offerSentence)
        setOffer({}, -1);
    if (!m_timer.isActive())
        m_timer.start();
}

void ProgressSync::flush() {
    m_timer.stop();
    push();
}

void ProgressSync::push() {
    if (!m_book || m_endpoint.isEmpty() || m_hash.isEmpty())
        return;
    const QString place = position(*m_book, m_sentence);
    if (place.isEmpty() || place == m_sent)
        return;
    m_sent = place;
    const double percentage = m_book->sentenceCount() > 0 ? double(m_sentence) / m_book->sentenceCount() : 0;
    const QJsonObject body{{"document", m_hash},
                           {"progress", place},
                           {"percentage", percentage},
                           {"device", "omareader"},
                           {"device_id", m_deviceId}};
    QNetworkRequest r = request("/syncs/progress");
    r.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    QNetworkReply *reply = m_network.put(r, QJsonDocument(body).toJson(QJsonDocument::Compact));
    ++m_sending;
    // Kavita says nothing useful back; a place it couldn't take is sent
    // again with the next change.
    connect(reply, &QNetworkReply::finished, this, [this, reply, place] {
        reply->deleteLater();
        --m_sending;
        if (reply->error() != QNetworkReply::NoError && m_sent == place)
            m_sent.clear();
    });
}

bool ProgressSync::waitForSent(int milliseconds) {
    QElapsedTimer clock;
    clock.start();
    while (m_sending > 0 && clock.elapsed() < milliseconds)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    return m_sending == 0;
}

void ProgressSync::pull() {
    QNetworkReply *reply = m_network.get(request("/syncs/progress/" + m_hash));
    m_pull = reply;
    const BookPtr book = m_book;
    connect(reply, &QNetworkReply::finished, this, [this, reply, book] {
        reply->deleteLater();
        if (reply != m_pull || book != m_book)
            return;
        m_pull = nullptr;
        // Kavita answers 400 for a book it hasn't hashed yet: nothing to offer.
        if (reply->error() != QNetworkReply::NoError)
            return;
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        if (o.value("device_id").toString() == m_deviceId)
            return;
        const QString place = o.value("progress").toString();
        const double percentage = o.value("percentage").toDouble();
        const int target = sentenceAt(*m_book, place, percentage);
        if (target < 0 || target <= m_sentence)
            return;
        // Only a different part of the book counts: the start of the part
        // already being read is not further on.
        if (position(*m_book, target) == position(*m_book, m_sentence) && !place.isEmpty())
            return;
        const Sentence &s = m_book->sentences.at(target);
        setOffer({{"percent", qRound(100.0 * target / qMax(1, m_book->sentenceCount()))},
                  {"chapterTitle", m_book->chapters.at(s.chapter).title}},
                 target);
    });
}

void ProgressSync::setOffer(const QVariantMap &offer, int sentence) {
    if (offer == m_offer && sentence == m_offerSentence)
        return;
    m_offer = offer;
    m_offerSentence = sentence;
    emit offerChanged();
}

void ProgressSync::acceptOffer() {
    const int target = m_offerSentence;
    setOffer({}, -1);
    if (target >= 0)
        emit jumpRequested(target);
}

void ProgressSync::dismissOffer() { setOffer({}, -1); }

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_progresssync.cpp"

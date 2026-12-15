#include "opds.h"

#include <QRegularExpression>
#include <QXmlStreamReader>

namespace {

const QString AcquisitionRel = QStringLiteral("http://opds-spec.org/acquisition");
const QString ImageRel = QStringLiteral("http://opds-spec.org/image");
const QString ThumbnailRel = QStringLiteral("http://opds-spec.org/image/thumbnail");

QString formatOf(const QString &type) {
    const QString t = type.section(';', 0, 0).trimmed().toLower();
    if (t == "application/epub+zip")
        return "epub";
    if (t == "application/pdf")
        return "pdf";
    return {};
}

bool isFeed(const QString &type) { return type.section(';', 0, 0).trimmed().toLower() == "application/atom+xml"; }

// Resolves a search template, keeping its {placeholders} as they are
// rather than percent-encoded.
QString resolveTemplate(const QString &href, const QUrl &base) {
    QString text = href;
    text.replace('{', "OMAREADEROPEN").replace('}', "OMAREADERCLOSE");
    const QUrl url = base.resolved(QUrl(text.trimmed()));
    if (!Opds::sameSite(url, base))
        return {};
    return url.toString(QUrl::FullyEncoded).replace("OMAREADEROPEN", "{").replace("OMAREADERCLOSE", "}")
        .replace("%3F}", "?}");
}

QUrl resolve(const QString &href, const QUrl &base) {
    if (href.trimmed().isEmpty())
        return {};
    const QUrl url = base.resolved(QUrl(href.trimmed()));
    return Opds::sameSite(url, base) ? url : QUrl();
}

// Reads an element's text, including any markup inside it as text.
QString textOf(QXmlStreamReader &xml) {
    return xml.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
}

void readLink(QXmlStreamReader &xml, OpdsEntry &entry, QUrl &thumbnail, QUrl &image, const QUrl &base) {
    const auto a = xml.attributes();
    const QString rel = a.value("rel").toString(), type = a.value("type").toString();
    const QUrl url = resolve(a.value("href").toString(), base);
    if (url.isEmpty())
        return;
    if (rel.startsWith(AcquisitionRel)) {
        const QString format = formatOf(type);
        // EPUB before PDF when a book comes as both: it reflows as written.
        if (!format.isEmpty() && (entry.format.isEmpty() || (entry.format == "pdf" && format == "epub"))) {
            entry.acquisition = url;
            entry.format = format;
        }
    } else if (rel == ThumbnailRel) {
        thumbnail = url;
    } else if (rel == ImageRel) {
        image = url;
    } else if (isFeed(type) && entry.navigation.isEmpty()) {
        entry.navigation = url;
    }
}

OpdsEntry readEntry(QXmlStreamReader &xml, const QUrl &base) {
    OpdsEntry entry;
    QUrl thumbnail, image;
    QString content;
    while (xml.readNextStartElement()) {
        const auto name = xml.name();
        if (name == u"id")
            entry.id = textOf(xml);
        else if (name == u"title")
            entry.title = textOf(xml);
        else if (name == u"author") {
            while (xml.readNextStartElement()) {
                if (xml.name() == u"name" && entry.author.isEmpty())
                    entry.author = textOf(xml);
                else
                    xml.skipCurrentElement();
            }
        } else if (name == u"summary")
            entry.summary = textOf(xml);
        else if (name == u"content")
            content = textOf(xml);
        else if (name == u"link") {
            readLink(xml, entry, thumbnail, image, base);
            xml.skipCurrentElement();
        } else
            xml.skipCurrentElement();
    }
    if (entry.summary.isEmpty())
        entry.summary = content;
    entry.cover = !thumbnail.isEmpty() ? thumbnail : image;
    if (entry.id.isEmpty())
        entry.id = entry.isBook() ? entry.acquisition.toString() : entry.navigation.toString();
    return entry;
}

}

namespace Opds {

bool sameSite(const QUrl &a, const QUrl &b) {
    return a.isValid() && b.isValid() && a.scheme().compare(b.scheme(), Qt::CaseInsensitive) == 0
           && a.host().compare(b.host(), Qt::CaseInsensitive) == 0
           && a.port(a.scheme() == "https" ? 443 : 80) == b.port(b.scheme() == "https" ? 443 : 80);
}

OpdsFeed parse(const QByteArray &data, const QUrl &base) {
    OpdsFeed feed;
    QXmlStreamReader xml(data);
    if (!xml.readNextStartElement() || xml.name() != u"feed") {
        feed.error = QStringLiteral("not an OPDS feed");
        return feed;
    }
    while (xml.readNextStartElement()) {
        const auto name = xml.name();
        if (name == u"title") {
            feed.title = textOf(xml);
        } else if (name == u"link") {
            const auto a = xml.attributes();
            const QString rel = a.value("rel").toString(), type = a.value("type").toString();
            const QString href = a.value("href").toString();
            if (rel == "next") {
                feed.next = resolve(href, base);
            } else if (rel == "search") {
                if (href.contains("{searchTerms}")) {
                    feed.searchTemplate = resolveTemplate(href, base);
                } else if (feed.searchDescription.isEmpty()) {
                    feed.searchDescription = resolve(href, base);
                }
            }
            xml.skipCurrentElement();
        } else if (name == u"entry") {
            const OpdsEntry entry = readEntry(xml, base);
            if (entry.isBook() || !entry.navigation.isEmpty())
                feed.entries.append(entry);
        } else {
            xml.skipCurrentElement();
        }
    }
    if (xml.hasError() && feed.entries.isEmpty())
        feed.error = xml.errorString();
    return feed;
}

QString searchTemplate(const QByteArray &description, const QUrl &base) {
    QXmlStreamReader xml(description);
    QString fallback;
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement || xml.name() != u"Url")
            continue;
        const QString type = xml.attributes().value("type").toString();
        const QString href = xml.attributes().value("template").toString();
        if (!href.contains("{searchTerms}"))
            continue;
        const QString resolved = resolveTemplate(href, base);
        if (resolved.isEmpty())
            continue;
        if (isFeed(type))
            return resolved;
        if (fallback.isEmpty())
            fallback = resolved;
    }
    return fallback;
}

QUrl searchUrl(const QString &searchTemplate, const QString &terms) {
    const QString encoded = QString::fromUtf8(QUrl::toPercentEncoding(terms.simplified()));
    QString url = searchTemplate;
    url.replace("{searchTerms}", encoded);
    // Optional OpenSearch parameters we don't fill in are left empty.
    static const QRegularExpression optional("\\{[A-Za-z:]+\\?\\}");
    url.replace(optional, QString());
    return QUrl(url, QUrl::StrictMode);
}

QString displayAddress(const QUrl &url) {
    QUrl shown = url.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment);
    // Kavita's address ends in the reader's key: show only its start.
    static const QRegularExpression key("(/api/opds/)([^/]{4})[^/]*", QRegularExpression::CaseInsensitiveOption);
    QString text = shown.toString();
    text.replace(key, "\\1\\2…");
    return text;
}

}

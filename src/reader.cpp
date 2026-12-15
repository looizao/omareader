#include "reader.h"

#include "progresssync.h"

#include "annotations.h"
#include "bookloader.h"
#include "exporter.h"
#include "filepicker.h"
#include "library.h"
#include "narrator.h"
#include "stats.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QFileInfo>
#include <QSettings>
#include <QUrl>
#include <QtConcurrent>
#include <cmath>
#include <tuple>

Reader::Reader(Library *library, Narrator *narrator, FilePicker *picker, QObject *parent)
    : QObject(parent), m_library(library), m_narrator(narrator), m_picker(picker) {
    QSettings settings;
    m_fontSize = qBound(12, settings.value("reader/fontSize", 20).toInt(), 48);
    m_lineHeight = qBound(1.0, settings.value("reader/lineHeight", 1.5).toDouble(), 2.4);
    m_contentWidth = qBound(420, settings.value("reader/contentWidth", 720).toInt(), 1600);
    m_serif = settings.value("reader/serif", true).toBool();
    m_focusMode = settings.value("reader/focusMode", false).toBool();
    m_fadeRead = settings.value("reader/fadeRead", true).toBool();
    m_steadyLine = settings.value("reader/steadyLine", true).toBool();
    m_hideControls = settings.value("reader/hideControls", true).toBool();
    // A choice saved by another version, or edited by hand, falls back to the default.
    auto choice = [&](const char *key, const QStringList &allowed, const QString &fallback) {
        const QString value = settings.value(key, fallback).toString();
        return allowed.contains(value) ? value : fallback;
    };
    m_spotlight = choice("reader/spotlight", spotlights(), m_spotlight);
    m_highlight = choice("reader/highlight", highlights(), m_highlight);
    m_highlightStrength = choice("reader/highlightStrength", strengths(), m_highlightStrength);

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(800);
    connect(&m_saveTimer, &QTimer::timeout, this, &Reader::saveNow);

    connect(&m_loader, &QFutureWatcher<std::pair<std::shared_ptr<Book>, QString>>::finished, this, [this] {
        const auto [book, error] = m_loader.result();
        m_loading = false;
        m_cancelLoad.reset();
        if (m_pagesToRecognise) {
            m_pagesRecognised = m_pagesToRecognise = 0;
            emit recognitionChanged();
        }
        emit loadingChanged();
        if (!book) {
            setError(error);
            return;
        }
        openBook(book);
    });

    if (m_picker) {
        connect(m_picker, &FilePicker::openSelected, this, [this](const QUrl &url) { open(url.toString()); });
        connect(m_picker, &FilePicker::failed, this, &Reader::setError);
    }
    if (m_narrator) {
        connect(m_narrator, &Narrator::positionChanged, this, &Reader::followNarrator);
        // The time left is at the voice's speed.
        connect(m_narrator, &Narrator::speedChanged, this, &Reader::progressChanged);
    }
    connect(this, &Reader::progressChanged, this, &Reader::bookmarkedChanged);
}

Reader::~Reader() {
    // Recognising a scanned book can take minutes; quitting doesn't wait.
    if (m_cancelLoad)
        m_cancelLoad->store(true);
    if (m_loader.isRunning())
        m_loader.waitForFinished();
    saveNow();
}

QStringList Reader::chapterTitles() const {
    QStringList titles;
    if (m_book)
        for (const auto &c : m_book->chapters)
            titles.append(c.title);
    return titles;
}

QString Reader::chapterTitle() const {
    return m_book && m_chapter < m_book->chapters.size() ? m_book->chapters.at(m_chapter).title : QString();
}

double Reader::progress() const {
    if (!m_book || m_book->sentenceCount() < 2)
        return 0;
    return qBound(0.0, double(m_sentence) / (m_book->sentenceCount() - 1), 1.0);
}

int Reader::audioMinutes(double speed) const {
    if (!m_book)
        return 0;
    // Both voices speak about 160 words a minute at normal speed.
    return int(std::ceil(m_book->wordCount() / (160.0 * qBound(0.5, speed, 2.0))));
}

void Reader::exportAudio() {
    if (!m_book || !m_exporter || m_exporter->running())
        return;
    Exporter::Options options;
    // The export keeps a copy of the voice as it is now; changing the voice
    // while it runs only affects listening.
    if (m_narrator) {
        m_narrator->refreshSetup();
        options.synthesis = m_narrator->synthesisOptions();
    } else {
        options.synthesis = Synthesis::optionsFor(VoiceSettings::loadSelected());
    }
    options.layout = Exporter::Layout(m_exporter->layout());
    options.format = Exporter::Format(m_exporter->format());
    options.folder = m_exporter->folder();
    m_exporter->start(m_book, options);
}

int Reader::minutesLeftInChapter() const {
    if (!m_book || m_chapter >= m_book->chapterFirstSentence.size())
        return 0;
    const int end = m_chapter + 1 < m_book->chapterFirstSentence.size() ? m_book->chapterFirstSentence.at(m_chapter + 1)
                                                                         : m_book->sentenceCount();
    int words = 0;
    for (int i = qMax(m_sentence, m_book->chapterFirstSentence.at(m_chapter)); i < end; ++i)
        words += int(m_book->sentences.at(i).words.size());
    // Both voices speak about 160 words a minute at normal speed.
    const double speed = m_narrator ? m_narrator->speed() : 1.0;
    return int(std::ceil(words / (160.0 * speed)));
}

int Reader::minutesLeft() const {
    if (!m_book || m_wordsBefore.size() != m_book->sentenceCount() + 1)
        return 0;
    const int words = m_wordsBefore.last() - m_wordsBefore.at(qBound(0, m_sentence, m_book->sentenceCount()));
    // Both voices speak about 160 words a minute at normal speed.
    const double speed = m_narrator ? m_narrator->speed() : 1.0;
    return int(std::ceil(words / (160.0 * speed)));
}

void Reader::setProgressSync(ProgressSync *sync) {
    m_sync = sync;
    if (!m_sync)
        return;
    // A pause or a stop is a good moment to tell Kavita where the reading is.
    if (m_narrator)
        connect(m_narrator, &Narrator::stateChanged, m_sync, [this] {
            if (m_narrator->state() == Narrator::Paused || m_narrator->state() == Narrator::Stopped) {
                saveNow();
                m_sync->flush();
            }
        });
    connect(m_sync, &ProgressSync::jumpRequested, this, [this](int sentence) {
        if (!m_book || sentence < 0 || sentence >= m_book->sentenceCount())
            return;
        const Sentence &s = m_book->sentences.at(sentence);
        goTo(s.chapter, s.paragraph, s.start);
    });
}

void Reader::setStats(ReadingStats *stats) {
    m_stats = stats;
    if (!m_stats)
        return;
    if (m_narrator) {
        connect(m_narrator, &Narrator::stateChanged, m_stats,
                [this] { m_stats->setListening(m_narrator->state() == Narrator::Playing); });
        connect(m_narrator, &Narrator::heard, m_stats, &ReadingStats::addHeard);
    }
    // A book removed from the library takes its time with it.
    if (m_library)
        connect(m_library, &Library::removed, m_stats, &ReadingStats::forget);
}

bool Reader::isUrlOrPath(const QString &text) {
    return text.startsWith("file:") || text.startsWith('/') || text.startsWith('~');
}

void Reader::open(const QString &pathOrUrl) {
    QString path = pathOrUrl.trimmed();
    if (path.startsWith("file:"))
        path = QUrl(path).toLocalFile();
    else if (path.startsWith("~/"))
        path = QDir::homePath() + path.mid(1);
    if (path.isEmpty())
        return;
    path = QFileInfo(path).absoluteFilePath();
    if (m_loading)
        return;
    if (m_book && m_book->path == path)
        return;
    setError({});
    m_loadingPath = path;
    m_loading = true;
    const auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_cancelLoad = cancel;
    emit loadingChanged();
    PdfOcr::Control control;
    control.cancel = cancel.get();
    control.progress = [this, cancel](int done, int total) {
        QMetaObject::invokeMethod(this, [this, cancel, done, total] {
            if (m_cancelLoad != cancel || (done == m_pagesRecognised && total == m_pagesToRecognise))
                return;
            m_pagesRecognised = done;
            m_pagesToRecognise = total;
            emit recognitionChanged();
        }, Qt::QueuedConnection);
    };
    m_loader.setFuture(QtConcurrent::run([path, control, cancel] {
        QString error;
        auto book = BookLoader::load(path, &error, control);
        // Hashing a large book takes a moment, so it's done here rather
        // than when the window shows it. A scanned one was hashed already,
        // to find its recognised text.
        if (book && book->fingerprint.isEmpty())
            book->fingerprint = Annotations::fingerprint(path);
        return std::make_pair(book, error);
    }));
}

void Reader::cancelLoading() {
    if (m_cancelLoad)
        m_cancelLoad->store(true);
}

void Reader::openDialog() {
    if (m_picker)
        m_picker->openBook();
}

bool Reader::addText(const QString &title, const QString &text, const QString &source, const QString &author) {
    if (!m_library || m_loading)
        return false;
    const QString path = m_library->addText(title, text, source, author);
    if (path.isEmpty()) {
        if (!text.trimmed().isEmpty())
            setError(tr("The text couldn't be saved in %1.").arg(m_library->textDirectory()));
        return false;
    }
    open(path);
    return true;
}

// Where a saved place's text is: at its saved place when it is still there,
// otherwise nearest to it, in its chapter first, then the chapters around.
// False when the entry has no text kept, or the text is gone.
static bool findAnchor(const Book &book, const LibraryEntry &entry, int *chapter, int *paragraph, int *offset) {
    if (entry.anchor.isEmpty() || book.chapters.isEmpty())
        return false;
    const int home = qBound(0, entry.chapter, int(book.chapters.size()) - 1);
    QList<int> chapters{home};
    for (int distance = 1; distance < book.chapters.size(); ++distance)
        for (int c : {home - distance, home + distance})
            if (c >= 0 && c < book.chapters.size())
                chapters.append(c);
    for (int c : std::as_const(chapters)) {
        const auto &paragraphs = book.chapters.at(c).paragraphs;
        const int near = c == entry.chapter ? qBound(0, entry.paragraph, int(paragraphs.size()) - 1) : 0;
        int best = -1, bestAt = -1;
        for (int p = 0; p < paragraphs.size(); ++p) {
            const QString &text = paragraphs.at(p).text;
            const int at = c == entry.chapter && p == entry.paragraph && entry.offset >= 0
                                   && QStringView(text).mid(qMin(int(text.size()), entry.offset)).startsWith(entry.anchor)
                               ? entry.offset
                               : int(text.indexOf(entry.anchor));
            if (at >= 0 && (best < 0 || qAbs(p - near) < qAbs(best - near))) {
                best = p;
                bestAt = at;
            }
        }
        if (best >= 0) {
            *chapter = c;
            *paragraph = best;
            *offset = bestAt;
            return true;
        }
    }
    return false;
}

void Reader::openBook(BookPtr book) {
    saveNow();
    if (m_narrator)
        m_narrator->setBook(book);
    m_book = std::move(book);
    m_wordsBefore.clear();
    if (m_book) {
        m_wordsBefore.reserve(m_book->sentenceCount() + 1);
        int words = 0;
        for (const Sentence &s : m_book->sentences) {
            m_wordsBefore.append(words);
            words += int(s.words.size());
        }
        m_wordsBefore.append(words);
    }
    if (m_stats)
        m_stats->setBook(m_book ? m_book->path : QString(), m_book ? m_book->title : QString());
    int chapter = 0, paragraph = 0;
    m_sentence = 0;
    if (m_library && m_book) {
        const bool known = m_library->contains(m_book->path);
        const LibraryEntry entry = m_library->entry(m_book->path);
        m_library->opened(*m_book);
        // Resume where reading stopped, if the book still has that place.
        int offset = entry.offset;
        if (known && findAnchor(*m_book, entry, &chapter, &paragraph, &offset)) {
            m_sentence = qMax(0, m_book->sentenceAt(chapter, paragraph, offset));
        } else if (known && entry.chapter < m_book->chapters.size()) {
            chapter = entry.chapter;
            paragraph = qBound(0, entry.paragraph, int(m_book->chapters.at(chapter).paragraphs.size()) - 1);
            // The offset finds the exact sentence; older entries only have
            // the sentence number.
            if (entry.offset >= 0)
                m_sentence = qMax(0, m_book->sentenceAt(chapter, paragraph, entry.offset));
            else
                m_sentence = entry.sentenceCount == m_book->sentenceCount()
                                 ? qBound(0, entry.sentence, m_book->sentenceCount() - 1)
                                 : qMax(0, m_book->sentenceAt(chapter, paragraph));
        }
    }
    if (m_annotations)
        m_annotations->setBook(m_book);
    if (m_sync)
        m_sync->bookOpened(m_book, m_sentence);
    clearSearch();
    emit bookChanged();
    setChapter(chapter, paragraph);
    emit progressChanged();
}

void Reader::closeBook() {
    saveNow();
    if (m_sync)
        m_sync->bookOpened(nullptr, -1);
    if (m_narrator) {
        m_narrator->stop();
        m_narrator->setBook(nullptr);
    }
    m_book.reset();
    m_wordsBefore.clear();
    if (m_stats)
        m_stats->setBook({});
    if (m_annotations)
        m_annotations->setBook(nullptr);
    clearSearch();
    m_paragraphs.clear();
    m_chapter = 0;
    m_anchorParagraph = 0;
    emit bookChanged();
    emit chapterChanged();
}

void Reader::setChapter(int chapter, int anchorParagraph) {
    if (!m_book)
        return;
    chapter = qBound(0, chapter, int(m_book->chapters.size()) - 1);
    m_chapter = chapter;
    m_anchorParagraph = anchorParagraph;
    m_paragraphs.clear();
    for (const auto &p : m_book->chapters.at(chapter).paragraphs) {
        QVariantList styles;
        for (const TextStyle &style : p.styles)
            styles.append(QVariantMap{{"start", style.start}, {"length", style.length}, {"flags", style.flags}});
        m_paragraphs.append(QVariantMap{{"text", p.text}, {"level", p.level}, {"styles", styles}, {"note", p.note}});
    }
    if (m_annotations)
        m_annotations->setChapter(chapter);
    emit chapterChanged();
}

void Reader::goToChapter(int chapter) {
    if (!m_book || chapter < 0 || chapter >= m_book->chapters.size())
        return;
    // Jumping elsewhere ends the narration rather than pulling the view back.
    if (m_narrator && m_narrator->active() && m_narrator->chapter() != chapter)
        m_narrator->stop();
    m_sentence = qMax(0, m_book->chapterFirstSentence.value(chapter));
    setChapter(chapter, 0);
    emit progressChanged();
    m_saveTimer.start();
    if (m_stats)
        m_stats->noteActivity();
}

void Reader::goTo(int chapter, int paragraph, int offset) {
    if (!m_book || chapter < 0 || chapter >= m_book->chapters.size())
        return;
    paragraph = qBound(0, paragraph, qMax(0, int(m_book->chapters.at(chapter).paragraphs.size()) - 1));
    // The place asked for, not where the voice is.
    if (m_narrator && m_narrator->active())
        m_narrator->stop();
    m_sentence = qMax(0, m_book->sentenceAt(chapter, paragraph, offset));
    setChapter(chapter, paragraph);
    emit progressChanged();
    m_saveTimer.start();
    if (m_stats)
        m_stats->noteActivity();
}

void Reader::setAnnotations(Annotations *annotations) {
    m_annotations = annotations;
    if (m_annotations)
        connect(m_annotations, &Annotations::changed, this, &Reader::bookmarkedChanged);
}

bool Reader::bookmarked() const {
    if (!m_book || !m_annotations || m_sentence >= m_book->sentenceCount())
        return false;
    const Sentence &s = m_book->sentences.at(m_sentence);
    return m_annotations->hasBookmark(s.chapter, s.paragraph);
}

void Reader::toggleBookmark() {
    if (!m_book || !m_annotations || m_book->sentenceCount() == 0)
        return;
    int sentence = qBound(0, m_sentence, m_book->sentenceCount() - 1);
    // The place is the chapter in view, even before the view settles on a
    // paragraph in it.
    if (m_book->sentences.at(sentence).chapter != m_chapter)
        sentence = m_book->sentenceAt(m_chapter, m_anchorParagraph);
    if (sentence < 0)
        return;
    const Sentence &s = m_book->sentences.at(sentence);
    m_annotations->toggleBookmark(s.chapter, s.paragraph, s.start);
}

QString Reader::passage(int paragraph, int start, int endParagraph, int end) const {
    if (!m_book)
        return {};
    if (endParagraph < paragraph || (endParagraph == paragraph && end < start)) {
        std::swap(paragraph, endParagraph);
        std::swap(start, end);
    }
    return Annotations::passage(*m_book, m_chapter, paragraph, start, endParagraph, end);
}

void Reader::copyPassage(int paragraph, int start, int endParagraph, int end) const {
    const QString text = passage(paragraph, start, endParagraph, end);
    if (!text.isEmpty())
        QGuiApplication::clipboard()->setText(text);
}

void Reader::copyText(const QString &text) const {
    if (!text.isEmpty())
        QGuiApplication::clipboard()->setText(text);
}

void Reader::nextChapter() { goToChapter(m_chapter + 1); }
void Reader::previousChapter() { goToChapter(m_chapter - 1); }

void Reader::setVisibleParagraph(int paragraph) {
    if (!m_book || (m_narrator && m_narrator->active()))
        return;
    const int current = m_sentence < m_book->sentenceCount() ? m_book->sentences.at(m_sentence).paragraph : -1;
    const bool sameChapter = m_sentence < m_book->sentenceCount() && m_book->sentences.at(m_sentence).chapter == m_chapter;
    if (sameChapter && current == paragraph)
        return;
    const int sentence = m_book->sentenceAt(m_chapter, paragraph);
    if (sentence < 0)
        return;
    m_sentence = sentence;
    m_anchorParagraph = paragraph;
    emit progressChanged();
    m_saveTimer.start();
    if (m_stats)
        m_stats->noteActivity();
}

void Reader::readFrom(int paragraph, int offset) {
    if (!m_book || !m_narrator)
        return;
    const int sentence = m_book->sentenceAt(m_chapter, paragraph, offset);
    if (sentence < 0)
        return;
    m_sentence = sentence;
    m_narrator->play(sentence);
}

int Reader::startingSentence() const {
    if (!m_book)
        return -1;
    int from = m_sentence;
    if (from >= m_book->sentenceCount() || m_book->sentences.at(from).chapter != m_chapter)
        from = qMax(0, m_book->sentenceAt(m_chapter, m_anchorParagraph));
    return from;
}

void Reader::togglePlay() {
    if (!m_book || !m_narrator)
        return;
    // Starting fresh reads from the saved place when it's on this chapter,
    // otherwise from the top of the chapter in view.
    m_narrator->toggle(startingSentence());
}

void Reader::showSentence(int sentence) {
    if (!m_book || sentence < 0 || sentence >= m_book->sentenceCount())
        return;
    const Sentence &s = m_book->sentences.at(sentence);
    if (sentence == m_sentence && s.chapter == m_chapter)
        return;
    m_sentence = sentence;
    if (s.chapter != m_chapter)
        setChapter(s.chapter, s.paragraph);
    m_anchorParagraph = s.paragraph;
    emit progressChanged();
    m_saveTimer.start();
}

void Reader::followNarrator() {
    if (!m_book || !m_narrator || !m_narrator->active())
        return;
    const int sentence = m_narrator->sentence();
    if (sentence < 0 || sentence >= m_book->sentenceCount())
        return;
    m_sentence = sentence;
    const Sentence &s = m_book->sentences.at(sentence);
    if (s.chapter != m_chapter)
        setChapter(s.chapter, s.paragraph);
    m_anchorParagraph = s.paragraph;
    emit progressChanged();
    m_saveTimer.start();
}

void Reader::clearSearch() {
    m_folded.clear();
    m_searchQuery.clear();
    m_matches.clear();
    m_searchResults.clear();
    m_searchIndex = -1;
    m_matchShown = false;
    emit searchChanged();
    emit matchChanged();
}

void Reader::search(const QString &query) {
    const QString trimmed = query.trimmed();
    if (!m_book || trimmed == m_searchQuery)
        return;
    m_searchQuery = trimmed;
    m_matches.clear();
    m_searchResults.clear();
    m_searchIndex = -1;
    m_matchShown = false;
    const QString needle = Text::fold(trimmed);
    if (!needle.isEmpty()) {
        if (m_folded.isEmpty()) {
            for (const Chapter &chapter : m_book->chapters) {
                QList<Folded> folded;
                folded.reserve(chapter.paragraphs.size());
                for (const Paragraph &p : chapter.paragraphs) {
                    Folded f;
                    f.text = Text::fold(p.text, &f.offsets);
                    folded.append(f);
                }
                m_folded.append(folded);
            }
        }
        for (int c = 0; c < m_folded.size(); ++c)
            for (int p = 0; p < m_folded.at(c).size(); ++p) {
                const Folded &f = m_folded.at(c).at(p);
                const QString &text = m_book->chapters.at(c).paragraphs.at(p).text;
                for (const auto &[start, end] : Text::find(text, f.text, f.offsets, needle))
                    m_matches.append({c, p, start, end});
            }
    }
    // The list shows each match with a little of the text around it, cut
    // at a space so it starts and ends on whole words.
    const int listed = qMin(int(m_matches.size()), SearchListLimit);
    for (int i = 0; i < listed; ++i) {
        const Match &m = m_matches.at(i);
        const QString &text = m_book->chapters.at(m.chapter).paragraphs.at(m.paragraph).text;
        int from = qMax(0, m.start - 40);
        if (from > 0) {
            const int space = text.indexOf(QLatin1Char(' '), from);
            from = space >= 0 && space < m.start ? space + 1 : from;
        }
        const int end = m.end;
        int to = qMin(int(text.size()), end + 80);
        if (to < text.size()) {
            const int space = text.lastIndexOf(QLatin1Char(' '), to);
            to = space > end ? space : to;
        }
        m_searchResults.append(QVariantMap{
            {"chapter", m.chapter},
            {"paragraph", m.paragraph},
            {"start", m.start},
            {"end", end},
            {"chapterTitle", m_book->chapters.at(m.chapter).title},
            {"before", (from > 0 ? QStringLiteral("…") : QString()) + text.mid(from, m.start - from)},
            {"text", text.mid(m.start, end - m.start)},
            {"after", text.mid(end, to - end) + (to < text.size() ? QStringLiteral("…") : QString())},
        });
    }
    emit searchChanged();
    emit matchChanged();
}

QVariantMap Reader::match() const {
    if (!m_matchShown || m_searchIndex < 0 || m_searchIndex >= m_matches.size())
        return {};
    const Match &m = m_matches.at(m_searchIndex);
    return {{"chapter", m.chapter}, {"paragraph", m.paragraph}, {"start", m.start}, {"end", m.end}};
}

void Reader::showMatch(int index) {
    if (!m_book || index < 0 || index >= m_matches.size())
        return;
    const Match &m = m_matches.at(index);
    m_searchIndex = index;
    m_matchShown = true;
    goTo(m.chapter, m.paragraph, m.start);
    emit matchChanged();
}

int Reader::matchAtPosition() const {
    int chapter = m_chapter, paragraph = m_anchorParagraph, offset = 0;
    if (m_book && m_sentence < m_book->sentenceCount() && m_book->sentences.at(m_sentence).chapter == m_chapter) {
        const Sentence &s = m_book->sentences.at(m_sentence);
        paragraph = s.paragraph;
        offset = s.start;
    }
    for (int i = 0; i < m_matches.size(); ++i) {
        const Match &m = m_matches.at(i);
        if (std::tie(m.chapter, m.paragraph, m.start) >= std::tie(chapter, paragraph, offset))
            return i;
    }
    return int(m_matches.size());
}

bool Reader::atShownMatch() const {
    if (!m_book || m_searchIndex < 0 || m_searchIndex >= m_matches.size())
        return false;
    const Match &m = m_matches.at(m_searchIndex);
    return m_chapter == m.chapter && m_sentence == m_book->sentenceAt(m.chapter, m.paragraph, m.start);
}

void Reader::nextMatch() {
    if (m_matches.isEmpty())
        return;
    const int next = atShownMatch() ? m_searchIndex + 1 : matchAtPosition();
    showMatch(next < m_matches.size() ? next : 0);
}

void Reader::previousMatch() {
    if (m_matches.isEmpty())
        return;
    const int previous = (atShownMatch() ? m_searchIndex : matchAtPosition()) - 1;
    showMatch(previous >= 0 ? previous : int(m_matches.size()) - 1);
}

void Reader::readMatch(int index) {
    if (!m_book || index < 0 || index >= m_matches.size())
        return;
    showMatch(index);
    const Match &m = m_matches.at(index);
    readFrom(m.paragraph, m.start);
}

void Reader::hideMatch() {
    if (!m_matchShown)
        return;
    m_matchShown = false;
    emit matchChanged();
}

void Reader::saveNow() {
    m_saveTimer.stop();
    if (!m_book || !m_library || m_sentence >= m_book->sentenceCount())
        return;
    const Sentence &s = m_book->sentences.at(m_sentence);
    // A place saved inside this sentence is kept as it is, so saving again
    // never moves it.
    int offset = s.start;
    const LibraryEntry saved = m_library->entry(m_book->path);
    if (saved.offset >= 0 && saved.chapter == s.chapter && saved.paragraph == s.paragraph
        && m_book->sentenceAt(saved.chapter, saved.paragraph, saved.offset) == m_sentence)
        offset = saved.offset;
    // The text there, enough of it to find the place again on its own.
    const QString anchor = m_book->chapters.at(s.chapter).paragraphs.at(s.paragraph).text.mid(offset, 60);
    m_library->savePosition(m_book->path, s.chapter, s.paragraph, m_sentence, m_book->sentenceCount(), offset, anchor);
    if (m_sync)
        m_sync->reading(m_sentence);
}

void Reader::setError(const QString &error) {
    if (error == m_error)
        return;
    m_error = error;
    emit errorChanged();
}

void Reader::clearError() { setError({}); }

void Reader::setFontSize(int size) {
    size = qBound(12, size, 48);
    if (size == m_fontSize)
        return;
    m_fontSize = size;
    QSettings().setValue("reader/fontSize", size);
    emit appearanceChanged();
}

void Reader::setLineHeight(double height) {
    height = qBound(1.0, std::round(height * 10) / 10, 2.4);
    if (qFuzzyCompare(height, m_lineHeight))
        return;
    m_lineHeight = height;
    QSettings().setValue("reader/lineHeight", height);
    emit appearanceChanged();
}

void Reader::setContentWidth(int width) {
    width = qBound(420, width, 1600);
    if (width == m_contentWidth)
        return;
    m_contentWidth = width;
    QSettings().setValue("reader/contentWidth", width);
    emit appearanceChanged();
}

void Reader::setSerif(bool serif) {
    if (serif == m_serif)
        return;
    m_serif = serif;
    QSettings().setValue("reader/serif", serif);
    emit appearanceChanged();
}

template <typename T> void Reader::setFocusSetting(T &member, const T &value, const char *key) {
    if (member == value)
        return;
    member = value;
    QSettings().setValue(key, value);
    emit focusChanged();
}

void Reader::setFocusMode(bool on) { setFocusSetting(m_focusMode, on, "reader/focusMode"); }
void Reader::setFadeRead(bool on) { setFocusSetting(m_fadeRead, on, "reader/fadeRead"); }
void Reader::setSteadyLine(bool on) { setFocusSetting(m_steadyLine, on, "reader/steadyLine"); }
void Reader::setHideControls(bool on) { setFocusSetting(m_hideControls, on, "reader/hideControls"); }

void Reader::setSpotlight(const QString &spotlight) {
    if (spotlights().contains(spotlight))
        setFocusSetting(m_spotlight, spotlight, "reader/spotlight");
}

void Reader::setHighlight(const QString &highlight) {
    if (highlights().contains(highlight))
        setFocusSetting(m_highlight, highlight, "reader/highlight");
}

void Reader::setHighlightStrength(const QString &strength) {
    if (strengths().contains(strength))
        setFocusSetting(m_highlightStrength, strength, "reader/highlightStrength");
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_reader.cpp"

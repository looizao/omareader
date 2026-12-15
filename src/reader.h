#pragma once

#include "book.h"

#include <QFutureWatcher>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

class Annotations;
class Exporter;
class FilePicker;
class Library;
class Narrator;
class ReadingStats;
class ProgressSync;

// The open book and what the window shows of it: the current chapter's
// paragraphs, the reading position, and the reading appearance. Exposed to
// QML as `reader`.
class Reader : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool hasBook READ hasBook NOTIFY bookChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // While a scanned PDF opens: how many of its pages have had their text
    // recognised, out of how many. Both 0 for any other book.
    Q_PROPERTY(int pagesRecognised READ pagesRecognised NOTIFY recognitionChanged)
    Q_PROPERTY(int pagesToRecognise READ pagesToRecognise NOTIFY recognitionChanged)
    Q_PROPERTY(QString path READ path NOTIFY bookChanged)
    Q_PROPERTY(QString title READ title NOTIFY bookChanged)
    Q_PROPERTY(QString author READ author NOTIFY bookChanged)
    Q_PROPERTY(QStringList chapterTitles READ chapterTitles NOTIFY bookChanged)
    Q_PROPERTY(int chapterCount READ chapterCount NOTIFY bookChanged)
    Q_PROPERTY(int chapter READ chapter NOTIFY chapterChanged)
    Q_PROPERTY(QString chapterTitle READ chapterTitle NOTIFY chapterChanged)
    Q_PROPERTY(QVariantList paragraphs READ paragraphs NOTIFY chapterChanged)
    Q_PROPERTY(int anchorParagraph READ anchorParagraph NOTIFY chapterChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    // The sentence the reading is at, as the voice and the server count them.
    Q_PROPERTY(int sentence READ sentence NOTIFY progressChanged)
    Q_PROPERTY(int minutesLeftInChapter READ minutesLeftInChapter NOTIFY progressChanged)
    // How long the rest of the book takes to hear at the voice's speed.
    Q_PROPERTY(int minutesLeft READ minutesLeft NOTIFY progressChanged)
    // Whether a bookmark marks the paragraph the reading position is in.
    Q_PROPERTY(bool bookmarked READ bookmarked NOTIFY bookmarkedChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY appearanceChanged)
    Q_PROPERTY(double lineHeight READ lineHeight WRITE setLineHeight NOTIFY appearanceChanged)
    Q_PROPERTY(int contentWidth READ contentWidth WRITE setContentWidth NOTIFY appearanceChanged)
    Q_PROPERTY(bool serif READ serif WRITE setSerif NOTIFY appearanceChanged)
    // Aids for keeping the eyes on the words being read. Focus mode turns
    // the chosen ones on together; the highlight settings apply always.
    Q_PROPERTY(bool focusMode READ focusMode WRITE setFocusMode NOTIFY focusChanged)
    // "off", "paragraph" or "sentence": what stays lit while the rest dims.
    Q_PROPERTY(QString spotlight READ spotlight WRITE setSpotlight NOTIFY focusChanged)
    // Fade the text already read, so the eye is not pulled back to it.
    Q_PROPERTY(bool fadeRead READ fadeRead WRITE setFadeRead NOTIFY focusChanged)
    // Keep the spoken line at one height and scroll the text under it.
    Q_PROPERTY(bool steadyLine READ steadyLine WRITE setSteadyLine NOTIFY focusChanged)
    // Hide the bars while the voice plays, until the mouse or a key wakes them.
    Q_PROPERTY(bool hideControls READ hideControls WRITE setHideControls NOTIFY focusChanged)
    // "glass", "both", "word" or "sentence": a glass window over the spoken
    // word, or which of the word and sentence the colour highlight marks.
    Q_PROPERTY(QString highlight READ highlight WRITE setHighlight NOTIFY focusChanged)
    // A search of the whole book: what was asked, every match there is,
    // and the first of them listed as {chapter, paragraph, start, end,
    // chapterTitle, before, text, after}, the text around the match included.
    Q_PROPERTY(QString searchQuery READ searchQuery NOTIFY searchChanged)
    Q_PROPERTY(int searchCount READ searchCount NOTIFY searchChanged)
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchChanged)
    // The match last shown, and the same as {chapter, paragraph, start, end}
    // while it is marked in the text; empty once the mark is put away.
    Q_PROPERTY(int searchIndex READ searchIndex NOTIFY matchChanged)
    Q_PROPERTY(QVariantMap match READ match NOTIFY matchChanged)
    // "subtle", "normal" or "strong".
    Q_PROPERTY(QString highlightStrength READ highlightStrength WRITE setHighlightStrength NOTIFY focusChanged)

public:
    Reader(Library *library, Narrator *narrator, FilePicker *picker, QObject *parent = nullptr);
    ~Reader() override;

    bool hasBook() const { return m_book != nullptr; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    int pagesRecognised() const { return m_pagesRecognised; }
    int pagesToRecognise() const { return m_pagesToRecognise; }
    // Stops opening the book, as when recognising a scanned PDF's text
    // takes longer than the reader wants to wait. The pages done are kept.
    Q_INVOKABLE void cancelLoading();
    QString path() const { return m_book ? m_book->path : QString(); }
    QString title() const { return m_book ? m_book->title : QString(); }
    QString author() const { return m_book ? m_book->author : QString(); }
    QStringList chapterTitles() const;
    int chapterCount() const { return m_book ? int(m_book->chapters.size()) : 0; }
    int chapter() const { return m_chapter; }
    QString chapterTitle() const;
    QVariantList paragraphs() const { return m_paragraphs; }
    int anchorParagraph() const { return m_anchorParagraph; }
    double progress() const;
    int minutesLeftInChapter() const;
    int minutesLeft() const;
    BookPtr book() const { return m_book; }
    int sentence() const { return m_sentence; }
    bool bookmarked() const;

    int fontSize() const { return m_fontSize; }
    double lineHeight() const { return m_lineHeight; }
    int contentWidth() const { return m_contentWidth; }
    bool serif() const { return m_serif; }
    void setFontSize(int size);
    void setLineHeight(double height);
    void setContentWidth(int width);
    void setSerif(bool serif);

    bool focusMode() const { return m_focusMode; }
    QString spotlight() const { return m_spotlight; }
    bool fadeRead() const { return m_fadeRead; }
    bool steadyLine() const { return m_steadyLine; }
    bool hideControls() const { return m_hideControls; }
    QString highlight() const { return m_highlight; }
    QString highlightStrength() const { return m_highlightStrength; }
    void setFocusMode(bool on);
    void setSpotlight(const QString &spotlight);
    void setFadeRead(bool on);
    void setSteadyLine(bool on);
    void setHideControls(bool on);
    void setHighlight(const QString &highlight);
    void setHighlightStrength(const QString &strength);

    // At most this many matches are listed; every one can still be stepped to.
    static constexpr int SearchListLimit = 500;
    QString searchQuery() const { return m_searchQuery; }
    int searchCount() const { return int(m_matches.size()); }
    QVariantList searchResults() const { return m_searchResults; }
    int searchIndex() const { return m_searchIndex; }
    QVariantMap match() const;
    // Finds the text everywhere in the open book, ignoring case, accents and
    // the kind of quotes and dashes; an empty query clears the search.
    Q_INVOKABLE void search(const QString &query);
    // Goes to a match and marks it in the text.
    Q_INVOKABLE void showMatch(int index);
    // The match after or before the one shown; with none shown yet, or once
    // the reading has moved on from it, the first one after or before the
    // reading position. Both wrap around.
    Q_INVOKABLE void nextMatch();
    Q_INVOKABLE void previousMatch();
    // Goes to a match and reads aloud from its sentence.
    Q_INVOKABLE void readMatch(int index);
    // Takes the mark off the match, keeping the search.
    Q_INVOKABLE void hideMatch();

    Q_INVOKABLE void open(const QString &pathOrUrl);
    Q_INVOKABLE void openDialog();
    // Saves pasted text to the library and opens it; false when there is
    // nothing to save. A web page's text keeps its address and byline.
    Q_INVOKABLE bool addText(const QString &title, const QString &text, const QString &source = {},
                             const QString &author = {});
    Q_INVOKABLE void closeBook();
    Q_INVOKABLE void goToChapter(int chapter);
    Q_INVOKABLE void nextChapter();
    Q_INVOKABLE void previousChapter();
    // The paragraph at the top of the view, as the user scrolls.
    Q_INVOKABLE void setVisibleParagraph(int paragraph);
    // Starts reading aloud at a clicked character.
    Q_INVOKABLE void readFrom(int paragraph, int offset);
    Q_INVOKABLE void togglePlay();
    // Where reading starts from: the reading position when it is in the
    // chapter in view, otherwise the top of the chapter in view.
    int startingSentence() const;
    // Moves the reading position to a sentence, turning to its chapter, as
    // RSVP does while it shows the sentence's words.
    void showSentence(int sentence);
    Q_INVOKABLE void clearError();
    // Exports the open book as audio with the narrator's voice and speed and
    // the exporter's remembered layout, format and folder.
    void setExporter(Exporter *exporter) { m_exporter = exporter; }
    // The open book's bookmarks, highlights and notes.
    void setAnnotations(Annotations *annotations);
    // Where the time spent with each book is counted.
    void setStats(ReadingStats *stats);
    // Keeps the place of a book from a Kavita library in step with Kavita.
    void setProgressSync(ProgressSync *sync);
    // Bookmarks the sentence being read, or the one at the top of the view,
    // or removes the bookmark already in its paragraph.
    Q_INVOKABLE void toggleBookmark();
    // Shows a place in the book, as the bookmarks and notes list it.
    Q_INVOKABLE void goTo(int chapter, int paragraph, int offset);
    // A passage of the open chapter, and the same copied to the clipboard.
    Q_INVOKABLE QString passage(int paragraph, int start, int endParagraph, int end) const;
    Q_INVOKABLE void copyPassage(int paragraph, int start, int endParagraph, int end) const;
    // Puts any text on the clipboard, such as an error to paste elsewhere.
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE void exportAudio();
    // Roughly how long the whole book takes to hear at this speed.
    Q_INVOKABLE int audioMinutes(double speed) const;
    Q_INVOKABLE static bool isUrlOrPath(const QString &text);

    void openBook(BookPtr book); // for tests and the loader
    void saveNow();

signals:
    void bookChanged();
    void loadingChanged();
    void errorChanged();
    void recognitionChanged();
    void chapterChanged();
    void progressChanged();
    void appearanceChanged();
    void focusChanged();
    void bookmarkedChanged();
    void searchChanged();
    void matchChanged();

private:
    struct Match {
        int chapter = 0;
        int paragraph = 0;
        int start = 0;
        int end = 0;
    };
    struct Folded {
        QString text;
        QList<int> offsets;
    };
    // Forgets the search, as a different book or none at all does.
    void clearSearch();
    // The first match at or after the reading position.
    int matchAtPosition() const;
    // Whether the reading position is still where the match shown left it.
    bool atShownMatch() const;
    static QStringList spotlights() { return {"off", "paragraph", "sentence"}; }
    static QStringList highlights() { return {"glass", "both", "word", "sentence"}; }
    static QStringList strengths() { return {"subtle", "normal", "strong"}; }
    // Stores a focus setting and announces it, when it changed.
    template <typename T> void setFocusSetting(T &member, const T &value, const char *key);
    void setChapter(int chapter, int anchorParagraph);
    void setError(const QString &error);
    void followNarrator();

    Library *m_library;
    Narrator *m_narrator;
    FilePicker *m_picker;
    Exporter *m_exporter = nullptr;
    Annotations *m_annotations = nullptr;
    ReadingStats *m_stats = nullptr;
    ProgressSync *m_sync = nullptr;
    BookPtr m_book;
    // How many words the book has before each sentence, and in all at the
    // end, so the time left is a subtraction.
    QList<int> m_wordsBefore;
    QFutureWatcher<std::pair<std::shared_ptr<Book>, QString>> m_loader;
    QString m_loadingPath;
    bool m_loading = false;
    // Set to stop the load in progress; each load has its own.
    std::shared_ptr<std::atomic<bool>> m_cancelLoad;
    int m_pagesRecognised = 0;
    int m_pagesToRecognise = 0;
    QString m_error;
    int m_chapter = 0;
    int m_anchorParagraph = 0;
    int m_sentence = 0;
    QVariantList m_paragraphs;
    QTimer m_saveTimer;

    QString m_searchQuery;
    QList<Match> m_matches;
    QVariantList m_searchResults;
    int m_searchIndex = -1;
    bool m_matchShown = false;
    // The open book's paragraphs folded for searching, by chapter, made on
    // the first search.
    QList<QList<Folded>> m_folded;

    int m_fontSize = 20;
    double m_lineHeight = 1.5;
    int m_contentWidth = 720;
    bool m_serif = true;

    bool m_focusMode = false;
    QString m_spotlight = QStringLiteral("paragraph");
    bool m_fadeRead = true;
    bool m_steadyLine = true;
    bool m_hideControls = true;
    QString m_highlight = QStringLiteral("glass");
    QString m_highlightStrength = QStringLiteral("normal");
};

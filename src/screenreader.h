#pragma once

#include "narrator.h"
#include "screencapture.h"
#include "screenrecogniser.h"
#include "screenscroll.h"
#include "screentext.h"

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QRectF>
#include <QTimer>
#include <QVariantList>
#include <functional>

class Theme;

// What the reader needs from the desktop it reads. ScreenApp's is the real
// one; tests have their own.
class ScreenDesk {
public:
    struct Output {
        QString name;
        QRect geometry; // logical, in the layout of all outputs
    };
    virtual ~ScreenDesk() = default;
    // Asked for at every pick, since they can change.
    virtual QList<Output> outputs() const = 0;
    // Takes the mouse pointer off the screen and calls done once it is gone,
    // until showPointer(). A pointer the compositor draws itself is in the
    // pictures taken of the screen, over whatever word it was left on.
    virtual void hidePointer(const std::function<void()> &done) = 0;
    virtual void showPointer() = 0;

    // The window at a place in the layout of all outputs.
    struct Target {
        // Changes when the window goes, moves, or is no longer the one
        // showing there; empty when there is none, or no way to know.
        QString id;
        bool terminal = false;
        QRect area = {}; // in the same layout; empty when not known
        QString title = {};
    };
    virtual Target under(const QPoint &place) const = 0;
    // Turns the mouse wheel this many notches, down when positive, over a
    // place on the output being read, with the reader's window letting
    // nothing else through, and calls done with whether it did. Nothing is
    // ever clicked or typed.
    virtual void turn(const QPointF &place, int notches, const std::function<void(bool)> &done) = 0;
    // Turns nothing more, and calls nothing more.
    virtual void stopTurning() = 0;
};

// `omareader screen`: reads aloud the text in a part of the screen, over a
// frozen picture of it, each word lit where it is. Or the whole page that
// scrolls there, taken by scrolling it. This is the whole of a reading, from the pick to the last word; ScreenApp gives it a window.
//
// What is on the screen may be anything, so it stays in this process's
// memory and in the session's private directory, which the voice needs. The
// library, the audio cache, the statistics and the server have no part in
// it, and no message or log repeats any of it.
class ScreenReader : public QObject, private ScreenPlace {
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    // The frozen picture and where it is, in logical coordinates from the
    // output's top left. Everything below is in the same coordinates.
    Q_PROPERTY(QImage picture READ picture NOTIFY pictureChanged)
    Q_PROPERTY(QRectF region READ region NOTIFY pictureChanged)
    // The sentence being read, as {rect, image} a line: that piece of the
    // picture with its background tinted.
    Q_PROPERTY(QVariantList sentence READ sentence NOTIFY highlightChanged)
    // The word being heard, as {rect, image}: two when it is split across
    // lines. The image is that piece of the picture in the accent.
    Q_PROPERTY(QVariantList word READ word NOTIFY highlightChanged)
    // A scrolled page in place of the picture: how tall it is, in strips to
    // draw it with. The region is where it shows, and the highlights' tops
    // are from the page's.
    Q_PROPERTY(bool whole READ whole NOTIFY pictureChanged)
    Q_PROPERTY(double pageHeight READ pageHeight NOTIFY pictureChanged)
    Q_PROPERTY(int stripCount READ stripCount NOTIFY pictureChanged)
    Q_PROPERTY(double stripHeight READ stripHeight NOTIFY pictureChanged)
    // While a page is taken: how many screens of it there are so far, and
    // whether the last picture is being taken, with nothing over it.
    Q_PROPERTY(int screens READ screens NOTIFY captureChanged)
    Q_PROPERTY(bool uncovered READ uncovered NOTIFY captureChanged)
    // What is worth knowing about a page that isn't all there.
    Q_PROPERTY(QString notice READ notice NOTIFY pictureChanged)
    Q_PROPERTY(int number READ number NOTIFY highlightChanged)
    Q_PROPERTY(int count READ count NOTIFY highlightChanged)
    // What went wrong, and whether choosing another region may put it right.
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(bool canRetry READ canRetry NOTIFY stateChanged)

public:
    enum State { Picking, Capturing, Recognising, Preparing, Playing, Paused, Failed, Closed };
    Q_ENUM(State)

    // directory is the session's private one.
    ScreenReader(const QString &directory, ScreenDesk *desk, Theme *theme, QObject *parent = nullptr);
    ~ScreenReader() override;

    // Checks that everything needed is installed, then lets the user pick,
    // or reads region straight away when one is given.
    // whole takes the page that scrolls there and not only what shows.
    void begin(const QRect &region = {}, bool whole = false);
    // For a problem found before the reading could begin.
    void fail(const QString &message, bool canRetry = false);
    // The output moved, turned or changed scale: the picture no longer
    // matches what is under it.
    void displayChanged();

    Q_INVOKABLE void toggle();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void next();
    Q_INVOKABLE void retry();
    Q_INVOKABLE void close();
    // From a reading of what shows, to one of the whole page it is part of.
    Q_INVOKABLE void readWhole();
    // Enough of the page: reads what was taken.
    Q_INVOKABLE void readNow();
    Q_INVOKABLE QImage strip(int index) const { return m_scroll.page().strip(index); }

    State state() const { return m_state; }
    QImage picture() const { return m_picture; }
    QRectF region() const { return m_region; }
    QVariantList sentence() const { return m_sentence; }
    QVariantList word() const { return m_word; }
    bool whole() const { return m_whole && !m_scroll.page().isEmpty(); }
    double pageHeight() const { return m_scroll.page().height() / scale(); }
    int stripCount() const { return whole() ? m_scroll.page().stripCount() : 0; }
    double stripHeight() const { return ScreenPage::StripRows / scale(); }
    int screens() const { return qMax(1, int(m_scroll.screens())); }
    bool uncovered() const { return m_uncovered; }
    QString notice() const { return m_notice; }
    const ScreenScroll &scroll() const { return m_scroll; }
    void setLimitsForTests(const ScreenScroll::Limits &limits) { m_limits = limits; }
    int number() const { return m_number; }
    int count() const { return m_count; }
    QString message() const { return m_message; }
    bool canRetry() const { return m_canRetry; }
    // The output being read, empty while there is none.
    QString output() const { return m_output.name; }
    // Milliseconds from the region being confirmed to each stage, as they
    // are reached; for --timings.
    const QList<std::pair<QString, qint64>> &timings() const { return m_timings; }

    Narrator *narrator() { return &m_narrator; }
    const ScreenText &text() const { return m_text; }
    // For tests: recognises the text without reading it, so what is drawn
    // can be checked on machines without an audio device.
    void keepQuietForTests() { m_quiet = true; }

    // The reader's bar and the room around it, which ScreenView.qml draws.
    static constexpr int BarHeight = 46;
    static constexpr int BarGap = 10;
    // How long a message stays up when nobody answers it.
    static constexpr int MessageMs = 20000;
    static constexpr int VoiceMs = 60000;

signals:
    void stateChanged();
    void pictureChanged();
    void highlightChanged();
    void captureChanged();
    // The reading is over; with the status the command exits with.
    void closed(int status);

private:
    void setState(State state);
    void reach(const QString &stage);
    void place(const QRect &region);
    void onCaptured(const QImage &picture);
    void onRecognised();
    void takePage();
    void onPage(ScreenScroll::End end);
    double scale() const;
    QImage piece(const QRect &pixels) const;
    // ScreenPlace, for the scrolling.
    void grab(const std::function<void(const QImage &)> &done) override;
    void turn(int notches, const std::function<void(bool)> &done) override;
    void uncover(const std::function<void()> &done) override;
    void onNarrator();
    void updateHighlight();
    // Ends the picker, the recogniser and the voice, and forgets the text.
    void halt();
    QString missing();

    QString m_directory;
    ScreenDesk *m_desk;
    Theme *m_theme;
    ScreenCapture m_capture;
    ScreenCapture::Tools m_tools;
    ScreenRecogniser m_recogniser;
    ScreenScroll m_scroll;
    ScreenScroll::Limits m_limits;
    std::function<void(const QImage &)> m_grabbed;
    QString m_target;
    QString m_title; // of the window the page is in
    QRect m_window;  // the window that was picked, when it was a whole one
    QPoint m_wheelAt; // in the layout of all outputs
    QTimer m_timeout;
    Narrator m_narrator;

    State m_state = Picking;
    ScreenDesk::Output m_output;
    QRect m_picked;
    QImage m_picture;
    QSize m_size;     // of the output's picture, in pixels
    QPoint m_corner;  // where m_picture is in it
    bool m_whole = false;
    bool m_uncovered = false;
    QString m_notice;
    QRectF m_region;
    ScreenText m_text;
    QVariantList m_sentence, m_word;
    int m_tinted = -1; // the sentence m_sentence is of
    int m_number = 0, m_count = 0;
    QList<int> m_numbers; // of each sentence, counting those that are said
    QString m_message;
    bool m_canRetry = false;
    bool m_quiet = false;
    QElapsedTimer m_clock;
    QList<std::pair<QString, qint64>> m_timings;
};

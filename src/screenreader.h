#pragma once

#include "narrator.h"
#include "screencapture.h"
#include "screentext.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QImage>
#include <QObject>
#include <QProcess>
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
};

// `omareader screen`: reads aloud the text in a part of the screen, over a
// frozen picture of it, each word lit where it is. This is the whole of a
// reading, from the pick to the last word; ScreenApp gives it a window.
//
// What is on the screen may be anything, so it stays in this process's
// memory and in the session's private directory, which the voice needs. The
// library, the audio cache, the statistics and the server have no part in
// it, and no message or log repeats any of it.
class ScreenReader : public QObject {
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
    Q_PROPERTY(int number READ number NOTIFY highlightChanged)
    Q_PROPERTY(int count READ count NOTIFY highlightChanged)
    // What went wrong, and whether choosing another region may put it right.
    Q_PROPERTY(QString message READ message NOTIFY stateChanged)
    Q_PROPERTY(bool canRetry READ canRetry NOTIFY stateChanged)

public:
    enum State { Picking, Recognising, Preparing, Playing, Paused, Failed, Closed };
    Q_ENUM(State)

    // directory is the session's private one.
    ScreenReader(const QString &directory, ScreenDesk *desk, Theme *theme, QObject *parent = nullptr);
    ~ScreenReader() override;

    // Checks that everything needed is installed, then lets the user pick,
    // or reads region straight away when one is given.
    void begin(const QRect &region = {});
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

    State state() const { return m_state; }
    QImage picture() const { return m_picture; }
    QRectF region() const { return m_region; }
    QVariantList sentence() const { return m_sentence; }
    QVariantList word() const { return m_word; }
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

    // How long a message stays up when nobody answers it.
    static constexpr int MessageMs = 20000;
    static constexpr int RecogniseMs = 30000;
    static constexpr int VoiceMs = 60000;

signals:
    void stateChanged();
    void pictureChanged();
    void highlightChanged();
    // The reading is over; with the status the command exits with.
    void closed(int status);

private:
    void setState(State state);
    void reach(const QString &stage);
    void place(const QRect &region);
    void onCaptured(const QImage &picture);
    void recognise();
    void onRecognised(const QByteArray &tsv);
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
    QProcess m_recogniser;
    QTimer m_timeout;
    QString m_tesseract, m_languages;
    QFutureWatcher<ScreenText::Prepared> m_preparing;
    ScreenText::Prepared m_prepared;
    Narrator m_narrator;

    State m_state = Picking;
    ScreenDesk::Output m_output;
    QRect m_picked;
    QImage m_picture;
    QSize m_whole;    // the size of the output's whole picture, in pixels
    QPoint m_corner;  // where m_picture is in it
    QRectF m_region;
    ScreenText m_text;
    QVariantList m_sentence, m_word;
    int m_tinted = -1; // the sentence m_sentence is of
    int m_number = 0, m_count = 0;
    QString m_message;
    bool m_canRetry = false;
    bool m_quiet = false;
    QElapsedTimer m_clock;
    QList<std::pair<QString, qint64>> m_timings;
};

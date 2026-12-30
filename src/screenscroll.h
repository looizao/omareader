#pragma once

#include "screenpage.h"

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QTimer>
#include <functional>

// The place on the screen being scrolled: ScreenReader's is a region of the
// real one, tests have pages of their own.
class ScreenPlace {
public:
    virtual ~ScreenPlace() = default;
    // A picture of it as it is now, or a null one.
    virtual void grab(const std::function<void(const QImage &)> &done) = 0;
    // Turns the mouse wheel over it this many notches, down when positive.
    // False when that wasn't safe, and nothing was turned.
    virtual void turn(int notches, const std::function<void(bool)> &done) = 0;
    // Takes the reader's own bar out of the pictures, for the last one.
    virtual void uncover(const std::function<void()> &done) = 0;
};

// Takes a whole page by scrolling it: up to its top, down to its end a
// little at a time, joining the pictures as it goes, and back to where it
// was. It turns the wheel only as far as it can tell what each turn did, and
// ends the page where it can't.
class ScreenScroll : public QObject {
    Q_OBJECT

public:
    // Why the page ends where it does.
    enum End {
        Bottom,  // it is all there
        Unmoved, // it doesn't scroll; the page is what was showing
        Asked,   // readNow()
        Limit,   // as much as is taken at once
        Lost,    // a move that couldn't be told for sure
        Stopped, // turning the wheel was no longer safe
    };
    Q_ENUM(End)

    struct Limits {
        int screens = 50;
        int ms = 60000;
        qint64 bytes = 256ll << 20;
    };

    explicit ScreenScroll(ScreenPlace *place, QObject *parent = nullptr);

    // hiddenRows at the bottom of the pictures are under the reader's bar.
    // showing is about how many rows of the page are in sight at once, as
    // far as is known before it has moved.
    void start(int hiddenRows, int showing, const Limits &limits);
    // Ends the page here, and goes back to where it was.
    void readNow();
    // Turns nothing more and says nothing more.
    void cancel();
    // Forgets the page as well.
    void clear();

    const ScreenPage &page() const { return m_stitcher.page(); }
    // Where the page shows in the pictures.
    QRect area() const { return m_stitcher.area(); }
    // How much there is, in heights of the place.
    double screens() const;
    // Whether the page was left where it was found; known at the end.
    bool restored() const { return m_restored; }
    bool fromTop() const { return m_fromTop; }
    // Waits this many times less, for pages that move at once.
    void hurryForTests(int times) { m_hurry = times; }

signals:
    // More of the page is known; what there is of it won't change.
    void grown();
    void finished(ScreenScroll::End end);
    void failed();

private:
    using Then = std::function<void(const QImage &)>;
    // Turns the wheel and hands over the picture once it has come to rest.
    void turn(int notches, const Then &then);
    void rest(const Then &then);
    void look(const Then &then);

    void probe();
    void climb();
    void descend();
    void onPicture(const QImage &picture);
    void recover(bool still);
    void tryEnd(const QImage &picture);
    void end(End why);
    void restore();
    ScreenStitcher::Move fromStart(const QImage &picture) const;
    void done();

    ScreenPlace *m_place;
    Limits m_limits;
    ScreenStitcher m_stitcher;
    QTimer m_wait;
    QElapsedTimer m_clock, m_resting, m_returning;
    quint64 m_run = 0; // answers to an earlier one are dropped
    int m_hidden = 0;
    int m_showing = 0;
    int m_hurry = 1;
    int m_restMs = 0;  // the least a turn takes
    QImage m_initial;  // as it was found
    QImage m_latest;   // the last picture at rest
    QImage m_before;   // the one before the turn
    QImage m_moving;   // the last one while it comes to rest
    int m_direction = 1;
    int m_notch = 0;   // rows a notch moves it
    int m_step = 1;    // notches at a time
    int m_ahead = 0;   // notches turned since the last picture that joined
    int m_tries = 0;
    int m_lost = 0;    // turns taken to find it again
    int m_at = -1;     // the page's row at the top on the way back, if known
    int m_home = -1;   // the page's row at the top when it was found
    bool m_fromTop = false;
    bool m_restored = false;
    bool m_asked = false;
    bool m_ending = false;
    bool m_plainEnd = false; // its last picture isn't joined, as it is blank
    End m_why = Bottom;
};

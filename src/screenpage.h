#pragma once

#include <QByteArray>
#include <QCache>
#include <QImage>
#include <QList>
#include <QRect>
#include <QSize>
#include <memory>

// A page taller than the screen, as one picture. It is kept in memory only,
// compressed in strips a couple of hundred rows high, and only the strips
// being looked at are opened, so a long document takes megabytes rather than
// gigabytes and no texture has to be as tall as the page.
class ScreenPage {
public:
    static constexpr int StripRows = 256;

    int width() const { return m_width; }
    int height() const { return m_height; }
    QSize size() const { return {m_width, m_height}; }
    bool isEmpty() const { return m_height == 0; }
    // Bytes kept, compressed.
    qint64 bytes() const { return m_bytes; }

    // Adds these rows of the image at the bottom. Every image has to be as
    // wide as the first.
    void append(const QImage &image, int fromRow, int rows);
    // The best row to cut the page at between these two: in the middle of
    // the widest stretch with nothing written across it.
    int gap(int fromRow, int toRow) const;
    // A piece of the page, clipped to it.
    QImage copy(const QRect &area) const;
    // The page strip by strip; the last can be shorter than the others.
    int stripCount() const { return (m_height + StripRows - 1) / StripRows; }
    QImage strip(int index) const;

private:

    int m_width = 0;
    int m_height = 0;
    qint64 m_bytes = 0;
    QList<QByteArray> m_strips; // whole strips, compressed
    QImage m_open;              // the one being filled
    int m_openRows = 0;
    std::unique_ptr<QCache<int, QImage>> m_decoded = std::make_unique<QCache<int, QImage>>(24);
};

// Joins pictures of the same place taken as it scrolls into one page.
//
// It never guesses. Two pictures are joined only when most of what is
// written in them agrees on how far it moved and no other distance explains
// it nearly as well; otherwise it says so and the page ends there. What
// doesn't move (toolbars, side panels, headers stuck to the top) and what
// moves by itself (scroll bars, counters) is told apart from the page in the
// first pair and left out of it.
class ScreenStitcher {
public:
    enum Outcome {
        First,     // the first picture, with nothing to join it to
        Joined,    // moved down by shift() rows
        Still,     // hasn't moved
        Uncertain, // can't be placed for sure, or is above it (a negative shift())
    };

    // hiddenRows at the bottom of each picture aren't looked at or used,
    // for the reader's own bar; finish() takes a picture without it.
    explicit ScreenStitcher(int hiddenRows = 0) : m_hidden(hiddenRows) {}

    Outcome add(const QImage &picture);
    int shift() const { return m_shift; }
    // Adds what is left of the last picture: all of it from a picture taken
    // with nothing in the way, or, without one, what can be trusted.
    void finish(const QImage &last = {});

    // Whether nothing is written in this many rows at the bottom of a
    // picture that couldn't be joined.
    bool plainBelow(const QImage &picture, int rows, int hiddenRows) const;

    // Where the page shows in the pictures; valid once two were joined, and
    // the whole picture until then.
    QRect area() const { return m_area; }
    // The row of the page at the top of the area in the last picture.
    int position() const { return m_position; }
    const ScreenPage &page() const { return m_page; }
    int joined() const { return m_joined; }

    // How far down b is from a (negative when it is above), or nothing
    // certain.
    struct Move {
        enum Kind { None, By, Unknown } kind = Unknown;
        int rows = 0;
    };
    static Move between(const QImage &a, const QImage &b, int hiddenRows = 0,
                        const QRect &area = {});

private:
    static Move moveOf(const QImage &first, const QImage &second, int hiddenRows, const QRect &area);
    void findArea(const QImage &a, const QImage &b, int shift);

    int m_hidden = 0;
    int m_shift = 0;
    int m_position = 0;
    int m_joined = 0;
    int m_taken = 0; // the row of m_last, in its area, up to which the page has it
    QRect m_area;
    QImage m_last;
    ScreenPage m_page;
};
